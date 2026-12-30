#include "Reading.h"
#include "AudioMidi.h"
#include "Decoder.h"
#include "core/Midi.h"
#include "core/transcribe/Store.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <algorithm>
#include <cmath>

namespace Audio {

using Transcribe::StageState;

QString beatText(const Beats& b) {
    if (b.source == QLatin1String("you")) return QStringLiteral("%1 BPM (yours) · %2 beats a bar").arg(std::lround(b.bpm)).arg(b.beatsPerBar);
    if (b.steady()) return QStringLiteral("%1 BPM · %2 beats a bar").arg(std::lround(b.bpm)).arg(b.beatsPerBar);
    if (b.bpm > 0) return QStringLiteral("No steady beat (about %1 BPM): timing kept as played").arg(std::lround(b.bpm));
    return QStringLiteral("No beat found: timing kept as played");
}

QString sizeText(qint64 bytes) {
    return bytes >= 1024 * 1024 ? QStringLiteral("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 1) : QStringLiteral("%1 KB").arg(std::max<qint64>(1, bytes / 1024));
}

Reading::Reading(Store& store, const QVector<StepInfo>& steps, const QString& threadName, QObject* parent)
    : Steps(steps, threadName, parent), m_store(store) {}

QString Reading::draft() const { QMutexLocker l(&m_lock); return m_draft; }
int Reading::draftNotes() const { QMutexLocker l(&m_lock); return m_draftNotes; }

bool Reading::wantsDraft() const { return m_watched && !m_cancel && (!m_drafted.isValid() || m_drafted.elapsed() >= m_draftWait); }

void Reading::showDraft(const std::function<QVector<Note>()>& find) {
    QElapsedTimer cost;
    cost.start();
    Transcription t;
    t.notes = find();
    for (const Note& n : t.notes) t.duration = std::max(t.duration, n.end);
    const QString text = written(t, m_record, m_settings).text;
    {
        QMutexLocker l(&m_lock);
        m_draft = text;
        m_draftNotes = int(t.notes.size());
    }
    m_draftWait = std::max<qint64>(500, cost.elapsed() * 20);
    m_drafted.start();
    notify(true);
}

bool Reading::begin(const QString& path, const Settings& settings, QString* error, const QString& again) {
    auto failStart = [&](const QString& m) { if (error) *error = m; return false; };
    if (!idle()) return failStart(QStringLiteral("This reading has started already"));
    const QFileInfo fi(path);
    if (!fi.isFile()) return failStart(QStringLiteral("%1 isn't there").arg(fi.fileName()));
    m_path = fi.absoluteFilePath();
    m_settings = settings;
    const Record* before = again.isEmpty() ? nullptr : m_store.find(again);
    m_again = before != nullptr;
    m_record = before ? *before : Record{};
    if (!before) {
        m_record.id = m_store.newId();
        m_record.title = fi.completeBaseName();
        m_record.created = QDateTime::currentDateTime();
    }
    if (const YouTube::Media from = YouTube::Shelf::at(m_path); !from.address.isEmpty()) {
        m_record.link = from.address;
        if (!before && !from.title.isEmpty()) m_record.title = from.title;
    }
    m_record.sourcePath = m_path;
    m_record.sourceName = fi.fileName();
    m_record.sourceSize = fi.size();
    m_record.modified = QDateTime::currentDateTime();
    m_record.format = fi.suffix().toUpper() + (isVideoExtension(fi.suffix()) ? QStringLiteral(" video") : QString());
    m_draft.clear();
    m_draftNotes = 0;
    m_drafted.invalidate();
    m_hold.reset(m_path);
    launch();
    return true;
}

bool Reading::keep(int step, const Transcription& t) {
    set(step, StageState::Running);
    MidiOptions mo;
    mo.followBeat = m_settings.followBeat;
    mo.title = m_record.title;
    mo.pedals = true;
    int ppq = 0;
    QString err;
    const QByteArray midi = toMidi(t, mo, &ppq);
    if (!t.notes.isEmpty()) {
        Midi::File back;
        if (!Midi::parse(midi, &back, &err)) { fail(step, QStringLiteral("The MIDI written couldn't be read back: %1").arg(err)); return false; }
        if (back.notes.isEmpty()) { fail(step, QStringLiteral("The MIDI written has no notes")); return false; }
    }
    if (m_cancel) return false;
    const QString id = m_record.id;
    if (!m_store.saveAnalysis(id, m_activations, m_waveform) || !m_store.saveTranscription(id, t) || !m_store.saveMidi(id, midi)) {
        fail(step, QStringLiteral("The reading couldn't be saved in shhh's data folder"));
        return false;
    }
    set(step, StageState::Done, t.notes.isEmpty() ? QStringLiteral("No notes to write")
                                                  : QStringLiteral("%1 notes · %2 ticks a beat · %3").arg(t.notes.size()).arg(ppq)
                                                        .arg(mo.followBeat && t.beats.steady() ? QStringLiteral("the tempo follows the beat") : QStringLiteral("one steady tempo")));
    if (m_settings.saveMidi && !t.notes.isEmpty()) {
        const QString folder = m_settings.midiFolderOrDefault();
        QDir().mkpath(folder);
        QString name = nameFor(m_record);
        name.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|]")), QStringLiteral("_"));
        QString path = QDir(folder).filePath(name + QStringLiteral(".mid"));
        for (int n = 2; QFileInfo::exists(path); ++n) path = QDir(folder).filePath(QStringLiteral("%1 (%2).mid").arg(name).arg(n));
        QSaveFile f(path);
        if (f.open(QIODevice::WriteOnly)) { f.write(midi); if (f.commit()) m_record.midiExport = path; }
    }
    return true;
}

void Reading::succeed(Transcription&& t) {
    m_record.notes = int(t.notes.size());
    m_record.high = t.count(Confidence::High);
    m_record.medium = t.count(Confidence::Medium);
    m_record.low = t.count(Confidence::Low);
    m_record.bpm = t.beats.bpm;
    m_record.error.clear();
    if (!m_again || m_record.status != QLatin1String("converted")) m_record.status = QStringLiteral("analyzed");
    m_record.modified = QDateTime::currentDateTime();
    m_result = std::move(t);
    m_ok = true;
}

void Reading::ended() {
    if (m_ok) {
        m_store.put(m_record);
    } else {
        if (m_cancel) setError(QStringLiteral("Cancelled"));
        if (!m_again) {
            Transcribe::removeFolder(m_store.folderOf(m_record.id));
            if (!m_cancel) {
                Record r = m_record;
                r.status = QStringLiteral("failed");
                r.error = error();
                r.modified = QDateTime::currentDateTime();
                m_store.put(r);
            }
        }
    }
    m_hold.reset();
}

}
