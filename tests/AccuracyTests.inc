#include "PianoMaker.inc"
#include "core/audio/LiveListener.h"

#include <QElapsedTimer>
#include <QJsonDocument>
#include <QThread>

namespace {
class PlayedSound : public Audio::SoundSource {
public:
    PlayedSound(std::shared_ptr<PianoMaker::Sound> sound, std::shared_ptr<std::atomic_bool> over, double pace)
        : m_sound(std::move(sound)), m_over(std::move(over)), m_pace(pace) {}
    bool open(QString*) override { m_clock.start(); return true; }
    bool read(std::vector<float>* stereo, int waitMs, QString*) override {
        QElapsedTimer t;
        t.start();
        do {
            const size_t due = size_t(double(m_clock.nsecsElapsed()) / 1e9 * m_pace * kRate), to = std::min(due, m_at + kRate / 10);
            if (to > m_at) {
                for (; m_at < to; ++m_at)
                    for (size_t c = 0; c < 2; ++c) stereo->push_back(m_at < m_sound->frames() ? m_sound->stereo[2 * m_at + c] : 0.f);
                if (m_at >= m_sound->frames() + kRate / 2) *m_over = true;
                return true;
            }
            QThread::msleep(4);
        } while (t.elapsed() < waitMs);
        return true;
    }
    void close() override {}
private:
    std::shared_ptr<PianoMaker::Sound> m_sound;
    std::shared_ptr<std::atomic_bool> m_over;
    double m_pace;
    QElapsedTimer m_clock;
    size_t m_at = 0;
};

struct Listened {
    QVector<PianoMaker::Heard> live, final;
    Audio::LiveListener::Diagnostics facts;
    double waited = 0;
    bool done = false;
};

QVector<PianoMaker::Heard> heardBy(const Audio::LiveListener& l) {
    QVector<PianoMaker::Heard> out;
    for (const Audio::Note& n : l.trace(1e7).notes) out << PianoMaker::Heard{n.start, n.end, n.midi};
    return out;
}

Listened listenTo(PianoMaker::Sound sound, double pace) {
    using Audio::LiveListener;
    Listened out;
    auto over = std::make_shared<std::atomic_bool>(false);
    auto shared = std::make_shared<PianoMaker::Sound>(std::move(sound));
    LiveListener::source = [=] { return std::make_unique<PlayedSound>(shared, over, pace); };
    LiveListener l;
    if (!l.start(nullptr)) return out;
    const int most = int(double(shared->frames()) / PianoMaker::kRate / pace * 1000) + 60000;
    if (!waitUntil([&] { return over->load() || l.state() == LiveListener::State::Failed; }, most)) return out;
    out.live = heardBy(l);
    QElapsedTimer t;
    t.start();
    l.stop();
    out.done = waitUntil([&] { return l.state() == LiveListener::State::Done; }, 600000);
    out.waited = double(t.elapsed()) / 1000;
    out.final = heardBy(l);
    out.facts = l.diagnostics();
    LiveListener::source = {};
    return out;
}

void showMarks(const QString& name, const PianoMaker::Marks& m) {
    std::printf("  %-38s %5d %5d | %5.1f %5.1f %6.1f | %6.1f | %5.1f %5.1f | %5.1f %5.1f %5.1f | %6.1f %3d %3d | %6.1f %5.1f\n", qPrintable(name), m.played, m.heard, m.missed(), m.wrong(), m.score(), m.chordNotes(),
                m.average(), m.unsteady(), m.endsRight(), m.tooLong(), m.tooShort(), m.again(), m.merged, m.twice, m.faintOnes(), m.loudOnes());
}
}

static bool writeStereo(const QString& path, const PianoMaker::Sound& s) {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    const quint32 bytes = quint32(s.stereo.size() * 2);
    const auto u32 = [&f](quint32 v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    const auto u16 = [&f](quint16 v) { f.write(reinterpret_cast<const char*>(&v), 2); };
    f.write("RIFF"); u32(36 + bytes); f.write("WAVEfmt "); u32(16); u16(1); u16(2); u32(PianoMaker::kRate); u32(PianoMaker::kRate * 4); u16(4); u16(16);
    f.write("data"); u32(bytes);
    QByteArray pcm(qsizetype(bytes), Qt::Uninitialized);
    auto* p = reinterpret_cast<qint16*>(pcm.data());
    for (const float v : s.stereo) *p++ = qint16(std::lround(std::clamp(v, -1.f, 1.f) * 32767));
    return f.write(pcm) == pcm.size();
}

static void testReadingAccuracy(const QString& tmp) {
    using PianoMaker::Marks;
    if (const QString only = qEnvironmentVariable("SHHH_ACCURACY_ONLY"); !only.isEmpty() && only != QLatin1String("files")) return;
    section("Reading accuracy: known notes against what the Audio Reader finds in a file");
    if (!Audio::NoteModel::available() || !Audio::AdvancedEngine::available()) { CHECK(false); return; }
    const QString wav = tmp + "/known notes.wav";
    const PianoMaker::WindowsSounds windows;
    Marks reader, own;
    double took = 0, itsTime = 0, seconds = 0;
    for (int voice = windows.available() ? 0 : 1; voice < 2; ++voice) {
        const PianoMaker::Piece piece = PianoMaker::song(50, 47 + unsigned(voice));
        PianoMaker::Sound sound = voice ? PianoMaker::play(piece) : windows.play(piece, 0);
        sound.toPeak(-6);
        CHECK(writeStereo(wav, sound));
        seconds += double(sound.frames()) / PianoMaker::kRate;
        Audio::Settings settings;
        settings.saveMidi = false;
        Audio::Job job;
        QString err;
        QElapsedTimer t;
        t.start();
        CHECK(job.start(wav, settings, &err) && runJob(job, 900000) && job.succeeded());
        took += double(t.elapsed()) / 1000;
        QVector<PianoMaker::Heard> found, itsNotes;
        for (const Audio::Note& n : job.transcription().notes) found << PianoMaker::Heard{n.start, n.end, n.midi};
        Audio::Store::instance().remove(job.record().id);
        QString shape, weights;
        CHECK(Audio::AdvancedEngine::locate(&shape, &weights));
        ShhhAudioEngine::TranscriptionOptions o;
        o.config = std::filesystem::path(shape.toStdWString());
        o.weights = std::filesystem::path(weights.toStdWString());
        t.restart();
        for (const auto& n : ShhhAudioEngine::transcribe(std::filesystem::path(wav.toStdWString()), o)) if (n.pitch > 0) itsNotes << PianoMaker::Heard{n.start, n.end, n.pitch};
        itsTime += double(t.elapsed()) / 1000;
        const Marks here = PianoMaker::compare(piece.keys, found), there = PianoMaker::compare(piece.keys, itsNotes);
        const QString name = voice ? QStringLiteral("modelled") : QStringLiteral("sampled");
        showMarks(name + QStringLiteral(", the Audio Reader"), here);
        showMarks(name + QStringLiteral(", the engine by itself"), there);
        reader.add(here);
        own.add(there);
    }
    std::printf("  %.0f s of music in %.1f s, by the engine itself in %.1f s\n", seconds, took, itsTime);
    CHECK(reader.score() >= 92 && reader.missed() < 10 && reader.wrong() < 6);
    CHECK(reader.missed() <= own.missed() && reader.score() >= own.score());
    CHECK(took < itsTime);
}

static void testAccuracy() {
    using PianoMaker::Marks;
    section("Listening accuracy: known notes against what shhh writes down");
    if (!Audio::NoteModel::available() || !Audio::AdvancedEngine::available()) { CHECK(false); return; }
    const double pace = qEnvironmentVariable("SHHH_ACCURACY_PACE", "4").toDouble();
    const QString only = qEnvironmentVariable("SHHH_ACCURACY_ONLY");
    const PianoMaker::WindowsSounds windows;
    struct Voice { QString name; std::function<PianoMaker::Sound(const PianoMaker::Piece&)> play; double least; };
    QVector<Voice> voices;
    if (windows.available()) voices << Voice{QStringLiteral("sampled"), [&windows](const PianoMaker::Piece& p) { return windows.play(p, 0); }, 86};
    voices << Voice{QStringLiteral("modelled"), [](const PianoMaker::Piece& p) { return PianoMaker::play(p); }, 85};
    std::printf("  %-38s %5s %5s | %5s %5s %6s | %6s | %5s %5s | %5s %5s %5s | %6s %3s %3s | %6s %5s\n", "", "notes", "heard", "miss%", "false%", "score", "chord%", "late", "+-ms", "ends%", "long%", "shrt%",
                "again%", "mrg", "dbl", "faint%", "loud%");
    Marks live, final;
    for (const Voice& voice : voices)
        for (const PianoMaker::Piece& piece : PianoMaker::exercises()) {
            const QString name = voice.name + QStringLiteral(", ") + piece.name;
            if (!only.isEmpty() && !name.contains(only)) continue;
            PianoMaker::Sound sound = voice.play(piece);
            sound.toPeak(-6);
            const Listened heard = listenTo(std::move(sound), pace);
            CHECK(heard.done && heard.facts.lost == 0);
            const Marks now = PianoMaker::compare(piece.keys, heard.live), then = PianoMaker::compare(piece.keys, heard.final);
            showMarks(name, then);
            live.add(now);
            final.add(then);
            const bool covered = piece.name.contains(QStringLiteral("loud and quiet")) || piece.name.contains(QStringLiteral("faint melody"));
            CHECK(covered ? then.score() >= 60 && then.wrong() < 25 : then.score() >= voice.least && then.missed() < (piece.keys.size() < 40 ? 25 : 15));
        }
    if (final.played) {
        showMarks(QStringLiteral("all, while it played"), live);
        showMarks(QStringLiteral("all, final"), final);
        if (only.isEmpty()) CHECK(final.score() >= 94 && final.missed() < 8 && final.wrong() < 6 && final.unsteady() < 12 && live.score() >= 80);
        if (only.isEmpty()) CHECK(final.tooLong() < 15 && final.endsRight() > 60 && final.again() > 95 && final.merged <= 6 && final.twice <= 12 && final.loudOnes() > 97);
    }
    if (!only.isEmpty()) return;

    section("Listening accuracy: very quiet sound, wide stereo, a piano beside talk and other instruments");
    const PianoMaker::Piece song = PianoMaker::song(24);
    {
        PianoMaker::Sound faint = PianoMaker::play(song);
        faint.toPeak(-52);
        const Listened heard = listenTo(std::move(faint), pace);
        const Marks m = PianoMaker::compare(song.keys, heard.final);
        showMarks(QStringLiteral("at a volume of -52 dB"), m);
        CHECK(m.score() >= 90);
    }
    {
        PianoMaker::Voice wide;
        wide.wide = true;
        PianoMaker::Sound s = PianoMaker::play(song, wide);
        for (size_t i = 1; i < s.stereo.size(); i += 2) s.stereo[i] = -s.stereo[i];
        s.toPeak(-6);
        const Listened heard = listenTo(std::move(s), pace);
        const Marks m = PianoMaker::compare(song.keys, heard.final);
        showMarks(QStringLiteral("left and right against each other"), m);
        CHECK(m.score() >= 88);
    }
    if (windows.available()) {
        PianoMaker::Piece held;
        PianoMaker::Hand h(5);
        for (double t = 0.5; t < 22; t += 0.8) for (int v = 0; v < 3; ++v) held.keys << PianoMaker::Key{t, t + 0.77, PianoMaker::scale(h.pick(-4, 2) + 2 * v), h.pick(70, 105)};
        held.settle();
        for (const auto& [name, program] : {std::pair{"strings", 48}, {"a choir", 52}, {"an organ", 19}}) {
            PianoMaker::Sound s = windows.play(held, program);
            s.toPeak(-8);
            const Listened heard = listenTo(std::move(s), pace);
            std::printf("  %s: %d notes taken for a piano, %d left out\n", name, int(heard.final.size()), heard.facts.foreign + heard.facts.unsure);
            CHECK(heard.done && heard.final.size() <= 6);
        }
    }

    section("Listening accuracy: a longer recording stays as good as it starts, in real time");
    {
        const double seconds = qEnvironmentVariable("SHHH_ACCURACY_SECONDS", "90").toDouble();
        const PianoMaker::Piece piece = PianoMaker::song(seconds, 31);
        PianoMaker::Sound s = PianoMaker::play(piece);
        s.toPeak(-6);
        const Listened heard = listenTo(std::move(s), 1);
        CHECK(heard.done && heard.facts.lost == 0);
        const auto part = [&](const QVector<PianoMaker::Heard>& notes, double from, double to) {
            QVector<PianoMaker::Key> keys;
            QVector<PianoMaker::Heard> in;
            for (const auto& k : piece.keys) if (k.on >= from && k.on < to) keys << k;
            for (const auto& n : notes) if (n.on >= from - 0.05 && n.on < to + 0.05) in << n;
            return PianoMaker::compare(keys, in);
        };
        const Marks first = part(heard.final, 0, seconds / 3), last = part(heard.final, seconds * 2 / 3, seconds + 5), all = PianoMaker::compare(piece.keys, heard.final),
                    shown = PianoMaker::compare(piece.keys, heard.live);
        showMarks(QStringLiteral("first third"), first);
        showMarks(QStringLiteral("last third"), last);
        showMarks(QStringLiteral("all, while it played"), shown);
        showMarks(QStringLiteral("all, final"), all);
        std::printf("  ready %.1f s after Stop; %s\n", heard.waited, QJsonDocument(heard.facts.toJson()).toJson(QJsonDocument::Compact).constData());
        CHECK(all.score() >= 94 && last.score() >= first.score() - 4 && std::abs(last.average() - first.average()) < 5);
        CHECK(shown.score() >= 80 && heard.facts.behindWorst < 3);
    }
}
