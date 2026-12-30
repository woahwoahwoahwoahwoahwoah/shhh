#include "core/Backups.h"
#include "core/NoteEdit.h"
#include "core/audio/AudioMidi.h"
#include "ui/transcribe/ScoreImportView.h"
#include "core/humanize/Studio.h"
#include "ui/components/ConfigPick.h"
#include "ui/components/StartStopButton.h"
#include "ui/pages/HumanizationPage.h"
#include "ui/pages/HumanizationSettings.h"
#include "ui/viewer/HumanizePicture.h"

namespace {
QByteArray humanizeData(const char* name) {
    QFile f(QStringLiteral(SHHH_SOURCE_DIR "/tests/data/humanize/") + QLatin1String(name));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

Midi::Conversion etude(const char* name = "etude.mid", int keys = 88) {
    Midi::File f;
    QString err;
    if (!Midi::parse(humanizeData(name), &f, &err)) return {};
    Midi::Options o;
    o.keys = keys;
    return Midi::convert(f, o, QLatin1String(name));
}

QVector<qint64> tidied(QVector<qint64> pedal) {
    for (qsizetype i = 0; i + 1 < pedal.size();) {
        if (pedal[i + 1] - pedal[i] < 500) pedal.remove(i, 2);
        else ++i;
    }
    return pedal;
}

Humanize::Score scoreOf(const Midi::Conversion& c) {
    Humanize::Score s;
    Humanize::Score::read(c.text, c.timing, 100, &s);
    return s;
}

Humanize::Score scoreOf(const QString& text, const QJsonObject& timing) {
    Humanize::Score s;
    Humanize::Score::read(text, timing, 100, &s);
    return s;
}

QVector<qint64> onTheirClock(const QVector<qint64>& theirs, const Humanize::Score& want, const Humanize::Score& mine) {
    QVector<qint64> all;
    for (const qint64 at : tidied(theirs)) {
        qint64 best = std::numeric_limits<qint64>::max(), by = 0;
        for (qsizetype i = 0; i < want.notes.size() && want.notes.size() == mine.notes.size(); ++i)
            for (const auto& [w, m] : {std::pair{want.notes[i].start, mine.notes[i].start}, std::pair{want.notes[i].end(), mine.notes[i].end()}})
                if (w <= at + 600 && at - w < best) { best = at - w; by = m - w; }
        all << at + by;
    }
    return all;
}

QVector<Humanize::Note> inTime(QVector<Humanize::Note> notes) {
    std::sort(notes.begin(), notes.end(), [](const auto& a, const auto& b) { return a.start / 3000 != b.start / 3000 ? a.start < b.start : a.pitch < b.pitch; });
    return notes;
}

Humanize::Settings only(bool pedal, bool velocity, bool random) {
    Humanize::Settings s;
    s.pedal.on = pedal;
    s.velocity.on = velocity;
    s.random.on = random;
    return s;
}

template <class Get> bool same(const Humanize::Score& a, const Humanize::Score& b, Get get) {
    if (a.notes.size() != b.notes.size()) return false;
    for (qsizetype i = 0; i < a.notes.size(); ++i) if (get(a.notes[i]) != get(b.notes[i])) return false;
    return true;
}
const auto startOf = [](const Humanize::Note& n) { return n.start; };
const auto lengthOf = [](const Humanize::Note& n) { return n.length; };
const auto loudOf = [](const Humanize::Note& n) { return n.velocity; };

QByteArray pedalTrack() {
    QByteArray t("\x00\xFF\x51\x03\x07\xA1\x20", 7);
    const auto at = [&](int delta, std::initializer_list<int> bytes) {
        t += vlq(quint32(delta));
        for (const int b : bytes) t += char(b);
    };
    at(0, {0xB0, 64, 127});
    at(0, {0x90, 60, 70});
    at(240, {0x80, 60, 0});
    at(0, {0x90, 64, 90});
    at(120, {0xB0, 64, 0});
    at(60, {0xB0, 64, 100});
    at(60, {0x80, 64, 0});
    at(0, {0x90, 67, 50});
    at(480, {0x80, 67, 0});
    at(240, {0xB0, 64, 20});
    at(0, {0x90, 72, 110});
    at(480, {0x80, 72, 0});
    t += QByteArray("\x00\xFF\x2F\x00", 4);
    return t;
}

bool pedalUp(const QVector<quint32>& ms) {
    int value = 0;
    for (const quint32 m : ms) if ((m & 0xF0) == 0xB0 && noteOf(m) == 64) value = velocityOf(m);
    return value == 0;
}
QStringList story(const QVector<quint32>& ms) {
    QStringList all;
    for (const quint32 m : ms) {
        if ((m & 0xF0) == 0xB0 && noteOf(m) == 64) all << (velocityOf(m) >= 64 ? QStringLiteral("down") : QStringLiteral("up"));
        else if (isOn(m)) all << QStringLiteral("%1/%2").arg(noteOf(m)).arg(velocityOf(m));
    }
    return all;
}

struct QuietKeyboard {
    std::function<bool(quint32, quint32, bool, bool)> consume;
    std::function<void(quint32, bool, bool)> act;
    QuietKeyboard() {
        auto& keys = KeyListener::instance();
        PlaybackThread::instance().run([&] { std::swap(consume, keys.consume); std::swap(act, keys.act); });
        keys.blockSignals(true);
    }
    ~QuietKeyboard() {
        auto& keys = KeyListener::instance();
        PlaybackThread::instance().run([&] { std::swap(consume, keys.consume); std::swap(act, keys.act); });
        keys.blockSignals(false);
    }
};

bool runHumanization(QString* why = nullptr) {
    auto& studio = Humanize::Studio::instance();
    QString err;
    if (!studio.start(&err)) {
        if (why) *why = err;
        return false;
    }
    return waitUntil([&] { return !studio.running(); }, 60000);
}
}

static void testHumanizeOriginals() {
    section("Humanization: the AI pianist and the random timing do exactly what the two original projects do");
    const Midi::Conversion c = etude();
    const Humanize::Score score = scoreOf(c);
    CHECK(c.notes == score.notes.size() && score.notes.size() >= 105 && score.timed && score.pedal.isEmpty() && c.runs == 0);
    QString why;
    CHECK(Humanize::PianistModel::available(&why));
    Humanize::Pianist pianist;
    for (const int number : Humanize::PianistModel::kNumbers) {
        const Midi::Conversion theirs = etude(QByteArray("etude-" + QByteArray::number(number) + ".mid").constData());
        const Humanize::Score want = scoreOf(theirs);
        Humanize::Settings s = only(true, true, false);
        s.pianist = number;
        s.pedal.shortestMs = 0;
        for (const bool older : {false, true}) {
            if (older && number == 7) continue;
            Humanize::PianistModel::olderCpu = older;
            QElapsedTimer t;
            t.start();
            double last = 0;
            bool rising = true;
            const Humanize::Result r = Humanize::humanize(pianist, score, s, nullptr, [&](Humanize::Stage stage, double part) {
                if (stage != Humanize::Stage::Analyzing) return;
                rising &= part >= last;
                last = part;
            });
            const qint64 ms = t.elapsed();
            Humanize::PianistModel::olderCpu = false;
            CHECK(r.ok && r.error.isEmpty() && rising && last > 0.9 && last <= 1.0);
            const Humanize::Score got = scoreOf(c.text, r.timing);
            const QVector<Humanize::Note>&a = got.notes, &b = want.notes;
            int apart = 0, most = 0;
            for (qsizetype i = 0; i < a.size() && a.size() == b.size(); ++i) {
                apart += a[i].pitch != b[i].pitch || a[i].event != b[i].event;
                most = std::max(most, std::abs(a[i].velocity - b[i].velocity));
            }
            const QVector<qint64> mine = tidied(got.pedal), theirPedal = onTheirClock(want.pedal, want, got);
            qint64 furthest = 0;
            for (qsizetype i = 0; i < mine.size() && mine.size() == theirPedal.size(); ++i) furthest = std::max(furthest, std::abs(mine[i] - theirPedal[i]));
            std::printf("  model %d%s: %lld ms, %lld notes, velocity apart by %d at most, pedal changes %lld and %lld, apart by %.1f ms at most\n", number, older ? " on an older processor" : "",
                        (long long)ms, (long long)a.size(), most, (long long)mine.size(), (long long)theirPedal.size(), double(furthest) / 1000.0);
            CHECK(a.size() == b.size() && apart == 0 && most == 0);
            CHECK(!mine.isEmpty() && mine.size() == theirPedal.size() && furthest <= 4000);
            CHECK(same(got, score, startOf) && same(got, score, lengthOf));
        }
    }

    const QJsonObject data = QJsonDocument::fromJson(humanizeData("random.json")).object();
    const QJsonArray input = data.value("input").toArray(), cases = data.value("cases").toArray();
    CHECK(input.size() == 105 && cases.size() == 5);
    int number = 0;
    for (const QJsonValue& v : cases) {
        const QJsonObject k = v.toObject(), options = k.value("options").toObject();
        const QJsonArray drift = k.value("drift").toArray(), start = k.value("start").toArray(), duration = k.value("duration").toArray(), want = k.value("notes").toArray();
        Humanize::RandomSettings s;
        s.drift = {drift[0].toInt() > 0, drift[0].toInt() / 1000, drift[2].toInt() / 1000, drift[1].toInt()};
        s.starts = {true, start[0].toInt() / 1000, start[2].toInt() / 1000, start[1].toInt()};
        s.durations = {true, duration[0].toInt() / 1000, duration[2].toInt() / 1000, int(std::lround(duration[3].toDouble() * 100)), duration[1].toInt()};
        s.power = int(std::lround(options.value("power").toDouble() * 10));
        s.gapMs = options.value("gap").toInt() < 0 ? -1 : options.value("gap").toInt() / 1000;
        s.legato = options.value("legato").toBool();
        s.samePitch = options.value("polyphonic").toBool();
        QVector<Humanize::Note> notes;
        for (int i = 0; i < input.size(); ++i) {
            Humanize::Note n;
            n.event = i;
            n.start = qint64(input[i][0].toDouble());
            n.length = qint64(input[i][1].toDouble());
            n.pitch = input[i][2].toInt();
            n.velocity = 1 + i;
            notes << n;
        }
        Humanize::randomize(&notes, s, qint64(data.value("length").toDouble()));
        std::sort(notes.begin(), notes.end(), [](const auto& a, const auto& b) { return a.event < b.event; });
        qint64 furthest = 0;
        bool loud = true;
        for (int i = 0; i < notes.size(); ++i) {
            furthest = std::max({furthest, std::abs(notes[i].start - qint64(want[i][0].toDouble())), std::abs(notes[i].length - qint64(want[i][1].toDouble()))});
            loud &= notes[i].velocity == 1 + i;
        }
        std::printf("  random case %d: apart by %lld microseconds at most\n", ++number, (long long)furthest);
        CHECK(furthest <= 1 && loud);
    }
}

static void testHumanizePipeline() {
    section("Humanization: every combination changes only its own part, the original stays, chords, runs and the text stay");
    const Midi::Conversion c = etude();
    const Humanize::Score score = scoreOf(c);
    Humanize::Pianist pianist;
    for (int mask = 0; mask < 8; ++mask) {
        const bool pedal = mask & 1, velocity = mask & 2, random = mask & 4;
        const Humanize::Settings s = only(pedal, velocity, random);
        CHECK(s.any() == (mask != 0));
        QVector<Humanize::Stage> seen;
        const Humanize::Result r = Humanize::humanize(pianist, score, s, nullptr, [&](Humanize::Stage stage, double) { if (seen.isEmpty() || seen.last() != stage) seen << stage; });
        if (mask == 0) {
            CHECK(!r.ok && !r.error.isEmpty() && r.timing.isEmpty());
            continue;
        }
        CHECK(r.ok && r.error.isEmpty());
        QVector<Humanize::Stage> planned = Humanize::stagesFor(s);
        planned.removeFirst();
        CHECK(seen == planned);
        const Humanize::Score got = scoreOf(c.text, r.timing);
        CHECK(got.timed && got.notes.size() == score.notes.size());
        CHECK(same(got, score, startOf) == !random && same(got, score, lengthOf) == !random);
        CHECK(same(got, score, loudOf) == !velocity);
        CHECK(got.pedal.isEmpty() == !pedal && got.pedal.size() % 2 == 0);
        CHECK(same(got, score, [](const Humanize::Note& n) { return n.pitch * 100000 + n.event; }));
        const Humanize::Origin o = Humanize::Origin::of(r.timing, c.text);
        QStringList parts;
        if (pedal) parts << "pedal";
        if (velocity) parts << "velocity";
        if (random) parts << "drift" << "starts" << "durations";
        CHECK(o.humanized && o.parts == parts && o.settings == s && o.before == c.timing);
        const Humanize::Changes ch = Humanize::Changes::between(score, got);
        CHECK(ch.any() && (ch.moved > 0) == random && (ch.louder + ch.softer > 0) == velocity && (ch.presses > 0) == pedal && ch.largestMoveMs <= 29.0);
        qint64 last = 0;
        for (int e = 0; e < got.steps.size(); ++e) {
            qint64 first = std::numeric_limits<qint64>::max();
            for (const auto& n : got.notes) if (n.event == e) first = std::min(first, n.start);
            CHECK(first >= last);
            last = first;
        }
    }

    Humanize::Settings part = only(false, false, true);
    part.random.drift.on = part.random.starts.on = false;
    Humanize::Score got = scoreOf(c.text, Humanize::humanize(pianist, score, part).timing);
    CHECK(same(got, score, startOf) && !same(got, score, lengthOf));
    part.random.durations.on = false;
    part.random.starts.on = true;
    got = scoreOf(c.text, Humanize::humanize(pianist, score, part).timing);
    CHECK(!same(got, score, startOf) && Humanize::Changes::between(score, got).largestMoveMs <= 8.01);
    part.random.starts.on = false;
    CHECK(!part.any() && !Humanize::humanize(pianist, score, part).ok);
    part.random.drift.on = true;
    got = scoreOf(c.text, Humanize::humanize(pianist, score, part).timing);
    double jump = 0;
    const QVector<Humanize::Note> ordered = inTime(score.notes);
    for (qsizetype i = 0; i < got.notes.size(); ++i)
        for (qsizetype k = i + 1; k < got.notes.size() && k < i + 6; ++k)
            if (score.notes[i].start == score.notes[k].start) jump = std::max(jump, std::abs(double(got.notes[i].start - got.notes[k].start)));
    CHECK(!same(got, score, startOf) && jump < 1);

    Humanize::Settings v = only(false, true, false);
    v.velocity.strength = 0;
    CHECK(same(scoreOf(c.text, Humanize::humanize(pianist, score, v).timing), score, loudOf));
    v.velocity.strength = 100;
    const Humanize::Score plain = scoreOf(c.text, Humanize::humanize(pianist, score, v).timing);
    v.velocity.loudness = 20;
    got = scoreOf(c.text, Humanize::humanize(pianist, score, v).timing);
    bool up = true;
    for (qsizetype i = 0; i < got.notes.size(); ++i) up &= got.notes[i].velocity == std::min(127, plain.notes[i].velocity + 20);
    CHECK(up);
    v.velocity.loudness = 0;
    v.velocity.contrast = 0;
    got = scoreOf(c.text, Humanize::humanize(pianist, score, v).timing);
    CHECK(same(got, got, loudOf) && Humanize::Changes::between(score, got).softest == Humanize::Changes::between(score, got).loudest);
    v.velocity.contrast = 200;
    const auto wide = Humanize::Changes::between(score, scoreOf(c.text, Humanize::humanize(pianist, score, v).timing)), usual = Humanize::Changes::between(score, plain);
    CHECK(wide.loudest - wide.softest > usual.loudest - usual.softest);
    v.velocity.contrast = 100;
    v.velocity.evenChords = true;
    got = scoreOf(c.text, Humanize::humanize(pianist, score, v).timing);
    bool even = true;
    for (qsizetype i = 1; i < got.notes.size(); ++i)
        if (got.notes[i].event == got.notes[i - 1].event && got.notes[i].step == got.notes[i - 1].step) even &= got.notes[i].velocity == got.notes[i - 1].velocity;
    CHECK(even && !same(got, plain, loudOf));
    v.velocity.evenChords = false;
    v.velocity.softest = 45;
    v.velocity.loudest = 50;
    const auto held = Humanize::Changes::between(score, scoreOf(c.text, Humanize::humanize(pianist, score, v).timing));
    CHECK(held.softest >= 45 && held.loudest <= 50);
    v = only(false, true, false);
    v.velocity.smoothing = 100;
    const auto rough = [](const Humanize::Score& s) {
        double sum = 0;
        const auto notes = inTime(s.notes);
        for (qsizetype i = 1; i < notes.size(); ++i) sum += std::abs(notes[i].velocity - notes[i - 1].velocity);
        return sum;
    };
    CHECK(rough(scoreOf(c.text, Humanize::humanize(pianist, score, v).timing)) < rough(plain) * 0.7);

    const auto downMs = [](const QVector<qint64>& p) { qint64 sum = 0; for (qsizetype i = 0; i + 1 < p.size(); i += 2) sum += p[i + 1] - p[i]; return sum / 1000; };
    Humanize::Settings p = only(true, false, false);
    QVector<qint64> amounts;
    for (const int amount : {10, 50, 100, 150, 200}) {
        p.pedal.amount = amount;
        amounts << downMs(scoreOf(c.text, Humanize::humanize(pianist, score, p).timing).pedal);
    }
    std::printf("  pedal down for %lld, %lld, %lld, %lld and %lld ms at 10, 50, 100, 150 and 200%%\n", (long long)amounts[0], (long long)amounts[1], (long long)amounts[2], (long long)amounts[3], (long long)amounts[4]);
    CHECK(std::is_sorted(amounts.cbegin(), amounts.cend()) && amounts[0] < amounts[2] && amounts[2] < amounts[4]);
    p.pedal.amount = 100;
    const QVector<qint64> usualPedal = scoreOf(c.text, Humanize::humanize(pianist, score, p).timing).pedal;
    p.pedal.timingMs = 40;
    const QVector<qint64> later = scoreOf(c.text, Humanize::humanize(pianist, score, p).timing).pedal;
    CHECK(later.size() == usualPedal.size() && std::equal(later.cbegin(), later.cend() - 1, usualPedal.cbegin(), [](qint64 a, qint64 b) { return a == b + 40000; }));
    p.pedal.timingMs = 0;
    p.pedal.shortestMs = 400;
    const QVector<qint64> calm = scoreOf(c.text, Humanize::humanize(pianist, score, p).timing).pedal;
    bool longEnough = true;
    for (qsizetype i = 1; i < calm.size(); ++i) longEnough &= calm[i] - calm[i - 1] >= 400000;
    CHECK(longEnough && calm.size() <= usualPedal.size());
    p.pedal.shortestMs = 60;
    p.pedal.steadiness = 100;
    CHECK(scoreOf(c.text, Humanize::humanize(pianist, score, p).timing).pedal.size() <= usualPedal.size());

    const Humanize::Settings all;
    const Humanize::Result first = Humanize::humanize(pianist, score, all), again = Humanize::humanize(pianist, score, all);
    CHECK(first.ok && again.ok && Humanize::plainTiming(first.timing) == Humanize::plainTiming(again.timing));
    Humanize::Settings other = all;
    other.random.starts.seed = 5;
    CHECK(Humanize::plainTiming(Humanize::humanize(pianist, score, other).timing) != Humanize::plainTiming(first.timing));

    std::atomic_bool stop{true};
    const Humanize::Result stopped = Humanize::humanize(pianist, score, all, &stop);
    CHECK(!stopped.ok && stopped.cancelled && stopped.timing.isEmpty());

    const QString text = "t y [tuo] {asd} - 8 [0wt]\n{fgh} | T";
    const Humanize::Score written = scoreOf(text, {});
    CHECK(!written.timed && written.notes.size() == 16 && written.pedal.isEmpty());
    const Humanize::Result w = Humanize::humanize(pianist, written, all);
    CHECK(w.ok);
    const Humanize::Score back = scoreOf(text, w.timing);
    CHECK(back.timed && back.notes.size() == 16 && back.steps == written.steps && !same(back, written, loudOf));
    CHECK(Humanize::Origin::of(w.timing, text).humanized && Humanize::Origin::of(w.timing, text).before.isEmpty());
    CHECK(!Humanize::Origin::of(w.timing, text + " t").humanized);
    Humanize::Score nothing;
    QString err;
    CHECK(!Humanize::Score::read("| - ", {}, 100, &nothing, &err) && nothing.empty() && !err.isEmpty());
}

static void testHumanizePedal() {
    section("Pedal: read from MIDI files, kept by export, played on keys and on a MIDI output, never left down");
    Midi::File f;
    QString err;
    CHECK(Midi::parse(midiFile({pedalTrack()}), &f, &err) && f.pedals.size() == 4);
    const Midi::Conversion c = Midi::convert(f, {}, "pedal.mid");
    CHECK(c.events == 4 && c.pedals == 2 && Timing::pedalOf(c.timing) == (QVector<qint64>{0, 375000, 437500, 1250000}));
    const Humanize::Score s = scoreOf(c);
    CHECK(s.pedal == Timing::pedalOf(c.timing));

    const auto track = [](std::initializer_list<int> bytes) {
        QByteArray t;
        for (const int b : bytes) t += char(b);
        return t + QByteArray("\x00\xFF\x2F\x00", 4);
    };
    const auto pedalOf = [&](const QList<QByteArray>& tracks, const QSet<int>& chosen = {}) {
        Midi::File m;
        CHECK(Midi::parse(midiFile(tracks), &m, &err));
        Midi::Options o;
        o.tracks = chosen;
        return Timing::pedalOf(Midi::convert(m, o, "x.mid").timing).size();
    };
    const QByteArray notes = track({0, 0x90, 60, 80, 0x83, 0x60, 0x80, 60, 0}), other = track({0, 0x91, 50, 80, 0x83, 0x60, 0x81, 50, 0, 0, 0xB1, 64, 127, 60, 0xB1, 64, 0});
    CHECK(pedalOf({notes, track({0, 0xB1, 64, 127, 60, 0xB1, 64, 0})}) == 2);
    CHECK(pedalOf({notes, other}) == 2 && pedalOf({notes, other}, {0}) == 0 && pedalOf({notes, other}, {1}) == 2);
    CHECK(pedalOf({notes}) == 0 && pedalOf({track({0, 0xB0, 64, 127, 0, 0x90, 60, 80, 60, 0xB0, 64, 63, 60, 0x80, 60, 0})}) == 2);

    Audio::Transcription heard;
    for (int i = 0; i < 4; ++i) {
        Audio::Note n;
        n.id = i + 1;
        n.midi = 60 + 2 * i;
        n.start = 0.5 * i;
        n.end = n.start + 0.4;
        heard.notes << n;
    }
    heard.pedals << Audio::Pedal{64, 0.1, 0.9} << Audio::Pedal{67, 0.2, 0.8} << Audio::Pedal{64, 1.0, 1.7};
    const Midi::Conversion fromSound = Audio::written(heard, {}, {});
    const QVector<qint64> soundPedal = Timing::pedalOf(fromSound.timing);
    CHECK(fromSound.events == 4 && fromSound.pedals == 2 && soundPedal.size() == 4 && std::abs(soundPedal[1] - soundPedal[0] - 800000) < 3000 && std::abs(soundPedal[2] - soundPedal[1] - 100000) < 3000);

    QTemporaryDir folder;
    QFile xml(folder.filePath("one hand.musicxml"));
    CHECK(xml.open(QIODevice::WriteOnly));
    const auto pedalMark = [](const char* type) { return QByteArray("<direction><direction-type><pedal type=\"") + type + "\"/></direction-type></direction>"; };
    const auto quarter = [](char step, int octave) { return QByteArray("<note><pitch><step>") + step + "</step><octave>" + QByteArray::number(octave) + "</octave></pitch><duration>1</duration><type>quarter</type></note>"; };
    xml.write("<?xml version=\"1.0\" encoding=\"UTF-8\"?><score-partwise version=\"4.0\"><part-list><score-part id=\"P1\"><part-name>Piano</part-name></score-part></part-list><part id=\"P1\">"
              "<measure number=\"1\"><attributes><divisions>1</divisions><time><beats>4</beats><beat-type>4</beat-type></time><clef><sign>G</sign><line>2</line></clef></attributes>"
              "<direction><direction-type><words/></direction-type><sound tempo=\"120\"/></direction>" + pedalMark("start") + quarter('C', 4) + quarter('E', 4) + pedalMark("change") + quarter('G', 4) + pedalMark("stop") + quarter('C', 5)
              + "</measure></part></score-partwise>");
    xml.close();
    ScoreImportView view;
    view.open({xml.fileName(), {}, "One hand", {}, {}, {}});
    CHECK(waitUntil([&] { return !view.busy(); }, 20000));
    const QString oneHand = view.save("One hand");
    CHECK(!oneHand.isEmpty() && Timing::pedalOf(SheetStore::instance().find(oneHand)->timing) == (QVector<qint64>{0, 1000000, 1000000, 1500000}));
    SheetStore::instance().remove(oneHand);

    auto& store = SheetStore::instance();
    const QString id = store.create("Pedal sheet", c.text, &err);
    CHECK(store.setTiming(id, c.timing) && Timing::pedalOf(store.find(id)->timing) == s.pedal);
    Timing::Input in;
    const Notation::Sheet sheet = Notation::parse(c.text);
    in.text = c.text;
    in.sheet = &sheet;
    in.source = Timing::sourceFor(c.timing, c.text, int(sheet.events.size()));
    for (int i = 0; i < sheet.events.size(); ++i) in.sourceIndex << i;
    in.original = true;
    in.holdMs = 30;
    const Timing::Plan plan = Timing::resolve(in);
    CHECK(plan.pedals == 2 && plan.notes.first().pedal.size() == 1 && plan.notes.first().pedal[0].down && plan.notes.first().pedal[0].atMs == 0);
    Velocity::Settings own;
    own.constant = 90;
    Midi::File g;
    CHECK(Midi::parse(Midi::write(sheet, plan, "again", 30, Velocity::resolve(own, sheet, {}, in.source, in.sourceIndex, 1)), &g, &err));
    const Midi::Conversion again = Midi::convert(g, {}, "again.mid");
    const QVector<qint64> kept = Timing::pedalOf(again.timing);
    CHECK(again.text == c.text && again.pedals == 2 && kept.size() == 4);
    for (qsizetype i = 0; i < kept.size() && kept.size() == 4; ++i) CHECK(std::abs(kept[i] - s.pedal[i]) <= 2500);
    CHECK(same(scoreOf(again), s, loudOf));

    auto& ap = Autoplayer::instance();
    auto& prefs = Preferences::instance();
    auto& sender = KeySender::instance();
    auto& md = MidiDevices::instance();
    auto* fake = new FakeMidi;
    md.setBackend(std::unique_ptr<MidiDevices::Backend>(fake));
    const bool simulated = sender.simulate, original = prefs.originalTiming();
    sender.simulate = true;
    ap.allowSelfTarget = true;
    ap.stop();
    prefs.setTargetMode(Preferences::TargetMode::SystemWide);
    prefs.setVelocity(QJsonObject{});
    prefs.setOriginalTiming(true);
    prefs.setSpeedPercent(100);
    prefs.setSustainMode(Preferences::SustainMode::Pedal);
    prefs.setSustainCutoffMs(4000);
    prefs.setSimulateSustain(true);
    ap.setMode(Autoplayer::Mode::Automatic);
    const auto playThrough = [&] {
        fake->clear();
        sender.flush();
        sender.pedalLog.clear();
        CHECK(ap.start(&err));
        const bool ended = waitUntil([&] { return ap.state() == Autoplayer::State::Finished; }, 8000);
        CHECK(ended);
        if (!ended) std::printf("  FAILINFO state %d, note %d of %d, countdown %d, waiting for a key %d, %s\n", int(ap.state()), ap.position(), ap.total(), ap.countdown(), ap.armed(), qPrintable(story(fake->messages()).join(' ')));
        CHECK(waitUntil([&] { return sender.keysDown() == 0 && !sender.pedalHeld.load() && allEnded(fake->messages()); }, 6000));
        sender.flush();
    };
    md.disconnectOutput();
    CHECK(ap.loadSheet(id, &err));
    playThrough();
    CHECK(sender.pedalLog == (QStringList{"down", "up", "down", "up"}) && !sender.pedalHeld.load() && sender.keysDown() == 0);
    md.connectOutput("Test Synth");
    CHECK(md.outputConnected());
    playThrough();
    CHECK(story(fake->messages()) == (QStringList{"down", "60/70", "64/90", "up", "down", "67/50", "up", "72/110"}));
    CHECK(allEnded(fake->messages()) && pedalUp(fake->messages()));

    prefs.setSpeedPercent(200);
    playThrough();
    CHECK(story(fake->messages()) == (QStringList{"down", "60/70", "64/90", "up", "down", "67/50", "up", "72/110"}) && pedalUp(fake->messages()));
    prefs.setSpeedPercent(100);

    ap.stop();
    ap.seek(2);
    fake->clear();
    CHECK(ap.start(&err));
    CHECK(waitUntil([&] { return ap.state() == Autoplayer::State::Finished; }, 8000));
    CHECK(waitUntil([&] { return allEnded(fake->messages()) && pedalUp(fake->messages()); }, 6000));
    CHECK(story(fake->messages()) == (QStringList{"down", "67/50", "up", "72/110"}));
    ap.setLoop(0, 2);
    fake->clear();
    CHECK(ap.start(&err));
    CHECK(waitUntil([&] { return story(fake->messages()).size() >= 14; }, 9000));
    ap.stop();
    ap.clearLoop();
    CHECK(story(fake->messages()).mid(0, 14) == (QStringList{"down", "60/70", "64/90", "up", "down", "67/50", "up", "down", "60/70", "64/90", "up", "down", "67/50", "up"}));
    CHECK(waitUntil([&] { return allEnded(fake->messages()) && pedalUp(fake->messages()); }, 1000));

    fake->clear();
    CHECK(ap.start(&err));
    CHECK(waitUntil([&] { return ap.position() >= 3; }, 4000));
    ap.pause();
    CHECK(waitUntil([&] { return pedalUp(fake->messages()) && allEnded(fake->messages()); }, 1000));
    err.clear();
    const bool resumed = ap.resume(&err);
    CHECK(resumed);
    if (!resumed) std::printf("  FAILINFO state %d, note %d of %d, said '%s', %s\n", int(ap.state()), ap.position(), ap.total(), qPrintable(err), qPrintable(story(fake->messages()).join(' ')));
    wait(50);
    ap.stop();
    CHECK(waitUntil([&] { return pedalUp(fake->messages()) && allEnded(fake->messages()); }, 1000));

    ap.setMode(Autoplayer::Mode::Manual);
    fake->clear();
    CHECK(ap.start(&err));
    for (int i = 0; i < 4; ++i) { ap.advance(); wait(180); }
    wait(200);
    ap.stop();
    wait(100);
    const QStringList manual = story(fake->messages());
    CHECK(manual.value(0) == "down" && manual.value(1) == "60/70" && manual.indexOf("up") > manual.indexOf("64/90") && manual.indexOf("up") < manual.indexOf("67/50"));
    CHECK(pedalUp(fake->messages()) && allEnded(fake->messages()));

    ap.setMode(Autoplayer::Mode::Automatic);
    prefs.setSustainMode(Preferences::SustainMode::Always);
    playThrough();
    CHECK(!story(fake->messages()).contains("up") || pedalUp(fake->messages()));
    prefs.setSustainMode(Preferences::SustainMode::Pedal);
    prefs.setSimulateSustain(false);
    playThrough();
    CHECK(story(fake->messages()) == (QStringList{"60/70", "64/90", "67/50", "72/110"}));

    prefs.setSimulateSustain(true);
    const QString bare = store.create("No pedal of its own", "t y [tu] o p", &err);
    CHECK(ap.loadSheet(bare, &err) && ap.plan().pedals == 0);
    md.disconnectOutput();
    prefs.setOriginalTiming(true);
    playThrough();
    CHECK(sender.pedalLog.value(0) == "down" && sender.pedalLog.last() == "up");

    const NoteEdit::Result moved = NoteEdit::insert(c.text, 0, -1, "t");
    CHECK(moved.ok);
    const QJsonObject t = NoteEdit::remapTiming(c.timing, moved);
    const QVector<qint64> shifted = Timing::pedalOf(t);
    CHECK(shifted.size() == 4 && shifted[0] > 0 && shifted[1] - shifted[0] == 375000);
    CHECK(Timing::sourceFor(t, moved.text, int(Notation::parse(moved.text).events.size())).valid);
    prefs.setSimulateSustain(false);
    prefs.setOriginalTiming(original);
    sender.simulate = simulated;
    ap.stop();
    store.remove(id);
    store.remove(bare);
}

static void testHumanizeSettings() {
    section("Humanization settings: kept, safe with missing, old and wrong values, in every backup, no new velocity settings");
    using namespace Humanize;
    auto& store = SettingsStore::instance();
    store.set({});
    store.setLevel(SettingsStore::Level::Basic);
    const Settings d;
    CHECK(store.now() == d && d.pedal.on && d.velocity.on && d.random.on && d.pianist == 6 && d.beyondBasic() == 0 && d.any());
    Settings s;
    s.pedal = {false, 140, -35, 90, 25, Decide::WhenSure};
    s.velocity = {true, 60, 130, -12, 40, true, 20, 100};
    s.random = {true, {false, 33, 2500, 12}, {true, 9, -7, 44}, {true, 21, 5, 110, 99}, 25, -1, true, false};
    s.pianist = 7;
    CHECK(Settings::fromJson(s.toJson()) == s && s.beyondBasic() == 19 && s.beyondAdvanced() == 9);
    int told = 0;
    const auto c = QObject::connect(&store, &SettingsStore::changed, [&] { ++told; });
    store.set(s);
    store.set(s);
    CHECK(told == 1 && store.now() == s);
    store.setLevel(SettingsStore::Level::Expert);
    CHECK(told == 2 && store.now() == s && store.level() == SettingsStore::Level::Expert);
    store.setLevel(SettingsStore::Level::Basic);
    CHECK(store.now() == s);
    store.setLevel(SettingsStore::Level::Advanced);
    store.reload();
    CHECK(store.now() == s && store.level() == SettingsStore::Level::Advanced);
    QObject::disconnect(c);

    CHECK(Settings::fromJson({}) == d);
    const Settings odd = Settings::fromJson({{"pedal", QJsonObject{{"on", "yes"}, {"amount", 5000}, {"timingMs", -9999}, {"decide", 7}}},
                                             {"velocity", QJsonObject{{"strength", -5}, {"softest", 120}, {"loudest", 30}, {"unknown", 1}}},
                                             {"random", QJsonArray{1, 2}}, {"pianist", 12}});
    CHECK(odd.pedal.on && odd.pedal.amount == PedalSettings::kAmountMax && odd.pedal.timingMs == -PedalSettings::kTiming && odd.pedal.decide == Decide::ForPiece);
    CHECK(odd.velocity.strength == 0 && odd.velocity.softest == 30 && odd.velocity.loudest == 120 && odd.random == d.random && odd.pianist == 6);
    Paths::settings().setValue("humanization/settings", "not json {");
    Paths::settings().setValue("humanization/level", 77);
    store.reload();
    CHECK(store.now() == d && store.level() == SettingsStore::Level::Expert);
    Paths::settings().remove("humanization");
    store.reload();
    CHECK(store.now() == d && store.level() == SettingsStore::Level::Basic);

    store.set(s);
    QString err;
    const QString backup = Backups::instance().create("Test", &err);
    QFile f(backup);
    CHECK(f.open(QIODevice::ReadOnly));
    const QJsonObject saved = QJsonDocument::fromJson(f.readAll()).object().value("settings").toObject();
    CHECK(Settings::fromJson(QJsonDocument::fromJson(saved.value("humanization/settings").toString().toUtf8()).object()) == s);
    f.close();
    Backups::instance().remove(backup);
    for (const QString& key : s.toJson().value("random").toObject().keys()) CHECK(!key.contains("elocity"));
    CHECK(Settings::joined({}) == "" && Settings::joined({"pedal"}) == "pedal" && Settings::joined({"a", "b", "c"}) == "a, b and c");
    store.set({});

    auto& configs = ConfigStore::instance();
    CHECK(configs.all().isEmpty() && configs.loaded().isEmpty() && configs.loadedName() == "Default" && !configs.changed());
    store.set(s);
    CHECK(configs.changed());
    const QString soft = configs.save("  Soft   touch ");
    CHECK(configs.all().size() == 1 && configs.loaded() == soft && configs.loadedName() == "Soft touch" && !configs.changed() && configs.find(soft)->settings == s);
    store.change([](Settings& x) { x.pedal.amount = 77; });
    CHECK(configs.changed() && configs.find(soft)->settings == s);
    const QString second = configs.save("soft touch");
    CHECK(configs.loadedName() == "soft touch 2" && configs.find(second)->settings.pedal.amount == 77 && configs.uniqueName("Default") == "Default 2");
    CHECK(configs.load(soft) && store.now() == s && configs.loaded() == soft && !configs.changed());
    store.change([](Settings& x) { x.velocity.strength = 5; });
    CHECK(configs.update() && configs.find(soft)->settings.velocity.strength == 5 && !configs.changed() && configs.find(second)->settings.velocity.strength == s.velocity.strength);
    CHECK(!configs.rename(second, "SOFT touch", &err) && err.contains("already") && !configs.rename(second, " ", &err) && !configs.rename(second, "default", &err) && configs.rename(second, "Evening", &err));
    const Settings mine = store.now();
    configs.reload();
    CHECK(configs.all().size() == 2 && configs.loaded() == soft && configs.find(second)->name == "Evening" && configs.find(soft)->settings == mine);
    CHECK(configs.load({}) && store.now() == d && configs.loadedName() == "Default" && !configs.load("nothing like it") && configs.loaded().isEmpty() && !configs.update());
    configs.load(soft);
    QTemporaryDir files;
    const QString path = files.filePath("soft.json");
    CHECK(configs.writeTo(path, &err));
    CHECK(configs.remove(soft) && !configs.remove(soft) && configs.loaded().isEmpty() && store.now() == mine && configs.changed());
    store.set({});
    const QString back = configs.readFrom(path, &err);
    CHECK(!back.isEmpty() && configs.loaded() == back && configs.loadedName() == "Soft touch" && store.now() == mine);
    const auto wrong = [&](const QByteArray& text) {
        QFile bad(files.filePath("bad.json"));
        CHECK(bad.open(QIODevice::WriteOnly) && bad.write(text) == text.size());
        bad.close();
        err.clear();
        CHECK(configs.readFrom(bad.fileName(), &err).isEmpty());
        return err;
    };
    CHECK(wrong("no json at all").contains("isn't a shhh humanization config") && wrong("{\"format\":\"shhh-humanizer\",\"version\":3}").contains("Note Configuration"));
    CHECK(wrong("{\"format\":\"shhh-humanization\",\"version\":99,\"settings\":{}}").contains("newer shhh") && wrong("{\"format\":\"shhh-humanization\",\"version\":1}").contains("isn't"));
    CHECK(configs.readFrom(files.filePath("missing.json"), &err).isEmpty() && err.contains("couldn't be read") && configs.all().size() == 2);
    Paths::settings().setValue("humanization/configs", "[{\"id\":\"\"},{\"id\":\"a\",\"name\":\"\"},7,{\"id\":\"b\",\"name\":\"Kept\",\"settings\":{}}]");
    configs.reload();
    CHECK(configs.all().size() == 1 && configs.all().first().name == "Kept" && configs.all().first().settings == d && configs.loaded().isEmpty());
    configs.remove("b");
    store.set({});
}

static void testHumanizeStudio() {
    section("Humanizing a sheet: playing stops and waits, the sheet is replaced, plays the new way, and the original comes back exactly");
    using namespace Humanize;
    auto& studio = Studio::instance();
    auto& store = SheetStore::instance();
    auto& ap = Autoplayer::instance();
    auto& prefs = Preferences::instance();
    auto& sender = KeySender::instance();
    auto& md = MidiDevices::instance();
    auto* fake = new FakeMidi;
    md.setBackend(std::unique_ptr<MidiDevices::Backend>(fake));
    sender.simulate = true;
    ap.allowSelfTarget = true;
    prefs.setTargetMode(Preferences::TargetMode::SystemWide);
    prefs.setVelocity(QJsonObject{});
    prefs.setOriginalTiming(true);
    prefs.setSpeedPercent(100);
    prefs.setSimulateSustain(true);
    prefs.setSustainMode(Preferences::SustainMode::Pedal);
    SettingsStore::instance().set({});
    QString err;
    const Midi::Conversion c = etude("etude.mid", 61);
    const QString id = store.create("Etude", c.text, &err), other = store.create("Another sheet", "t y u", &err);
    CHECK(store.setTiming(id, c.timing));
    CHECK(ap.loadSheet(id, &err));
    ap.setMode(Autoplayer::Mode::Automatic);
    md.connectOutput("Test Synth");

    QVector<QPair<End, QString>> ends;
    const auto watch = QObject::connect(&studio, &Studio::finished, [&](End e, const QString& m) { ends.push_back({e, m}); });
    CHECK(studio.loaded() && !studio.humanized() && !studio.running() && studio.statusText() == "Not humanized yet" && studio.canStart());
    CHECK(ap.start(&err));
    CHECK(waitUntil([&] { return ap.position() >= 2; }, 3000) && ap.active());
    QStringList stages;
    const auto stageWatch = QObject::connect(&studio, &Studio::changed, [&] { if (studio.running() && stages.value(stages.size() - 1) != stageName(studio.stage())) stages << stageName(studio.stage()); });
    CHECK(studio.start(&err));
    CHECK(studio.running() && !ap.inSession() && !ap.heldFor().isEmpty());
    CHECK(waitUntil([&] { return allEnded(fake->messages()) && pedalUp(fake->messages()); }, 1000));
    err.clear();
    CHECK(!ap.start(&err) && err == ap.heldFor());
    err.clear();
    CHECK(!ap.loadSheet(other, &err) && !err.isEmpty() && ap.sheetId() == id);
    CHECK(!studio.start(&err) && !studio.canStart() && !studio.restore(&err));
    CHECK(!store.claimEdit(id, &ap) && store.editor(id) == &studio && !SheetDocument::live().editable(&err));
    ap.advance();
    CHECK(!ap.inSession());
    int turns = 0;
    CHECK(waitUntil([&] { ++turns; return !studio.running(); }, 60000));
    CHECK(turns > 3);
    CHECK(ends.size() == 1 && ends[0].first == End::Done && ends[0].second == "“Etude” is humanized" && studio.statusText() == "Humanized: pedal, velocity, drift, starts and durations");
    CHECK(stages.contains(stageName(Stage::Analyzing)));
    CHECK(ap.heldFor().isEmpty() && store.claimEdit(id, &ap) && SheetDocument::live().editable(&err));
    store.releaseEdit(id, &ap);
    CHECK(studio.humanized() && studio.upToDate() && store.find(id)->text == c.text && ap.text() == c.text && ap.sheetId() == id);
    const QJsonObject humanized = store.find(id)->timing;
    CHECK(humanized != c.timing && Origin::of(humanized, c.text).before == c.timing);
    CHECK(ap.plan().pedals > 0 && studio.changes().any() && studio.current().notes.size() == studio.original().notes.size());

    fake->clear();
    CHECK(ap.start(&err));
    CHECK(waitUntil([&] { return notesOn(fake->messages()).size() >= 24; }, 9000));
    ap.stop();
    wait(150);
    QVector<Note> notes = studio.current().notes;
    std::stable_sort(notes.begin(), notes.end(), [](const Note& a, const Note& b) { return a.start < b.start; });
    QMap<int, QVector<int>> heard, wanted;
    int count = 0;
    for (const quint32 m : fake->messages()) if (isOn(m) && count++ < 20) heard[noteOf(m)] << velocityOf(m);
    bool exact = true;
    for (auto it = heard.cbegin(); it != heard.cend(); ++it) {
        QVector<int> own;
        for (const Note& n : notes) if (n.pitch == it.key()) own << n.velocity;
        for (int i = 0; i < it.value().size(); ++i) exact &= own.value(i) == it.value()[i];
    }
    CHECK(exact && count >= 20);
    CHECK(story(fake->messages()).contains("down") && pedalUp(fake->messages()) && allEnded(fake->messages()));

    Velocity::Settings constant;
    constant.mode = Velocity::Mode::Constant;
    constant.constant = 41;
    prefs.setVelocity(constant.toJson());
    CHECK(Studio::velocitySilent() == Studio::Silent::VelocityElsewhere);
    fake->clear();
    CHECK(ap.start(&err));
    CHECK(waitUntil([&] { return notesOn(fake->messages()).size() >= 4; }, 4000));
    ap.stop();
    for (const quint32 m : fake->messages()) if (isOn(m)) CHECK(velocityOf(m) == 41);
    prefs.setVelocity(QJsonObject{});
    CHECK(Studio::velocitySilent() == Studio::Silent::No);

    CHECK(runHumanization() && ends.size() == 2 && ends[1].first == End::Done);
    CHECK(plainTiming(store.find(id)->timing) == plainTiming(humanized) && Origin::of(store.find(id)->timing, c.text).before == c.timing);
    SettingsStore::instance().change([](Settings& s) { s.pedal.on = false; s.random.on = false; });
    CHECK(!studio.upToDate());
    CHECK(runHumanization() && studio.parts() == QStringList{"velocity"} && ap.plan().pedals == 0);
    CHECK(same(studio.current(), studio.original(), startOf) && !same(studio.current(), studio.original(), loudOf));
    CHECK(Origin::of(store.find(id)->timing, c.text).before == c.timing);

    SettingsStore::instance().change([](Settings& s) { s = {}; s.pianist = 7; });
    const QJsonObject beforeStop = store.find(id)->timing;
    CHECK(studio.start(&err));
    wait(120);
    studio.cancel();
    CHECK(waitUntil([&] { return !studio.running(); }, 10000));
    CHECK(ends.last().first == End::Stopped && store.find(id)->timing == beforeStop && ap.heldFor().isEmpty() && !store.editor(id));

    SettingsStore::instance().set({});
    CHECK(studio.start(&err));
    QJsonObject changedMeanwhile = beforeStop;
    changedMeanwhile["note"] = "changed";
    CHECK(store.setTiming(id, changedMeanwhile));
    CHECK(waitUntil([&] { return !studio.running(); }, 60000));
    CHECK(ends.last().first == End::Failed && !ends.last().second.isEmpty() && store.find(id)->timing == changedMeanwhile && ap.heldFor().isEmpty());
    CHECK(store.setTiming(id, beforeStop));
    ap.reloadIfCurrent(id);

    SettingsStore::instance().change([](Settings& s) { s.pedal.on = s.velocity.on = s.random.on = false; });
    err.clear();
    CHECK(!studio.canStart(&err) && !err.isEmpty() && !studio.start() && !studio.running() && store.find(id)->timing == beforeStop);
    SettingsStore::instance().set({});

    CHECK(studio.restore(&err) && !studio.humanized() && store.find(id)->timing == c.timing && ap.plan().pedals == 0);
    CHECK(!studio.restore(&err) && !err.isEmpty());

    CHECK(store.claimEdit(id, &ap));
    CHECK(!studio.start(&err) && err.contains("editor") && ap.heldFor().isEmpty());
    store.releaseEdit(id, &ap);

    CHECK(runHumanization() && studio.humanized());
    QString renamed;
    CHECK(store.update(id, "Etude, renamed", c.text, &renamed));
    ap.reloadIfCurrent(id);
    CHECK(studio.humanized());
    const NoteEdit::Result edited = NoteEdit::insert(c.text, 0, -1, "t");
    CHECK(edited.ok);
    if (edited.ok) {
        const QJsonObject t = NoteEdit::remapTiming(store.find(id)->timing, edited);
        const Origin o = Origin::of(t, edited.text);
        CHECK(o.humanized && Timing::sourceFor(o.before, edited.text, int(Notation::parse(edited.text).events.size())).valid);
        const auto was = Timing::pedalOf(store.find(id)->timing), now = Timing::pedalOf(t);
        CHECK(now.size() == was.size() && now.value(0) > was.value(0) && scoreOf(edited.text, o.before).notes.size() == studio.original().notes.size() + 1);
    }

    CHECK(ap.loadSheet(other, &err) && !studio.humanized() && studio.loaded());
    CHECK(runHumanization() && studio.humanized() && !store.find(other)->timing.isEmpty());
    CHECK(studio.restore(&err) && store.find(other)->timing.isEmpty());

    const auto gapsOf = [&](const Humanize::Score& s) {
        QVector<qint64> gaps;
        for (qsizetype i = 1; i < s.notes.size(); ++i) gaps << (s.notes[i].start - s.notes[i - 1].start) / 1000;
        return gaps;
    };
    CHECK(gapsOf(studio.current()) == (QVector<qint64>{300, 300}));
    const AutoProfile mine = HumanizerStore::instance().automatic();
    AutoProfile quick = mine;
    quick.baseDelayMs = 120;
    HumanizerStore::instance().saveAuto(quick);
    prefs.setOriginalTiming(false);
    CHECK(gapsOf(studio.current()) == (QVector<qint64>{120, 120}) && ap.plan().notes[1].startMs == 120);
    CHECK(runHumanization() && studio.humanized() && gapsOf(studio.original()) == (QVector<qint64>{120, 120}));
    CHECK(std::abs(gapsOf(studio.current())[0] - 120) <= 57 && std::abs(ap.plan().notes[1].startMs - 120) <= 57);
    prefs.setOriginalTiming(true);
    CHECK(gapsOf(studio.original()) == (QVector<qint64>{120, 120}));
    CHECK(studio.restore(&err) && gapsOf(studio.current()) == (QVector<qint64>{300, 300}));
    HumanizerStore::instance().saveAuto(mine);

    ap.loadDraft("Draft", "t y [tu] {asd}", {});
    CHECK(ap.hasDraft() && studio.loaded() && !studio.humanized());
    CHECK(runHumanization() && studio.humanized() && ap.hasDraft() && !ap.draftTiming().isEmpty() && ap.text() == "t y [tu] {asd}");
    CHECK(studio.restore(&err) && ap.draftTiming().isEmpty());

    prefs.setSimulateSustain(false);
    CHECK(Studio::pedalSilent() == Studio::Silent::SustainOff);
    CHECK(ap.loadSheet(id, &err) && runHumanization() && ends.last().second.contains("Turn on Sustain") && !prefs.simulateSustain());
    prefs.setSimulateSustain(true);
    prefs.setSustainMode(Preferences::SustainMode::Always);
    CHECK(Studio::pedalSilent() == Studio::Silent::SustainAlways);
    prefs.setSustainMode(Preferences::SustainMode::Pedal);
    CHECK(Studio::pedalSilent() == Studio::Silent::No);
    prefs.setOriginalTiming(false);
    AutoProfile configured = HumanizerStore::instance().automatic();
    CHECK(Studio::timingSilent() == !configured.useSourceTiming);
    prefs.setOriginalTiming(true);
    CHECK(!Studio::timingSilent());
    md.disconnectOutput();
    CHECK(Studio::velocitySilent() == Studio::Silent::NoOutput);

    QString dense;
    for (int i = 0; i < 9000; ++i) dense += QString(QLatin1Char("tyuiop"[i % 6])) + QLatin1Char(i % 40 == 39 ? '\n' : ' ');
    const QString big = store.create("Nine thousand notes", dense, &err);
    CHECK(ap.loadSheet(big, &err));
    QElapsedTimer t;
    t.start();
    qint64 longest = 0, last = 0;
    CHECK(studio.start(&err));
    while (studio.running() && t.elapsed() < 90000) {
        QApplication::processEvents(QEventLoop::AllEvents, 5);
        longest = std::max(longest, t.elapsed() - last);
        last = t.elapsed();
    }
    std::printf("  9000 notes: %lld ms, the window waited %lld ms at most, %s\n", (long long)t.elapsed(), (long long)longest, qPrintable(ends.last().second));
    CHECK(studio.humanized() && ends.last().first == End::Done && studio.current().notes.size() == 9000);
    CHECK(studio.restore(&err));

    QObject::disconnect(watch);
    QObject::disconnect(stageWatch);
    prefs.setSimulateSustain(false);
    SettingsStore::instance().set({});
    ap.stop();
    for (const QString& s : {id, other, big}) store.remove(s);
}

static void testHumanizeEvery() {
    section("Humanize every sheet: done as soon as a sheet is loaded, Start waits for it, sheets set back and real playing stay as they are");
    using namespace Humanize;
    auto& studio = Studio::instance();
    auto& settings = SettingsStore::instance();
    auto& store = SheetStore::instance();
    auto& ap = Autoplayer::instance();
    auto& prefs = Preferences::instance();
    KeySender::instance().simulate = true;
    ap.allowSelfTarget = true;
    prefs.setTargetMode(Preferences::TargetMode::SystemWide);
    prefs.setOriginalTiming(true);
    prefs.setSpeedPercent(100);
    settings.set({});
    settings.setEverySheet(false);
    ap.setMode(Autoplayer::Mode::Automatic);
    const auto ready = [&] { return waitUntil([&] { return !studio.running(); }, 60000); };
    QString err;
    const Midi::Conversion c = etude("etude.mid", 61);
    const auto make = [&](const QString& name, const QString& text) { return store.create(name, text, &err); };
    const QString first = make("First", c.text), second = make("Second", "t y u [ti] o p"), third = make("Third", "p o i u y t"), fourth = make("Fourth", "t u o"), fifth = make("Fifth", "y i p"), person = make("Person", c.text);
    CHECK(store.setTiming(first, c.timing));

    Humanize::Score played = scoreOf(c.text, c.timing);
    CHECK(!performed(played) && !performed(scoreOf("t y u [ti] o p", {})));
    Settings loose;
    loose.pedal.on = loose.velocity.on = false;
    loose.random.on = loose.random.drift.on = loose.random.starts.on = true;
    loose.random.drift.amountMs = 60;
    loose.random.starts.amountMs = 40;
    settings.set(loose);
    CHECK(ap.loadSheet(first, &err) && runHumanization());
    const QJsonObject real = plainTiming(store.find(first)->timing);
    CHECK(performed(scoreOf(c.text, real)) && store.setTiming(person, real) && studio.restore(&err));
    settings.set({});

    int told = 0;
    const auto watch = QObject::connect(&studio, &Studio::finished, [&] { ++told; });
    CHECK(ap.loadSheet(second, &err) && ap.loadSheet(first, &err));
    wait(60);
    CHECK(!studio.running() && !studio.humanized() && studio.statusText() == "Not humanized yet");
    settings.setEverySheet(true);
    CHECK(Paths::settings().value("humanization/everySheet").toBool() && studio.running() && ap.startsAfterHold());
    CHECK(ready() && studio.humanized() && told == 0 && Origin::of(store.find(first)->timing, c.text).before == c.timing);
    const QJsonObject done = store.find(first)->timing;

    CHECK(ap.loadSheet(second, &err) && studio.running() && !ap.inSession());
    CHECK(ap.start(&err) && ap.waiting() && !ap.inSession());
    CHECK(waitUntil([&] { return ap.inSession(); }, 60000) && studio.humanized() && !ap.waiting() && ap.sheetId() == second);
    ap.stop();

    CHECK(studio.restore(&err) && !studio.humanized() && studio.setBack() && studio.statusText() == "Set back to the original");
    CHECK(ap.loadSheet(first, &err));
    wait(60);
    CHECK(!studio.running() && studio.humanized() && store.find(first)->timing == done && !studio.setBack());
    CHECK(ap.loadSheet(second, &err));
    wait(60);
    CHECK(!studio.running() && !studio.humanized() && studio.setBack());
    CHECK(runHumanization() && studio.humanized() && !studio.setBack() && told == 1);

    CHECK(ap.loadSheet(person, &err));
    wait(60);
    CHECK(!studio.running() && !studio.humanized() && studio.statusText() == "Played by a person, left as it is" && store.find(person)->timing == real);
    CHECK(runHumanization() && studio.humanized() && studio.restore(&err));

    CHECK(ap.loadSheet(third, &err) && studio.running());
    CHECK(ap.loadSheet(fourth, &err) && ap.sheetId() == fourth && ap.start(&err) && ap.waiting());
    CHECK(waitUntil([&] { return ap.inSession(); }, 60000) && studio.humanized() && ap.sheetId() == fourth);
    CHECK(store.find(third)->timing.isEmpty() && !store.editor(third) && !store.editor(fourth) && ap.heldFor().isEmpty());
    ap.stop();

    CHECK(ap.loadSheet(third, &err) && ap.start(&err) && ap.waiting());
    ap.stop();
    CHECK(!ap.waiting() && ready() && studio.humanized());
    wait(120);
    CHECK(!ap.inSession());

    ap.enqueue(fifth);
    CHECK(ap.playNextInQueue(&err) && ap.sheetId() == fifth && ap.waiting());
    CHECK(waitUntil([&] { return ap.inSession(); }, 60000) && studio.humanized());
    ap.stop();

    ap.loadDraft("Draft", "t y [tu] {asd}", {});
    CHECK(studio.running() && ready() && studio.humanized() && ap.hasDraft());
    CHECK(studio.restore(&err));
    wait(60);
    CHECK(!studio.running() && !studio.humanized());

    ap.loadDraft("Another draft", "u i o", {});
    CHECK(studio.running());
    studio.cancel();
    CHECK(ready());
    wait(60);
    CHECK(!studio.running() && !studio.humanized() && ap.heldFor().isEmpty());

    ap.loadDraft("Third draft", "u i o p", {});
    CHECK(studio.running());
    settings.setEverySheet(false);
    CHECK(ready() && !studio.humanized() && !settings.everySheet());

    settings.change([](Settings& s) { s.pedal.on = s.velocity.on = s.random.on = false; });
    settings.setEverySheet(true);
    wait(60);
    CHECK(!studio.running() && !studio.humanized());
    settings.set({});
    CHECK(studio.running() && ready() && studio.humanized());
    settings.setEverySheet(false);

    QObject::disconnect(watch);
    ap.stop();
    for (const QString& s : {first, second, third, fourth, fifth, person}) store.remove(s);
}

static void testHumanizePage() {
    section("Smart Humanization page: three levels, every setting does its work, the picture shows the real notes, the Session Box shows the same");
    using namespace Humanize;
    auto& studio = Studio::instance();
    auto& settings = SettingsStore::instance();
    auto& store = SheetStore::instance();
    auto& ap = Autoplayer::instance();
    auto& prefs = Preferences::instance();
    settings.set({});
    settings.setLevel(SettingsStore::Level::Basic);
    prefs.setSimulateSustain(false);
    prefs.setSustainMode(Preferences::SustainMode::Pedal);
    prefs.setOriginalTiming(true);
    ap.setMode(Autoplayer::Mode::Automatic);
    QString err;
    const Midi::Conversion c = etude("etude.mid", 61);
    const QString id = store.create("Etude for the page", c.text, &err);
    CHECK(store.setTiming(id, c.timing) && ap.loadSheet(id, &err));

    HumanizationPage page;
    page.resize(1130, 660);
    page.show();
    page.activated();
    wait(80);
    CHECK(page.sideBySide() && page.verticalScrollBar()->maximum() == 0);
    auto* level = page.findChild<SegmentedControl*>("humanizationLevel");
    auto* start = page.findChild<StartStopButton*>("startHumanization");
    auto* back = page.findChild<QAbstractButton*>("humanizationBack");
    auto* shows = page.findChild<SegmentedControl*>("humanizationShows");
    auto* picture = page.picture();
    CHECK(level && start && back && shows && picture);
    const auto shown = [&](const char* name) { auto* w = page.findChild<QWidget*>(name); return w && w->isVisible(); };
    CHECK(shown("humanizePedalAmount") && shown("humanizeStrength") && shown("humanizeDriftAmount") && shown("humanizeStartsAmount") && shown("humanizeDurationsAmount"));
    CHECK(!shown("humanizeContrast") && !shown("humanizePower") && !shown("humanizePianist") && !back->isVisible() && !shows->isVisible());
    const Settings before = settings.now();
    level->setIndex(1);
    wait(40);
    CHECK(settings.level() == SettingsStore::Level::Advanced && settings.now() == before);
    CHECK(shown("humanizeContrast") && shown("humanizePedalTiming") && shown("humanizeDriftStep") && shown("humanizeDurationsScale") && !shown("humanizePower") && !shown("humanizeDriftSeed"));
    level->setIndex(2);
    wait(40);
    CHECK(shown("humanizePower") && shown("humanizeDriftSeed") && shown("humanizeLegato") && shown("humanizeSamePitch") && shown("humanizeSoftest") && shown("humanizePianist") && settings.now() == before);

    struct Row { const char* name; int value; std::function<int(const Settings&)> get; };
    const QVector<Row> rows{
        {"humanizePedalAmount", 140, [](const Settings& s) { return s.pedal.amount; }}, {"humanizePedalTiming", -25, [](const Settings& s) { return s.pedal.timingMs; }},
        {"humanizePedalShortest", 120, [](const Settings& s) { return s.pedal.shortestMs; }}, {"humanizePedalSteadiness", 35, [](const Settings& s) { return s.pedal.steadiness; }},
        {"humanizeStrength", 70, [](const Settings& s) { return s.velocity.strength; }}, {"humanizeContrast", 150, [](const Settings& s) { return s.velocity.contrast; }},
        {"humanizeLoudness", -9, [](const Settings& s) { return s.velocity.loudness; }}, {"humanizeSmoothing", 45, [](const Settings& s) { return s.velocity.smoothing; }},
        {"humanizeSoftest", 12, [](const Settings& s) { return s.velocity.softest; }}, {"humanizeLoudest", 111, [](const Settings& s) { return s.velocity.loudest; }},
        {"humanizeDriftAmount", 31, [](const Settings& s) { return s.random.drift.amountMs; }}, {"humanizeDriftStep", 2000, [](const Settings& s) { return s.random.drift.stepMs; }},
        {"humanizeDriftSeed", 5, [](const Settings& s) { return s.random.drift.seed; }}, {"humanizeStartsAmount", 14, [](const Settings& s) { return s.random.starts.amountMs; }},
        {"humanizeStartsShift", 3, [](const Settings& s) { return s.random.starts.shiftMs; }}, {"humanizeStartsSeed", 6, [](const Settings& s) { return s.random.starts.seed; }},
        {"humanizeDurationsAmount", 27, [](const Settings& s) { return s.random.durations.amountMs; }}, {"humanizeDurationsShift", -4, [](const Settings& s) { return s.random.durations.shiftMs; }},
        {"humanizeDurationsScale", 90, [](const Settings& s) { return s.random.durations.scale; }}, {"humanizeDurationsSeed", 7, [](const Settings& s) { return s.random.durations.seed; }},
        {"humanizePower", 15, [](const Settings& s) { return s.random.power; }}, {"humanizeGap", 8, [](const Settings& s) { return s.random.gapMs; }}};
    for (const Row& r : rows) {
        auto* spin = page.findChild<QSpinBox*>(r.name);
        CHECK(spin != nullptr);
        if (!spin) continue;
        const Settings was = settings.now();
        spin->setValue(r.value);
        CHECK(r.get(settings.now()) == r.value && settings.now() != was);
        auto* slider = page.findChild<Slider*>(QString::fromLatin1(r.name) + "Slider");
        CHECK(slider && slider->value() == r.value);
    }
    page.findChild<QSpinBox*>("humanizeSoftest")->setValue(120);
    CHECK(settings.now().velocity.softest == 120 && settings.now().velocity.loudest == 120);
    page.findChild<QSpinBox*>("humanizeLoudest")->setValue(100);
    CHECK(settings.now().velocity.softest == 100 && settings.now().velocity.loudest == 100);
    for (const auto& [name, get] : {std::pair<const char*, std::function<bool(const Settings&)>>{"humanizeEvenChords", [](const Settings& s) { return s.velocity.evenChords; }},
                                    {"humanizeLegato", [](const Settings& s) { return s.random.legato; }}, {"humanizeSamePitch", [](const Settings& s) { return s.random.samePitch; }},
                                    {"humanizeDrift", [](const Settings& s) { return s.random.drift.on; }}, {"humanizeStarts", [](const Settings& s) { return s.random.starts.on; }},
                                    {"humanizeDurations", [](const Settings& s) { return s.random.durations.on; }}, {"humanizePedal", [](const Settings& s) { return s.pedal.on; }},
                                    {"humanizeVelocity", [](const Settings& s) { return s.velocity.on; }}, {"humanizeRandom", [](const Settings& s) { return s.random.on; }}}) {
        auto* t = page.findChild<Toggle*>(name);
        CHECK(t != nullptr);
        if (!t) continue;
        const bool was = get(settings.now());
        CHECK(t->isChecked() == was);
        t->click();
        CHECK(get(settings.now()) == !was && t->isChecked() == !was);
        t->click();
        CHECK(get(settings.now()) == was);
    }
    page.findChild<Dropdown*>("humanizePedalDecide")->setCurrent("Only when really sure");
    CHECK(settings.now().pedal.decide == Decide::WhenSure);
    page.findChild<Dropdown*>("humanizePianist")->setCurrent("Model 7, slower");
    CHECK(settings.now().pianist == 7);
    const Settings mine = settings.now();
    level->setIndex(0);
    wait(40);
    CHECK(settings.now() == mine && shown("humanizationHidden") && page.findChild<QLabel*>("humanizationHidden")->text().contains(QString::number(mine.beyondBasic())));
    auto* reset = page.findChild<QAbstractButton*>("humanizeReset");
    CHECK(reset && reset->isEnabled());
    reset->click();
    CHECK(settings.now() == Settings() && reset->text() == "Undo" && !shown("humanizationHidden"));
    reset->click();
    CHECK(settings.now() == mine && reset->text() == "Reset to Defaults");
    reset->click();
    page.findChild<Toggle*>("humanizeDrift")->click();
    CHECK(reset->text() == "Reset to Defaults" && !settings.now().random.drift.on);
    settings.set({});

    auto& configs = ConfigStore::instance();
    auto* pick = page.findChild<Dropdown*>("humanizeConfig");
    auto* keep = page.findChild<Button*>("humanizeConfigSave");
    CHECK(pick && keep && pick->current() == "Default" && pick->options() == QStringList{"Default"} && keep->isEnabled());
    settings.set(mine);
    CHECK(pick->current().isEmpty());
    answerModal([](QWidget* m) {
        auto* ask = qobject_cast<QInputDialog*>(m);
        if (!ask) return false;
        CHECK(ask->textValue() == "My config");
        ask->setTextValue("Concert");
        ask->accept();
        return true;
    });
    keep->click();
    CHECK(configs.loadedName() == "Concert" && pick->current() == "Concert" && pick->options() == (QStringList{"Default", "Concert"}) && !keep->isEnabled());
    settings.change([](Settings& x) { x.pedal.amount = 55; });
    CHECK(pick->current().isEmpty() && keep->isEnabled());
    pick->setCurrent("Concert");
    CHECK(settings.now() == mine && pick->current() == "Concert");
    settings.change([](Settings& x) { x.pedal.amount = 55; });
    keep->click();
    CHECK(configs.find(configs.loaded())->settings.pedal.amount == 55 && !keep->isEnabled());
    reset->click();
    CHECK(settings.now() == Settings() && pick->current() == "Default" && reset->text() == "Undo");
    reset->click();
    CHECK(settings.now().pedal.amount == 55 && pick->current() == "Concert");
    CHECK(misfits(&page, QStringLiteral("Smart Humanization with a config")) == 0);
    configs.remove(configs.loaded());
    CHECK(pick->options() == QStringList{"Default"} && pick->current().isEmpty());
    settings.set({});
    CHECK(pick->current() == "Default");

    const auto edgeOf = [&](const QWidget* w) { return w->mapTo(&page, QPoint(0, 0)).x(); };
    for (const char* name : {"humanizePedalAmount", "humanizeStrength", "humanizeDriftAmount"}) {
        auto* slider = page.findChild<Slider*>(QString::fromLatin1(name) + "Slider");
        auto* title = slider ? slider->parentWidget()->findChild<QLabel*>() : nullptr;
        CHECK(slider && title && edgeOf(slider) == edgeOf(title));
        if (!slider) continue;
        const QImage drawn = slider->grab().toImage().convertToFormat(QImage::Format_ARGB32);
        const double scale = drawn.devicePixelRatio();
        const int row = int(11 * scale);
        const QColor blank = drawn.pixelColor(drawn.width() / 2, 1);
        int first = -1, last = -1;
        for (int x = 0; x < drawn.width(); ++x)
            if (drawn.pixelColor(x, row) != blank) { if (first < 0) first = x; last = x; }
        CHECK(first >= 0 && first <= scale && last >= drawn.width() - 1 - scale);
    }
    page.findChild<QAbstractButton*>("humanizeShuffle")->click();
    CHECK(settings.now().random.drift.seed != 0 && settings.now().random.starts.seed != 0 && settings.now().random.durations.seed != 0 && settings.now().beyondBasic() == 0);
    settings.set({});

    CHECK(shown("humanizePedalOffer") && shown("humanizePedalOfferButton") && !prefs.simulateSustain());
    page.findChild<QAbstractButton*>("humanizePedalOfferButton")->click();
    CHECK(prefs.simulateSustain() && !shown("humanizePedalOffer"));
    prefs.setSustainMode(Preferences::SustainMode::Always);
    CHECK(shown("humanizePedalOffer"));
    page.findChild<QAbstractButton*>("humanizePedalOfferButton")->click();
    CHECK(prefs.sustainMode() == Preferences::SustainMode::Pedal && !shown("humanizePedalOffer"));
    Velocity::Settings other;
    other.mode = Velocity::Mode::Random;
    prefs.setVelocity(other.toJson());
    CHECK(shown("humanizeVelocityOfferButton"));
    page.findChild<QAbstractButton*>("humanizeVelocityOfferButton")->click();
    CHECK(Velocity::current().mode == Velocity::Mode::Sheet);
    prefs.setVelocity(QJsonObject{});

    CHECK(!picture->humanized() && picture->facts(0).size() == 4 && picture->facts(0)[0].change.isEmpty());
    SessionBox box;
    box.resize(420, 540);
    box.show();
    box.showTab(0, false);
    auto* boxStart = box.findChild<Button*>("sessionHumanize");
    auto* boxPedal = box.findChild<Toggle*>("sessionHumanizePedal");
    auto* boxRandom = box.findChild<Toggle*>("sessionHumanizeRandom");
    CHECK(boxStart && boxPedal && boxRandom && boxStart->isEnabled() && boxPedal->isChecked() && boxRandom->isChecked());
    boxPedal->click();
    CHECK(!settings.now().pedal.on && !page.findChild<Toggle*>("humanizePedal")->isChecked());
    page.findChild<Toggle*>("humanizePedal")->click();
    CHECK(boxPedal->isChecked() && settings.now().pedal.on);

    auto* every = page.findChild<Toggle*>("humanizeEvery");
    auto* boxEvery = box.findChild<Toggle*>("sessionHumanizeEvery");
    CHECK(every && boxEvery && every->isVisible() && boxEvery->isVisible() && !every->isChecked() && !boxEvery->isChecked() && start->isVisible());
    if (every && boxEvery) {
        const auto rightOf = [&page](QWidget* w) { return w->mapTo(&page, QPoint(w->width(), 0)).x(); };
        const auto says = [&page](const QString& text) { return std::ranges::any_of(page.findChildren<QLabel*>(), [&](QLabel* l) { return l->isVisible() && l->text() == text; }); };
        CHECK(std::abs(rightOf(every) - rightOf(picture->parentWidget())) <= 2 && says("Humanize every sheet") && says("Only when you press Start"));
        CHECK(settings.now().any());
        studio.cancel();
        boxEvery->click();
        CHECK(settings.everySheet() && every->isChecked() && says("As soon as you load it") && studio.running() && start->active());
        every->click();
        CHECK(!settings.everySheet() && !boxEvery->isChecked() && says("Only when you press Start"));
        CHECK(waitUntil([&] { return !studio.running(); }, 60000) && !studio.humanized());
        wait(400);
    }

    auto* pedalNote = box.findChild<QLabel*>("sustainNote");
    box.showTab(1, false);
    CHECK(pedalNote && !pedalNote->isVisible());
    CHECK(start->isEnabled() && !start->active());
    start->click();
    CHECK(studio.running() && start->active() && shown("humanizeStages") && boxStart->text() == "Stop");
    CHECK(waitUntil([&] { return !studio.running(); }, 60000));
    wait(700);
    CHECK(pedalNote && pedalNote->isVisible() && pedalNote->text().contains("own pedal"));
    box.showTab(0, false);
    CHECK(!start->active() && back->isVisible() && shows->isVisible() && shown("humanizationSummary") && boxStart->text() == "Start" && box.findChild<QWidget*>("sessionHumanizeBack")->isVisible());
    CHECK(picture->humanized() && picture->shows() == HumanizePicture::Shows::Compare);
    const Humanize::Score &was = studio.original(), &now = studio.current();
    bool honest = true;
    for (int i = 0; i < now.notes.size(); ++i) {
        const auto f = picture->facts(i);
        honest &= f.size() == 4 && f[2].value == QString::number(now.notes[i].velocity) && f[1].value == QStringLiteral("%1 ms").arg(std::llround(double(now.notes[i].length) / 1000.0));
        const int louder = now.notes[i].velocity - was.notes[i].velocity;
        honest &= louder == 0 ? f[2].change == "as before" : f[2].change.startsWith(QString::number(std::abs(louder))) && f[2].change.contains(louder > 0 ? "louder" : "softer");
        const bool down = (std::upper_bound(now.pedal.cbegin(), now.pedal.cend(), now.notes[i].start) - now.pedal.cbegin()) % 2;
        honest &= f[3].value == (down ? "down" : "up");
    }
    CHECK(honest);
    picture->showAll();
    CHECK(picture->allShown() && picture->noteRect(int(now.notes.size()) - 1).right() <= picture->width());
    picture->setZoom(300);
    picture->showTime(0);
    const QRectF first = picture->noteRect(0);
    CHECK(picture->noteAt(first.center()) == 0 && picture->noteAt(QPointF(first.center().x(), 5)) == -1);
    const double left = first.left();
    shows->setIndex(0);
    wait(500);
    CHECK(picture->shows() == HumanizePicture::Shows::Original);
    const double shift = double(now.notes[0].start - was.notes[0].start) / 1e6 * 300;
    CHECK(std::abs((left - picture->noteRect(0).left()) - shift) < 0.6);
    CHECK(picture->facts(0)[2].value == QString::number(was.notes[0].velocity));
    const auto press = [picture](int key) {
        QKeyEvent e(QEvent::KeyPress, key, Qt::NoModifier);
        QApplication::sendEvent(picture, &e);
    };
    press(Qt::Key_Right);
    CHECK(picture->picked() >= 0);
    const int picked = picture->picked();
    press(Qt::Key_Right);
    CHECK(picture->picked() != picked);
    press(Qt::Key_Escape);
    CHECK(picture->picked() == -1);
    shows->setIndex(2);
    wait(400);
    CHECK(!picture->grab().toImage().isNull());

    back->click();
    CHECK(!studio.humanized() && !back->isVisible() && !shows->isVisible() && !picture->humanized() && store.find(id)->timing == c.timing);

    page.resize(916, 576);
    wait(60);
    CHECK(page.sideBySide() && page.verticalScrollBar()->maximum() == 0 && page.findChild<QWidget*>("humanizeEvery")->mapTo(&page, QPoint(0, 22)).y() <= page.height());
    page.resize(640, 660);
    wait(60);
    CHECK(!page.sideBySide() && page.verticalScrollBar()->maximum() > 0 && page.horizontalScrollBar()->maximum() == 0 && shown("humanizeStrength"));
    page.resize(1130, 660);
    wait(60);
    CHECK(page.sideBySide() && page.verticalScrollBar()->maximum() == 0 && page.horizontalScrollBar()->maximum() == 0 && shown("humanizeStrength"));

    ap.loadDraft("Empty", "", {});
    page.activated();
    CHECK(shown("humanizationNothing") && !picture->isVisible() && !start->isEnabled());
    prefs.setSimulateSustain(false);
    store.remove(id);
    settings.setLevel(SettingsStore::Level::Basic);
}

static void testHumanize() {
    Autoplayer::instance().stop();
    const QuietKeyboard quiet;
    testHumanizeOriginals();
    testHumanizePipeline();
    testHumanizePedal();
    testHumanizeSettings();
    testHumanizeStudio();
    testHumanizeEvery();
    testHumanizePage();
    MidiDevices::instance().disconnectOutput();
    Autoplayer::instance().stop();
}
