namespace {
QString shotsDir() { return qEnvironmentVariable("SHHH_SHOTS"); }

void shootWidget(QWidget* w, const QString& name) {
    const QString dir = shotsDir();
    if (dir.isEmpty() || !w) return;
    QDir().mkpath(dir);
    wait(200);
    w->grab().save(dir + "/" + name + ".png");
}

void shootPage(MainWindow& window, const QString& name) {
    const QString dir = shotsDir();
    if (dir.isEmpty()) return;
    QDir().mkpath(dir);
    wait(250);
    for (QScrollArea* area : window.findChildren<QScrollArea*>())
        if (area->isVisible() && area->widget() && area->window() == &window && area->widget()->width() > 500) {
            area->widget()->grab().save(dir + "/" + name + ".png");
            return;
        }
    window.grab().save(dir + "/" + name + ".png");
}
}

static void shootHeldNotes(const QString& prefix);
static void testFeatureShots(const QString& tmp) {
    section("feature screens (pictures only)");
    if (shotsDir().isEmpty()) { std::printf("  (set SHHH_SHOTS to take pictures)\n"); return; }
    if (qEnvironmentVariable("SHHH_SHOTS_ONLY") == QLatin1String("held")) { shootHeldNotes("held"); return; }
    QString err;
    QStringList lines;
    const QString keys = QStringLiteral("tyuiopasdfghjqwer");
    for (int l = 0; l < 10; ++l) {
        QStringList parts;
        for (int i = 0; i < 12; ++i) {
            const int k = (l * 5 + i * 3) % keys.size();
            parts << (i % 4 == 0 ? QStringLiteral("[%1%2]").arg(keys[k]).arg(keys[(k + 4) % keys.size()]) : QString(keys[k]));
        }
        lines << parts.join(' ');
    }
    const QString id = SheetStore::instance().create("Layout check", lines.join('\n'), &err);
    CHECK(!id.isEmpty());
    Autoplayer::instance().loadSheet(id, &err);

    MainWindow window;
    window.askRecover = [](const RecoveryDraft&) { return 1; };
    window.resize(1440, 960);
    window.show();
    wait(200);

    window.go("sheets", false);
    auto* sheets = window.findChild<SheetsPage*>();
    if (sheets) {
        sheets->editNote(id, 4);
        wait(300);
        if (sheets->visualEditor()) { sheets->visualEditor()->roll()->fit(); sheets->visualEditor()->selectNotes({4, 5}, 4); }
        wait(300);
        shootPage(window, "sheets_visual_selected");
        shootWidget(&window, "sheets_visual_selected_window");
        if (sheets->visualEditor()) sheets->visualEditor()->selectNotes({}, -1);
        wait(300);
        shootPage(window, "sheets_visual_none");
        sheets->setVisualMode(false);
        wait(200);
        shootPage(window, "sheets_text_editing");
        sheets->cancelEdit();
    }
    window.go("viewer", false);
    if (auto* v = qobject_cast<ViewerPage*>(window.page("viewer"))) {
        v->workspace()->setEditing(true);
        v->workspace()->selectNotes({3}, 3);
        wait(300);
        shootWidget(&window, "viewer_editing");
        v->workspace()->askLeave = [] { return 1; };
        v->workspace()->setEditing(false);
        v->workspace()->askLeave = {};
    }
    auto& ap = Autoplayer::instance();
    for (auto [mode, name] : {std::pair{Autoplayer::Mode::Manual, "manual"}, std::pair{Autoplayer::Mode::Automatic, "automatic"},
                              std::pair{Autoplayer::Mode::Natural, "natural"}}) {
        ap.setMode(mode);
        window.go("autoplayer", false);
        wait(200);
        shootWidget(&window, QStringLiteral("autoplayer_%1").arg(name));
    }
    ap.setMode(Autoplayer::Mode::Manual);
    if (FloaterWindow* f = FloaterManager::instance().open("pitch")) {
        f->present();
        wait(200);
        shootWidget(f, "floater_pitch");
        f->close();
    }
    if (FloaterWindow* f = FloaterManager::instance().open("current-sheet")) {
        f->present();
        wait(200);
        shootWidget(f, "floater_current_sheet");
        f->close();
    }

    if (Audio::NoteModel::available()) {
        const int rate = 44100;
        std::vector<float> song(size_t(rate * 8.5), 0.f);
        const int melody[] = {60, 62, 64, 65, 67, 65, 64, 62, 60, 64, 67, 72};
        for (int i = 0; i < 12; ++i) addTone(song, rate, 0.5 + i * 0.5, 0.42, melody[i]);
        for (int m : {48, 52, 55}) addTone(song, rate, 6.5, 1.6, m, 0.9);
        const QString wav = tmp + "/features/piece.wav";
        QDir().mkpath(tmp + "/features");
        CHECK(writeWav(wav, song, rate, 2));
        window.go("audio", false);
        auto* page = window.findChild<AudioReaderPage*>();
        if (page) page->setEngine(Audio::Engine::Legacy);
        if (page && page->startFile(wav, &err)) {
            QElapsedTimer clock;
            clock.start();
            while (page->view() == AudioReaderPage::View::Progress && clock.elapsed() < 120000) wait(20);
            wait(500);
            for (::Panel* p : page->findChildren<::Panel*>()) if (p->objectName() == "audioFinding" || p->objectName() == "audioBeat") p->setExpanded(false, false);
            wait(300);
            shootPage(window, "audio_review_closed");
            for (::Panel* p : page->findChildren<::Panel*>()) if (p->objectName() == "audioFinding") p->setExpanded(true, false);
            wait(300);
            shootPage(window, "audio_review_finding_open");
            for (::Panel* p : page->findChildren<::Panel*>()) if (p->objectName() == "audioBeat") p->setExpanded(true, false);
            wait(300);
            shootPage(window, "audio_review_both_open");
            window.resize(1000, 800);
            wait(300);
            shootPage(window, "audio_review_narrow");
            window.resize(1440, 960);
            page->closeReview();
        }
    }
}

static void testNoteAssistFeatures() {
    section("Note Assist: any wrong key put right, the case, right keys played for you, holding");
    using NaturalInput::compare;
    {
        NaturalInput::AssistSettings s;
        s.enabled = true;
        s.anyKey = true;
        QString from;
        CHECK_EQ(NaturalInput::assist("t", compare("t", "p", false), s, &from), QString("t"));
        CHECK_EQ(from, QString("p"));
        CHECK_EQ(NaturalInput::assist("qet", compare("qet", "qep", false), s, &from), QString("t"));
        CHECK_EQ(from, QString("p"));
        CHECK_EQ(NaturalInput::assist("qet", compare("qet", "qe", false), s, &from), QString("t"));
        CHECK(from.size() == 1 && from.at(0).isNull());
        s.anyKey = false;
        CHECK(NaturalInput::assist("t", compare("t", "p", false), s).isEmpty());
        NaturalMode d;
        CHECK(d.assist.anyKey && d.assist.ownKeys);
        NaturalMode m;
        m.assist.anyKey = false;
        m.assist.ownKeys = false;
        const NaturalMode back = NaturalMode::fromJson(m.toJson());
        CHECK(!back.assist.anyKey && !back.assist.ownKeys);
        QJsonObject old = d.toJson();
        QJsonObject a = old.value("assist").toObject();
        a.remove("anyKey");
        a.remove("ownKeys");
        old["assist"] = a;
        CHECK(NaturalMode::fromJson(old).assist.anyKey && NaturalMode::fromJson(old).assist.ownKeys);
    }

    auto& ap = Autoplayer::instance();
    auto& prefs = Preferences::instance();
    auto& sender = KeySender::instance();
    auto& kl = KeyListener::instance();
    sender.simulate = true;
    sender.sent.clear();
    ap.allowSelfTarget = true;
    ap.setMode(Autoplayer::Mode::Natural);
    QString err;
    QStringList made;
    auto load = [&](const QString& name, const QString& text) {
        const QString id = SheetStore::instance().create(name, text, &err);
        CHECK(ap.loadSheet(id, &err));
        made << id;
    };
    auto hookDown = [&kl](quint32 vk, quint32 mods = 0) {
        const bool held = kl.consume(vk, mods, true, false);
        natKeyDown(vk, mods);
        return held;
    };
    auto hookUp = [&kl](quint32 vk) {
        const bool held = kl.consume(vk, 0, false, false);
        natKeyUp(vk);
        return held;
    };
    NaturalMode nm;
    nm.assist.enabled = true;
    prefs.setNaturalMode(nm);

    load("Assist any key", "t y u [qe] E");
    CHECK(ap.start(&err));
    CHECK(hookDown('P') && hookUp('P'));
    wait(120);
    CHECK(ap.position() == 1 && ap.noteStatus(0) == Autoplayer::NoteStatus::Assisted && sender.sent == QStringList{"t"});
    wait(80);
    CHECK(!hookDown('Y') && !hookUp('Y'));
    CHECK(ap.position() == 2 && sender.sent == QStringList{"t"});
    wait(80);
    CHECK(hookDown('Z'));
    wait(120);
    CHECK(ap.position() == 3 && sender.sent == (QStringList{"t", "u"}) && sender.keysDown() == 1);
    wait(150);
    CHECK(sender.keysDown() == 1);
    CHECK(hookUp('Z') && sender.keysDown() == 0);
    wait(80);
    CHECK(!hookDown('Q'));
    CHECK(hookDown('Y'));
    wait(120);
    CHECK(ap.position() == 4 && ap.noteStatus(3) == Autoplayer::NoteStatus::Assisted && sender.sent == (QStringList{"t", "u", "e"}));
    CHECK(!hookUp('Q') && hookUp('Y'));
    wait(80);
    CHECK(hookDown('E') && hookUp('E'));
    wait(120);
    CHECK(ap.state() == Autoplayer::State::Finished && sender.sent == (QStringList{"t", "u", "e", "E"}));
    ap.stop();

    nm.ignoreCase = true;
    prefs.setNaturalMode(nm);
    sender.sent.clear();
    load("Assist case", "E t [Qe]");
    CHECK(ap.start(&err));
    CHECK(hookDown('E') && hookUp('E'));
    wait(120);
    CHECK(ap.position() == 1 && ap.noteStatus(0) == Autoplayer::NoteStatus::Correct && sender.sent == QStringList{"E"}
          && ap.lastHeard().kind == Autoplayer::Heard::Correct && ap.lastHeard().assisted == "E");
    wait(80);
    CHECK(hookDown('T', NaturalInput::Shift) && hookUp('T'));
    wait(120);
    CHECK(ap.position() == 2 && sender.sent == (QStringList{"E", "t"}));
    wait(80);
    CHECK(hookDown('Q') && !hookDown('E'));
    wait(40);
    CHECK(ap.state() == Autoplayer::State::Finished && sender.sent == (QStringList{"E", "t", "Q"}));
    hookUp('Q');
    hookUp('E');
    ap.stop();
    {
        NaturalMode off = nm;
        off.assist.enabled = false;
        prefs.setNaturalMode(off);
        CHECK(ap.start(&err));
        CHECK(!hookDown('E') && !hookUp('E'));
        wait(120);
        CHECK(ap.position() == 1 && sender.sent == (QStringList{"E", "t", "Q"}));
        ap.stop();
    }

    nm = NaturalMode{};
    nm.assist.enabled = true;
    nm.assist.ownKeys = false;
    prefs.setNaturalMode(nm);
    sender.sent.clear();
    load("Assist own keys", "[qe] t s");
    CHECK(ap.start(&err));
    CHECK(hookDown('Q') && hookDown('E'));
    wait(40);
    CHECK(ap.position() == 1 && ap.noteStatus(0) == Autoplayer::NoteStatus::Correct && sender.sent == (QStringList{"q", "e"}));
    CHECK(sender.keysDown() == 2);
    CHECK(hookUp('Q') && hookUp('E') && sender.keysDown() == 0);
    wait(80);
    CHECK(hookDown('R') && hookUp('R'));
    wait(120);
    CHECK(ap.position() == 2 && sender.sent == (QStringList{"q", "e", "t"}));
    ap.stop();

    nm = NaturalMode{};
    nm.assist.enabled = true;
    nm.assist.enforce = false;
    prefs.setNaturalMode(nm);
    sender.sent.clear();
    load("Assist ahead", "a s d");
    CHECK(ap.start(&err));
    CHECK(!hookDown('S') && !hookUp('S'));
    wait(120);
    CHECK(ap.position() == 2 && ap.noteStatus(0) == Autoplayer::NoteStatus::Skipped && ap.noteStatus(1) == Autoplayer::NoteStatus::Correct
          && sender.sent.isEmpty() && ap.lastHeard().kind == Autoplayer::Heard::Ahead);
    ap.stop();
    nm.assist.enforce = true;
    prefs.setNaturalMode(nm);
    CHECK(ap.start(&err));
    CHECK(hookDown('S') && hookUp('S'));
    wait(120);
    CHECK(ap.position() == 2 && ap.noteStatus(0) == Autoplayer::NoteStatus::Skipped && ap.noteStatus(1) == Autoplayer::NoteStatus::Correct
          && sender.sent == QStringList{"s"} && ap.lastHeard().kind == Autoplayer::Heard::Ahead);
    ap.stop();

    prefs.setNaturalMode(NaturalMode{});
    for (const QString& id : made) SheetStore::instance().remove(id);
    sender.simulate = false;
    sender.sent.clear();
    ap.allowSelfTarget = false;
    ap.setMode(Autoplayer::Mode::Manual);
}

static void testPlaybackModeFeatures() {
    section("Playback: no scheduling in Natural; Hold to play in Manual");
    auto& ap = Autoplayer::instance();
    auto& prefs = Preferences::instance();
    auto& sender = KeySender::instance();
    sender.simulate = true;
    sender.sent.clear();
    ap.allowSelfTarget = true;
    QString err;
    const QString id = SheetStore::instance().create("Hold to play test", "t y u i o p a s d f", &err);
    CHECK(ap.loadSheet(id, &err));

    CHECK(prefs.autoScheduling());
    ap.setMode(Autoplayer::Mode::Automatic);
    CHECK(ap.schedulingAllowed());
    CHECK(ap.scheduleStart(30, &err) && ap.scheduled());
    ap.setMode(Autoplayer::Mode::Natural);
    CHECK(!ap.scheduled() && !ap.schedulingAllowed());
    CHECK(!ap.scheduleStart(30, &err) && err.contains("Natural"));
    prefs.setStartDelaySec(20);
    CHECK(ap.start(&err) && ap.active() && !ap.scheduled());
    ap.stop();
    ap.setMode(Autoplayer::Mode::Manual);
    CHECK(!ap.schedulingAllowed() && !ap.scheduleStart(30, &err) && err.contains("Automatic"));
    CHECK(ap.start(&err) && ap.active() && !ap.scheduled());
    ap.stop();
    ap.setMode(Autoplayer::Mode::Automatic);
    CHECK(ap.start(&err) && !ap.active() && ap.scheduled());
    ap.cancelSchedule();
    prefs.setStartDelaySec(0);
    prefs.setAutoScheduling(false);
    CHECK(!ap.schedulingAllowed() && !ap.scheduleStart(10, &err) && err.contains("Scheduling"));
    prefs.setStartDelaySec(20);
    CHECK(ap.start(&err) && ap.active() && !ap.scheduled() && ap.countdown() == 0);
    ap.stop();
    prefs.setStartDelaySec(0);
    prefs.setAutoScheduling(true);
    CHECK(ap.schedulingAllowed());
    CHECK(Paths::settings().value("playback/schedulingVersion").toInt() == 2);

    ap.setMode(Autoplayer::Mode::Manual);
    const quint32 pauseVk = prefs.keys(Preferences::Action::Pause).value(0, Keys::kPause);
    CHECK(!prefs.manualHoldToPlay() && !prefs.holdToPlay(Preferences::PlaybackMode::Manual));
    CHECK(ap.start(&err));
    natKeyDown(pauseVk);
    natKeyUp(pauseVk);
    CHECK(ap.paused());
    ap.stop();
    prefs.setManualHoldToPlay(true);
    sender.sent.clear();
    CHECK(onDisk("playback/manualHoldToPlay").toBool() && prefs.holdToPlay(Preferences::PlaybackMode::Manual)
          && !prefs.holdToPlay(Preferences::PlaybackMode::Automatic));
    CHECK(ap.start(&err) && ap.position() == 0);
    natKeyDown(pauseVk);
    wait(20);
    CHECK(ap.holdPlaying() && ap.active() && ap.position() == 1);
    const int gap = std::max(60, ap.plan().notes.value(1).gapMs);
    wait(int(gap * 2.5));
    const int during = ap.position();
    CHECK(during >= 3 && ap.active());
    natKeyUp(pauseVk);
    CHECK(!ap.holdPlaying());
    const int stoppedAt = ap.position();
    wait(gap * 3);
    CHECK(ap.position() == stoppedAt && ap.active());
    natKeyDown(prefs.keys(Preferences::Action::Trigger).first());
    natKeyUp(prefs.keys(Preferences::Action::Trigger).first());
    CHECK(ap.position() == stoppedAt + 1);
    natKeyDown(pauseVk);
    wait(20);
    CHECK(ap.position() == stoppedAt + 2 && ap.holdPlaying());
    natKeyDown(pauseVk, 0, true);
    CHECK(ap.position() == stoppedAt + 2);
    wait(gap * 12 + 200);
    if (ap.state() != Autoplayer::State::Finished) std::printf("  FAILINFO state %d at %d of %d, holding %d, gap %d, %d sent\n", int(ap.state()), ap.position(), ap.total(), int(ap.holdPlaying()), gap, int(sender.sent.size()));
    CHECK(ap.state() == Autoplayer::State::Finished && !ap.holdPlaying());
    natKeyUp(pauseVk);
    ap.stop();
    if (sender.sent.size() != 10) std::printf("  FAILINFO %d notes sent of 10\n", int(sender.sent.size()));
    CHECK(sender.sent.size() == 10);
    prefs.setManualHoldToPlay(false);

    SheetStore::instance().remove(id);
    sender.simulate = false;
    sender.sent.clear();
    ap.allowSelfTarget = false;
}

static void testSheetEditFeatures(const QString& tmp) {
    Q_UNUSED(tmp);
    section("Editing: the whole sheet transposed and moved by octaves; the Sheets editing layout");
    using namespace Notation;
    {
        const QString text = QStringLiteral("t [tu] {ty[uo]} - | e\n  r  [qw]");
        int folded = -1, merged = -1;
        QString err;
        const QString up = shiftText(text, 1, false, &folded, &merged, &err);
        CHECK(err.isEmpty() && folded == 0 && merged == 0);
        CHECK_EQ(up, QStringLiteral("T [Ti] {TY[iO]} - | E\n  t  [QW]"));
        CHECK_EQ(shiftText(up, -1, false), text);
        CHECK_EQ(shiftText(text, 12, false), QStringLiteral("s [sf] {sd[fh]} - | p\n  a  [io]"));
        CHECK_EQ(shiftText(text, 0, false), text);
        const QString high = QStringLiteral("m [vm] b");
        CHECK_EQ(shiftText(high, 1, false, nullptr, nullptr, &err), high);
        CHECK(err.contains("above the keyboard") && err.contains("m"));
        CHECK_EQ(shiftText(high, 1, true, &folded, &merged), QStringLiteral("L [VL] B"));
        CHECK(folded == 2);
        CHECK_EQ(shiftText(QStringLiteral("[lm]"), 1, true, &folded, &merged), QStringLiteral("[L]"));
        CHECK(folded == 1 && merged == 1);
        CHECK(shiftRange(QStringLiteral("t y")) == qMakePair(-pitchOf('t'), keyCount() - 1 - pitchOf('y')));
        CHECK(shiftRange(QStringLiteral("| - |")) == qMakePair(0, 0));
        const NoteEdit::Result r = NoteEdit::shiftSheet(QStringLiteral("t y"), 0, 2, false);
        CHECK(r.ok && r.text == "y u" && r.map == (QVector<int>{0, 1}));
        const NoteEdit::Result bad = NoteEdit::shiftSheet(high, 0, 1, false);
        CHECK(!bad.ok && bad.error.contains("Keep transposed notes in range"));
    }
    QString err;
    auto& prefs = Preferences::instance();
    const bool keep = prefs.keepInRange();
    const QString id = SheetStore::instance().create("Transpose test", "t [tu] {yu}\n| o p |", &err);
    CHECK(!id.isEmpty() && Autoplayer::instance().loadSheet(id, &err));
    MainWindow window;
    window.askRecover = [](const RecoveryDraft&) { return 1; };
    window.resize(1440, 960);
    window.show();
    wait(150);

    window.go("sheets", false);
    auto* sheets = window.findChild<SheetsPage*>();
    CHECK(sheets && sheets->pitchButton());
    if (sheets && sheets->pitchButton()) {
        sheets->openSheet(id);
        CHECK(sheets->beginEdit());
        wait(60);
        SheetPitchButton* pitch = sheets->pitchButton();
        CHECK(pitch->isVisible() && pitch->text() == "Transpose sheet");
        auto* editor = sheets->findChild<SheetEditor*>();
        QString before;
        for (SheetEditor* e : sheets->findChildren<SheetEditor*>()) if (!e->isReadOnly() || e->isVisible()) { editor = e; break; }
        CHECK(editor);
        if (editor) {
            before = editor->toPlainText();
            CHECK(pitch->transposeBy(2));
            CHECK_EQ(editor->toPlainText(), shiftText(before, 2, false));
            CHECK(pitch->text().contains("+2") && pitch->semitonesMoved() == 2);
            CHECK(pitch->octaveBy(-1));
            CHECK_EQ(editor->toPlainText(), shiftText(before, -10, false));
            editor->undo();
            CHECK_EQ(editor->toPlainText(), shiftText(before, 2, false));
            editor->redo();
            CHECK(pitch->moveBack());
            CHECK_EQ(editor->toPlainText(), before);
            CHECK(pitch->semitonesMoved() == 0 && pitch->octavesMoved() == 0);
            sheets->setVisualMode(true);
            wait(60);
            CHECK(pitch->transposeBy(1));
            CHECK_EQ(editor->toPlainText(), shiftText(before, 1, false));
            CHECK(sheets->visualEditor() && sheets->visualEditor()->document()->state().text == editor->toPlainText());
            prefs.setKeepInRange(false);
            CHECK(!pitch->canMove(60) && pitch->canMove(1) && !pitch->octaveBy(5));
            prefs.setKeepInRange(true);
            CHECK(pitch->canMove(60));
            sheets->setVisualMode(false);
            CHECK(sheets->saveEdit());
            CHECK_EQ(SheetStore::instance().find(id)->text, shiftText(before, 1, false));
            CHECK(!pitch->isVisible());
        }
    }

    window.go("viewer", false);
    auto* vp = qobject_cast<ViewerPage*>(window.page("viewer"));
    if (vp) {
        NoteWorkspace* ws = vp->workspace();
        auto* pitch = ws->findChild<SheetPitchButton*>();
        CHECK(pitch && !pitch->isVisible());
        ws->setEditing(true);
        wait(60);
        CHECK(pitch && pitch->isVisible());
        ws->selectNotes({1}, 1);
        ws->editSelection([](NoteOverride& o) { o.holdMs = 222; }, "hold");
        const QString text = ws->document()->state().text;
        CHECK(ws->shiftSheet(12));
        const QString moved = ws->document()->state().text;
        CHECK_EQ(moved, shiftText(text, 12, true));
        const QStringList ids = NoteEdit::idsFor(moved, prefs.pitchShift());
        const DocState st = ws->document()->state();
        const DelayProfile& prof = Autoplayer::instance().automatic() ? st.automatic : st.manual;
        CHECK(ids.size() > 1 && prof.notes.value(ids[1]).holdMs == 222);
        CHECK(ws->undo() && ws->document()->state().text == text);
        ws->askLeave = [] { return 1; };
        ws->setEditing(false);
        ws->askLeave = {};
    }
    prefs.setKeepInRange(keep);

    if (sheets) {
        window.go("sheets", false);
        sheets->editNote(id, 2);
        wait(200);
        NoteWorkspace* ws = sheets->visualEditor();
        if (ws) {
            ws->selectNotes({2, 3}, 2);
            wait(250);
            auto* roll = ws->roll();
            auto* side = ws->findChild<QWidget*>("noteSidePanel");
            auto* panel = ws->findChild<QWidget*>("noteSettingsPanel");
            CHECK(roll && side && panel);
            if (roll && side && panel) {
                const QPoint rollBottom = roll->mapTo(ws, QPoint(0, roll->height()));
                const QPoint sideTop = side->mapTo(ws, QPoint(0, 0));
                const int gap = sideTop.y() - rollBottom.y();
                CHECK(gap >= 0 && gap < 90);
                if (gap >= 90) std::printf("  FAILINFO gap between the notes and the note panel: %d px\n", gap);
                for (int i = 0; i < 60 && panel->height() < 200; ++i) wait(25);
                CHECK(panel->height() >= 200);
                if (panel->height() < 200) std::printf("  FAILINFO note panel height %d\n", panel->height());
            }
            shootPage(window, "after_sheets_visual_selected");
        }
        sheets->cancelEdit();
    }
    SheetStore::instance().remove(id);
}

static void testMidiTranscribeFeatures(const QString& tmp) {
    section("MIDI Importer: a page of its own; MIDI files into sheets; damaged files said plainly");
    QDir().mkpath(tmp + "/midi");
    {
        QFile f(QStringLiteral(SHHH_SOURCE_DIR) + "/tests/data/transcribe/simple-melody.mid");
        CHECK(f.open(QIODevice::ReadOnly));
        const QByteArray good = f.readAll();
        Midi::File m;
        QString why;
        CHECK(Midi::parse(good, &m, &why) && !m.notes.isEmpty());
        CHECK(!Midi::parse(QByteArray("hello there, not midi"), &m, &why) && why.contains("isn't a MIDI file"));
        CHECK(!Midi::parse(good.left(30), &m, &why) && !why.isEmpty());
        QByteArray bad = good;
        const qsizetype trk = bad.indexOf("MTrk");
        if (trk > 0 && bad.size() > trk + 12) {
            bad[trk + 8] = 0x00;
            bad[trk + 9] = char(0xFF);
            bad[trk + 10] = 0x51;
            bad[trk + 11] = char(0x7F);
            CHECK(!Midi::parse(bad, &m, &why) && !why.isEmpty());
        }
        QRandomGenerator rng(7);
        int read = 0, refused = 0;
        for (int i = 0; i < 3000; ++i) {
            QByteArray d = good;
            const int changes = 1 + int(rng.bounded(6));
            for (int c = 0; c < changes; ++c) d[int(rng.bounded(int(d.size())))] = char(rng.bounded(256));
            if (rng.bounded(4) == 0) d.truncate(int(rng.bounded(int(d.size()))));
            Midi::File out;
            QString e;
            if (Midi::parse(d, &out, &e)) {
                ++read;
                Midi::Options o;
                const Midi::Conversion conv = Midi::convert(out, o, "fuzz.mid");
                Q_UNUSED(conv);
            } else {
                ++refused;
                CHECK(!e.isEmpty() || false);
            }
        }
        CHECK(read + refused == 3000);
        std::printf("  (3000 damaged copies: %d still read, %d refused with a reason)\n", read, refused);
    }
    MainWindow window;
    window.askRecover = [](const RecoveryDraft&) { return 1; };
    window.resize(1440, 960);
    window.show();
    wait(150);
    CHECK(window.sidebar()->item("midi") && window.sidebar()->item("midi")->text() == "MIDI Importer");
    CHECK(window.sidebar()->item("transcribe") && window.sidebar()->item("transcribe")->text() == "PDF Transcriber");
    CHECK(MainWindow::digitForPage("midi") == -1 && MainWindow::pageForDigit(4) == "library");
    window.go("transcribe", false);
    wait(60);
    if (auto* pdf = window.findChild<TranscribePage*>()) {
        CHECK(pdf->title() == "PDF Transcriber");
        bool midiIn = false, pdfDrop = false;
        for (QLabel* l : pdf->findChildren<QLabel*>()) {
            midiIn |= l->text().contains("A MIDI file") || l->text().contains("or a MIDI file") || l->text().contains(".mid)");
            pdfDrop |= l->text() == "Drop a PDF of piano sheet music here";
        }
        for (Button* b : pdf->findChildren<Button*>()) midiIn |= b->text().contains("Choose MIDI");
        CHECK(!midiIn && pdfDrop && pdf->findChild<Button*>("transcribeChoosePdf"));
    }
    CHECK(window.palette()->runId("page:midi") && window.current() == "midi");
    auto* page = window.findChild<MidiImporterPage*>();
    CHECK(page && page->isVisible() && page->view() == MidiImporterPage::View::Start && page->title() == "MIDI Importer");
    if (!page) return;
    CHECK(page->findChild<Button*>("midiChoose") && page->findChild<::Panel*>("midiSettings") && page->findChild<::Panel*>("midiHistory"));
    if (auto* drums = page->findChild<Toggle*>("midiDefaultDrums")) {
        drums->click();
        CHECK(Paths::settings().value("midi/skipPercussion").toBool() == drums->isChecked());
        drums->click();
    }
    const QString src = QStringLiteral(SHHH_SOURCE_DIR) + "/tests/data/transcribe/";
    int made = 0;
    for (const QString& name : {QStringLiteral("simple-melody.mid"), QStringLiteral("dense-chords.mid"), QStringLiteral("separate-hands.mid"),
                                QStringLiteral("meters-tempi.mid"), QStringLiteral("tempo-marks.mid")}) {
        QString err;
        CHECK(page->openFile(src + name, &err));
        CHECK(page->view() == MidiImporterPage::View::File && page->importView()->loaded());
        auto* fileName = page->findChild<QLabel*>("midiFileName");
        CHECK(fileName && fileName->isVisible() && fileName->text() == name);
        CHECK(page->findChild<SheetEditor*>("midiPreview") && !page->findChild<SheetEditor*>("midiPreview")->toPlainText().isEmpty());
        if (made == 0) shootPage(window, "after_midi_importer_file");
        auto* import = page->findChild<Button*>("midiImport");
        CHECK(import && import->isVisible());
        if (import) import->click();
        CHECK(page->view() == MidiImporterPage::View::Start);
        const SheetEntry* e = SheetStore::instance().find(page->lastSheet());
        CHECK(e && !e->text.isEmpty() && !e->timing.isEmpty());
        if (!e) continue;
        ++made;
        Midi::File f;
        CHECK(Midi::parseFile(src + name, &f, &err));
        const Notation::Sheet sheet = Notation::parse(e->text);
        CHECK(sheet.errorCount() == 0 && !sheet.events.isEmpty());
        CHECK(Autoplayer::instance().loadSheet(e->id, &err) && Autoplayer::instance().hasSourceTiming());
        const double planned = Autoplayer::instance().plan().totalMs / 1000.0;
        CHECK(planned > 0 && std::abs(planned - f.seconds()) < std::max(2.0, f.seconds() * 0.2));
        auto* card = page->findChild<Card*>("midiResult");
        CHECK(card && card->isVisible() && page->findChild<QLabel*>("midiResultText")->text().contains(name));
        CHECK(page->historySheets().value(0) == e->id);
    }
    CHECK(made == 5 && page->historySheets().size() == 5);
    CHECK(!page->findChildren<QWidget*>("midiHistoryRow").isEmpty());
    {
        const QString before = page->lastSheet();
        const int sheets = int(SheetStore::instance().all().size());
        QString err;
        CHECK(page->openFile(src + "rhythms.mid", &err));
        auto* close = page->findChild<Button*>("midiCancel");
        CHECK(close && close->text() == "Close");
        if (close) close->click();
        CHECK(page->view() == MidiImporterPage::View::Start && page->lastSheet() == before
              && int(SheetStore::instance().all().size()) == sheets);
    }
    {
        QString err;
        CHECK(!page->openFile(tmp + "/midi/none.mid", &err) && err.contains("isn't there"));
        QFile junk(tmp + "/midi/junk.mid");
        CHECK(junk.open(QIODevice::WriteOnly));
        junk.write("this is text pretending to be midi");
        junk.close();
        CHECK(!page->openFile(junk.fileName(), &err) && err.contains("can't be read") && err.contains("isn't a MIDI file"));
        CHECK(page->findChild<Card*>("midiError")->isVisible() && page->findChild<QLabel*>("midiErrorText")->text() == err);
        QFile cut(tmp + "/midi/cut.mid");
        QFile good(src + "simple-melody.mid");
        CHECK(good.open(QIODevice::ReadOnly) && cut.open(QIODevice::WriteOnly));
        cut.write(good.read(40));
        cut.close();
        CHECK(!page->openFile(cut.fileName(), &err) && err.contains("can't be read") && page->view() == MidiImporterPage::View::Start);
    }
    {
        QMimeData mime;
        mime.setUrls({QUrl::fromLocalFile(src + "simple-melody.mid")});
        QDragEnterEvent enter(QPoint(60, 60), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(page->viewport(), &enter);
        CHECK(enter.isAccepted());
        QDropEvent drop(QPointF(60, 60), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(page->viewport(), &drop);
        CHECK(page->view() == MidiImporterPage::View::File);
        page->closeFile();
    }
    {
        MidiImportDialog dlg(src + "simple-melody.mid", &window);
        CHECK(dlg.loaded() && dlg.view() && dlg.conversion().events > 0);
        MidiImportDialog bad(tmp + "/midi/junk.mid", &window);
        CHECK(!bad.loaded() && !bad.error().isEmpty());
    }
    shootPage(window, "after_midi_importer");
}

static void testSheetTextFeatures() {
    section("Dropped text: sheets recognized, other text refused; the Current sheet floater's Interactive mode");
    using SheetText::recognize;
    using SheetText::isNotationLine;
    CHECK(isNotationLine("t y u i o p") && isNotationLine("[tu] i o | o i u y") && isNotationLine("{tuo} [6e] 8 0"));
    CHECK(isNotationLine("tyuio pasdf ghjkl") && isNotationLine("e e e r t t r e w q q w e") && isNotationLine("[qet]"));
    CHECK(isNotationLine("tu io pa"));
    CHECK(isNotationLine("T y Y - i O"));
    CHECK(!isNotationLine("T y U - i O"));
    CHECK(!isNotationLine("hello world") && !isNotationLine("Fur Elise - Beethoven") && !isNotationLine("Verse 1:"));
    CHECK(!isNotationLine("Arranged by John Smith") && !isNotationLine("This is a sentence, with words.") && !isNotationLine("Tempo: 120 bpm"));
    CHECK(!isNotationLine("I love this song") && !isNotationLine("") && !isNotationLine("   "));
    {
        const auto r = recognize("Fur Elise\nby Beethoven\n\no p o p o u y t\n[6e] r t y | u i o\n\nVerse 2:\nt y u");
        CHECK(r.kind == SheetText::Recognized::Notation && r.name == "Fur Elise" && r.notes >= 15 && r.errors == 0);
        CHECK(!r.text.contains("Beethoven") && !r.text.contains("Verse") && r.text.contains("[6e]") && r.linesLeftOut == 2);
    }
    {
        const auto r = recognize("[tu] i o {asd}");
        CHECK(r.ok() && r.name.isEmpty() && r.notes == 4 && r.text == "[tu] i o {asd}");
    }
    {
        const auto r = recognize("[tu i o");
        CHECK(r.ok() && r.errors == 1);
    }
    {
        const auto r = recognize("Dear friend,\nThank you for the lovely evening. We should meet again soon!\nBest wishes, Sam");
        CHECK(!r.ok() && r.reason.contains("words"));
    }
    CHECK(!recognize("").ok() && !recognize("....  ;;; ???").ok() && recognize("....  ;;; ???").reason.contains("no piano notes"));
    CHECK(!recognize("https://example.com/sheets/song").ok());
    CHECK(!recognize("{\"name\": \"x\", \"value\": 3}").ok() && recognize("{\"a\":1}").reason.contains("not a shhh sheet"));
    {
        const QJsonObject o{{"format", "shhh-sheet"}, {"version", 1}, {"name", "From JSON"}, {"text", "[tu] i o"}, {"author", "Me"}};
        const auto r = recognize(QString::fromUtf8(QJsonDocument(o).toJson()));
        CHECK(r.kind == SheetText::Recognized::ShhhSheet && r.name == "From JSON" && r.notes == 3);
        const QJsonObject newer{{"format", "shhh-sheet"}, {"version", 9}, {"text", "t"}};
        CHECK(!recognize(QString::fromUtf8(QJsonDocument(newer).toJson())).ok());
    }
    CHECK(recognize("{tuo} y u").kind == SheetText::Recognized::Notation);

    MainWindow window;
    window.askRecover = [](const RecoveryDraft&) { return 1; };
    window.resize(1440, 960);
    window.show();
    wait(150);
    window.go("sheets", false);
    auto* sheets = window.findChild<SheetsPage*>();
    if (sheets) {
        const int before = int(SheetStore::instance().all().size());
        const QString id = sheets->dropText("My dropped song\n[tu] i o | p o i u\ny t r e");
        const SheetEntry* e = SheetStore::instance().find(id);
        CHECK(e && e->name == "My dropped song" && e->text == "[tu] i o | p o i u\ny t r e");
        CHECK(int(SheetStore::instance().all().size()) == before + 1);
        CHECK(sheets->findChild<SheetEditor*>() && sheets->findChild<SheetEditor*>()->toPlainText() == e->text);
        CHECK(sheets->dropText("Just a few words about nothing at all").isEmpty());
        CHECK(int(SheetStore::instance().all().size()) == before + 1);
        QMimeData mime;
        mime.setText("[qe] t y | u i");
        QDragEnterEvent enter(QPoint(50, 50), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(sheets->viewport(), &enter);
        CHECK(enter.isAccepted() && sheets->findChild<QLabel*>("sheetsDropText")->text().contains("recognized"));
        QDropEvent drop(QPointF(50, 50), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(sheets->viewport(), &drop);
        wait(80);
        CHECK(int(SheetStore::instance().all().size()) == before + 2);
        const QJsonObject o{{"format", "shhh-sheet"}, {"version", 1}, {"name", "JSON drop"}, {"text", "t y u"}, {"author", "Somebody"}};
        const QString jid = sheets->dropText(QString::fromUtf8(QJsonDocument(o).toJson()));
        const SheetEntry* j = SheetStore::instance().find(jid);
        CHECK(j && j->name == "JSON drop" && j->author == "Somebody" && j->text == "t y u");
        for (const QString& x : {id, jid}) SheetStore::instance().remove(x);
    }

    QString err;
    const QString sid = SheetStore::instance().create("Interactive test", "t y u i o p\n[as] d f", &err);
    auto& ap = Autoplayer::instance();
    ap.setMode(Autoplayer::Mode::Manual);
    CHECK(ap.loadSheet(sid, &err));
    if (FloaterWindow* f = FloaterManager::instance().open("current-sheet")) {
        f->present();
        wait(120);
        auto* view = f->findChild<CurrentSheetView*>("currentSheetView");
        auto* toggle = f->findChild<IconButton*>("currentSheetInteractive");
        CHECK(view && toggle && !view->interactive() && view->testAttribute(Qt::WA_TransparentForMouseEvents));
        if (view && toggle) {
            toggle->click();
            CHECK(view->interactive() && !view->testAttribute(Qt::WA_TransparentForMouseEvents) && toggle->isChecked());
            CHECK(Paths::settings().value(QStringLiteral("floaters/%1/interactive").arg(f->instanceId())).toBool());
            wait(50);
            const QRectF r = view->noteRect(4);
            CHECK(!r.isNull() && view->noteAt(r.center()) == 4 && view->noteAt(QPointF(-5, -5)) == -1);
            QMouseEvent move(QEvent::MouseMove, r.center(), view->mapToGlobal(r.center()), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(view, &move);
            CHECK(view->hovered() == 4 && view->toolTip().contains("Note 5"));
            auto* tag = f->findChild<QWidget*>("currentSheetModeTag");
            CHECK(tag && tag->isVisible());
            const int before = ap.position();
            clickAt(view, r.center());
            CHECK(view->selection() == QList<int>{4} && ap.position() == before);
            const QPointF chord = view->noteRect(6).center();
            QMouseEvent shiftPress(QEvent::MouseButtonPress, chord, view->mapToGlobal(chord), Qt::LeftButton, Qt::LeftButton, Qt::ShiftModifier);
            QApplication::sendEvent(view, &shiftPress);
            QMouseEvent shiftRelease(QEvent::MouseButtonRelease, chord, view->mapToGlobal(chord), Qt::LeftButton, Qt::NoButton, Qt::ShiftModifier);
            QApplication::sendEvent(view, &shiftRelease);
            CHECK(view->selection() == (QList<int>{4, 5, 6}) && view->selectionText() == "o p [as]");
            const QPointF one = view->noteRect(1).center();
            QMouseEvent ctrlPress(QEvent::MouseButtonPress, one, view->mapToGlobal(one), Qt::LeftButton, Qt::LeftButton, Qt::ControlModifier);
            QApplication::sendEvent(view, &ctrlPress);
            QMouseEvent ctrlRelease(QEvent::MouseButtonRelease, one, view->mapToGlobal(one), Qt::LeftButton, Qt::NoButton, Qt::ControlModifier);
            QApplication::sendEvent(view, &ctrlRelease);
            CHECK(view->selection() == (QList<int>{1, 4, 5, 6}));
            shootWidget(f, "after_floater_current_sheet_interactive");
            QMouseEvent dbl(QEvent::MouseButtonDblClick, r.center(), view->mapToGlobal(r.center()), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(view, &dbl);
            CHECK(ap.position() == 4 && ap.inSession());
            ap.stop();
            const QPoint floaterAt = f->pos();
            clickAt(view, view->noteRect(2).center());
            CHECK(f->pos() == floaterAt);
            toggle->click();
            CHECK(!view->interactive() && view->testAttribute(Qt::WA_TransparentForMouseEvents) && view->selection().isEmpty() && !tag->isVisible());
        }
        QMimeData mime;
        mime.setText("Floater song\nq w e r | t y");
        QDragEnterEvent enter(QPoint(40, 60), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(f, &enter);
        CHECK(enter.isAccepted());
        QDropEvent drop(QPointF(40, 60), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(f, &drop);
        wait(120);
        CHECK(ap.sheetName() == "Floater song");
        const QString loaded = ap.sheetId();
        shootWidget(f, "after_floater_current_sheet");
        f->close();
        if (!loaded.isEmpty() && loaded != sid) SheetStore::instance().remove(loaded);
    }
    SheetStore::instance().remove(sid);
}

static void testVisualizerFeatures() {
    section("Piano Visualizer: the page, key styles, glow, keys held for their notes, the preview, one look with the floaters");
    auto& ap = Autoplayer::instance();
    auto& sk = SoundingKeys::instance();
    auto& sender = KeySender::instance();
    const ViewerStyle saved = ViewerStyle::current();
    QString err;
    const QString id = SheetStore::instance().create("Visualizer test", "t [uo] {asd} y\np - [qe] r", &err);
    CHECK(ap.loadSheet(id, &err));
    MainWindow window;
    window.askRecover = [](const RecoveryDraft&) { return 1; };
    window.resize(1440, 960);
    window.show();
    wait(150);
    CHECK(window.sidebar()->item("piano") && window.sidebar()->item("piano")->text() == "Piano Visualizer");
    const QStringList order = MainWindow::pageOrder();
    CHECK(order.indexOf("piano") == order.indexOf("viewer") + 1);
    CHECK(MainWindow::digitForPage("piano") == -1 && MainWindow::pageForDigit(2) == "viewer" && MainWindow::pageForDigit(3) == "humanizer");
    CHECK(window.palette()->runId("page:piano") && window.current() == "piano");
    auto* page = window.findChild<PianoVisualizerPage*>();
    CHECK(page && page->piano() && page->piano()->isVisible());
    if (!page) return;
    PianoKeyboard* piano = page->piano();
    wait(100);
    CHECK(piano->height() >= 380 && !piano->stripRect().isEmpty() && piano->keysRect().bottom() <= piano->stripRect().top() + 0.5);

    FloaterWindow* floater = FloaterManager::instance().open("piano");
    CHECK(floater);
    PianoKeyboard* small = floater ? floater->findChild<PianoKeyboard*>("floaterPiano") : nullptr;
    if (floater) { floater->present(); wait(100); }
    auto* styleBox = page->findChild<Dropdown*>("pianoKeyStyle");
    CHECK(styleBox);
    QImage looks[5];
    const PianoLayout L = piano->layout();
    for (int s = 0; s < 5 && styleBox; ++s) {
        styleBox->setCurrent(ViewerStyle::keyStyleNames()[s]);
        wait(40);
        CHECK(ViewerStyle::current().keyStyle == ViewerStyle::KeyStyle(s) && Paths::settings().value("piano/keyStyle").toInt() == s);
        looks[s] = piano->grab(piano->keysRect().toAlignedRect()).toImage();
        if (small) {
            CHECK(small->grab().toImage().size().isValid());
        }
    }
    int distinct = 0;
    for (int a = 0; a < 5; ++a) {
        bool unique = true;
        for (int b = 0; b < a; ++b) unique &= looks[a] != looks[b];
        distinct += unique;
    }
    CHECK(distinct == 5);
    styleBox->setCurrent(ViewerStyle::keyStyleNames()[0]);
    wait(30);
    if (small) {
        const QImage a = piano->grab(piano->keysRect().toAlignedRect()).toImage();
        const PianoLayout sl = small->layout();
        const QImage b = small->grab(small->keysRect().toAlignedRect()).toImage();
        const int pitch = Notation::pitchOf('t');
        const QColor ca = a.pixelColor(int(L.center(pitch)), 12), cb = b.pixelColor(int(sl.center(pitch)), 12);
        CHECK(std::abs(ca.red() - cb.red()) + std::abs(ca.green() - cb.green()) + std::abs(ca.blue() - cb.blue()) < 30);
    }
    if (auto* glow = page->findChild<Toggle*>("pianoGlow")) {
        glow->click();
        CHECK(!ViewerStyle::current().glow && !Paths::settings().value("piano/glow").toBool());
        glow->click();
        CHECK(ViewerStyle::current().glow);
    }
    if (auto* intensity = page->findChild<ValueControl*>("pianoGlowIntensity")) {
        intensity->setValue(90, true);
        CHECK(ViewerStyle::current().glowIntensity == 90);
    }
    {
        ViewerStyle v = ViewerStyle::current();
        v.whiteKeyColor = QColor("#334455");
        v.save();
        wait(30);
        const QImage img = piano->grab(piano->keysRect().toAlignedRect()).toImage();
        const QColor c = img.pixelColor(int(L.center(Notation::pitchOf('t'))), img.height() - 8);
        CHECK(std::abs(c.red() - 0x33) < 40 && std::abs(c.blue() - 0x55) < 40);
        auto* back = page->findChild<Button*>("pianoWhiteKeysReset");
        CHECK(back && back->isVisible());
    }
    if (auto* reset = page->findChild<Button*>("pianoResetLook")) {
        reset->click();
        const ViewerStyle d;
        CHECK(!ViewerStyle::current().whiteKeyColor.isValid() && ViewerStyle::current().glowIntensity == d.glowIntensity
              && ViewerStyle::current().keyStyle == ViewerStyle::Realistic);
    }

    sender.simulate = true;
    sk.clear();
    {
        CHECK(ViewerStyle::current().keyHold == ViewerStyle::NoteLength);
        const int len = PianoKeys::soundingMs(ap.plan(), 0);
        CHECK(len >= 120);
        sender.press("t", 30);
        emit ap.noteStarted(0);
        wait(len / 2);
        CHECK(sk.isActive(Notation::pitchOf('t')));
        CHECK(!sk.easing());
        wait(len / 2 + 200);
        CHECK(!sk.isActive(Notation::pitchOf('t')));
        ViewerStyle v = ViewerStyle::current();
        v.keyHold = ViewerStyle::KeyDown;
        v.save();
        sender.press("t", 30);
        emit ap.noteStarted(0);
        wait(130);
        CHECK(!sk.isActive(Notation::pitchOf('t')));
        v.keyHold = ViewerStyle::NoteLength;
        v.save();
        sender.press("y", 30);
        emit ap.noteStarted(3);
        wait(40);
        CHECK(sk.isActive(Notation::pitchOf('y')));
        emit ap.stateChanged(Autoplayer::State::Stopped);
        wait(120);
        CHECK(!sk.isActive(Notation::pitchOf('y')));
    }
    wait(300);
    CHECK(!sk.easing());

    {
        sender.sent.clear();
        auto& pv = PianoPreview::instance();
        CHECK(!pv.playing());
        CHECK(pv.start(0, &err) && pv.playing());
        wait(60);
        CHECK(!sk.active().isEmpty() && sender.sent.isEmpty());
        CHECK(page->findChild<Button*>("pianoPreview")->text() == "Stop preview");
        CHECK(!page->nowPlaying().isEmpty());
        const double t0 = pv.nowMs();
        wait(200);
        CHECK(pv.nowMs() > t0 + 150);
        ap.allowSelfTarget = true;
        CHECK(ap.start(&err));
        CHECK(!pv.playing());
        ap.stop();
        CHECK(pv.start(0, &err));
        const qint64 total = ap.plan().totalMs;
        QElapsedTimer clock;
        clock.start();
        while (pv.playing() && clock.elapsed() < total + 3000) wait(30);
        CHECK(!pv.playing() && sender.sent.isEmpty());
        wait(250);
        CHECK(sk.active().isEmpty());
        ap.allowSelfTarget = false;
    }
    if (auto* bpm = page->findChild<NumberField*>("pianoBpm")) {
        const int before = ap.bpm();
        if (before > 0 && bpm->isVisible()) {
            bpm->setValue(before * 2);
            CHECK(Preferences::instance().speedPercent() >= 190 && Preferences::instance().speedPercent() <= 210);
            Preferences::instance().setSpeedPercent(100);
        }
    }
    shootPage(window, "after_piano_visualizer");
    {
        sender.press("tuoqe", 2500);
        emit ap.noteStarted(1);
        wait(120);
        for (int s : {0, 2, 3}) {
            ViewerStyle v = ViewerStyle::current();
            v.keyStyle = ViewerStyle::KeyStyle(s);
            v.save();
            wait(60);
            shootWidget(page->findChild<Card*>("pianoVisualizerCard"), QStringLiteral("after_piano_style_%1").arg(ViewerStyle::keyStyleNames()[s].toLower()));
        }
        if (floater) shootWidget(floater, "after_piano_floater");
        sender.releaseAll();
    }
    if (floater) floater->close();
    sender.simulate = false;
    sender.sent.clear();
    saved.save();
    sk.clear();
    SheetStore::instance().remove(id);
}

static void testLayoutFeatures(const QString& tmp) {
    section("Layouts that keep their shape: the Transpose floater, Audio Reader's sheet, checkable buttons");
    if (FloaterWindow* f = FloaterManager::instance().open("pitch")) {
        f->present();
        wait(80);
        const QSize size = f->size();
        CHECK(f->minimumSize() == f->maximumSize() && size == QSize(280, 170));
        f->resize(600, 400);
        wait(30);
        CHECK(f->size() == size);
        auto* grip = f->findChild<QSizeGrip*>();
        CHECK(!grip || !grip->isVisible());
        for (QWidget* w : f->findChildren<QWidget*>())
            if (w->isVisible() && w->window() == f && !qobject_cast<QSizeGrip*>(w))
                CHECK(w->height() >= std::min(w->minimumSizeHint().height(), w->sizeHint().height()) - 1 || w->sizeHint().height() <= 0);
        shootWidget(f, "after_floater_pitch");
        f->close();
    }
    {
        Button plain("Loop section", "repeat", Button::Ghost, true);
        plain.setCheckable(true);
        plain.resize(plain.sizeHint());
        const QImage off = plain.grab().toImage();
        plain.setChecked(true);
        const QImage on = plain.grab().toImage();
        CHECK(off != on);
        Button box("Hold to play", {}, Button::Ghost, true);
        box.setCheckStyle(true);
        CHECK(box.isCheckable() && box.sizeHint().width() > Button("Hold to play", {}, Button::Ghost, true).sizeHint().width());
        box.resize(box.sizeHint());
        const QImage boxOff = box.grab().toImage();
        box.setChecked(true);
        CHECK(box.grab().toImage() != boxOff);
    }
    {
        MainWindow window;
        window.askRecover = [](const RecoveryDraft&) { return 1; };
        window.resize(1440, 960);
        window.show();
        wait(100);
        auto& ap = Autoplayer::instance();
        auto& prefs = Preferences::instance();
        window.go("autoplayer", false);
        auto* hold = window.findChild<Toggle*>("holdToRun");
        auto* holdLabel = window.findChild<QLabel*>("holdToRunLabel");
        CHECK(hold && holdLabel && !window.findChild<Button*>("holdToRun"));
        if (hold && holdLabel) {
            const QList<quint32> was = prefs.keys(Preferences::Action::Pause);
            CHECK(holdLabel->text() == QStringLiteral("Hold %1 to play").arg(Keys::name(was.value(0))));
            CHECK(hold->accessibleName() == holdLabel->text());
            CHECK(Keys::name(VK_OEM_5) != "\\" || was.value(0) != VK_OEM_5 || holdLabel->text() == "Hold \\ to play");
            const int width = holdLabel->sizeHint().width();
            for (int i = 1; i < was.size(); ++i) prefs.removeKey(Preferences::Action::Pause, 1);
            CHECK(prefs.replaceKey(Preferences::Action::Pause, 0, VK_F8).isEmpty());
            wait(60);
            CHECK(holdLabel->text() == "Hold F8 to play" && holdLabel->sizeHint().width() > width);
            CHECK(prefs.removeKey(Preferences::Action::Pause, 0).isEmpty());
            wait(60);
            CHECK(holdLabel->text() == "Hold a key to play" && hold->toolTip().contains("Keyboard Shortcuts"));
            CHECK(holdLabel->toolTip() == hold->toolTip());
            for (quint32 vk : was) CHECK(prefs.addKey(Preferences::Action::Pause, vk).isEmpty());
            wait(60);
            CHECK(holdLabel->text() == QStringLiteral("Hold %1 to play").arg(Keys::name(was.value(0))));
        }
        auto* sessionTabs = window.findChild<TabBar*>("sessionTabs");
        CHECK(hold && sessionTabs && window.findChild<QWidget*>("sessionTabPlaying")->isAncestorOf(hold));
        if (sessionTabs) sessionTabs->setIndex(0);
        wait(220);
        if (hold) {
            ap.setMode(Autoplayer::Mode::Manual);
            wait(30);
            CHECK(hold->isVisible() && hold->isChecked() == prefs.manualHoldToPlay());
            CHECK(hold->visibleRegion().boundingRect().size() == hold->size());
            hold->click();
            wait(60);
            if (QWidget* session = window.findChild<QWidget*>("sessionPages")) shootWidget(session->parentWidget(), "hold_in_session");
            CHECK(prefs.manualHoldToPlay() && hold->isChecked() && !prefs.holdToRun());
            auto says = [&](const QString& what) {
                const QString key = prefs.keyNames(Preferences::Action::Pause, "/");
                for (QLabel* l : window.findChildren<QLabel*>()) if (l->isVisible() && l->text().contains(key + ' ' + what + '.')) return true;
                return false;
            };
            CHECK(says("plays while held") && !says("pauses"));
            hold->click();
            CHECK(says("pauses") && !says("plays while held"));
            hold->click();
            ap.setMode(Autoplayer::Mode::Automatic);
            wait(30);
            CHECK(hold->isVisible() && !hold->isChecked());
            hold->click();
            CHECK(prefs.holdToRun() && hold->isChecked());
            ap.setMode(Autoplayer::Mode::Natural);
            wait(30);
            CHECK(!hold->isVisible());
            auto* schedule = window.findChild<Button*>("schedule");
            auto* scheduling = window.findChild<Button*>("autoScheduling");
            CHECK(schedule && scheduling && scheduling->checkStyle());
            CHECK(!schedule->isVisible() && !scheduling->isVisible());
            ap.setMode(Autoplayer::Mode::Manual);
            wait(30);
            CHECK(!schedule->isVisible() && !scheduling->isVisible());
            ap.setMode(Autoplayer::Mode::Automatic);
            wait(30);
            CHECK(scheduling->isVisible() && scheduling->isChecked() && schedule->isVisible());
            scheduling->click();
            CHECK(!prefs.autoScheduling() && !scheduling->isChecked() && !schedule->isVisible());
            scheduling->click();
            CHECK(prefs.autoScheduling() && schedule->isVisible());
            ap.setMode(Autoplayer::Mode::Manual);
            prefs.setManualHoldToPlay(false);
            prefs.setHoldToRun(false);
            wait(30);
            CHECK(!hold->isChecked());
        }
        if (Audio::NoteModel::available()) {
            const int rate = 44100;
            std::vector<float> song(size_t(rate * 5.5), 0.f);
            const int melody[] = {60, 64, 67, 72, 67, 64, 60, 62};
            for (int i = 0; i < 8; ++i) addTone(song, rate, 0.5 + i * 0.5, 0.42, melody[i]);
            const QString wav = tmp + "/features/layout.wav";
            QDir().mkpath(tmp + "/features");
            CHECK(writeWav(wav, song, rate, 2));
            window.go("audio", false);
            auto* audio = window.findChild<AudioReaderPage*>();
            QString err;
            if (audio) audio->setEngine(Audio::Engine::Legacy);
            if (audio && audio->startFile(wav, &err)) {
                QElapsedTimer clock;
                clock.start();
                while (audio->view() == AudioReaderPage::View::Progress && clock.elapsed() < 120000) wait(20);
                wait(400);
                auto* card = audio->findChild<QWidget*>("audioSheetPreview");
                CHECK(card);
                if (card) {
                    for (::Panel* p : audio->findChildren<::Panel*>()) if (p->objectName() == "audioFinding" || p->objectName() == "audioBeat") p->setExpanded(false, false);
                    wait(250);
                    const int closed = card->height();
                    for (::Panel* p : audio->findChildren<::Panel*>()) if (p->objectName() == "audioFinding" || p->objectName() == "audioBeat") p->setExpanded(true, false);
                    wait(250);
                    const int open = card->height();
                    CHECK(std::abs(open - closed) <= 2);
                    if (std::abs(open - closed) > 2) std::printf("  FAILINFO sheet card %d px with the panels closed, %d open\n", closed, open);
                    shootPage(window, "after_audio_review_both_open");
                    window.resize(1000, 800);
                    wait(300);
                    shootPage(window, "after_audio_review_narrow");
                    window.resize(1440, 960);
                    wait(200);
                }
                audio->closeReview();
            }
        }
        {
            window.go("autoplayer", false);
            ap.setMode(Autoplayer::Mode::Manual);
            wait(80);
            auto* choice = window.findChild<SegmentedControl*>("autoplayerLayout");
            auto* sessionBox = window.findChild<QWidget*>("sessionBox");
            auto* player = window.findChild<QWidget*>("playerBox");
            CHECK(choice && sessionBox && player);
            if (choice && sessionBox && player) {
                CHECK(choice->index() == 0 && choice->options().value(0) == "Side by side" && choice->options().value(1) == "Standard");
                wait(150);
                const QPoint s0 = sessionBox->mapTo(&window, QPoint(0, 0)), p0 = player->mapTo(&window, QPoint(0, 0));
                if (s0.x() <= p0.x() + player->width() - 1 || std::abs(s0.y() - p0.y()) >= 4)
                    std::printf("  FAILINFO session at %d,%d (%d wide), player at %d,%d (%d wide), window %d wide\n", s0.x(), s0.y(), sessionBox->width(), p0.x(), p0.y(), player->width(), window.width());
                CHECK(s0.x() > p0.x() + player->width() - 1 && std::abs(s0.y() - p0.y()) < 4);
                CHECK(sessionBox->width() >= 300 && sessionBox->width() <= 400);
                shootWidget(&window, "after_autoplayer_side");
                window.resize(1180, 820);
                wait(200);
                auto* page = window.findChild<AutoplayerPage*>();
                CHECK(page && page->widget()->width() <= page->viewport()->width());
                CHECK(sessionBox->mapTo(&window, QPoint(0, 0)).x() > player->mapTo(&window, QPoint(0, 0)).x() + player->width() - 1);
                CHECK(player->width() >= 470);
                shootWidget(&window, "after_autoplayer_side_1180");
                window.resize(960, 760);
                wait(200);
                CHECK(page && page->widget()->width() <= page->viewport()->width());
                CHECK(sessionBox->mapTo(&window, QPoint(0, 0)).y() > player->mapTo(&window, QPoint(0, player->height())).y() - 1);
                window.resize(1440, 960);
                wait(200);
                choice->setIndex(1);
                wait(150);
                CHECK(Paths::settings().value("autoplayer/layout").toString() == "standard");
                CHECK(sessionBox->mapTo(&window, QPoint(0, 0)).y() > player->mapTo(&window, QPoint(0, player->height())).y() - 1);
                CHECK(sessionBox->maximumWidth() == QWIDGETSIZE_MAX);
                shootPage(window, "after_autoplayer_standard");
                {
                    MainWindow again;
                    again.askRecover = [](const RecoveryDraft&) { return 1; };
                    CHECK(again.findChild<SegmentedControl*>("autoplayerLayout")->index() == 1);
                }
                choice->setIndex(0);
                wait(150);
                CHECK(Paths::settings().value("autoplayer/layout").toString() == "side");
            }
            auto* tabs = window.findChild<TabBar*>("sessionTabs");
            CHECK(tabs && tabs->count() == 5);
            if (tabs) {
                const char* names[] = {"Playing", "Sound", "MIDI", "Sheet", "Target"};
                const char* pages[] = {"sessionTabPlaying", "sessionTabSound", "sessionTabMidi", "sessionTabSheet", "sessionTabTarget"};
                const char* inside[] = {"profile", "speed", "sessionMidiOutput", "preset", "autoResume"};
                for (int i = 0; i < 5; ++i) {
                    CHECK(tabs->tabText(i) == names[i]);
                    tabs->setIndex(i);
                    wait(220);
                    auto* tabPage = window.findChild<QWidget*>(pages[i]);
                    auto* control = window.findChild<QWidget*>(inside[i]);
                    CHECK(tabPage && tabPage->isVisible() && control && tabPage->isAncestorOf(control));
                    CHECK(Paths::settings().value("autoplayer/sessionTabName").toString() == names[i]);
                    for (int k = 0; k < 5; ++k) if (k != i) CHECK(!window.findChild<QWidget*>(pages[k])->isVisible());
                    int groups = 0;
                    for (FieldGroup* g : tabPage->findChildren<FieldGroup*>()) {
                        ++groups;
                        CHECK(g->objectName().startsWith("session") && (g->titleLabel()->text().size() > 1 || g->objectName() == "sessionQueueGroup"));
                    }
                    CHECK(groups >= 2);
                }
                auto top = [&](const char* name) {
                    QWidget* w = window.findChild<QWidget*>(name);
                    return w ? w->mapTo(&window, QPoint(0, 0)).y() : -1;
                };
                tabs->setIndex(0);
                wait(220);
                CHECK(top("sessionKeysGroup") >= 0 && top("sessionKeysGroup") < top("sessionTimingGroup") && top("sessionTimingGroup") < top("sessionProfileGroup"));
                {
                    QWidget* timing = window.findChild<QWidget*>("sessionTimingGroup");
                    int lowest = 0;
                    for (QWidget* g : window.findChild<QWidget*>("sessionTabPlaying")->findChildren<FieldGroup*>()) lowest = std::max(lowest, top(qPrintable(g->objectName())));
                    CHECK(timing && top("sessionProfileGroup") == lowest && timing->isAncestorOf(window.findChild<QWidget*>("autoplayerTiming"))
                          && window.findChild<QWidget*>("sessionProfileGroup")->isAncestorOf(window.findChild<QWidget*>("profile")));
                    CHECK(window.findChild<SegmentedControl*>("autoplayerTiming")->options() == (QStringList{"Configured", "Original"}));
                }
                tabs->setIndex(2);
                wait(220);
                CHECK(top("sessionMidiDevicesGroup") < top("sessionMidiPlaybackGroup") && top("sessionMidiPlaybackGroup") < top("sessionMidiTracksGroup")
                      && !window.findChild<QWidget*>("sessionMidiAdvancedGroup") && !window.findChild<QWidget*>("sessionMidiSustainGroup"));
                CHECK(window.findChild<QWidget*>("sessionTabSound")->isAncestorOf(window.findChild<QWidget*>("sessionSustainGroup")));
                shootWidget(window.findChild<QWidget*>("sessionBox"), "session_midi");
                tabs->setIndex(3);
                wait(220);
                CHECK(top("sessionSheetGroup") < top("sessionQueueGroup") && top("sessionQueueGroup") < top("sessionPresetGroup"));
                CHECK(window.findChild<QWidget*>("sessionPresetGroup")->isAncestorOf(window.findChild<QWidget*>("preset")));
                shootWidget(window.findChild<QWidget*>("sessionBox"), "session_sheet");
                tabs->setIndex(0);
                wait(220);
                shootWidget(window.findChild<QWidget*>("sessionBox"), "session_playing");
                tabs->setIndex(0);
                tabs->setFocus();
                pressKey(tabs, Qt::Key_Right);
                wait(60);
                CHECK(tabs->index() == 1);
                for (const char* name : {"preset", "savePresetHere", "profile", "autoplayerTiming", "pressMode",
                                         "autoplayerAnyKeys", "speed", "speedReset", "bpm", "transpose", "octave", "autoResume", "holdToRun",
                                         "noDoubles", "keepMidiPlaying", "smartTranspose", "fullKeyboard", "simulateSustain", "sustainCutoff", "sustainMode", "pedalKey",
                                         "velocityMode", "midiTracks", "sessionMidiBridge", "sessionMidiInput", "sessionMidiOutput"})
                    CHECK(window.findChild<QWidget*>(name) && window.findChild<QWidget*>("sessionPages")->isAncestorOf(window.findChild<QWidget*>(name)));
                tabs->setIndex(0);
            }
        }
        shootWidget(&window, "after_autoplayer");
    }
}

static void testDesktopNotices() {
    section("Desktop notifications: shown outside the window, never focused, hidden from capture when asked");
    auto& dn = DesktopNotices::instance();
    CHECK(!dn.enabled());
    CHECK(!dn.show(Bus::Info, "Off: nothing shows"));
    CHECK(dn.shown().isEmpty());
    dn.setEnabled(true);
    CHECK(dn.enabled() && Paths::settings().value("notifications/desktop").toBool());
    dn.setStreamable(true);
    QWidget* activeBefore = QApplication::activeWindow();
    CHECK(dn.show(Bus::Warning, "Paused: the target window isn't in front", "pause", "Autoplayer"));
    wait(350);
    QVector<DesktopNotice*> live = dn.shown();
    CHECK_EQ(int(live.size()), 1);
    if (!live.isEmpty()) {
        DesktopNotice* n = live.first();
        CHECK(n->isWindow() && n->isVisible() && !n->parentWidget());
        CHECK(n->windowFlags().testFlag(Qt::WindowStaysOnTopHint) && n->windowFlags().testFlag(Qt::WindowDoesNotAcceptFocus)
              && n->windowFlags().testFlag(Qt::Tool) && n->testAttribute(Qt::WA_ShowWithoutActivating));
        CHECK(!n->isActiveWindow() && QApplication::activeWindow() == activeBefore && n->focusPolicy() == Qt::NoFocus);
        const QRect area = QGuiApplication::primaryScreen()->availableGeometry();
        const int m = n->margin();
        const QRect card = n->geometry().adjusted(m, m, -m, -m);
        CHECK(area.contains(card) && card.right() > area.center().x() && card.bottom() > area.center().y());
        CHECK(!n->hiddenFromCapture());
        shootWidget(n, "after_notice_streamable");
        CHECK(dn.show(Bus::Warning, "Paused: the target window isn't in front", "pause", "Autoplayer"));
        CHECK_EQ(int(dn.shown().size()), 1);
        for (int i = 0; i < 4; ++i) dn.show(Bus::Info, QStringLiteral("Queue: next up is sheet %1").arg(i + 1));
        wait(400);
        live = dn.shown();
        CHECK_EQ(int(live.size()), DesktopNotices::kMaxShown);
        if (live.size() >= 2) CHECK(live.last()->y() > live[live.size() - 2]->y());
        auto cardOf = [](DesktopNotice* d) { const int m = d->margin(); return d->geometry().adjusted(m, m, -m, -m); };
        for (int i = 0; i + 1 < live.size(); ++i) CHECK(!cardOf(live[i]).intersects(cardOf(live[i + 1])));
        dn.closeAll();
        wait(400);
        CHECK(dn.shown().isEmpty());
    }
    dn.setStreamable(false);
    CHECK(!Paths::settings().value("notifications/streamable").toBool());
    CHECK(dn.show(Bus::Success, "Finished “Nocturne”"));
    wait(350);
    live = dn.shown();
    if (!live.isEmpty()) {
        DesktopNotice* n = live.first();
        if (DesktopNotices::captureHidingSupported()) {
            CHECK(n->hiddenFromCapture() && !n->testAttribute(Qt::WA_TranslucentBackground) && n->margin() == 0);
            const QRect area = QGuiApplication::primaryScreen()->availableGeometry();
            CHECK(area.contains(n->geometry()) && n->width() == DesktopNotice::kWidth);
            dn.setStreamable(true);
            CHECK(!n->hiddenFromCapture());
            dn.setStreamable(false);
            CHECK(n->hiddenFromCapture());
        } else {
            CHECK(!n->hiddenFromCapture());
        }
        shootWidget(n, "after_notice_hidden");
        const QPoint c = n->rect().center();
        QMouseEvent press(QEvent::MouseButtonPress, c, n->mapToGlobal(c), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(n, &press);
        CHECK(n->dismissing());
        wait(400);
        CHECK(dn.shown().isEmpty());
    }
    CHECK(dn.show(Bus::Success, "Saved by itself"));
    wait(300);
    const bool pointedAt = !dn.shown().isEmpty() && dn.shown().last()->geometry().contains(QCursor::pos());
    wait(ToastHost::lifetime(Bus::Success) + 2200 + 300);
    bool stillThere = false;
    for (DesktopNotice* n : dn.shown()) stillThere |= n->message() == "Saved by itself";
    CHECK(!stillThere || pointedAt);
    dn.closeAll();
    wait(300);
    dn.setStreamable(true);
    {
        MainWindow window;
        window.askRecover = [](const RecoveryDraft&) { return 1; };
        CHECK(dn.windowInFront && !dn.windowInFront());
        wait(100);
        dn.closeAll();
        wait(300);
        notifyInfo("Stopped: the queue is empty");
        wait(300);
        live = dn.shown();
        CHECK(!live.isEmpty() && live.last()->message() == "Stopped: the queue is empty");
        dn.closeAll();
        wait(300);
        bool front = true;
        dn.windowInFront = [&front] { return front; };
        CHECK(!dn.route(Bus::Info, "In front: in the window"));
        front = false;
        CHECK(dn.route(Bus::Info, "Behind the game: on the desktop"));
        dn.closeAll();
        wait(300);
        auto* settings = window.findChild<SettingsPage*>();
        auto* on = settings ? settings->findChild<Toggle*>("desktopNotifications") : nullptr;
        auto* stream = settings ? settings->findChild<Toggle*>("notificationsStreamable") : nullptr;
        auto* tryIt = settings ? settings->findChild<Button*>("desktopNotificationTest") : nullptr;
        CHECK(on && stream && tryIt && on->isChecked() && stream->isChecked() && settings->categoryOf(on) == "application");
        CHECK(stream->isEnabled() == DesktopNotices::captureHidingSupported());
        if (on && stream && tryIt) {
            tryIt->click();
            wait(300);
            CHECK(!dn.shown().isEmpty() && dn.shown().last()->title() == "Notifications");
            stream->click();
            CHECK(!dn.streamable());
            if (DesktopNotices::captureHidingSupported() && !dn.shown().isEmpty()) CHECK(dn.shown().first()->hiddenFromCapture());
            stream->click();
            on->click();
            CHECK(!dn.enabled() && !tryIt->isEnabled());
            wait(300);
            CHECK(dn.shown().isEmpty());
            on->click();
            CHECK(dn.enabled());
        }
        dn.windowInFront = nullptr;
    }
    dn.setEnabled(false);
    dn.closeAll();
    wait(300);
}

static void shootHeldNotes(const QString& prefix) {
    if (shotsDir().isEmpty()) return;
    auto& ap = Autoplayer::instance();
    auto& sender = KeySender::instance();
    QString err;
    const QString id = SheetStore::instance().create("Held notes", "t - - - y u [tuo] - - - o o p", &err);
    CHECK(ap.loadSheet(id, &err));
    sender.simulate = true;
    ap.allowSelfTarget = true;
    ap.setMode(Autoplayer::Mode::Manual);
    FloaterWindow* f = FloaterManager::instance().open("piano");
    if (!f) return;
    f->present();
    f->resize(620, 340);
    wait(150);
    CHECK(ap.start(&err));
    const quint32 trigger = Preferences::instance().keys(Preferences::Action::Trigger).first();
    natKeyDown(trigger);
    wait(60);
    shootWidget(f, prefix + "_held_start");
    wait(900);
    shootWidget(f, prefix + "_held_long");
    natKeyUp(trigger);
    wait(250);
    shootWidget(f, prefix + "_released");
    for (int i = 0; i < 2; ++i) { natKeyDown(trigger); natKeyUp(trigger); wait(120); }
    natKeyDown(trigger);
    wait(700);
    shootWidget(f, prefix + "_chord_held");
    natKeyUp(trigger);
    ap.stop();
    ap.setMode(Autoplayer::Mode::Automatic);
    CHECK(ap.start(&err));
    wait(450);
    shootWidget(f, prefix + "_automatic_a");
    wait(500);
    shootWidget(f, prefix + "_automatic_b");
    ap.stop();
    ap.setMode(Autoplayer::Mode::Manual);
    f->close();
    sender.simulate = false;
    sender.sent.clear();
    ap.allowSelfTarget = false;
    SheetStore::instance().remove(id);
}
