// Synthesia Video Reader: finding the keyboard by itself, watching it, combining picture and sound,
// and its page. Included by ReaderTests.inc. Every video is made here (VideoMaker.inc), so what was
// played is known to the note; ShhhVideoEngine's own Test.mp4 is read as well, if it's there.
#include "VideoMaker.inc"
#include "core/video/Fusion.h"
#include "core/video/VideoJob.h"
#include "core/video/Viewer.h"
#include "core/video/Watch.h"
#include "ui/video/KeyboardView.h"
#include "ui/video/VideoReaderPage.h"

namespace {
struct Score { int wanted = 0, hit = 0, ends = 0, hands = 0, extra = 0; QStringList missed; };
// What was found against what was played (`by`: semitones the keys were taken to be off).
Score score(const QVector<Audio::Note>& found, const QVector<VideoMaker::Key>& played, double startWithin, double endWithin, double later = 0, int by = 0) {
    Score s;
    QVector<bool> used(found.size(), false);
    for (const VideoMaker::Key& k : played) {
        ++s.wanted;
        int best = -1;
        const double start = k.start + later;
        for (int i = 0; i < found.size(); ++i)
            if (!used[i] && found[i].midi == k.midi + by && std::abs(found[i].start - start) <= startWithin && (best < 0 || std::abs(found[i].start - start) < std::abs(found[best].start - start))) best = i;
        if (best < 0) { s.missed << QStringLiteral("%1@%2").arg(Audio::noteName(k.midi)).arg(start, 0, 'f', 2); continue; }
        used[best] = true;
        ++s.hit;
        s.ends += std::abs(found[best].end - start - k.length) <= endWithin;
        s.hands += found[best].hand == k.hand;
    }
    s.extra = int(std::count(used.begin(), used.end(), false));
    return s;
}

bool findIn(const QString& path, Video::Adjustment* a, QString* err, double* seconds = nullptr) {
    Video::File f;
    std::atomic_bool cancel{false};
    Video::Samples s;
    if (!f.open(path, err) || !Video::takeSamples(f, 0, 0, &s, &cancel, err)) return false;
    if (seconds) *seconds = f.seconds();
    *a = Video::findKeyboard(s);
    return true;
}

// Files the parts share: made once.
QString layoutVideo(const QString& dir, const VideoMaker::Layout& l, QVector<VideoMaker::Key>* played) {
    QDir().mkpath(dir);
    const QString path = dir + "/" + QLatin1String(l.name) + ".mp4";
    *played = VideoMaker::piece(l.style.first, l.style.last, l.seconds, l.seed, l.style.title + 0.8);
    if (!QFileInfo(path).isFile() && !VideoMaker::make(path, l.style, *played, l.seconds)) return {};
    return path;
}

// A transcription's sheet, where you'd use it: read as notation, shown in Sheets, and played by the
// Autoplayer at the moments the notes were.
void checkSheet(MainWindow& window, const QString& sheetId, const Audio::Transcription& t, const QString& shot) {
    const SheetEntry* sheet = SheetStore::instance().find(sheetId);
    CHECK(sheet && !sheet->text.isEmpty());
    if (!sheet) return;
    const Notation::Sheet parsed = Notation::parse(sheet->text);
    CHECK(parsed.playable() && parsed.errorCount() == 0);
    CHECK(Timing::sourceFor(sheet->timing, sheet->text, int(parsed.events.size())).valid);
    // Sheets shows it.
    window.go("sheets", false);
    emit Bus::instance().openSheet(sheetId);
    wait(250);
    bool shown = false;
    for (SheetEditor* e : window.findChildren<SheetEditor*>()) shown |= e->isVisible() && e->toPlainText() == sheet->text;
    CHECK(shown);
    if (!shot.isEmpty()) shootPage(window, shot + "_editor");
    // The Autoplayer's plan: each note when it was.
    auto& ap = Autoplayer::instance();
    const auto mode = ap.mode();
    QString err;
    CHECK(ap.loadSheet(sheetId, &err));
    ap.setMode(Autoplayer::Mode::Automatic);
    QVector<double> planned, played;
    const Timing::Plan& plan = ap.plan();
    const Notation::Sheet& s = ap.sheet();
    CHECK(plan.notes.size() == s.events.size() && plan.sourceTiming);
    for (int i = 0; i < plan.notes.size() && i < s.events.size(); ++i)
        for (int j = 0; j < s.events[i].steps.size(); ++j) planned << (plan.notes[i].originalStartMs + plan.notes[i].automatic.stepOffsetMs.value(j)) / 1000.0;
    for (const Audio::Note& n : t.notes) played << n.start;
    std::sort(planned.begin(), planned.end());
    std::sort(played.begin(), played.end());
    int close = 0;
    for (double p : played) {
        const double want = p - played.first() + planned.value(0);   // (the plan counts from the file's start: a bar line)
        const auto it = std::lower_bound(planned.begin(), planned.end(), want);
        double d = 1e9;
        if (it != planned.end()) d = std::min(d, *it - want);
        if (it != planned.begin()) d = std::min(d, want - *(it - 1));
        close += d <= 0.045;
        if (d > 0.045) std::printf("    FAILINFO the note at %.3f s is planned %.0f ms off\n", want, d * 1000);
    }
    std::printf("    sheet: %d events; %d of %d notes planned within 45 ms of when they were\n", int(s.events.size()), close, int(played.size()));
    CHECK(close >= 0.97 * played.size());
    // …and each key for as long as it was held, the keys of a chord too.
    if (!t.notes.isEmpty()) {
        double first = 1e9;
        for (const Audio::Note& n : t.notes) first = std::min(first, n.start);
        int same = 0, inChords = 0;
        for (const Audio::Note& n : t.notes) {
            double best = 1e9;
            for (int i = 0; i < plan.notes.size() && i < s.events.size(); ++i) {
                const double from = plan.notes[i].originalStartMs / 1000.0, want = n.start - first + planned.value(0);
                if (from > want + 0.1) break;
                if (from < want - 1.0) continue;
                for (int j = 0; j < s.events[i].steps.size(); ++j)
                    for (int k = 0; k < s.events[i].steps[j].keys.size(); ++k) {
                        if ((Notation::pitchOf(s.events[i].steps[j].keys[k]) + 36 - n.midi) % 12) continue;   // (moved by octaves into range)
                        const double at = from + (plan.notes[i].automatic.stepOffsetMs.value(j) + plan.notes[i].automatic.keyOffsetMs.value(j).value(k)) / 1000.0;
                        if (std::abs(at - want) > 0.045) continue;
                        const int own = plan.notes[i].keyDurationMs.value(j).value(k, plan.notes[i].durationMs);
                        best = std::min(best, std::abs(own / 1000.0 - (n.end - n.start)));
                    }
            }
            same += best <= 0.06;
        }
        for (const auto& n : plan.notes) inChords += !n.keyDurationMs.isEmpty();
        std::printf("    %d of %d keys planned for their own length (%d chords or groups whose keys differ)\n", same, int(t.notes.size()), inChords);
        CHECK(same >= 0.95 * t.notes.size());
    }
    // The Visual Viewer, and playing it (nothing is really typed).
    window.go("viewer", false);
    wait(400);
    if (!shot.isEmpty()) shootPage(window, shot + "_viewer");
    auto& sender = KeySender::instance();
    const bool simulated = sender.simulate;
    sender.simulate = true;
    sender.sent.clear();
    ap.allowSelfTarget = true;
    CHECK(ap.startNow(&err));
    wait(2500);
    CHECK(sender.sent.size() >= 3);
    ap.stop();
    ap.allowSelfTarget = false;
    sender.simulate = simulated;
    sender.sent.clear();
    ap.setMode(mode);
}
} // namespace

// The keyboard, the keys, the notes: no window.
static void testVideoCore(const QString& tmp) {
    using namespace Video;
    section("Synthesia Video Reader: the keyboard found by itself, keys watched, notes, fusion");
    // ---- Keys and places.
    {
        CHECK(whitesBetween(21, 108) == 51 && whiteAt(60, 7) == 72 && whiteAt(60, -1) == 59 && isBlack(61) && !isBlack(64));
        Keyboard k = Keyboard::guess(QSize(1280, 720));
        CHECK(k.isValid() && k.keys() == 88 && k.whites() == 52 && k.problem().isEmpty());
        k.moved.insert(60, QPointF(2, -3));
        k.lights << Light{qRgb(10, 20, 30), false, 1, true} << Light{qRgb(1, 2, 3), true, 0, false};
        k.from = 1.5;
        const Keyboard back = Keyboard::fromJson(k.toJson());
        CHECK(back.first == k.first && std::abs(back.left - k.left) < 0.01 && back.moved.value(60) == QPointF(2, -3) && back.lights.size() == 2 && !back.lights[1].on && back.from == 1.5);
        const Keyboard half = k.scaledTo(QSize(640, 360));
        CHECK(std::abs(half.point(60).x() * 2 - k.point(60).x()) < 0.01 && std::abs(half.whiteWidth() * 2 - k.whiteWidth()) < 0.01);
        // The engine is asked for the same places.
        const shhh::Settings e = k.engine();
        for (int m : {21, 59, 60, 61, 108}) {
            const shhh::Point at = e.point(m - e.base);
            if (QLineF(QPointF(at.x, at.y), k.point(m)).length() > 0.75) std::printf("  FAILINFO key %d: engine %.2f %.2f, shown %.2f %.2f\n", m, double(at.x), double(at.y), k.point(m).x(), k.point(m).y());
            CHECK(QLineF(QPointF(at.x, at.y), k.point(m)).length() <= 0.75);   // (the engine's are whole pixels)
        }
        Keyboard none;
        CHECK(!none.isValid() && !none.problem().isEmpty());
        k.last = k.first + 4;
        CHECK(!k.isValid());
    }

    // ---- Every layout: found by itself, then read by picture alone.
    for (const VideoMaker::Layout& l : VideoMaker::layouts()) {
        QVector<VideoMaker::Key> played;
        const QString path = layoutVideo(tmp + "/videos", l, &played);
        CHECK(!path.isEmpty());
        if (path.isEmpty()) continue;
        QString err;
        Adjustment a;
        QElapsedTimer clock;
        clock.start();
        CHECK(findIn(path, &a, &err));
        const qint64 found = clock.restart();
        const Keyboard& k = a.keyboard;
        const int by = k.first - l.style.first;
        CHECK(a.found && k.keys() == l.style.last - l.style.first + 1 && by % 12 == 0);
        if (!a.found || by % 12 != 0) { std::printf("  FAILINFO %s: %d–%d, meant %d–%d\n", l.name, k.first, k.last, l.style.first, l.style.last); continue; }
        // Sure only when it can be: with the edges cut off, or on a short keyboard, which octave it is can't be seen — and that's said.
        const bool told = QLatin1String(l.name) != "zoomed" && QLatin1String(l.name) != "upright";
        CHECK(a.certain() == told && (told ? by == 0 : a.doubts.join(' ').contains("octave")));
        CHECK(!a.rest.isNull());
        // Every point on its key.
        QTransform level;
        level.translate(l.style.keys.left(), l.style.keys.top());
        level.rotate(-l.style.angle);
        level.translate(-l.style.keys.left(), -l.style.keys.top());
        int off = 0;
        for (int m = l.style.first; m <= l.style.last; ++m) off += !VideoMaker::keyRect(l.style, m).contains(level.map(k.point(m + by)));
        CHECK_EQ(off, 0);
        File f;
        Strip strip;
        std::atomic_bool cancel{false};
        CHECK(f.open(path, &err) && watch(f, k, &strip, &cancel, &err));
        const Watched w = readNotes(strip, k, 50);
        const double one = strip.pictureSeconds();
        const Score s = score(w.notes, played, 1.6 * one, 2.1 * one, 0, by);
        std::printf("  %-9s %d keys in %lld ms, %d pictures watched in %lld ms: %d of %d notes, %d extra, %d ends, %d hands%s\n", l.name, k.keys(), found, strip.pictures(), clock.elapsed(),
                    s.hit, s.wanted, s.extra, s.ends, s.hands, s.missed.isEmpty() ? "" : qPrintable(" (missed " + s.missed.mid(0, 4).join(' ') + ")"));
        CHECK(s.hit >= 0.97 * s.wanted && s.extra <= 1 && s.ends >= 0.95 * s.wanted);
        if (l.style.light[0] != l.style.light[1]) CHECK(s.hands >= 0.97 * s.wanted && Keyboard{k}.hands() == 2);
        CHECK(w.bars == l.style.falling);
        if (l.style.title > 0) CHECK(w.hiddenSeconds > 1 && w.hiddenSeconds < 2);
        // What's lit in a single picture (the preview): the keys played then.
        Picture p;
        const double at = played[played.size() / 2].start + 0.1;
        CHECK(f.at(at, &p, &err));
        Keyboard lit = k;
        lit.lights = w.lights;
        QSet<int> now, want;
        for (const Lit& x : litIn(p.image(), a.rest, lit)) now.insert(x.midi - by);
        for (const VideoMaker::Key& x : played) if (p.time >= x.start && p.time < x.start + x.length - l.style.gap) want.insert(x.midi);
        CHECK(now == want);
    }

    // ---- No keyboard in it: said, with what to do; never a made-up one that looks sure.
    {
        const QString path = tmp + "/videos/nokeys.mp4";
        QDir().mkpath(tmp + "/videos");
        CHECK(VideoMaker::write(path, QSize(640, 360), 30, 5, [](QImage& im, double t) {
            QPainter p(&im);
            p.fillRect(im.rect(), QColor(30, 60, 40));
            for (int i = 0; i < 9; ++i) p.fillRect(QRectF(40 + i * 64 + 20 * std::sin(t * 2 + i), 60 + 30 * i * std::abs(std::cos(t + i)) / 4, 40, 90), QColor::fromHsv(i * 40, 180, 220));
        }, {}, 44100));
        Adjustment a;
        QString err;
        CHECK(findIn(path, &a, &err) && !a.certain() && !a.doubts.isEmpty());
        std::printf("  without a keyboard: %s\n", a.doubts.isEmpty() ? "" : a.doubts.first().toUtf8().constData());
        // Not a video at all; a file that isn't there.
        QFile bad(tmp + "/videos/bad.mp4");
        CHECK(bad.open(QIODevice::WriteOnly) && bad.write(QByteArray(20000, 'x')) == 20000);
        bad.close();
        File f;
        CHECK(!f.open(bad.fileName(), &err) && !err.isEmpty());
        err.clear();
        CHECK(!f.open(tmp + "/videos/none.mp4", &err) && !err.isEmpty());
    }

    // ---- Picture and sound: the surest of both. (What's heard is made up here, from what was played.)
    {
        const VideoMaker::Layout l = VideoMaker::layouts().first();
        QVector<VideoMaker::Key> played;
        const QString path = layoutVideo(tmp + "/videos", l, &played);
        QString err;
        Adjustment a;
        File f;
        Strip strip;
        std::atomic_bool cancel{false};
        CHECK(findIn(path, &a, &err) && f.open(path, &err) && watch(f, a.keyboard, &strip, &cancel, &err));
        const Watched w = readNotes(strip, a.keyboard, 50);
        std::mt19937 rng(3);
        const auto hear = [&](double later, int octave, double missing) {
            QVector<Audio::Note> out;
            for (const VideoMaker::Key& k : played) {
                if (rng() % 1000 < missing * 1000) continue;
                Audio::Note n;
                n.midi = k.midi + 12 * octave;
                n.start = k.start + later + (int(rng() % 21) - 10) / 1000.0;
                n.end = n.start + k.length * 0.8;
                n.velocity = 60 + int(rng() % 40);
                n.attack = n.strength = 0.95;
                out << n;
                if (rng() % 8 == 0) { n.midi += 12; n.attack = 0.6; out << n; }   // an octave above that wasn't played
            }
            return out;
        };
        Blend b = blend(w, strip, hear(0.25, 0, 0.1), true);
        Score s = score(b.notes, played, 0.03, 0.08, 0.25);
        std::printf("  picture + sound: later %.3f s, %d both, %d seen, %d heard, %d unseen; %d of %d, %d extra\n", b.later, b.both, b.seenOnly, b.heardOnly, b.unseen, s.hit, s.wanted, s.extra);
        CHECK(b.together && std::abs(b.later - 0.25) < 0.015 && b.octaves == 0);
        CHECK(s.hit >= 0.97 * s.wanted && s.extra <= 1 && s.hands >= 0.97 * s.wanted);       // the octaves above: heard, but their keys weren't lit
        CHECK(b.unseen >= 3 && b.seenOnly >= 3);                                              // and what the sound missed was seen
        CHECK(std::any_of(b.notes.cbegin(), b.notes.cend(), [](const Audio::Note& n) { return n.seen > 0.5 && n.attack > 0.5; }));
        // The octave the keys are in: told by the sound.
        b = blend(w, strip, hear(0, 1, 0.1), true);
        CHECK(b.together && b.octaves == 1 && score(b.notes, played, 0.03, 0.1, 0, 12).hit >= 0.97 * played.size());
        // Other music under it: not mixed in, and said.
        QVector<Audio::Note> other;
        for (const VideoMaker::Key& k : VideoMaker::piece(21, 108, 14, 99, 0.37)) { Audio::Note n; n.midi = k.midi + int(rng() % 9) - 4; n.start = k.start + (rng() % 900) / 1000.0; n.end = n.start + k.length; n.attack = 0.95; other << n; }
        b = blend(w, strip, other, true);
        CHECK(!b.together && b.notes.size() == w.notes.size());
        // Nothing heard: the picture alone.
        b = blend(w, strip, {}, true);
        CHECK(!b.together && b.notes.size() == w.notes.size());
    }
}

// Whole readings: files in, MIDI and sheets out.
static void testVideoReading(const QString& tmp) {
    using namespace Video;
    using Audio::Engine;
    section("Synthesia Video Reader: whole readings, with and without sound");
    QString why, err;
    const auto finish = [](Job& job, int ms) { return waitFor([&] { return !job.running(); }, ms) && job.succeeded(); };
    Audio::Settings settings = Audio::Settings::load(QStringLiteral("videoReader"));
    settings.saveMidi = false;
    settings.shortestSureMs = 20;
    const QVector<VideoMaker::Layout> all = VideoMaker::layouts();

    // ---- The zoomed-in one, whose octave the picture can't tell, with its sound 0.2 s late.
    {
        VideoMaker::Layout l = all[4];
        l.name = "upright_sound";
        l.style.soundLater = 0.2;
        QVector<VideoMaker::Key> played;
        const QString path = layoutVideo(tmp + "/videos", l, &played);
        Adjustment a;
        CHECK(!path.isEmpty() && findIn(path, &a, &err) && a.found && a.keyboard.first == 41);
        for (const Engine engine : {Engine::Advanced, Engine::Legacy, Engine::Off}) {
            if (engine == Engine::Advanced && !Audio::AdvancedEngine::available(&why)) { std::printf("  (%s)\n", qPrintable(why)); continue; }
            Job job(engine);
            QElapsedTimer clock;
            clock.start();
            CHECK(job.start(path, a.keyboard, settings, &err));
            CHECK(finish(job, 240000));
            if (!job.succeeded()) { std::printf("  FAILINFO %s\n", qPrintable(job.error())); continue; }
            const Audio::Transcription& t = job.transcription();
            const Details d = Details::fromJson(Audio::Store::video().loadDetails(job.record().id));
            const bool heard = engine != Engine::Off;
            const Score s = score(t.notes, played, 0.06, 0.12, heard ? 0.2 : 0, heard ? 0 : -12);
            std::printf("  %s: %d of %d notes, %d extra, %d ends, %d hands in %.1f s; %d both, %d seen, %d heard, %d unseen; %.0f BPM; %s\n", qPrintable(Audio::engineTitle(engine)), s.hit, s.wanted, s.extra,
                        s.ends, s.hands, clock.elapsed() / 1000.0, d.both, d.seenOnly, d.heardOnly, d.unseen, t.beats.bpm, qPrintable(job.detail(Step::Combine)));
            CHECK(t.source == (heard ? "video+sound" : "video") && t.fromVideo());
            CHECK(s.hit >= 0.97 * s.wanted && s.extra <= 2 && s.hands >= 0.97 * s.wanted);
            CHECK(job.keyboard().first == (heard ? 53 : 41));                                  // the sound said which octave
            CHECK(d.sound == (heard ? Audio::engineTitle(engine) : QString()) && d.soundProblem.isEmpty() && d.keyboard.isValid());
            CHECK(std::abs(t.beats.bpm - 120) < 3 || std::abs(t.beats.bpm - 60) < 2 || std::abs(t.beats.bpm - 240) < 5);
            CHECK(t.count(Audio::Confidence::High) > 0.8 * t.notes.size());
            // MIDI: every note, at its time.
            const QByteArray midi = Audio::toMidi(t, Audio::MidiOptions{});
            Midi::File f;
            CHECK(Midi::parse(midi, &f, &err) && f.notes.size() == t.notes.size());
            // Kept, and found again as it was.
            Audio::Transcription back;
            CHECK(Audio::Store::video().loadTranscription(job.record().id, &back) && back.notes.size() == t.notes.size() && back.source == t.source && back.notes.first().hand == t.notes.first().hand);
            if (engine != Engine::Advanced) continue;
            // Read again with a changed keyboard: its sound isn't listened to a second time.
            Keyboard k = job.keyboard();
            k.right = k.key(k.last - 12).right();
            k.last -= 12;
            Job again(engine);
            clock.restart();
            CHECK(again.start(path, k, settings, &err, job.record().id));
            CHECK(finish(again, 60000) && again.heardBefore() && again.record().id == job.record().id);
            std::printf("  read again with fewer keys in %.1f s: %d notes\n", clock.elapsed() / 1000.0, int(again.transcription().notes.size()));
            CHECK(again.transcription().notes.size() > 10);
        }
        // Only a part of it.
        Keyboard part = a.keyboard;
        part.from = 4;
        part.to = 8;
        Job job(Engine::Off);
        CHECK(job.start(path, part, settings, &err) && finish(job, 60000));
        const auto& n = job.transcription().notes;
        CHECK(!n.isEmpty() && n.first().start >= 3.9 && n.last().start <= 8.05);
    }

    // ---- No sound in it, though it was to be listened to: read all the same, and said.
    {
        VideoMaker::Layout l = all[1];
        l.name = "silent";
        l.style.sound = false;
        QVector<VideoMaker::Key> played;
        const QString path = layoutVideo(tmp + "/videos", l, &played);
        Adjustment a;
        CHECK(!path.isEmpty() && findIn(path, &a, &err) && a.certain());
        Job job(Engine::Legacy);
        CHECK(job.start(path, a.keyboard, settings, &err) && finish(job, 60000));
        const Details d = Details::fromJson(Audio::Store::video().loadDetails(job.record().id));
        std::printf("  without sound: %s\n", qPrintable(job.detail(Step::Listen)));
        CHECK(!d.soundProblem.isEmpty() && job.transcription().source == "video" && score(job.transcription().notes, played, 0.07, 0.1).hit >= 0.97 * played.size());
        CHECK(!job.transcription().remarks.isEmpty());
    }

    // ---- Cancelled: nothing kept; a keyboard that isn't one: refused before it starts.
    {
        QVector<VideoMaker::Key> played;
        const QString path = layoutVideo(tmp + "/videos", all[2], &played);
        Adjustment a;
        CHECK(findIn(path, &a, &err));
        const int before = int(Audio::Store::video().all().size());
        Job job(Engine::Off);
        CHECK(job.start(path, a.keyboard, settings, &err));
        wait(250);
        QElapsedTimer clock;
        clock.start();
        job.cancel();
        CHECK(waitFor([&] { return !job.running(); }, 5000) && clock.elapsed() < 2000 && !job.succeeded() && job.error() == "Cancelled");
        CHECK(int(Audio::Store::video().all().size()) == before);
        Job none(Engine::Off);
        err.clear();
        CHECK(!none.start(path, Keyboard{}, settings, &err) && !err.isEmpty());
    }

    // ---- ShhhVideoEngine's own test video: real Synthesia, real music.
    if (const QString path = checkoutFile("ShhhVideoEngine/Test.mp4"); !path.isEmpty() && Audio::AdvancedEngine::available()) {
        Adjustment a;
        CHECK(findIn(path, &a, &err) && a.certain() && a.keyboard.first == 21 && a.keyboard.whites() == 42 && a.keyboard.hands() == 2);
        Job job(Engine::Advanced);
        QElapsedTimer clock;
        clock.start();
        CHECK(job.start(path, a.keyboard, settings, &err) && finish(job, 400000));
        const Details d = Details::fromJson(Audio::Store::video().loadDetails(job.record().id));
        const auto& t = job.transcription();
        std::printf("  Test.mp4 in %.1f s: %d notes; %d seen and heard, %d only seen, %d only heard, %d unseen; sound %.2f s later; %.0f BPM; %d sure\n", clock.elapsed() / 1000.0, int(t.notes.size()),
                    d.both, d.seenOnly, d.heardOnly, d.unseen, d.later, t.beats.bpm, t.count(Audio::Confidence::High));
        CHECK(t.source == "video+sound" && d.both >= 490 && d.seenOnly + d.heardOnly <= 10);
        CHECK(t.count(Audio::Confidence::High) >= 0.95 * t.notes.size());
    } else std::printf("  (ShhhVideoEngine/Test.mp4 isn't here: skipped)\n");
}

// The page, from dropping a video to a sheet that plays.
static void testVideoPage(const QString& tmp) {
    using namespace Video;
    using Audio::Engine;
    using Looking = VideoReaderPage::Looking;
    using View = ReaderPage::View;
    section("Synthesia Video Reader: the page");
    QString err;
    const QVector<VideoMaker::Layout> all = VideoMaker::layouts();
    QVector<VideoMaker::Key> played, other;
    const QString sure = layoutVideo(tmp + "/videos", all[0], &played), unsure = layoutVideo(tmp + "/videos", all[4], &other);
    const double pictures = 1.0 / all[0].style.fps;
    Paths::settings().remove(QStringLiteral("videoReader"));
    MainWindow window;
    window.resize(1440, 1000);
    window.show();
    wait(150);
    // In the sidebar under Transcribe, after Audio Reader; in the palette; no shortcut moved.
    const QStringList order = MainWindow::pageOrder();
    CHECK(window.sidebar()->item("video") && window.sidebar()->item("video")->text() == "Synthesia Video Reader" && order.indexOf("video") == order.indexOf("audio") + 1);
    CHECK(MainWindow::digitForPage("video") == -1 && MainWindow::digitForPage("settings") == 9);
    CHECK(window.palette()->runId("page:video") && window.current() == "video");
    wait(250);
    auto* page = window.findChild<VideoReaderPage*>();
    CHECK(page && page->view() == View::Start);
    if (!page) return;
    shootPage(window, "video_start");
    // Who listens: the Shhh Audio Engine unless you say otherwise; or nobody.
    auto* pick = page->findChild<SegmentedControl*>("videoEngine");
    CHECK(pick && pick->options().size() == 3 && pick->index() == 0 && page->settings().engine == Engine::Advanced);
    page->setEngine(Engine::Off);
    CHECK(Audio::Settings::load("videoReader").engine == Engine::Off && Audio::Settings::load().engine != Engine::Off);   // Audio Reader's own choice is its own
    // What can't be read is refused, plainly.
    CHECK(!page->startFile(tmp + "/videos/none.mp4", &err) && err.contains("isn't there"));
    { QFile f(tmp + "/videos/song.mp3"); CHECK(f.open(QIODevice::WriteOnly)); f.write("x"); }
    CHECK(!page->startFile(tmp + "/videos/song.mp3", &err) && err.contains("Audio Reader"));
    page->settings().saveMidi = false;

    // ---- A video dropped on it: its keyboard is found by itself and shown.
    {
        QMimeData mime;
        mime.setUrls({QUrl::fromLocalFile(sure)});
        QDropEvent drop(QPointF(20, 20), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QDragEnterEvent enter(QPoint(20, 20), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(page->viewport(), &enter);
        CHECK(enter.isAccepted());
        QApplication::sendEvent(page->viewport(), &drop);
        CHECK(page->view() == View::Setup);
        if (page->view() != View::Setup) CHECK(page->startFile(sure, &err));
    }
    auto* read = page->findChild<Button*>("videoRead");
    auto* confirm = page->findChild<Button*>("videoConfirm");
    KeyboardView* view = page->canvas();
    CHECK(read && !read->isEnabled());                         // not before its keyboard is known
    QElapsedTimer stall;
    stall.start();
    qint64 longest = 0;
    CHECK(waitFor([&] { longest = std::max(longest, stall.restart()); return page->looking() == Looking::Sure || page->looking() == Looking::Unsure || page->looking() == Looking::Missing; }, 60000));
    std::printf("  while it looked for the keyboard the window waited %lld ms at most\n", longest);
    CHECK(longest < 400);
    CHECK(page->looking() == Looking::Sure && page->confirmed() && page->keyboard().first == 21 && page->keyboard().last == 108 && read->isEnabled() && !confirm->isVisible());
    CHECK(waitFor([&] { return !view->picture().isNull(); }, 5000));
    shootPage(window, "video_setup");
    // The keys lit at a moment are seen (the preview).
    page->seekSetup(3.0);
    CHECK(waitFor([&] { return std::abs(page->viewer()->shown() - 3.0) <= pictures + 0.001; }, 5000));
    wait(60);
    {
        QSet<int> want, now;
        for (const VideoMaker::Key& k : played) if (3.0 >= k.start && 3.0 < k.start + k.length - 0.02) want.insert(k.midi);
        for (const Lit& l : view->litNow()) now.insert(l.midi);
        CHECK(!want.isEmpty() && now == want);
    }
    // ---- Adjusting by hand: a point dragged, undone; the whole keyboard; first key, octaves, black keys, tilt.
    {
        const Keyboard was = page->keyboard();
        const QPointF p = was.point(60), to = p + QPointF(4, -6);
        view->select(60);
        dragFromTo(view, view->toWidget(p), view->toWidget(to));
        wait(30);
        CHECK(page->keyboard().moved.contains(60) && QLineF(page->keyboard().point(60), to).length() < 1.5 && QLineF(page->keyboard().point(62), was.point(62)).length() < 0.01);
        auto* putBack = page->findChild<Button*>("videoPutBack");
        CHECK(putBack->isVisible() && putBack->text().contains("moved point"));
        page->undoSetup();
        CHECK(page->keyboard().moved.isEmpty() && QLineF(page->keyboard().point(60), p).length() < 0.01);
        page->redoSetup();
        CHECK(page->keyboard().moved.contains(60));
        putBack->click();
        CHECK(page->keyboard().moved.isEmpty() && !putBack->isVisible());
        page->findChild<Dropdown*>("videoFirstKey")->setCurrent("C1", true);
        CHECK(page->keyboard().first == 24 && page->keyboard().whites() == 52);
        page->undoSetup();
        page->findChild<Button*>("videoOctaveUp")->click();
        CHECK(page->keyboard().first == 33);
        page->undoSetup();
        page->findChild<NumberField*>("videoTurn")->setValue(12);
        CHECK(QString(page->findChild<NumberField*>("videoTurn")->spin()->text()).replace(',', '.') == QStringLiteral("1.2°"));
        CHECK(std::abs(page->keyboard().angle - 1.2) < 1e-6);
        page->undoSetup();
        CHECK(page->keyboard().first == 21 && page->keyboard().angle == was.angle);
        // Arrow keys move what's chosen by a pixel.
        view->select(60);
        view->setFocus();
        pressKey(view, Qt::Key_Right);
        CHECK(std::abs(page->keyboard().point(60).x() - was.point(60).x() - 1) < 0.01);
        page->undoSetup();
        // Closer, and the whole picture again.
        page->findChild<Button*>("videoShowKeyboard")->click();
        wait(50);
        shootPage(window, "video_setup_closer");
        page->findChild<Button*>("videoShowAll")->click();
        CHECK(std::abs(view->zoom() - 1) < 0.01);
        // Only a part of it.
        page->seekSetup(2);
        page->findChild<Button*>("videoPartFrom")->click();
        CHECK(std::abs(page->keyboard().from - 2) < 0.05 && page->findChild<QLabel*>("videoPartText")->text().contains("0:02"));
        page->findChild<Button*>("videoPartAll")->click();
        CHECK(page->keyboard().from == 0);
        // Auto Adjustment puts right what was moved; what it was before is one Undo away.
        Keyboard wrong = page->keyboard();
        wrong.left += 60;
        wrong.right += 60;
        page->setKeyboard(wrong);
        page->findChild<Button*>("videoAuto")->click();
        CHECK(page->looking() == Looking::Finding && !read->isEnabled());
        CHECK(waitFor([&] { return page->looking() != Looking::Finding; }, 60000) && page->looking() == Looking::Sure && std::abs(page->keyboard().left - was.left) < 1);
    }
    for (const int width : {980, 1180}) {
        window.resize(width, 760);
        wait(300);
        // The engines' names are all there, beside or under each other.
        CHECK(pick->width() >= (pick->stacked() ? pick->stackedWidth() : pick->besideWidth()) && pick->mapTo(page->viewport(), QPoint(pick->width(), 0)).x() <= page->viewport()->width());
        CHECK(pick->width() <= pick->parentWidget()->parentWidget()->width());
        CHECK_EQ(misfits(page, QStringLiteral("a video's keyboard at %1").arg(width)), 0);
    }
    shootPage(window, "video_setup_small");
    window.resize(1440, 1000);
    wait(150);
    // Played there: the picture moves on.
    {
        page->seekSetup(1.0);
        auto* playing = page->findChild<IconButton*>("videoSetupPlay");
        CHECK(waitFor([&] { return playing->isEnabled(); }, 8000));
        wait(150);
        const double from = page->viewer()->shown();
        playing->click();
        CHECK(waitFor([&] { return page->viewer()->shown() > from + 0.5; }, 6000));
        playing->click();
    }
    // ---- Read.
    CHECK(page->canRead(&err));
    read->click();
    CHECK(page->view() == View::Progress && page->job());
    wait(150);
    shootPage(window, "video_progress");
    CHECK(waitFor([&] { return page->view() != View::Progress || !page->job() || !page->job()->running(); }, 120000) && page->view() == View::Review);
    if (page->view() != View::Review) { std::printf("  FAILINFO %s\n", page->job() ? qPrintable(page->job()->error()) : ""); return; }
    const Audio::Transcription& t = page->transcription();
    Score s = score(t.notes, played, 0.06, 0.08);
    std::printf("  read: %d of %d notes, %d extra\n", s.hit, s.wanted, s.extra);
    CHECK(s.hit >= 0.97 * s.wanted && s.extra <= 1 && t.source == "video");
    // The video beside its notes follows where you are, with the notes on its keys.
    CHECK(waitFor([&] { return page->asideViewer()->isOpen() && !page->aside()->picture().isNull(); }, 8000));
    page->seek(3.0);
    CHECK(waitFor([&] { return std::abs(page->asideViewer()->shown() - 3.0) < 0.05; }, 5000));
    wait(100);
    shootPage(window, "video_review");
    CHECK(page->findChild<QLabel*>("videoBesideText")->text().contains("picture alone"));
    CHECK(page->findChild<QLabel*>("videoLegend")->text().contains("Left hand"));
    const QString id = page->recordId();
    // Corrected, then found again with another shortest note: from what was seen, not the video; undoable.
    const int had = int(t.notes.size());
    page->edit("Delete", [&](Audio::Transcription* x) { x->notes.removeFirst(); return true; });
    page->settings().shortestSureMs = 200;
    CHECK(page->reanalyze(&err));
    CHECK(page->transcription().notes.size() < had - 1 && page->transcription().leftShort > 0);
    page->undo();
    CHECK(int(page->transcription().notes.size()) == had - 1);
    page->undo();
    CHECK(int(page->transcription().notes.size()) == had);
    page->settings().shortestSureMs = 20;
    // ---- Its keyboard adjusted from here: read again into the same record; Back leaves it as it is.
    CHECK(page->adjustAgain(&err) && page->view() == View::Setup);
    CHECK(waitFor([&] { return page->looking() == Looking::Sure && page->viewer()->isOpen(); }, 10000) && page->keyboard().first == 21 && page->confirmed());
    CHECK(read->text() == "Read it again");
    page->leaveSetup();
    CHECK(page->view() == View::Review && page->recordId() == id && int(page->transcription().notes.size()) == had);
    CHECK(page->adjustAgain(&err) && waitFor([&] { return page->viewer()->isOpen(); }, 10000));
    {
        Keyboard k = page->keyboard();
        k.last = 72;                                           // up to C5 only
        k.right = page->keyboard().key(72).right();
        page->setKeyboard(k);
    }
    CHECK(page->read(&err) && page->job()->isAgain());
    CHECK(waitFor([&] { return page->view() == View::Review; }, 60000) && page->recordId() == id);
    CHECK(int(page->transcription().notes.size()) < had && page->canUndo());
    page->undo();
    CHECK(int(page->transcription().notes.size()) == had);
    // ---- MIDI, and a sheet that opens, shows and plays.
    {
        const QString mid = tmp + "/videos/whole.mid";
        CHECK(page->exportMidiTo(mid, &err));
        Midi::File f;
        CHECK(Midi::parseFile(mid, &f, &err) && int(f.notes.size()) == had);
        const auto made = page->makeSheet(false, false);
        CHECK(made.ok && !made.sheetId.isEmpty());
        checkSheet(window, made.sheetId, page->transcription(), "video_sheet");
        window.go("video", false);
        wait(150);
        CHECK(page->view() == View::Review && page->recordId() == id);
    }
    for (const int width : {980, 1180}) {
        window.resize(width, 760);
        wait(300);
        // The engines' names are all there, beside or under each other.
        CHECK(pick->width() >= (pick->stacked() ? pick->stackedWidth() : pick->besideWidth()) && pick->mapTo(page->viewport(), QPoint(pick->width(), 0)).x() <= page->viewport()->width());
        CHECK(pick->width() <= pick->parentWidget()->parentWidget()->width());
        CHECK_EQ(misfits(page, QStringLiteral("a video's review at %1").arg(width)), 0);
    }
    window.resize(1440, 1000);
    page->closeReview();
    CHECK(page->view() == View::Start);
    wait(200);
    CHECK_EQ(misfits(page, QStringLiteral("Synthesia Video Reader's start")), 0);

    // ---- A keyboard whose octave can't be seen: not used until you've said it's right.
    CHECK(page->startFile(unsure, &err));
    CHECK(waitFor([&] { return page->looking() == Looking::Unsure; }, 60000));
    CHECK(!page->confirmed() && !read->isEnabled() && confirm->isVisible() && page->findChild<QLabel*>("videoDoubts")->text().contains("octave"));
    CHECK(!page->read(&err) && err.contains("Check the points"));
    wait(150);
    shootPage(window, "video_setup_unsure");
    page->findChild<Dropdown*>("videoFirstKey")->setCurrent("F3", true);   // which it is
    confirm->click();
    CHECK(read->isEnabled() && !confirm->isVisible() && page->keyboard().last == 89);
    // A color that isn't notes, switched off; and one picked from a lit key.
    const double at = other[4].start + 0.08;
    page->seekSetup(at);
    CHECK(waitFor([&] { return std::abs(page->viewer()->shown() - at) < 0.05; }, 5000));
    wait(80);
    {
        const int lights = int(page->keyboard().lights.size());
        CHECK(lights >= 4);
        Keyboard k = page->keyboard();
        k.lights.clear();
        page->setKeyboard(k);
        page->findChild<Button*>("videoPickColor")->click();
        CHECK(view->picking());
        int key = -1;
        for (const VideoMaker::Key& x : other) if (at >= x.start && at < x.start + x.length - 0.03 && !Video::isBlack(x.midi)) key = x.midi;
        CHECK(key >= 0);
        const QPointF p = view->toWidget(page->keyboard().point(key));
        QMouseEvent press(QEvent::MouseButtonPress, p, view->mapToGlobal(p), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(view, &press);
        QMouseEvent release(QEvent::MouseButtonRelease, p, view->mapToGlobal(p), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(view, &release);
        wait(50);
        CHECK(!page->keyboard().lights.isEmpty() && page->keyboard().lightsByYou && !view->picking());
        page->findChild<Button*>("videoLearnColors")->click();
        CHECK(int(page->keyboard().lights.size()) == lights && !page->keyboard().lightsByYou);
    }
    CHECK(page->read(&err));
    CHECK(waitFor([&] { return page->view() == View::Review; }, 60000));
    s = score(page->transcription().notes, other, 0.06, 0.1);
    CHECK(s.hit >= 0.97 * s.wanted && s.extra <= 1);
    page->closeReview();
    // Nothing lit in what's read: no notes come of it, and it goes back to the points rather than saying it's done.
    CHECK(page->startFile(sure, &err) && waitFor([&] { return page->looking() == Looking::Sure; }, 60000));
    {
        Keyboard k = page->keyboard();
        k.to = 0.7;                                            // (the first note comes at 0.8 s)
        page->setKeyboard(k);
        const int records = int(Audio::Store::video().all().size());
        CHECK(page->read(&err));
        CHECK(waitFor([&] { return page->view() != View::Progress; }, 60000) && page->view() == View::Setup);
        CHECK(!page->confirmed() && page->findChild<QLabel*>("videoDoubts")->text().contains("No notes") && int(Audio::Store::video().all().size()) == records);
    }
    page->leaveSetup();
    CHECK(page->view() == View::Start);
    // The history has what was read; opened from there, it's all back, video beside it.
    CHECK(Audio::Store::video().find(id) && page->openRecord(id, &err) && page->view() == View::Review && int(page->transcription().notes.size()) == had);
    page->closeReview();
    page->setEngine(Engine::Advanced);
}
