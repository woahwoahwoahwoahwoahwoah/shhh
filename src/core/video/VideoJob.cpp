#include "VideoJob.h"
#include "Fusion.h"
#include "VideoFile.h"
#include "Watch.h"
#include "core/audio/Analysis.h"
#include "core/audio/Listen.h"

#include <algorithm>
#include <cmath>

namespace Video {

using namespace Audio;
using Transcribe::StageState;

namespace { const QString kSoundFile = QStringLiteral("sound.bin"); }

QString stepTitle(Step s, Engine sound) {
    switch (s) {
    case Step::Open: return QStringLiteral("Opening the video");
    case Step::Watch: return QStringLiteral("Watching the keys");
    case Step::Listen: return sound == Engine::Off ? QStringLiteral("Drawing its sound") : QStringLiteral("Listening to its sound");
    case Step::Combine: return sound == Engine::Off ? QStringLiteral("Finding the notes") : QStringLiteral("Combining picture and sound");
    case Step::Beat: return QStringLiteral("Finding the beat");
    case Step::Check: return QStringLiteral("Checking what's unsure");
    case Step::Midi: return QStringLiteral("Making MIDI");
    case Step::Sheet: return QStringLiteral("Making the shhh sheet");
    }
    return {};
}

// The Shhh Audio Engine takes most of the time by far; else watching does.
static QVector<Reading::StepInfo> stepList(Engine sound) {
    static const double with[kSteps] = {0.01, 0.15, 0.79, 0.02, 0.01, 0.01, 0.01, 0}, without[kSteps] = {0.02, 0.76, 0.14, 0.03, 0.02, 0.01, 0.02, 0};
    QVector<Reading::StepInfo> out;
    for (int i = 0; i < kSteps; ++i) out << Reading::StepInfo{stepTitle(Step(i), sound), (sound == Engine::Advanced ? with : without)[i]};
    return out;
}

QJsonObject Details::toJson() const {
    return {{"keyboard", keyboard.toJson()}, {"sound", sound}, {"soundProblem", soundProblem}, {"agreement", agreement}, {"later", later},
            {"both", both}, {"seenOnly", seenOnly}, {"heardOnly", heardOnly}, {"unseen", unseen}};
}

Details Details::fromJson(const QJsonObject& o) {
    Details d;
    d.keyboard = Keyboard::fromJson(o.value("keyboard").toObject());
    d.sound = o.value("sound").toString();
    d.soundProblem = o.value("soundProblem").toString();
    d.agreement = o.value("agreement").toDouble(-1);
    d.later = o.value("later").toDouble();
    d.both = o.value("both").toInt();
    d.seenOnly = o.value("seenOnly").toInt();
    d.heardOnly = o.value("heardOnly").toInt();
    d.unseen = o.value("unseen").toInt();
    return d;
}

Job::Job(Engine sound, QObject* parent) : Reading(Store::video(), stepList(sound), QStringLiteral("Synthesia Video Reader"), parent), m_sound(sound) {}
Job::~Job() { stop(); }

bool Job::start(const QString& path, const Keyboard& keyboard, const Settings& settings, QString* error, const QString& again) {
    if (const QString why = keyboard.problem(); !why.isEmpty()) { if (error) *error = why; return false; }
    QString why;
    if (m_sound == Engine::Advanced ? !AdvancedEngine::available(&why) : m_sound == Engine::Legacy && !NoteModel::available(&why)) { if (error) *error = why; return false; }
    m_keyboard = keyboard;
    Settings s = settings;
    s.engine = m_sound;
    // Read again with the points or colors changed: its sound is the same, and hearing it is what takes long.
    m_heardBefore = false;
    if (const Record* r = again.isEmpty() ? nullptr : m_store.find(again); r && m_sound != Engine::Off) {
        const Details d = Details::fromJson(m_store.loadDetails(again));
        if (d.sound == engineTitle(m_sound) && d.soundProblem.isEmpty() && r->sourceHash == fingerprint(path)
            && m_store.loadHeard(again, &m_before, kSoundFile) && m_store.loadAnalysis(again, &m_activations, &m_waveform) && !m_before.isEmpty())
            m_heardBefore = true;
    }
    if (!m_heardBefore) { m_activations = Activations{}; m_waveform = Waveform{}; m_before = Heard{}; }
    return begin(path, s, error, again);
}

void Job::work() {
    const auto set = [this](Step s, StageState st, const QString& detail = {}) { Reading::set(int(s), st, detail); };
    const auto fail = [this](Step s, const QString& why) { Reading::fail(int(s), why); };
    set(Step::Sheet, StageState::Pending, QStringLiteral("After you've checked the notes: Transcribe makes the shhh sheet"));

    // 1. The video.
    set(Step::Open, StageState::Running);
    QString err;
    File video;
    m_record.sourceHash = fingerprint(m_path);
    if (m_record.sourceHash.isEmpty()) { fail(Step::Open, QStringLiteral("The video couldn't be opened")); return; }
    if (!video.open(m_path, &err)) { fail(Step::Open, err); return; }
    m_keyboard = m_keyboard.scaledTo(QSize(video.width(), video.height()));
    m_record.format = QStringLiteral("%1 · %2 × %3 · %4 a second").arg(m_record.format).arg(video.width()).arg(video.height()).arg(std::round(video.fps() * 100) / 100);
    m_record.engine = QStringLiteral("ShhhVideoEngine") + (m_sound == Engine::Off ? QString() : QStringLiteral(" + ") + engineTitle(m_sound));
    set(Step::Open, StageState::Done, QStringLiteral("%1 · %2 · %3").arg(m_record.format, video.format(), m_keyboard.rangeText()));
    if (m_cancel) return;

    // 2. Every picture's keys, by the video engine.
    set(Step::Watch, StageState::Running);
    const double whole = (m_keyboard.to > 0 ? std::min(m_keyboard.to, video.seconds()) : video.seconds()) - m_keyboard.from;
    Strip strip;
    QElapsedTimer clock;
    clock.start();
    const bool watched = watch(video, m_keyboard, &strip, &m_cancel, &err, [&](double at) {
        QString text = whole > 0 ? QStringLiteral("%1 of %2").arg(clockText(at), clockText(whole)) : clockText(at);
        if (const QString left = whole > 0 ? timeLeft(clock.elapsed() / 1000.0, at / whole) : QString(); !left.isEmpty()) text += QStringLiteral(" · ") + left;
        part(int(Step::Watch), whole > 0 ? at / whole : 0, text);
    });
    if (!watched) { if (!m_cancel) fail(Step::Watch, err.isEmpty() ? QStringLiteral("The video couldn't be read") : err); return; }
    const Watched seen = readNotes(strip, m_keyboard, m_settings.detection);
    if (!seen.lights.isEmpty()) m_keyboard.lights = seen.lights;
    const double length = std::max(video.seconds(), strip.times.back() + strip.pictureSeconds());
    set(Step::Watch, StageState::Done, QStringLiteral("%1 pictures · %2 notes seen · %3%4").arg(strip.pictures()).arg(seen.notes.size())
            .arg(m_keyboard.hands() == 1 ? QStringLiteral("one color") : QStringLiteral("%1 colors").arg(m_keyboard.hands()))
            .arg(seen.bars ? QStringLiteral(" · falling notes followed") : QString()));
    if (m_cancel) return;

    // 3. Its sound.
    set(Step::Listen, StageState::Running);
    Details details;
    QVector<Note> heard;
    Heard sound;                                      // as it was heard, kept for reading it again
    if (m_heardBefore) {
        sound = m_before;
        heard = sound.notes;
        details.sound = engineTitle(m_sound);
        set(Step::Listen, StageState::Done, QStringLiteral("%1 notes, as the %2 heard them last time").arg(heard.size()).arg(engineTitle(m_sound)));
    } else {
        Ears ears(&m_cancel);
        Hearing hearing;
        clock.restart();
        // A video without sound, or one whose sound can't be heard, still has its picture: that's said, not passed over.
        QString problem;
        if (!ears.load(m_sound, &problem) || !ears.listen(m_path, &hearing, &problem, [&](double at, double total) {
                QString text = total > 0 ? QStringLiteral("%1 of %2").arg(clockText(at), clockText(total)) : clockText(at);
                if (m_sound != Engine::Off) text += QStringLiteral(" · ") + engineTitle(m_sound);
                if (const QString left = total > 0 ? timeLeft(clock.elapsed() / 1000.0, at / total) : QString(); !left.isEmpty()) text += QStringLiteral(" · ") + left;
                part(int(Step::Listen), total > 0 ? at / total : 0, text);
            })) {
            if (m_cancel) return;
            hearing = Hearing{};
            hearing.waveform.samples = qint64(length * kSampleRate);
            hearing.waveform.peaks = QByteArray(qsizetype((hearing.waveform.samples + Waveform::kBlock - 1) / Waveform::kBlock * 2), char(0));
            if (problem.isEmpty()) problem = QStringLiteral("it couldn't be read");
            if (m_sound != Engine::Off) details.soundProblem = problem;
            set(Step::Listen, StageState::Done, QStringLiteral("No sound to go by (%1): the picture alone is read").arg(problem));
        } else if (m_sound == Engine::Off) {
            set(Step::Listen, StageState::Done, QStringLiteral("For playing it and checking the notes; it isn't listened to"));
        } else {
            if (m_sound == Engine::Advanced) sound = hearing.advanced;
            else { Settings usual; usual.lowest = kLowestMidi; usual.highest = kHighestMidi; sound.notes = findNotes(hearing.activations, usual).notes; }   // (Detection is about the keys here)
            heard = sound.notes;
            details.sound = engineTitle(m_sound);
            set(Step::Listen, StageState::Done, QStringLiteral("%1 notes heard in %2 (%3)").arg(heard.size()).arg(clockText(clock.elapsed() / 1000.0), engineTitle(m_sound)));
        }
        m_waveform = std::move(hearing.waveform);
        m_activations = std::move(hearing.activations);
    }
    if (m_cancel) return;

    // 4. The strongest of both.
    set(Step::Combine, StageState::Running);
    // (Only the part of the sound that was watched.)
    if (m_keyboard.from > 0 || m_keyboard.to > 0)
        heard.removeIf([&](const Note& n) { return n.start < strip.times.front() - 0.2 || n.start > strip.times.back() + 0.2; });
    const Blend mixed = blend(seen, strip, heard, m_sound == Engine::Advanced);
    Transcription t;
    t.source = mixed.together ? QStringLiteral("video+sound") : QStringLiteral("video");
    t.notes = mixed.notes;
    if (mixed.octaves) {
        m_keyboard.first += 12 * mixed.octaves;
        m_keyboard.last += 12 * mixed.octaves;
        QHash<int, QPointF> moved;
        for (auto it = m_keyboard.moved.cbegin(); it != m_keyboard.moved.cend(); ++it) moved.insert(it.key() + 12 * mixed.octaves, it.value());
        m_keyboard.moved = moved;
    }
    if (mixed.together) t.pedals = sound.pedals;
    Heard all{t.notes, t.pedals};
    t.notes = Video::keep(all.notes, m_settings, &t.leftShort);
    t.leftUnseen = mixed.unseen;
    t.duration = std::max(length, m_waveform.seconds());
    t.nextId = int(t.notes.size()) + 1;
    details.agreement = heard.isEmpty() ? -1 : mixed.agreement;
    details.later = mixed.later;
    details.both = mixed.both;
    details.seenOnly = mixed.seenOnly;
    details.heardOnly = mixed.heardOnly;
    details.unseen = mixed.unseen;
    details.keyboard = m_keyboard;
    if (m_activations.isEmpty()) m_activations = synthesize(all.notes, t.duration);
    QStringList said{QStringLiteral("%1 note%2").arg(t.notes.size()).arg(t.notes.size() == 1 ? "" : "s")};
    if (mixed.together) {
        said << QStringLiteral("%1 seen and heard").arg(mixed.both);
        if (mixed.seenOnly) said << QStringLiteral("%1 only seen").arg(mixed.seenOnly);
        if (mixed.heardOnly) said << QStringLiteral("%1 only heard").arg(mixed.heardOnly);
        if (mixed.unseen) said << QStringLiteral("%1 heard but not played, going by the keys").arg(mixed.unseen);
        if (mixed.octaves) said << QStringLiteral("moved %1 octave%2 to fit the sound").arg(std::abs(mixed.octaves)).arg(std::abs(mixed.octaves) == 1 ? "" : "s");
    } else if (!heard.isEmpty()) said << QStringLiteral("the sound doesn't fit the picture, so it wasn't used");
    set(Step::Combine, StageState::Done, said.join(QStringLiteral(" · ")));
    if (m_cancel) return;

    // 5–6. The beat, and what's unsure.
    set(Step::Beat, StageState::Running);
    t.beats = findBeats(synthesize(t.notes, t.duration), t.notes, m_settings, t.duration);
    set(Step::Beat, StageState::Done, beatText(t.beats));
    if (m_cancel) return;
    set(Step::Check, StageState::Running);
    assess(&t, m_settings);
    // What this video in particular came with.
    if (!details.soundProblem.isEmpty()) t.remarks.prepend(QStringLiteral("Its sound couldn't be used (%1): the notes are from the picture alone.").arg(details.soundProblem));
    else if (!heard.isEmpty() && !mixed.together)
        t.remarks.prepend(QStringLiteral("What's heard doesn't fit what's seen (%1% of the notes line up), so the notes are from the picture alone. Another recording may have been put under it, or the points sit on the wrong keys.")
                             .arg(std::lround(mixed.agreement * 100)));
    if (mixed.octaves) t.remarks.prepend(QStringLiteral("The keyboard was read %1 octave%2 %3 than it was set: that's where the sound has the notes.").arg(std::abs(mixed.octaves)).arg(std::abs(mixed.octaves) == 1 ? "" : "s")
                                            .arg(mixed.octaves > 0 ? QStringLiteral("higher") : QStringLiteral("lower")));
    if (seen.hiddenSeconds > 2) t.remarks << QStringLiteral("The keyboard isn't in the picture for %1 of it. What's played then isn't seen.").arg(clockText(seen.hiddenSeconds));
    t.limits = limitations(t, m_waveform, m_settings);
    set(Step::Check, StageState::Done, QStringLiteral("%1 sure · %2 to check · %3 doubtful%4").arg(t.count(Confidence::High)).arg(t.count(Confidence::Medium)).arg(t.count(Confidence::Low))
            .arg(t.limits.isEmpty() ? QString() : QStringLiteral(" · %1 thing%2 to know about this video").arg(t.limits.size()).arg(t.limits.size() == 1 ? "" : "s")));
    if (m_cancel) return;

    // 7. MIDI, and what it takes to find the notes again.
    m_record.seconds = t.duration;
    if (!keep(int(Step::Midi), t)) return;
    if (!m_store.saveHeard(m_record.id, all) || (!sound.isEmpty() && !m_store.saveHeard(m_record.id, sound, kSoundFile)) || !m_store.saveDetails(m_record.id, details.toJson())) {
        fail(Step::Midi, QStringLiteral("The reading couldn't be saved in shhh's data folder"));
        return;
    }
    succeed(std::move(t));
}

} // namespace Video
