#include "ShhhAudioEngine/Engine.h"
#include "core/audio/AdvancedEngine.h"
#include "core/audio/Listen.h"
#include "ui/audio/EngineChoice.h"
#include "VideoMaker.inc"

namespace {
QString checkoutFile(const QString& relative) {
    QDir d(QCoreApplication::applicationDirPath());
    for (int i = 0; i < 5; ++i, d.cdUp()) if (QFileInfo::exists(d.filePath(relative))) return d.filePath(relative);
    return {};
}

bool excerpt(const QString& from, const QString& to, double seconds) {
    using namespace Audio;
    const qint64 want = qint64(seconds * 44100);
    std::vector<float> both[2];
    std::atomic_bool cancel{false};
    QString err;
    WideSink wide;
    wide.rate = 44100;
    wide.sink = [&](const float* s, qint64 frames, int channels) {
        for (qint64 i = 0; i < frames && qint64(both[0].size()) < want; ++i)
            for (int c = 0; c < 2; ++c) both[c].push_back(s[i * channels + std::min(c, channels - 1)]);
        return qint64(both[0].size()) < want;
    };
    decode(from, [&](const float*, qint64) { return qint64(both[0].size()) < want; }, wide, &cancel, nullptr, &err);
    if (qint64(both[0].size()) < want / 2) return false;
    QFile f(to);
    if (!f.open(QIODevice::WriteOnly)) return false;
    const quint32 n = quint32(both[0].size());
    auto u32 = [&](quint32 v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](quint16 v) { f.write(reinterpret_cast<const char*>(&v), 2); };
    f.write("RIFF"); u32(36 + n * 4); f.write("WAVEfmt "); u32(16); u16(1); u16(2); u32(44100); u32(44100 * 4); u16(4); u16(16);
    f.write("data"); u32(n * 4);
    QByteArray pcm(n * 4, Qt::Uninitialized);
    auto* p = reinterpret_cast<qint16*>(pcm.data());
    for (quint32 i = 0; i < n; ++i) for (int c = 0; c < 2; ++c) *p++ = qint16(std::lround(std::clamp(both[c][i], -1.f, 1.f) * 32767));
    return f.write(pcm) == pcm.size();
}

bool pianoMusic(const QString& to, double seconds, bool* recorded, QVector<Expected>* played = nullptr) {
    const QString song = checkoutFile("ShhhAudioEngine/input.mp3");
    *recorded = !song.isEmpty();
    if (*recorded) return excerpt(song, to, seconds);
    std::printf("  (ShhhAudioEngine/input.mp3 isn't here: music made for the test instead)\n");
    const QVector<VideoMaker::Key> keys = VideoMaker::piece(21, 108, seconds, 11);
    if (played) for (const VideoMaker::Key& k : keys) if (k.start < 22) *played << Expected{k.start, k.length, k.midi};
    return writeWav(to, VideoMaker::sound(keys, seconds, 44100, 0), 44100, 2);
}

bool waitFor(const std::function<bool()>& done, int ms) {
    QElapsedTimer t;
    t.start();
    while (!done() && t.elapsed() < ms) wait(25);
    return done();
}
}

static void testChoosingNotes() {
    using namespace Audio;
    section("Audio Reader: which of the notes heard are kept");
    Heard heard;
    const auto add = [&heard](int midi, double from, double to, double attack) {
        Note n;
        n.id = int(heard.notes.size()) + 1;
        n.midi = midi;
        n.start = from;
        n.end = to;
        n.attack = attack;
        heard.notes << n;
    };
    add(60, 1, 2, 0.99);
    add(64, 1, 2, 0.2);
    add(67, 1, 1.5, 0.97);
    add(67, 1.5, 2.2, 0.15);
    add(72, 3, 3.01, 0.98);
    add(74, 4, 5, 0.6);
    const auto midis = [](const Found& f) { QVector<int> out; for (const Note& n : f.notes) out << n.midi; return out; };
    Settings s;
    int unsure = -1;
    const Found usual = choose(heard, {}, s, &unsure);
    CHECK(midis(usual) == QVector<int>({60, 67, 74}) && unsure == 0 && usual.leftShort == 1);
    CHECK(usual.notes.size() == 3 && usual.notes[1].start == 1 && usual.notes[1].end == 2.2);
    s.detection = 10;
    CHECK(midis(choose(heard, {}, s, &unsure)) == QVector<int>({60, 67}) && unsure == 1);
    s.detection = 100;
    const Found all = choose(heard, {}, s, &unsure);
    CHECK(midis(all) == QVector<int>({60, 64, 67, 67, 74}) && unsure == 0);
    s = Settings{};
    Transcription t;
    t.source = "advanced";
    t.notes = all.notes;
    assess(&t, s);
    CHECK(t.count(Confidence::Low) == 2 && t.notes[1].confidence == Confidence::Low && !t.notes[1].doubts.isEmpty() && t.notes[0].confidence == Confidence::High);
    Activations quick;
    quick.frames = int(6 * kFrameRate);
    quick.note.fill(0, qsizetype(quick.frames) * kKeys);
    quick.onset = quick.note;
    const auto sounds = [&quick](int midi, double from, double to) {
        const int first = int(from * kFrameRate) - 1;
        for (int f = first; f < to * kFrameRate; ++f) {
            quick.note[qsizetype(f) * kKeys + midi - kLowestMidi] = char(200);
            if (f < first + 3) quick.onset[qsizetype(f) * kKeys + midi - kLowestMidi] = char(220);
        }
    };
    sounds(60, 1, 2);
    sounds(64, 1, 2);
    sounds(67, 1, 2.2);
    CHECK(midis(choose(heard, quick, s)) == QVector<int>({60, 67}));
    sounds(74, 4, 5);
    CHECK(midis(choose(heard, quick, s)) == QVector<int>({60, 67, 74}));
    s.lowest = 70;
    CHECK(midis(choose(heard, quick, s)) == QVector<int>({74}));
    CHECK(Settings::load().togetherMs == 30 && Settings::load("videoReader").togetherMs == 10);
}

static void testAdvancedEngine(const QString& tmp) {
    using namespace Audio;
    section("Shhh Audio Engine: real music, confidence, pedal, found again, cancelled, missing");
    QString why;
    CHECK(AdvancedEngine::available(&why));
    if (!AdvancedEngine::available()) { std::printf("  (%s)\n", qPrintable(why)); return; }
    Paths::settings().remove("audioReader/engine");
    CHECK(Settings{}.engine == Engine::Advanced && Settings::load().engine == Engine::Advanced);
    const QString theirs = checkoutFile("tests/data/readers/ShhhAudioEngine input.mid");
    CHECK(!theirs.isEmpty());
    if (theirs.isEmpty()) return;
    QDir().mkpath(tmp + "/readers");
    const QString wav = tmp + "/readers/music.wav";
    bool recorded = false;
    QVector<Expected> expected;
    CHECK(pianoMusic(wav, 26, &recorded, &expected));
    Settings settings;
    settings.saveMidi = false;
    Job job;
    QString err;
    QStringList said;
    QObject::connect(&job, &Reading::changed, &job, [&] { const QString d = job.detail(Step::Listen); if (said.isEmpty() || said.last() != d) said << d; });
    QElapsedTimer clock;
    clock.start();
    qint64 stall = 0;
    QElapsedTimer tick;
    tick.start();
    CHECK(job.start(wav, settings, &err));
    bool done = false;
    QObject::connect(&job, &Reading::finished, &job, [&] { done = true; });
    while (!done && clock.elapsed() < 300000) { wait(5); stall = std::max(stall, tick.restart()); }
    CHECK(job.succeeded() && job.engine() == Engine::Advanced);
    if (!job.succeeded()) { std::printf("  FAILINFO %s\n", qPrintable(job.error())); return; }
    std::printf("  26 s of music in %.1f s; the window waited %lld ms at most; %s\n", clock.elapsed() / 1000.0, stall, qPrintable(job.detail(Step::Listen)));
    CHECK(stall < 400);
    CHECK(!said.filter(QStringLiteral("Shhh Audio Engine")).isEmpty());
    const Transcription& t = job.transcription();
    CHECK(t.source == "advanced" && job.record().engine == "Shhh Audio Engine");
    Midi::File ref;
    CHECK(Midi::parseFile(theirs, &ref, &err));
    if (recorded) for (const auto& n : ref.notes) {
        const double from = ref.tickToUs(n.tick) / 1e6, to = ref.tickToUs(n.endTick) / 1e6;
        if (from < 22 && to - from >= 0.02) expected << Expected{from, to - from, n.pitch};
    }
    int extra = 0;
    QStringList missing;
    QVector<Note> inside;
    for (const Note& n : t.notes) if (n.start < 22) inside << n;
    const int hits = matched(inside, expected, 0.03, &extra, &missing);
    std::printf("  %d of the %d notes %s, %d others%s\n", hits, int(expected.size()), recorded ? "its own program writes" : "played", extra, missing.isEmpty() ? "" : qPrintable("; missing " + missing.join(", ").left(200)));
    if (recorded) CHECK(expected.size() > 40 && hits >= expected.size() * 0.985 && extra <= std::max(2, int(expected.size() * 0.02)));
    else {
        std::printf("  (the comparison with what its own program writes needs that recording: skipped)\n");
        CHECK(expected.size() > 40 && hits >= expected.size() * 0.5);
    }
    {
        ShhhAudioEngine::TranscriptionOptions o;
        o.weights = std::filesystem::path(checkoutFile("ShhhAudioEngine/pretrained/2.0.safetensors").toStdWString());
        o.config = std::filesystem::path(checkoutFile("ShhhAudioEngine/pretrained/2.0.conf").toStdWString());
        const ShhhAudioEngine::Notes own = ShhhAudioEngine::transcribe(std::filesystem::path(wav.toStdWString()), o);
        int same = 0, close = 0, its = 0;
        QVector<Note> theirNotes;
        for (const ShhhAudioEngine::Note& e : own) {
            if (e.pitch <= 0) continue;
            ++its;
            Note x;
            x.midi = e.pitch;
            x.start = e.start;
            x.end = e.end;
            if (x.start < 22) theirNotes << x;
            for (const Note& n : t.notes)
                if (e.pitch == n.midi && std::abs(e.start - n.start) < 0.03) {
                    ++same;
                    close += std::abs(e.start - n.start) < 0.01 && std::abs(e.velocity - n.velocity) <= 6;
                    break;
                }
        }
        int theirExtra = 0;
        const int theirHits = matched(theirNotes, expected, 0.03, &theirExtra, nullptr);
        std::printf("  the engine's own program hears %d notes in the same sound: %d of them are here, %d at the same time and as loud. It finds %d of those played, the Audio Reader %d\n", its, same, close, theirHits, hits);
        CHECK(same >= its * 0.95 && close >= same * 0.95 && hits >= theirHits);
    }
    for (const Note& n : t.notes) {
        CHECK(n.attack > 0 && n.attack <= 1 && n.velocity >= 1 && n.velocity <= 127);
        if (n.confidence != Confidence::High) CHECK(!n.doubts.isEmpty());
    }
    CHECK(t.count(Confidence::High) > t.notes.size() * 0.7);
    std::printf("  %d sure, %d to check, %d doubtful; %d pedal strokes; %s\n", t.count(Confidence::High), t.count(Confidence::Medium), t.count(Confidence::Low), int(t.pedals.size()),
                qPrintable(job.detail(Step::Beat)));
    for (const QString& l : t.limits) CHECK(!l.contains("Basic Pitch"));
    Heard heard;
    CHECK(Store::instance().loadHeard(job.record().id, &heard) && heard.notes.size() >= t.notes.size() && heard.pedals.size() == t.pedals.size());
    const Transcription again = refine(heard, job.activations(), job.waveform(), settings, t.duration);
    CHECK(again.notes.size() == t.notes.size() && again.source == "advanced");
    Settings longer = settings;
    longer.shortestSureMs = 150;
    const Transcription fewer = refine(heard, job.activations(), job.waveform(), longer, t.duration);
    CHECK(fewer.notes.size() < t.notes.size() && fewer.leftShort == t.notes.size() - fewer.notes.size() + t.leftShort);
    Settings narrow = settings;
    narrow.lowest = 60;
    bool in = true;
    for (const Note& n : refine(heard, job.activations(), job.waveform(), narrow, t.duration).notes) in &= n.midi >= 60;
    CHECK(in);
    MidiOptions mo;
    mo.pedals = true;
    Midi::File back;
    CHECK(Midi::parse(toMidi(t, mo), &back, &err) && back.notes.size() == t.notes.size());
    Transcription loaded;
    CHECK(Store::instance().loadTranscription(job.record().id, &loaded, &err) && loaded.source == "advanced" && loaded.notes.size() == t.notes.size()
          && loaded.pedals.size() == t.pedals.size());
    const QString folder = Store::instance().folderOf(job.record().id);
    Store::instance().remove(job.record().id);
    CHECK(!QFileInfo::exists(folder));
    {
        Job j;
        const auto before = Store::instance().all().size();
        CHECK(j.start(wav, settings, &err));
        waitFor([&] { return j.state(Step::Listen) == Transcribe::StageState::Running; }, 60000);
        wait(1500);
        QElapsedTimer c;
        c.start();
        j.cancel();
        CHECK(waitFor([&] { return !j.running(); }, 20000) && !j.succeeded());
        std::printf("  cancelled in %lld ms\n", c.elapsed());
        CHECK(c.elapsed() < 4000 && Store::instance().all().size() == before);
    }
    {
        qputenv("SHHH_ADVANCED_ENGINE", (tmp + "/nowhere").toUtf8());
        QString gone;
        CHECK(!AdvancedEngine::available(&gone) && !gone.isEmpty());
        std::printf("  without its network: \"%s\"\n", qPrintable(gone));
        Job j;
        CHECK(!j.start(wav, settings, &err) && err == gone);
        EngineChoice choice("test", false, Engine::Advanced);
        CHECK(!choice.ready() && !choice.findChild<QWidget*>("testEngineTrouble")->isHidden());
        qunsetenv("SHHH_ADVANCED_ENGINE");
        choice.refresh();
        CHECK(choice.ready());
    }
}

static void testAdvancedPage(const QString& tmp, const QString& shots) {
    using namespace Audio;
    section("Audio Reader: choosing the engine, reading with it, read again with the other");
    CHECK_EQ(engineTitle(Engine::Advanced), QString("Shhh Audio Engine"));
    CHECK_EQ(Record::fromJson(QJsonObject{{"id", "a"}, {"engine", "Advanced AI Engine"}}).engine, QString("Shhh Audio Engine"));
    CHECK_EQ(Record::fromJson(QJsonObject{{"id", "a"}, {"engine", "ShhhVideoEngine + Advanced AI Engine"}}).engine, QString("ShhhVideoEngine + Shhh Audio Engine"));
    CHECK_EQ(Record::fromJson(QJsonObject{{"id", "a"}, {"engine", engineTitle(Engine::Legacy)}}).engine, engineTitle(Engine::Legacy));
    if (!AdvancedEngine::available() || !NoteModel::available()) { CHECK(false); return; }
    auto shoot = [&shots](QWidget* w, const QString& name) {
        if (shots.isEmpty()) return;
        QDir().mkpath(shots);
        wait(200);
        w->grab().save(shots + "/" + name + ".png");
    };
    QDir().mkpath(tmp + "/readers");
    const QString wav = tmp + "/readers/piano music.wav";
    bool recorded = false;
    CHECK(pianoMusic(wav, 14, &recorded));
    Paths::settings().remove("audioReader/engine");
    MainWindow window;
    window.askRecover = [](const RecoveryDraft&) { return 1; };
    window.resize(1440, 1000);
    window.show();
    window.go("audio", false);
    wait(200);
    auto* page = window.findChild<AudioReaderPage*>();
    CHECK(page);
    if (!page) return;
    auto* pick = page->findChild<SegmentedControl*>("audioEngine");
    auto* about = page->findChild<QLabel*>("audioEngineAbout");
    CHECK(pick && pick->options() == QStringList({"Shhh Audio Engine (Default)", "Legacy Audio Engine"}) && pick->index() == 0);
    CHECK(about && about->text().contains("Slower, but significantly more accurate"));
    auto shown = [&](const char* name) { auto* w = page->findChild<QWidget*>(name); while (w && !qobject_cast<ControlRow*>(w)) w = w->parentWidget(); return w && !w->isHidden(); };
    CHECK(shown("audioCertainty") && shown("audioShortestSure") && !shown("audioDetection") && !shown("audioSustain"));
    shoot(&window, "reader_start_advanced");
    page->setEngine(Engine::Legacy);
    CHECK(Settings::load().engine == Engine::Legacy && pick->index() == 1 && about->text().contains("older engine"));
    CHECK(!shown("audioCertainty") && shown("audioDetection") && shown("audioSustain") && shown("audioLowest"));
    page->setEngine(Engine::Advanced);
    CHECK(Settings::load().engine == Engine::Advanced && shown("audioCertainty"));
    page->settings().saveMidi = false;
    QString err;
    CHECK(page->startFile(wav, &err) && page->view() == AudioReaderPage::View::Progress);
    waitFor([&] { return page->job() && page->job()->progress() > 0.3; }, 60000);
    shoot(&window, "reader_progress_advanced");
    CHECK(waitFor([&] { return page->view() != AudioReaderPage::View::Progress || (page->job() && !page->job()->running()); }, 240000) && page->view() == AudioReaderPage::View::Review);
    if (page->view() != AudioReaderPage::View::Review) { std::printf("  FAILINFO %s\n", page->job() ? qPrintable(page->job()->error()) : ""); return; }
    wait(400);
    CHECK(page->transcription().source == "advanced" && page->transcription().notes.size() > 20);
    auto* choice = page->engineChoice();
    auto* again = page->findChild<Button*>("audioReadAgain");
    CHECK(choice->isVisible() && again && !again->isVisible());
    page->select({page->transcription().notes.first().id});
    wait(100);
    shoot(&window, "reader_review_advanced");
    const QString id = page->recordId();
    const auto mine = page->transcription();
    CHECK(page->findChild<Button*>("audioReanalyze")->isEnabled() && page->reanalyze(&err));
    CHECK(page->transcription().notes.size() == mine.notes.size());
    page->edit("Delete", [&](Transcription* t) { t->notes.removeFirst(); return true; });
    const int corrected = int(page->transcription().notes.size());
    pick->setIndex(1);
    CHECK(again->isVisible() && page->settings().engine == Engine::Legacy);
    CHECK(page->transcription().source == "advanced");
    page->ensureWidgetVisible(choice, 0, 40);
    shoot(&window, "reader_review_other_engine");
    again->click();
    CHECK(page->view() == AudioReaderPage::View::Progress && page->job()->isAgain());
    CHECK(waitFor([&] { return page->view() == AudioReaderPage::View::Review; }, 120000));
    CHECK(page->recordId() == id && page->transcription().source.isEmpty() && page->transcription().notes.size() > 10 && !again->isVisible());
    CHECK(page->record().engine.startsWith("Basic Pitch"));
    CHECK(page->canUndo());
    page->undo();
    CHECK(page->transcription().source == "advanced" && int(page->transcription().notes.size()) == corrected);
    page->redo();
    CHECK(page->transcription().source.isEmpty());
    pick->setIndex(0);
    const int had = int(page->transcription().notes.size());
    CHECK(page->readAgain(&err));
    wait(600);
    page->job()->cancel();
    CHECK(waitFor([&] { return page->view() == AudioReaderPage::View::Review; }, 20000) && page->recordId() == id && int(page->transcription().notes.size()) == had);
    CHECK(Store::instance().find(id) != nullptr);
    const auto made = page->makeSheet(false, false);
    CHECK(made.ok && !made.sheetId.isEmpty() && made.notes > 10);
    CHECK(SheetStore::instance().find(made.sheetId) != nullptr);
    for (const int width : {980, 1180}) {
        window.resize(width, 760);
        wait(250);
        CHECK_EQ(misfits(page, QStringLiteral("a reading's review at %1").arg(width)), 0);
    }
    page->closeReview();
    wait(200);
    CHECK_EQ(misfits(page, QStringLiteral("Audio Reader's start at 1180")), 0);
    shoot(&window, "reader_start_small");
    page->setEngine(Engine::Advanced);
}

#include "VideoTests.inc"

static void testReaders(const QString& tmp, const QString& only = {}) {
    const QString shots = qEnvironmentVariable("SHHH_SHOTS");
    const auto part = [&only](const char* name) { return only.isEmpty() || only == QLatin1String(name); };
    if (part("choosing") || part("advanced")) testChoosingNotes();
    if (part("advanced")) testAdvancedEngine(tmp);
    if (part("advancedui")) testAdvancedPage(tmp, shots);
    if (part("videocore")) testVideoCore(tmp);
    if (part("video")) testVideoReading(tmp);
    if (part("videoui")) testVideoPage(tmp);
}
