namespace {
QString lagSheet(int events) {
    QStringList parts;
    parts.reserve(events);
    const QString keys = QStringLiteral("qwertyuiopasdfghjklzxcvbnm1234567890QWERTYIOPSDGHJLZCVB");
    const int n = int(keys.size());
    for (int i = 0; i < events; ++i) {
        QString chord;
        for (int k = 0; k < 6; ++k) chord += keys[(i * 7 + k * 9) % n];
        parts << (i % 4 == 3 ? QString(keys[(i * 5) % n]) : QStringLiteral("[%1]").arg(chord));
        if (i % 24 == 23) parts.last() += QLatin1Char('\n');
    }
    return parts.join(' ');
}

struct LagRun { int played = 0, behind = 0; double longestMs = 0, busyPercent = 0; };
LagRun lagPlay(int ms) {
    LagRun r;
    auto& ap = Autoplayer::instance();
    QElapsedTimer all, step;
    all.start();
    double busy = 0;
    while (all.elapsed() < ms) {
        step.start();
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        const double took = step.nsecsElapsed() / 1e6;
        busy += took;
        r.longestMs = std::max(r.longestMs, took);
        r.behind = std::max(r.behind, ap.timingStats().notes - ap.position());
        if (took < 1) QThread::msleep(1);
    }
    r.played = ap.timingStats().notes;
    r.busyPercent = 100.0 * busy / double(all.elapsed());
    return r;
}

double lagFrame(PianoKeyboard& piano, int frames) {
    QElapsedTimer t;
    t.start();
    for (int i = 0; i < frames; ++i) piano.repaint();
    return t.nsecsElapsed() / 1e6 / frames;
}
}

static void testLag() {
    section("lag: long, dense, fast sheets - the piano's frames, the pages while it plays, a MIDI output connected mid-sheet");
    auto& ap = Autoplayer::instance();
    auto& prefs = Preferences::instance();
    auto& md = MidiDevices::instance();
    auto& sender = KeySender::instance();
    ap.stop();
    auto* fake = new FakeMidi;
    md.setBackend(std::unique_ptr<MidiDevices::Backend>(fake));
    const bool simulated = sender.simulate, self = ap.allowSelfTarget;
    sender.simulate = true;
    ap.allowSelfTarget = true;
    prefs.setTargetMode(Preferences::TargetMode::SystemWide);
    prefs.setSpeedPercent(100);
    const QString autoBefore = HumanizerStore::instance().activeAutoId();
    AutoProfile quick = HumanizerStore::instance().automatic();
    quick.baseDelayMs = 12;
    quick.countdownSec = 0;
    quick.dashPauseMs = quick.linePauseMs = 0;
    HumanizerStore::instance().setActiveAuto(HumanizerStore::instance().saveAuto(quick));
    ap.setMode(Autoplayer::Mode::Automatic);

    double shortFrame = 0, longFrame = 0;
    for (const int events : {1500, 24000}) {
        ap.setDraft(QStringLiteral("Lag"), lagSheet(events));
        CHECK_EQ(ap.total(), events);
        PianoKeyboard piano;
        piano.setFill(true);
        piano.resize(1200, 600);
        piano.show();
        ap.seek(events / 2);
        wait(30);
        lagFrame(piano, 3);
        (events == 1500 ? shortFrame : longFrame) = lagFrame(piano, 8);
    }
    std::printf("  piano frame: %.1f ms on 1,500 notes, %.1f ms on 24,000\n", shortFrame, longFrame);
    CHECK(longFrame < 40);
    CHECK(longFrame < shortFrame * 2.5 + 5);

    auto play = [&](const char* what, QWidget& w, double mostMs, int mostBehind) {
        w.resize(1400, 900);
        w.show();
        wait(100);
        ap.seek(0);
        QString err;
        CHECK(ap.start(&err));
        lagPlay(400);
        const LagRun r = lagPlay(2500);
        ap.stop();
        std::printf("  %-34s %4d notes, at most %4d behind, longest freeze %6.1f ms, busy %3.0f%%\n", what, r.played, r.behind, r.longestMs, r.busyPercent);
        CHECK(r.played > 100);
        CHECK(r.longestMs < mostMs && r.behind < mostBehind);
    };
    {
        PianoVisualizerPage page;
        play("Piano Visualizer page:", page, 250, 60);
    }
    {
        AutoplayerPage page;
        play("Autoplayer page:", page, 250, 60);
        if (auto* view = page.findChild<SegmentedControl*>("autoplayerViewMode")) {
            emit view->changed(1);
            wait(400);
            play("Autoplayer page, whole sheet:", page, 250, 60);
            emit view->changed(0);
        }
    }
    {
        AutoplayerPage page;
        PianoKeyboard piano;
        page.resize(1400, 900);
        page.show();
        piano.setFill(true);
        piano.resize(900, 400);
        piano.show();
        wait(150);
        ap.seek(0);
        QString err;
        CHECK(ap.start(&err));
        lagPlay(400);
        QElapsedTimer t;
        t.start();
        md.connectOutput("Test Synth");
        const double connect = t.nsecsElapsed() / 1e6;
        CHECK(md.outputConnected());
        fake->clear();
        const LagRun r = lagPlay(2500);
        const int sent = int(fake->messages().size());
        std::printf("  MIDI output connected mid-sheet: %.1f ms to connect; then %d behind, longest freeze %.1f ms, busy %.0f%%, %d messages\n",
                    connect, r.behind, r.longestMs, r.busyPercent, sent);
        CHECK(connect < 150 && r.longestMs < 250 && r.behind < 60);
        CHECK(sent > 500);
        ap.stop();
        CHECK(waitUntil([&] { return md.soundingCount() == 0; }, 1500) && allEnded(fake->messages()));
        md.disconnectOutput();
    }
    HumanizerStore::instance().setActiveAuto(autoBefore);
    sender.simulate = simulated;
    ap.allowSelfTarget = self;
    ap.unload();
    auto* empty = new FakeMidi;
    empty->ins.clear();
    empty->outs.clear();
    md.setBackend(std::unique_ptr<MidiDevices::Backend>(empty));
}

static void testPace() {
    section("pace: how late notes are while the PC is idle, the window hangs and every core is busy");
    auto& ap = Autoplayer::instance();
    auto& prefs = Preferences::instance();
    KeySender::instance().simulate = true;
    ap.allowSelfTarget = true;
    prefs.setTargetMode(Preferences::TargetMode::SystemWide);
    constexpr int kGap = 50, kNotes = 1200;
    AutoProfile even = HumanizerStore::instance().automatic();
    even.baseDelayMs = kGap;
    even.countdownSec = 0;
    even.dashPauseMs = even.linePauseMs = 0;
    HumanizerStore::instance().setActiveAuto(HumanizerStore::instance().saveAuto(even));
    ap.setMode(Autoplayer::Mode::Automatic);
    ap.setDraft(QStringLiteral("Pace"), lagSheet(kNotes + 100));
    std::printf("  %d notes, one every %d ms, high-resolution timer: %s\n", kNotes, kGap, PlaybackThread::instance().highResolution() ? "yes" : "no");
    const auto run = [&](const char* what, bool freeze, int burners) {
        std::atomic_bool stop{false};
        std::vector<std::unique_ptr<QThread>> load;
        for (int i = 0; i < burners; ++i) {
            load.emplace_back(QThread::create([&stop] { for (volatile double x = 1; !stop;) x = x * 1.0000001 + 1e-9; }));
            load.back()->start();
        }
        ap.stop();
        ap.seek(0);
        QString why;
        CHECK(ap.start(&why));
        while (ap.timingStats().notes < kNotes && ap.active()) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
            QThread::msleep(freeze ? 400 : 2);
        }
        const Autoplayer::TimingStats s = ap.timingStats();
        ap.stop();
        stop = true;
        for (const auto& t : load) t->wait();
        std::printf("  %-38s late by %.2f ms on average, %.1f ms at most\n", what, s.averageMs, s.worstMs);
        CHECK(s.notes >= kNotes && s.averageMs < 5);
        wait(300);
    };
    const int cores = QThread::idealThreadCount();
    run("PC idle:", false, 0);
    run("Window frozen, 400 ms at a time:", true, 0);
    run("Every core busy:", false, cores);
    run("Both at once:", true, cores);
    ap.unload();
}
