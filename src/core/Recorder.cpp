#include "Recorder.h"
#include "Autoplayer.h"
#include "Input.h"
#include "Midi.h"
#include "NaturalInput.h"
#include "Notation.h"
#include "Paths.h"
#include "Preferences.h"
#include "SheetStore.h"
#include "transcribe/Timeline.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QSaveFile>
#include <QUuid>
#include <algorithm>

// ================================================================ Recording
int Recording::fromShhh() const {
    int n = 0;
    for (const RecordedNote& r : notes) n += r.byShhh;
    return n;
}

int Recording::fromKeys() const { return int(notes.size()) - fromShhh(); }

int Recording::chords(int windowMs) const {
    int count = 0;
    for (int i = 0; i < notes.size();) {
        int j = i + 1;
        while (j < notes.size() && notes[j].start - notes[i].start <= windowMs) ++j;
        if (j - i > 1) ++count;
        i = j;
    }
    return count;
}

Recording Recording::trimmed(qint64 from, qint64 to) const {
    Recording r = *this;
    from = std::max<qint64>(0, from);
    to = std::min(std::max(from, to), duration);
    r.notes.clear();
    for (RecordedNote n : notes) {
        if (n.start < from || n.start >= to) continue;
        n.length = std::min(n.length, to - n.start);
        n.start -= from;
        r.notes << n;
    }
    r.duration = to - from;
    return r;
}

Recording Recording::withoutSilence() const {
    if (notes.isEmpty()) return trimmed(0, 0);
    qint64 end = 0;
    for (const RecordedNote& n : notes) end = std::max(end, n.start + n.length);
    return trimmed(notes.first().start, end);
}

namespace {
void put16(QByteArray& b, int v) { b.append(char((v >> 8) & 0xFF)); b.append(char(v & 0xFF)); }
void put32(QByteArray& b, quint32 v) { for (int s = 24; s >= 0; s -= 8) b.append(char((v >> s) & 0xFF)); }
void putVar(QByteArray& b, quint32 v) {
    QByteArray tmp;
    tmp.prepend(char(v & 0x7F));
    while ((v >>= 7)) tmp.prepend(char((v & 0x7F) | 0x80));
    b.append(tmp);
}
} // namespace

QByteArray Recording::toMidi() const {
    // 500 ticks a quarter at 120 quarters a minute: one tick is exactly a millisecond.
    struct Ev { qint64 at; int order; QByteArray bytes; };
    QVector<Ev> evs;
    for (const RecordedNote& n : notes) {
        const int p = std::clamp(n.pitch, 0, 127);
        evs.push_back({n.start, 1, QByteArray::fromRawData("\x90", 1) + char(p) + char(80)});
        evs.push_back({n.start + std::max<qint64>(1, n.length), 0, QByteArray::fromRawData("\x80", 1) + char(p) + char(0)});
    }
    std::stable_sort(evs.begin(), evs.end(), [](const Ev& a, const Ev& b) { return a.at != b.at ? a.at < b.at : a.order < b.order; });
    QByteArray track;
    putVar(track, 0);
    const QByteArray title = name.toUtf8().left(120);
    track.append("\xFF\x03", 2);
    putVar(track, quint32(title.size()));
    track.append(title);
    putVar(track, 0);
    track.append("\xFF\x51\x03\x07\xA1\x20", 6);   // 500000 µs a quarter
    qint64 last = 0;
    for (const Ev& e : evs) {
        putVar(track, quint32(e.at - last));
        last = e.at;
        track.append(e.bytes);
    }
    putVar(track, quint32(std::max<qint64>(0, duration - last)));
    track.append("\xFF\x2F\x00", 3);
    QByteArray out("MThd", 4);
    put32(out, 6);
    put16(out, 0);
    put16(out, 1);
    put16(out, 500);
    out.append("MTrk", 4);
    put32(out, quint32(track.size()));
    out.append(track);
    return out;
}

Transcribe::Performance Recording::performance() const {
    using Transcribe::Frac;
    Transcribe::Performance p;
    p.tempos = {qMakePair(Frac(), 60.0)};   // a quarter a second: start and length in seconds
    for (int i = 0; i < notes.size(); ++i) {
        Transcribe::PerformedNote n;
        n.noteId = i + 1;
        n.start = Frac(notes[i].start, 1000);
        n.duration = Frac(std::max<qint64>(1, notes[i].length), 1000);
        n.midi = notes[i].pitch;
        n.velocity = 80;
        n.hand = Transcribe::Hand::Right;
        p.notes << n;
    }
    p.end = Frac(std::max<qint64>(1, duration), 1000);
    return p;
}

QJsonObject Recording::toJson() const {
    QJsonArray ns;
    for (const RecordedNote& n : notes)
        ns.append(QJsonArray{QString(n.key), n.pitch, double(n.start), double(n.length), n.byShhh ? 1 : 0});
    return {{"format", kFormat}, {"version", 1}, {"id", id}, {"name", name}, {"created", created.toString(Qt::ISODateWithMs)},
            {"duration", double(duration)}, {"sheetId", sheetId}, {"notes", ns}};
}

Recording Recording::fromJson(const QJsonObject& o) {
    Recording r;
    r.id = o.value("id").toString();
    r.name = o.value("name").toString();
    r.created = QDateTime::fromString(o.value("created").toString(), Qt::ISODateWithMs);
    r.duration = qint64(o.value("duration").toDouble());
    r.sheetId = o.value("sheetId").toString();
    for (const QJsonValue& v : o.value("notes").toArray()) {
        const QJsonArray a = v.toArray();
        if (a.size() < 5 || a[0].toString().isEmpty()) continue;
        RecordedNote n;
        n.key = a[0].toString().at(0);
        n.pitch = a[1].toInt();
        n.start = qint64(a[2].toDouble());
        n.length = qint64(a[3].toDouble());
        n.byShhh = a[4].toInt() != 0;
        r.notes << n;
    }
    return r;
}

RecordingSheet makeSheet(const Recording& recording, const QString& name, int chordWindowMs, bool foldOutOfRange) {
    RecordingSheet out;
    if (recording.notes.isEmpty()) { out.error = QStringLiteral("There are no notes in it"); return out; }
    Midi::File file;
    QString err;
    if (!Midi::parse(recording.toMidi(), &file, &err)) { out.error = err; return out; }
    Midi::Options o;
    o.chordToleranceMs = std::clamp(chordWindowMs, 1, 200);
    o.foldOutOfRange = foldOutOfRange;
    o.lineBreakPerBar = true;
    const Midi::Conversion c = Midi::convert(file, o, recording.name + QStringLiteral(".mid"));
    if (c.text.trimmed().isEmpty()) { out.error = QStringLiteral("None of its notes fit the 61-key range"); return out; }
    auto& sheets = SheetStore::instance();
    out.name = sheets.uniqueName(name.trimmed().isEmpty() ? recording.name : name.trimmed());
    out.sheetId = sheets.create(out.name, c.text, &err);
    if (out.sheetId.isEmpty()) { out.error = err; return out; }
    sheets.setTiming(out.sheetId, c.timing);
    sheets.markImported(out.sheetId);
    out.ok = true;
    out.notes = c.notes;
    out.folded = c.folded;
    out.dropped = c.dropped;
    return out;
}

// ============================================================ RecordingStore
RecordingStore& RecordingStore::instance() {
    static RecordingStore s;
    return s;
}

RecordingStore::RecordingStore() { reload(); }

QString RecordingStore::folder() const { return Paths::sub(QStringLiteral("recordings")); }

void RecordingStore::reload() {
    m_all.clear();
    const QDir dir(folder());
    for (const QString& f : dir.entryList({QStringLiteral("*.json")}, QDir::Files)) {
        QFile file(dir.filePath(f));
        if (!file.open(QIODevice::ReadOnly)) continue;
        const QJsonObject o = QJsonDocument::fromJson(file.readAll()).object();
        if (o.value("format").toString() != QLatin1String(Recording::kFormat)) continue;
        Recording r = Recording::fromJson(o);
        if (r.id.isEmpty()) continue;
        m_all << r;
    }
    std::sort(m_all.begin(), m_all.end(), [](const Recording& a, const Recording& b) { return a.created > b.created; });
    emit changed();
}

const Recording* RecordingStore::find(const QString& id) const {
    for (const Recording& r : m_all) if (r.id == id) return &r;
    return nullptr;
}

QString RecordingStore::newId() const { return QStringLiteral("r-") + QUuid::createUuid().toString(QUuid::Id128).left(12); }

bool RecordingStore::save(const Recording& r, QString* error) {
    if (r.id.isEmpty() || r.id.contains(QLatin1Char('/')) || r.id.contains(QLatin1Char('\\'))) {
        if (error) *error = QStringLiteral("The recording has no name to be kept under");
        return false;
    }
    QSaveFile f(QDir(folder()).filePath(r.id + QStringLiteral(".json")));
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(r.toJson()).toJson(QJsonDocument::Compact)) <= 0 || !f.commit()) {
        if (error) *error = QStringLiteral("The recording couldn't be saved");
        return false;
    }
    bool replaced = false;
    for (Recording& x : m_all) if (x.id == r.id) { x = r; replaced = true; }
    if (!replaced) m_all.prepend(r);
    std::sort(m_all.begin(), m_all.end(), [](const Recording& a, const Recording& b) { return a.created > b.created; });
    emit changed();
    return true;
}

bool RecordingStore::rename(const QString& id, const QString& name, QString* error) {
    const Recording* r = find(id);
    if (!r) { if (error) *error = QStringLiteral("That recording isn't there anymore"); return false; }
    if (name.trimmed().isEmpty()) { if (error) *error = QStringLiteral("Give it a name"); return false; }
    Recording copy = *r;
    copy.name = name.trimmed().left(120);
    return save(copy, error);
}

bool RecordingStore::setSheet(const QString& id, const QString& sheetId) {
    const Recording* r = find(id);
    if (!r) return false;
    Recording copy = *r;
    copy.sheetId = sheetId;
    return save(copy);
}

bool RecordingStore::remove(const QString& id) {
    const int before = int(m_all.size());
    m_all.removeIf([&](const Recording& r) { return r.id == id; });
    if (m_all.size() == before) return false;
    QFile::remove(QDir(folder()).filePath(id + QStringLiteral(".json")));
    emit changed();
    return true;
}

QString RecordingStore::uniqueName(const QString& base) const {
    auto taken = [this](const QString& n) {
        for (const Recording& r : m_all) if (r.name.compare(n, Qt::CaseInsensitive) == 0) return true;
        return false;
    };
    if (!taken(base)) return base;
    for (int i = 2;; ++i) {
        const QString n = QStringLiteral("%1 (%2)").arg(base).arg(i);
        if (!taken(n)) return n;
    }
}

// ================================================================== Recorder
Recorder& Recorder::instance() {
    static Recorder r;
    return r;
}

Recorder::Recorder() {
    auto& sender = KeySender::instance();
    connect(&sender, &KeySender::pressedKeys, this, [this](const QString& keys, qint64 at) { shhhDown(keys, at); });
    connect(&sender, &KeySender::releasedKey, this, [this](QChar key, qint64 at) { shhhUp(key, at); });
    connect(&KeyListener::instance(), &KeyListener::keyEvent, this, &Recorder::keyEvent);
    // shhh closing mid-recording: what was played is kept, never lost.
    if (QCoreApplication::instance())
        connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, [this] {
            if (!busy()) return;
            Recording r = stop();
            if (r.notes.isEmpty()) return;
            r.name = RecordingStore::instance().uniqueName(r.name + QStringLiteral(" (kept when shhh closed)"));
            if (RecordingStore::instance().save(r)) emit keptOnExit(r.id);
        });
}

Recorder::OwnKeys Recorder::ownKeys() const {
    const QString v = Paths::settings().value("recorder/ownKeys", "game").toString();
    return v == QLatin1String("anywhere") ? OwnKeys::Anywhere : v == QLatin1String("off") ? OwnKeys::Off : OwnKeys::InGame;
}

void Recorder::setOwnKeys(OwnKeys k) {
    Paths::settings().setValue("recorder/ownKeys", k == OwnKeys::Anywhere ? "anywhere" : k == OwnKeys::Off ? "off" : "game");
}

void Recorder::setState(State s) {
    if (s == m_state) return;
    m_state = s;
    emit stateChanged(s);
}

bool Recorder::start(QString* error) {
    if (busy()) { if (error) *error = QStringLiteral("A recording is already going"); return false; }
    m_rec = Recording{};
    m_rec.id = RecordingStore::instance().newId();
    m_rec.created = QDateTime::currentDateTime();
    m_rec.name = QStringLiteral("Recording %1").arg(QLocale().toString(m_rec.created, QStringLiteral("d MMM, HH:mm")));
    m_open.clear();
    m_ownDown.clear();
    m_startAt = KeyListener::nowMs();
    m_pausedTotal = 0;
    m_pauseAt = 0;
    // Your own keys are heard through the keyboard listener, also with no playback going.
    KeyListener::instance().keepInstalled(QStringLiteral("recorder"), true);
    setState(State::Recording);
    return true;
}

void Recorder::pause() {
    if (m_state != State::Recording) return;
    m_pauseAt = KeyListener::nowMs();
    closeAll(m_pauseAt);   // notes held now end where the pause starts
    setState(State::Paused);
}

void Recorder::resume() {
    if (m_state != State::Paused) return;
    m_pausedTotal += KeyListener::nowMs() - m_pauseAt;
    m_ownDown.clear();     // keys still down from before are released in the pause, not played
    setState(State::Recording);
}

Recording Recorder::stop() {
    if (m_state == State::Idle) return {};
    const qint64 now = KeyListener::nowMs();
    if (m_state == State::Recording) closeAll(now);
    m_rec.duration = std::max<qint64>(0, m_state == State::Paused ? timeOf(m_pauseAt) : timeOf(now));
    std::stable_sort(m_rec.notes.begin(), m_rec.notes.end(), [](const RecordedNote& a, const RecordedNote& b) {
        return a.start != b.start ? a.start < b.start : a.pitch < b.pitch;
    });
    Recording out = m_rec;
    m_rec = Recording{};
    m_open.clear();
    m_ownDown.clear();
    KeyListener::instance().keepInstalled(QStringLiteral("recorder"), false);
    if (!Autoplayer::instance().needsKeyListener()) KeyListener::instance().uninstall();
    setState(State::Idle);
    return out;
}

qint64 Recorder::elapsedMs() const {
    if (m_state == State::Idle) return 0;
    return timeOf(m_state == State::Paused ? m_pauseAt : KeyListener::nowMs());
}

qint64 Recorder::timeOf(qint64 at) const { return std::max<qint64>(0, at - m_startAt - m_pausedTotal); }

void Recorder::down(QChar key, bool byShhh, qint64 at) {
    if (m_state != State::Recording || key.isNull() || !Notation::isNote(key)) return;
    auto it = m_open.find(key);
    if (it != m_open.end()) { ++it->holders; return; }   // already down: one note, not two
    RecordedNote n;
    n.key = key;
    n.pitch = 36 + Notation::pitchOf(key);
    n.start = timeOf(at);
    n.length = -1;
    n.byShhh = byShhh;
    m_rec.notes << n;
    m_open.insert(key, Open{int(m_rec.notes.size()) - 1, 1});
    emit noteRecorded(n);
}

void Recorder::up(QChar key, qint64 at) {
    auto it = m_open.find(key);
    if (it == m_open.end()) return;
    if (--it->holders > 0) return;
    RecordedNote& n = m_rec.notes[it->note];
    n.length = std::max<qint64>(1, timeOf(at) - n.start);
    m_open.erase(it);
}

void Recorder::closeAll(qint64 at) {
    for (auto it = m_open.begin(); it != m_open.end(); ++it) {
        RecordedNote& n = m_rec.notes[it->note];
        n.length = std::max<qint64>(1, timeOf(at) - n.start);
    }
    m_open.clear();
}

void Recorder::shhhDown(const QString& keys, qint64 at) {
    for (QChar c : keys) down(c, true, at);
}

void Recorder::shhhUp(QChar key, qint64 at) { up(key, at); }

bool Recorder::ownKeysNow() const {
    if (ownKeysHere) return ownKeysHere();
    switch (ownKeys()) {
    case OwnKeys::Off: return false;
    case OwnKeys::Anywhere: return !Windows::foregroundIsSelf();
    case OwnKeys::InGame: {
        if (Windows::foregroundIsSelf()) return false;
        const QString target = Preferences::instance().targetExe();
        return target.isEmpty() || Windows::foregroundExe().compare(target, Qt::CaseInsensitive) == 0;
    }
    }
    return false;
}

void Recorder::keyEvent(quint32 vk, quint32 mods, bool isDown, bool repeat, bool consumed, qint64 at) {
    if (!isDown) {
        const auto it = m_ownDown.find(vk);
        if (it == m_ownDown.end()) return;
        const QChar key = *it;
        m_ownDown.erase(it);
        up(key, at);
        return;
    }
    // A note you played: a fresh press that reached the game, typing a note key, not one of
    // shhh's own keys or a shortcut.
    if (m_state != State::Recording || repeat || consumed || m_ownDown.contains(vk)) return;
    if (mods & (NaturalInput::Ctrl | NaturalInput::Alt | NaturalInput::Win)) return;
    if (Preferences::instance().isAnyBound(vk)) return;
    const QChar key = NaturalInput::keyFor(vk, mods & NaturalInput::Shift);
    if (key.isNull() || !Notation::isNote(key) || !ownKeysNow()) return;
    m_ownDown.insert(vk, key);
    down(key, false, at);
}
