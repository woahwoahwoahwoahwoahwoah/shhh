#include "AudioJob.h"
#include "Analysis.h"
#include "Listen.h"

#include <algorithm>
#include <cmath>

namespace Audio {

using Transcribe::StageState;

QString stepTitle(Step s) {
    switch (s) {
    case Step::Open: return QStringLiteral("Opening the recording");
    case Step::Listen: return QStringLiteral("Listening for notes");
    case Step::Notes: return QStringLiteral("Finding the notes");
    case Step::Beat: return QStringLiteral("Finding the beat");
    case Step::Check: return QStringLiteral("Checking what's unsure");
    case Step::Midi: return QStringLiteral("Making MIDI");
    case Step::Sheet: return QStringLiteral("Making the shhh sheet");
    }
    return {};
}

// Listening is nearly all of the time; the rest takes moments.
static QVector<Reading::StepInfo> stepList() {
    static const double weight[kSteps] = {0.02, 0.9, 0.03, 0.02, 0.01, 0.02, 0};
    QVector<Reading::StepInfo> out;
    for (int i = 0; i < kSteps; ++i) out << Reading::StepInfo{stepTitle(Step(i)), weight[i]};
    return out;
}

Job::Job(QObject* parent) : Reading(Store::instance(), stepList(), QStringLiteral("Audio Reader"), parent) {}
Job::~Job() { stop(); }

bool Job::start(const QString& path, const Settings& settings, QString* error, const QString& again) {
    QString why;
    const bool there = settings.engine == Engine::Legacy ? NoteModel::available(&why) : AdvancedEngine::available(&why);
    if (!there) { if (error) *error = why; return false; }
    return begin(path, settings, error, again);
}

void Job::work() {
    const auto set = [this](Step s, StageState st, const QString& detail = {}) { Reading::set(int(s), st, detail); };
    const auto fail = [this](Step s, const QString& why) { Reading::fail(int(s), why); };
    set(Step::Sheet, StageState::Pending, QStringLiteral("After you've checked the notes: Transcribe makes the shhh sheet"));

    // 1. The file and the engine.
    set(Step::Open, StageState::Running);
    const bool advanced = m_settings.engine != Engine::Legacy;
    Ears ears(&m_cancel);
    QString err;
    m_record.sourceHash = fingerprint(m_path);
    if (m_record.sourceHash.isEmpty()) { fail(Step::Open, QStringLiteral("The recording couldn't be opened")); return; }
    if (!ears.load(advanced ? Engine::Advanced : Engine::Legacy, &err)) { if (!m_cancel) fail(Step::Open, err); return; }
    m_record.engine = ears.name();
    set(Step::Open, StageState::Done, QStringLiteral("%1 · %2 · %3").arg(m_record.format, sizeText(m_record.sourceSize), m_record.engine));
    if (m_cancel) return;

    // 2. Decoded piece by piece and heard as it comes.
    set(Step::Listen, StageState::Running);
    Hearing hearing;
    QElapsedTimer clock;
    clock.start();
    const bool ok = ears.listen(m_path, &hearing, &err, [&](double heard, double total) {
        QString text = total > 0 ? QStringLiteral("%1 of %2").arg(clockText(heard), clockText(total)) : clockText(heard);
        if (advanced) {
            text += QStringLiteral(" · ") + engineTitle(Engine::Advanced);
            if (const QString left = total > 0 ? timeLeft(clock.elapsed() / 1000.0, heard / total) : QString(); !left.isEmpty()) text += QStringLiteral(" · ") + left;
        }
        part(int(Step::Listen), total > 0 ? heard / total : 0, text);
    });
    if (!ok) { if (!m_cancel) fail(Step::Listen, err); return; }
    const double seconds = hearing.seconds, took = std::max(0.001, clock.elapsed() / 1000.0);
    m_record.seconds = seconds;
    m_waveform = std::move(hearing.waveform);
    set(Step::Listen, StageState::Done, QStringLiteral("%1 heard in %2 (%3× real time)")
            .arg(clockText(seconds), clockText(took)).arg(seconds / took, 0, 'f', seconds / took >= 10 ? 0 : 1));

    // 3–5. Notes, beat, confidence.
    set(Step::Notes, StageState::Running);
    Transcription t;
    QStringList left;
    if (advanced) {
        t.source = QStringLiteral("advanced");
        t.pedals = hearing.advanced.pedals;
        Found found = choose(hearing.advanced, hearing.activations, m_settings, &t.leftUnsure);
        t.notes = std::move(found.notes);
        t.leftShort = found.leftShort;
        // (When the Legacy engine's model is missing, the notes stand in for what it would have heard.)
        m_activations = hearing.activations.isEmpty() ? synthesize(t.notes, seconds) : std::move(hearing.activations);
        if (t.leftUnsure) left << QStringLiteral("%1 the engine was unsure of").arg(t.leftUnsure);
    } else {
        m_activations = std::move(hearing.activations);
        Found found = findNotes(m_activations, m_settings);
        t.notes = std::move(found.notes);
        t.leftShort = found.leftShort;
        t.leftAttackless = found.leftAttackless;
        t.heldAsOne = found.heldAsOne;
        if (t.leftAttackless) left << QStringLiteral("%1 without an attack").arg(t.leftAttackless);
        if (t.heldAsOne) left << QStringLiteral("%1 faint restarts heard as held notes").arg(t.heldAsOne);
    }
    if (t.leftShort) left.prepend(QStringLiteral("%1 too short").arg(t.leftShort));
    t.duration = seconds;
    t.nextId = int(t.notes.size()) + 1;
    set(Step::Notes, StageState::Done, QStringLiteral("%1 note%2%3").arg(t.notes.size()).arg(t.notes.size() == 1 ? "" : "s")
            .arg(left.isEmpty() ? QString() : QStringLiteral(" · left out: %1").arg(left.join(QStringLiteral(", ")))));
    if (m_cancel) return;

    set(Step::Beat, StageState::Running);
    t.beats = findBeats(advanced ? synthesize(t.notes, seconds) : m_activations, t.notes, m_settings, seconds);
    set(Step::Beat, StageState::Done, beatText(t.beats));
    if (m_cancel) return;

    set(Step::Check, StageState::Running);
    assess(&t, m_settings);
    t.limits = limitations(t, m_waveform, m_settings);
    set(Step::Check, StageState::Done, QStringLiteral("%1 sure · %2 to check · %3 doubtful%4")
            .arg(t.count(Confidence::High)).arg(t.count(Confidence::Medium)).arg(t.count(Confidence::Low))
            .arg(t.limits.isEmpty() ? QString() : QStringLiteral(" · %1 thing%2 to know about this recording").arg(t.limits.size()).arg(t.limits.size() == 1 ? "" : "s")));
    if (m_cancel) return;

    // 6. MIDI, read back as written; with it, the engine's own notes (to find them again with other settings).
    if (!keep(int(Step::Midi), t)) return;
    if (advanced && !m_store.saveHeard(m_record.id, hearing.advanced)) { fail(Step::Midi, QStringLiteral("The reading couldn't be saved in shhh's data folder")); return; }
    succeed(std::move(t));
}

} // namespace Audio
