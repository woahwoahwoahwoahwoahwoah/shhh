// Autoplayer, Note Configuration, recording and interface improvements: Auto Resume, the
// right note enforced, the case forced, both cases in a chord, wrong notes ignored, the
// Current Sheet floater's Edit mode, the playback profile picker, the Recorder floater and
// unsaved recordings, scrolling menus, tooltips kept in the window, the navigator's order and
// Glass. Included by tests.cpp (after FeatureTests.inc).
#include "ui/Glass.h"
#include "ui/pages/GlassSection.h"
#include "ui/pages/ProfilePicker.h"
#include <QInputDialog>
#include <QPainter>
#include <QToolTip>

// A 1×1 GIF of `frames` frames, red and blue by turns, looping (Qt writes no GIFs).
static QByteArray movingGif(int frames) {
    QByteArray b = QByteArray::fromHex("4749463839610100010080000" "0ff00000000ff");
    b += QByteArray::fromHex("21ff0b") + QByteArray("NETSCAPE2.0") + QByteArray::fromHex("0301000000");
    for (int i = 0; i < frames; ++i) {
        b += QByteArray::fromHex("21f90400050000002c0000000001000100000202");
        b += QByteArray::fromHex(i % 2 ? "4c0100" : "440100");
    }
    b += char(0x3b);
    return b;
}

// ------------------------------------------------------------------ Auto Resume
static void testAutoResume() {
    section("Auto Resume: a pause from leaving the target plays on when it's back; your own pause stays");
    auto& ap = Autoplayer::instance();
    auto& prefs = Preferences::instance();
    auto& sender = KeySender::instance();
    sender.simulate = true;
    sender.sent.clear();
    QString err;
    AutoProfile quick = HumanizerStore::instance().automatic();
    quick.baseDelayMs = 120;
    quick.countdownSec = 0;
    quick.dashPauseMs = quick.linePauseMs = 0;
    const QString previousAuto = HumanizerStore::instance().activeAutoId();
    const QString autoId = HumanizerStore::instance().saveAuto(quick);
    HumanizerStore::instance().setActiveAuto(autoId);
    const QString id = SheetStore::instance().create("Auto Resume test", "a s d f", &err);
    CHECK(ap.loadSheet(id, &err));
    ap.setMode(Autoplayer::Mode::Automatic);
    // The game: a window playing in the background — there, or not (yet).
    prefs.setTargetMode(Preferences::TargetMode::Window);
    prefs.setTarget("absent-piano.exe", "Absent Piano");
    prefs.setBackgroundTarget(true);
    bool back = false;
    ap.testBackgroundWindow = [&back] { return back ? quintptr(0x5150) : quintptr(0); };
    const int grace = ap.resumeGraceMs;
    ap.resumeGraceMs = 100;
    QStringList notices;
    auto conn = QObject::connect(&ap, &Autoplayer::notice, [&](const QString& n) { notices << n; });
    prefs.setAutoResume(true);
    CHECK(onDisk("playback/autoResume").toBool());

    // Gone: paused, and it says it will carry on…
    CHECK(ap.start(&err));
    wait(300);
    CHECK(ap.paused() && ap.interrupted() && sender.sent.isEmpty());
    CHECK(!notices.isEmpty() && notices.last().contains("plays on when you're back"));
    // …back: after a moment, it does — once.
    back = true;
    {
        QElapsedTimer t;
        t.start();
        while (ap.state() != Autoplayer::State::Finished && t.elapsed() < 4000) wait(30);
        wait(300);   // (and nothing more after it)
    }
    CHECK(ap.state() == Autoplayer::State::Finished && sender.sent == (QStringList{"a", "s", "d", "f"}));
    CHECK(notices.filter("Resumed").size() == 1);
    ap.stop();

    // Paused by you while it waits: a pause of yours — it stays.
    back = false;
    sender.sent.clear();
    notices.clear();
    CHECK(ap.start(&err));
    wait(300);
    CHECK(ap.paused() && ap.interrupted());
    ap.pause();
    CHECK(ap.paused() && !ap.interrupted());
    CHECK(!notices.isEmpty() && notices.last().contains("Staying paused"));
    back = true;
    wait(700);
    CHECK(ap.paused() && sender.sent.isEmpty() && notices.filter("Resumed").isEmpty());
    ap.stop();

    // Your own pause while playing is never resumed for you.
    back = true;
    sender.sent.clear();
    CHECK(ap.start(&err));
    wait(60);
    ap.pause();
    const QStringList sentAtPause = sender.sent;
    wait(700);
    CHECK(ap.paused() && !ap.interrupted() && sender.sent == sentAtPause);
    ap.stop();

    // Off: an interruption waits for Resume, as before.
    prefs.setAutoResume(false);
    back = false;
    sender.sent.clear();
    notices.clear();
    CHECK(ap.start(&err));
    wait(300);
    CHECK(ap.paused() && !notices.isEmpty() && !notices.last().contains("plays on"));
    back = true;
    wait(700);
    CHECK(ap.paused() && sender.sent.isEmpty());
    ap.stop();

    QObject::disconnect(conn);
    ap.resumeGraceMs = grace;
    ap.testBackgroundWindow = nullptr;
    prefs.setBackgroundTarget(false);
    prefs.setTargetMode(Preferences::TargetMode::SystemWide);
    prefs.setTarget({}, {});
    SheetStore::instance().remove(id);
    HumanizerStore::instance().setActiveAuto(previousAuto);
    HumanizerStore::instance().removeAuto(autoId);
    sender.sent.clear();
}

// ------------------------------------------- Natural: right note, case, chords, wrong notes
static void testNaturalStrictness() {
    section("Natural: the right note enforced, the case forced, both cases in a chord, wrong notes ignored");
    {
        NaturalMode d;
        CHECK(d.assist.enforce && !d.forceCase && !d.chordCase && !d.ignoreWrong);   // the defaults
        NaturalMode m;
        m.forceCase = m.chordCase = m.ignoreWrong = true;
        m.assist.enforce = false;
        const NaturalMode back = NaturalMode::fromJson(m.toJson());
        CHECK(back.forceCase && back.chordCase && back.ignoreWrong && !back.assist.enforce);
        QJsonObject old = d.toJson();
        QJsonObject a = old.value("assist").toObject();
        a.remove("enforce");
        old["assist"] = a;
        old.remove("forceCase");
        CHECK(NaturalMode::fromJson(old).assist.enforce && !NaturalMode::fromJson(old).forceCase);   // saved before they existed
        CHECK(m.anyCaseMatches() && !d.anyCaseMatches());
        // Pure: enforcing, any key at all stands for the note — however far, with "missed" off.
        NaturalInput::AssistSettings s;
        s.enabled = true;
        s.anyKey = false;
        s.missed = false;
        s.enforce = true;
        QString from;
        CHECK_EQ(NaturalInput::assist("t", NaturalInput::compare("t", "p", false), s, &from), QString("t"));
        CHECK_EQ(from, QString("p"));
        s.enforce = false;
        CHECK(NaturalInput::assist("t", NaturalInput::compare("t", "p", false), s).isEmpty());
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

    // Note Assist, always the right note: any wrong key — however far — is put right, and the
    // wrong key itself never reaches the game: never both.
    {
        NaturalMode nm;
        nm.assist.enabled = true;
        nm.assist.anyKey = false;
        nm.assist.missed = false;
        prefs.setNaturalMode(nm);
        load("Enforce", "t y [qe]");
        CHECK(ap.start(&err));
        CHECK(hookDown('P') && hookUp('P'));                    // p, far from t: held back…
        wait(120);
        CHECK(ap.position() == 1 && ap.noteStatus(0) == Autoplayer::NoteStatus::Assisted && sender.sent == QStringList{"t"});   // …t alone
        wait(80);
        CHECK(!hookDown('Y') && !hookUp('Y'));                  // right: straight through
        wait(80);
        CHECK(!hookDown('Q'));                                  // [qe]: q right…
        CHECK(hookDown('P'));                                   // …p wrong: held back, e in its place
        wait(120);
        CHECK(ap.state() == Autoplayer::State::Finished && sender.sent == (QStringList{"t", "e"}));
        // What the viewer and recordings are told was played: the sheet's note, in place of p.
        CHECK(ap.lastHeard().kind == Autoplayer::Heard::Assisted && ap.lastHeard().assisted == "e");
        CHECK(!hookUp('Q') && hookUp('P'));                     // p's release stays out with it
        ap.stop();
        // Off: a far key isn't Note Assist's to fix (as before) — it's yours, and wrong.
        nm.assist.enforce = false;
        prefs.setNaturalMode(nm);
        sender.sent.clear();
        CHECK(ap.start(&err));
        CHECK(!hookDown('P') && !hookUp('P'));
        wait(120);
        CHECK(ap.position() == 0 && sender.sent.isEmpty());
        ap.stop();
    }

    // Force correct case: the other case isn't the note — the sheet's case plays instead, never yours.
    {
        NaturalMode nm;
        nm.forceCase = true;
        prefs.setNaturalMode(nm);
        sender.sent.clear();
        load("Force case", "E t [Qe]");
        CHECK(ap.start(&err));
        CHECK(hookDown('E') && hookUp('E'));                    // e for E: held back…
        wait(120);
        CHECK(ap.position() == 1 && sender.sent == QStringList{"E"});   // …E in its place
        CHECK(ap.noteStatus(0) == Autoplayer::NoteStatus::Assisted && ap.lastHeard().caseForced);
        wait(80);
        CHECK(hookDown('T', NaturalInput::Shift) && hookUp('T'));   // T for t
        wait(120);
        CHECK(ap.position() == 2 && sender.sent == (QStringList{"E", "t"}));
        wait(80);
        CHECK(!hookDown('E') && hookDown('Q'));                 // [Qe]: e right, q for Q held back
        wait(120);
        CHECK(ap.state() == Autoplayer::State::Finished && sender.sent == (QStringList{"E", "t", "Q"}));
        hookUp('E');
        hookUp('Q');
        ap.stop();
        // Either case counts (kept, at the bottom of the section): e for E is right, and plays as you pressed it.
        nm.forceCase = false;
        nm.ignoreCase = true;
        prefs.setNaturalMode(nm);
        sender.sent.clear();
        CHECK(ap.start(&err));
        CHECK(!hookDown('E') && !hookUp('E'));
        wait(120);
        CHECK(ap.position() == 1 && ap.noteStatus(0) == Autoplayer::NoteStatus::Correct && sender.sent.isEmpty());
        ap.stop();
    }

    // Both cases in a chord: one key stands for both — [oO] can be played.
    {
        NaturalMode nm;
        nm.chordCase = true;
        prefs.setNaturalMode(nm);
        sender.sent.clear();
        load("Chord case", "[oO] [eE] t");
        CHECK(ap.start(&err));
        CHECK(!hookDown('O'));                                  // o: yours, and O with it
        wait(120);
        CHECK(ap.position() == 1 && ap.noteStatus(0) == Autoplayer::NoteStatus::Correct && sender.sent == QStringList{"O"});
        hookUp('O');
        wait(80);
        CHECK(!hookDown('E', NaturalInput::Shift));             // E: yours, and e with it
        wait(120);
        CHECK(ap.position() == 2 && sender.sent == (QStringList{"O", "e"}));
        hookUp('E');
        ap.stop();
        // Off: o alone is half of [oO].
        prefs.setNaturalMode(NaturalMode{});
        sender.sent.clear();
        CHECK(ap.start(&err));
        CHECK(!hookDown('O') && !hookUp('O'));
        wait(150);
        CHECK(ap.position() == 0 && sender.sent.isEmpty());
        ap.stop();
    }

    // Ignore wrong notes: a wrong key never plays and never counts; right keys are untouched,
    // and a chord isn't spoilt by a wrong key with it.
    {
        NaturalMode nm;
        nm.ignoreWrong = true;
        prefs.setNaturalMode(nm);
        sender.sent.clear();
        load("Ignore wrong", "t [qe] y");
        CHECK(ap.start(&err));
        CHECK(hookDown('P') && hookUp('P'));                    // wrong: kept from the game…
        wait(120);
        CHECK(ap.position() == 0 && ap.noteStatus(0) != Autoplayer::NoteStatus::Wrong && sender.sent.isEmpty());   // …and not a miss
        CHECK(ap.lastHeard().kind == Autoplayer::Heard::Ignored);
        CHECK(!hookDown('T') && !hookUp('T'));                  // right: straight through
        wait(120);
        CHECK(ap.position() == 1 && ap.noteStatus(0) == Autoplayer::NoteStatus::Correct);
        wait(80);
        CHECK(!hookDown('Q') && hookDown('P') && !hookDown('E'));   // [qe] with p among them
        wait(120);
        CHECK(ap.position() == 2 && ap.noteStatus(1) == Autoplayer::NoteStatus::Correct && sender.sent.isEmpty());   // p never played
        hookUp('Q');
        CHECK(hookUp('P'));                                     // its release stays out too
        hookUp('E');
        ap.stop();
        // With Note Assist on, it puts the wrong key right instead (it comes first).
        nm.assist.enabled = true;
        prefs.setNaturalMode(nm);
        sender.sent.clear();
        CHECK(ap.start(&err));
        CHECK(hookDown('P') && hookUp('P'));
        wait(120);
        CHECK(ap.position() == 1 && sender.sent == QStringList{"t"});
        ap.stop();
    }
    prefs.setNaturalMode(NaturalMode{});
    ap.setMode(Autoplayer::Mode::Manual);
    ap.allowSelfTarget = false;
    sender.sent.clear();
    for (const QString& id : made) SheetStore::instance().remove(id);
}

// --------------------------------------------------------------------- the interface
static void testImprovementUi(const QString& tmp) {
    section("Interface: toolbar, profile picker, floater editing, recordings, menus, tooltips, navigator, Glass");
    auto& ap = Autoplayer::instance();
    auto& prefs = Preferences::instance();
    QString err;
    // (Names are kept to 80 characters — still far more than the header has room for.)
    const QString longName = QStringLiteral("A sheet with a very long name indeed, far longer than the header has room for");
    const QString sid = SheetStore::instance().create(longName, "t y u i o p\n[qe] t", &err);
    CHECK(longName.size() <= 80);
    CHECK(ap.loadSheet(sid, &err));
    MainWindow window;
    window.askRecover = [](const RecoveryDraft&) { return 1; };
    window.resize(1440, 960);
    window.show();
    wait(200);
    window.go("autoplayer", false);
    wait(150);
    auto* player = window.findChild<AutoplayerPage*>();
    CHECK(player);

    // The modes, Automatic first; the toolbar's two groups never overlap, at any width.
    auto* modes = window.findChild<SegmentedControl*>("playMode");
    CHECK(modes && modes->options() == (QStringList{"Automatic", "Manual", "Natural"}));
    ap.setMode(Autoplayer::Mode::Natural);
    wait(80);
    auto rectIn = [&](QWidget* w) { return QRect(w->mapTo(&window, QPoint(0, 0)), w->size()); };
    for (int width : {1440, 1180, 1000, 920}) {
        window.resize(width, 860);
        wait(180);
        auto* modeGroup = window.findChild<QWidget*>("autoplayerModeGroup");
        auto* tools = window.findChild<QWidget*>("autoplayerViewTools");
        auto* gear = window.findChild<QWidget*>("naturalSettings");
        auto* view = window.findChild<QWidget*>("autoplayerViewMode");
        CHECK(modeGroup && tools && gear && view && gear->isVisible() && view->isVisible());
        if (modeGroup && tools && gear && view) {
            CHECK(!rectIn(modeGroup).intersects(rectIn(tools)));
            CHECK(!rectIn(gear).intersects(rectIn(view)) && !rectIn(modes).intersects(rectIn(view)));
            for (const char* name : {"autoplayerFloat", "autoplayerFocus", "autoplayerEditSheet", "autoplayerViewMode"}) {
                auto* b = window.findChild<QWidget*>(name);
                CHECK(b && tools->isAncestorOf(b));
            }
        }
        CHECK(player && player->widget()->width() <= player->viewport()->width());   // nothing runs off the side
    }
    window.resize(1440, 960);
    wait(150);
    ap.setMode(Autoplayer::Mode::Manual);

    // The long name: cut short with "…", the whole name in its tooltip; the sheet's name unchanged.
    auto* name = window.findChild<ElidedLabel*>("autoplayerSheetName");
    CHECK(name && name->toolTip().contains(longName));
    window.resize(1000, 860);
    wait(150);
    CHECK(name && name->elided() && name->width() <= name->parentWidget()->width());
    CHECK(SheetStore::instance().find(sid) && SheetStore::instance().find(sid)->name == longName);
    window.resize(1440, 960);
    wait(100);

    // Auto Resume's switch, in the Target tab.
    auto* resume = window.findChild<Toggle*>("autoResume");
    CHECK(resume && !resume->isChecked());                       // (the tests keep it off)
    if (resume) {
        resume->click();
        CHECK(prefs.autoResume());
        resume->click();
        CHECK(!prefs.autoResume());
    }

    // The playback profile picker: every profile, the one in use marked; new ones appear at once;
    // Cancel changes nothing, Use this profile uses it.
    {
        const QString before = prefs.activeProfileId();
        ProfilePicker picker(&window);
        picker.show();
        wait(80);
        CHECK(picker.findChild<QWidget*>("profileChoice-normal") && picker.findChild<QWidget*>("profileChoice-slow")
              && picker.findChild<QWidget*>("profileChoice-fast"));
        CHECK(picker.findChildren<QWidget*>("profileInUse").size() == 1);
        const QString mine = prefs.createProfile(prefs.uniqueProfileName("Picker test"), prefs.activeProfile());
        wait(50);
        CHECK(picker.findChild<QWidget*>("profileChoice-" + mine));                  // live
        CHECK(picker.findChildren<QWidget*>("profileChoice-" + mine).size() == 1);   // once
        picker.select(mine);
        CHECK(picker.selected() == mine && prefs.activeProfileId() == before);       // chosen, not used yet
        picker.close();
        answerModal([](QWidget* m) {
            auto* p = qobject_cast<ProfilePicker*>(m);
            if (!p) return false;
            p->findChild<QAbstractButton*>("profilePickerCancel")->click();
            return true;
        });
        CHECK(!ProfilePicker::choose(&window) && prefs.activeProfileId() == before);
        answerModal([mine](QWidget* m) {
            auto* p = qobject_cast<ProfilePicker*>(m);
            if (!p) return false;
            p->select(mine);
            p->findChild<QAbstractButton*>("profilePickerUse")->click();
            return true;
        });
        CHECK(ProfilePicker::choose(&window) && prefs.activeProfileId() == mine);
        // From the Autoplayer's Playing tab.
        auto* open = window.findChild<QAbstractButton*>("profileChoose");
        CHECK(open && open->text() == "Choose…");
        bool opened = false;
        answerModal([&opened](QWidget* m) {
            auto* p = qobject_cast<ProfilePicker*>(m);
            if (!p) return false;
            opened = true;
            p->reject();
            return true;
        });
        if (open) open->click();
        CHECK(opened);
        prefs.setActiveProfile(before);
        prefs.removeProfile(mine);
    }

    // The Current Sheet floater's Edit mode: the loaded sheet itself is edited (no copy), Save
    // writes it; leaving with unsaved edits asks; viewing never takes the keyboard.
    {
        const int sheetsBefore = int(SheetStore::instance().all().size());
        FloaterWindow* f = FloaterManager::instance().open("current-sheet");
        CHECK(f);
        if (f) {
            f->present();
            wait(120);
            auto* edit = f->findChild<QAbstractButton*>("currentSheetEdit");
            auto* editor = f->findChild<QPlainTextEdit*>("currentSheetEditor");
            CHECK(edit && editor && !editor->isVisible() && !f->takesKeyboard());
            if (edit && editor) {
                edit->click();
                wait(80);
                CHECK(editor->isVisible() && f->takesKeyboard() && editor->toPlainText() == ap.text());
                editor->setPlainText("t y u i o p\n[qe] t y");
                wait(30);
                CHECK(sheetFloatersHaveUnsavedEdits());
                CHECK(f->findChild<QAbstractButton*>("currentSheetSave")->isEnabled());
                f->findChild<QAbstractButton*>("currentSheetSave")->click();
                wait(80);
                CHECK(SheetStore::instance().find(sid)->text == "t y u i o p\n[qe] t y" && ap.text() == "t y u i o p\n[qe] t y");
                CHECK(int(SheetStore::instance().all().size()) == sheetsBefore && !sheetFloatersHaveUnsavedEdits());
                // Unsaved, then leaving edit mode: asked — Keep editing stays, Discard goes back.
                editor->setPlainText("t t t");
                int asked = 0;
                askFloaterEdits = [&asked](const QString&) { return ++asked == 1 ? 2 : 1; };
                edit->click();
                wait(40);
                CHECK(asked == 1 && editor->isVisible() && edit->isChecked());
                edit->click();
                wait(40);
                CHECK(asked == 2 && !editor->isVisible() && SheetStore::instance().find(sid)->text == "t y u i o p\n[qe] t y");
                CHECK(!f->takesKeyboard());
                askFloaterEdits = {};
            }
            f->close();
        }
    }

    // Recording: the Recorder floater comes up as recording starts (one, never a second); an
    // unsaved recording can be saved as a sheet, named, from it and from Recordings.
    {
        auto& rec = Recorder::instance();
        auto recorders = [] {
            int n = 0;
            for (FloaterWindow* w : FloaterManager::instance().openFloaters()) n += w->kindId() == "recorder";
            return n;
        };
        for (FloaterWindow* w : FloaterManager::instance().openFloaters()) if (w->kindId() == "recorder") w->close();
        wait(50);
        CHECK(Recordings::showFloaterOnStart());                // on by default
        CHECK(rec.start(&err));
        wait(80);
        CHECK(recorders() == 1);
        rec.pause();
        rec.resume();
        wait(50);
        CHECK(recorders() == 1);                                 // resuming isn't starting
        rec.stop();
        CHECK(recorders() == 1);
        // Started again: the one open comes into view, no second.
        for (FloaterWindow* w : FloaterManager::instance().openFloaters()) if (w->kindId() == "recorder") w->hide();
        CHECK(rec.start(&err));
        wait(80);
        CHECK(recorders() == 1);
        for (FloaterWindow* w : FloaterManager::instance().openFloaters())
            if (w->kindId() == "recorder") CHECK(w->isVisible());
        rec.stop();
        // Off: it doesn't come up.
        Recordings::setShowFloaterOnStart(false);
        for (FloaterWindow* w : FloaterManager::instance().openFloaters()) if (w->kindId() == "recorder") w->close();
        wait(50);
        CHECK(rec.start(&err));
        wait(80);
        CHECK(recorders() == 0);
        rec.stop();
        Recordings::setShowFloaterOnStart(true);

        // A recording kept, not a sheet yet: "Save sheet" in the floater, named; then it's gone.
        Recording kept;
        kept.id = QStringLiteral("improvement-rec");
        kept.name = QStringLiteral("Evening take");
        kept.created = QDateTime::currentDateTime();
        kept.duration = 1200;
        for (int i = 0; i < 4; ++i) {
            RecordedNote n;
            n.start = i * 250;
            n.length = 200;
            n.key = QChar("tyui"[i]);
            n.pitch = 60 + i * 2;
            kept.notes << n;
        }
        CHECK(RecordingStore::instance().save(kept, &err));
        CHECK(Recordings::latestUnsaved() && Recordings::latestUnsaved()->id == kept.id && Recordings::unsaved(kept));
        FloaterWindow* f = FloaterManager::instance().open("recorder");
        CHECK(f);
        if (f) {
            f->present();
            wait(80);
            auto* save = f->findChild<QAbstractButton*>("recorderSaveSheet");
            auto* info = f->findChild<ElidedLabel*>("recorderUnsaved");
            CHECK(save && save->isVisible() && info && info->isVisible() && info->toolTip().contains("Evening take"));
            answerModal([](QWidget* m) {
                auto* dlg = qobject_cast<QInputDialog*>(m);
                if (!dlg) return false;
                CHECK(dlg->textValue() == "Evening take");         // its name, to start from
                dlg->setTextValue("Evening take (sheet)");
                dlg->accept();
                return true;
            });
            if (save) save->click();
            wait(80);
            const Recording* now = RecordingStore::instance().find(kept.id);
            CHECK(now && !Recordings::unsaved(*now));
            const SheetEntry* made = now ? SheetStore::instance().find(now->sheetId) : nullptr;
            CHECK(made && made->name == "Evening take (sheet)");
            CHECK(save && !save->isVisible() && !Recordings::latestUnsaved());   // saved: the button goes
            if (made) SheetStore::instance().remove(made->id);
            wait(30);
            CHECK(save && save->isVisible());                    // its sheet deleted: unsaved again
            f->close();
        }
        // In Recordings: saved or not, at a glance; Save sheet only where there's none.
        {
            auto* list = RecordingsDialog::showFor(&window);
            wait(80);
            CHECK(list->findChild<QWidget*>("recordingUnsaved") && list->findChild<QWidget*>("recordingSaveSheet"));
            list->close();
        }
        // A new recording's review closed with shhh (no choice made): kept, never lost.
        {
            Recording fresh = kept;
            fresh.id = QStringLiteral("improvement-rec-2");
            fresh.name = QStringLiteral("Closing take");
            fresh.sheetId.clear();
            auto* review = new RecordingReview(fresh, true, &window);
            review->show();
            wait(40);
            delete review;
            QString keptId;
            for (const Recording& x : RecordingStore::instance().all())
                if (x.name.startsWith("Closing take")) keptId = x.id;
            CHECK(!keptId.isEmpty());
            if (!keptId.isEmpty()) RecordingStore::instance().remove(keptId);
        }
        RecordingStore::instance().remove(kept.id);
    }

    // Menus: at most kMaxRows show; a longer one scrolls, the row the keyboard is on in view.
    {
        Menu m(&window);
        for (int i = 0; i < 40; ++i) m.add(QStringLiteral("Item %1").arg(i + 1), i % 5 == 0 ? "check" : QString());
        m.actions().at(3)->setEnabled(false);
        m.addSeparator();
        m.add("Last");
        m.popup(window.mapToGlobal(QPoint(200, 120)));
        wait(150);
        CHECK(m.isVisible() && m.height() <= m.maximumHeight() && m.scrolls());
        m.setActiveAction(m.actions().first());
        bool alwaysInView = true;
        for (int i = 0; i < 60 && !(m.activeAction() && m.activeAction()->text() == "Last"); ++i) {
            pressKey(&m, Qt::Key_Down);
            if (QAction* a = m.activeAction()) alwaysInView &= m.rect().contains(m.actionGeometry(a));
        }
        wait(60);
        QAction* active = m.activeAction();
        CHECK(alwaysInView && active && m.rect().contains(m.actionGeometry(active)));
        CHECK(active && active->text() == "Last");               // reached the end, past the separator
        CHECK(m.actions().at(3)->isEnabled() == false);          // a disabled row stays disabled
        m.close();
        // A short menu doesn't scroll.
        Menu shortMenu(&window);
        for (int i = 0; i < 4; ++i) shortMenu.add(QStringLiteral("Item %1").arg(i));
        shortMenu.popup(window.mapToGlobal(QPoint(200, 120)));
        wait(100);
        CHECK(shortMenu.isVisible() && !shortMenu.scrolls());
        shortMenu.close();
        // Near the bottom of the screen, a menu below a button opens upward instead.
        const QRect screen = window.screen()->availableGeometry();
        QWidget anchorWin;
        anchorWin.setWindowFlags(Qt::Tool | Qt::FramelessWindowHint);
        anchorWin.setGeometry(screen.left() + 100, screen.bottom() - 60, 120, 40);
        anchorWin.show();
        wait(80);
        Menu below(&anchorWin);
        for (int i = 0; i < 10; ++i) below.add(QStringLiteral("Choice %1").arg(i));
        QRect shown;
        QTimer::singleShot(150, [&] {
            if (QWidget* p = QApplication::activePopupWidget()) { shown = p->geometry(); p->close(); }
        });
        below.popupBelow(&anchorWin);
        CHECK(shown.isValid() && shown.bottom() <= anchorWin.geometry().top() && screen.contains(shown));
        anchorWin.hide();
    }

    // Tooltips: compact, and kept inside the window — a long one wraps to it.
    {
        CHECK(qApp->styleSheet().contains("QToolTip") && qApp->styleSheet().contains("padding: 2px 6px"));
        window.raise();
        window.activateWindow();
        wait(80);
        const QString longTip = QString("A tooltip that runs on and on ").repeated(12);
        const QPoint at = window.mapToGlobal(QPoint(window.width() - 30, window.height() - 30));
        QToolTip::showText(at, longTip, &window);
        wait(200);
        QWidget* tip = nullptr;
        for (QWidget* w : QApplication::topLevelWidgets())
            if (w->objectName() == "qtooltip_label" && w->isVisible()) tip = w;
        if (tip) {
            CHECK(window.frameGeometry().contains(tip->geometry()));
            if (!window.frameGeometry().contains(tip->geometry()))
                std::printf("  FAILINFO tip %d,%d %dx%d in window %d,%d %dx%d\n", tip->x(), tip->y(), tip->width(), tip->height(),
                            window.frameGeometry().x(), window.frameGeometry().y(), window.frameGeometry().width(), window.frameGeometry().height());
        } else {
            std::printf("  (no tooltip shown: the window isn't in front — skipped)\n");
        }
        QToolTip::hideText();
    }

    // Configuration history and comparing: out of the interface; what's recorded is kept.
    {
        bool listed = false;
        for (const Command& c : window.commands()) listed |= c.id.contains("config-history") || c.id.contains("config-compare");
        CHECK(!listed && !window.findChild<QWidget*>("configHistory"));
    }

    // The navigator: Play, Library, Transcribe, Insights.
    {
        auto y = [&](const char* key) { return window.sidebar()->item(key)->mapTo(&window, QPoint(0, 0)).y(); };
        CHECK(y("humanizer") < y("library") && y("collections") < y("midi") && y("audio") < y("history"));
    }

    // Glass: off by default; on, the window and dialogs get a backdrop and see-through surfaces —
    // the theme itself untouched; off again, all as before.
    {
        auto& glass = Glass::instance();
        CHECK(!glass.active() && !GlassSettings::load().enabled);
        const Palette themeBefore = Theme::instance().base();
        const QString sheetBefore = qApp->styleSheet();
        window.go("autoplayer", false);
        wait(80);
        const QImage plain = window.grab().toImage();
        GlassSettings g = glass.settings();
        g.enabled = true;
        glass.setSettings(g);
        wait(150);
        CHECK(glass.active() && GlassSettings::load().enabled);
        CHECK(glass.covers(&window) && glass.covers(window.findChild<Card*>()));
        CHECK(glass.surface(Theme::p().sheet, Glass::Layer::Workspace, &window).alphaF() < 1.0);
        CHECK(qApp->styleSheet().contains("#Root { background: transparent; }"));
        CHECK(Theme::instance().base().bg == themeBefore.bg && Theme::instance().base().border == themeBefore.border);   // the theme as it was
        CHECK(Theme::instance().find(themeBefore.id) && Theme::instance().find(themeBefore.id)->sheet == themeBefore.sheet);
        const QImage glassy = window.grab().toImage();
        CHECK(glassy.size() == plain.size() && glassy != plain);
        // A picture: placed without stretching, softened, kept as shhh's own copy.
        QImage pic(640, 360, QImage::Format_RGB32);
        {
            QPainter p(&pic);
            QLinearGradient lg(0, 0, 640, 360);
            lg.setColorAt(0, QColor("#ff8a3d"));
            lg.setColorAt(1, QColor("#3d7bff"));
            p.fillRect(pic.rect(), lg);
            p.fillRect(QRect(280, 140, 80, 80), Qt::white);
        }
        const QString picPath = tmp + "/glass-backdrop.png";
        CHECK(pic.save(picPath));
        CHECK(glass.setPicture(picPath, &err) && glass.hasPicture() && glass.pictureInfo().contains("640 × 360"));
        const QString copied = QDir(Paths::sub("backgrounds")).filePath(glass.settings().picture);
        CHECK(QFileInfo::exists(copied) && QFileInfo::exists(picPath));
        wait(100);
        const QImage withPicture = window.grab().toImage();
        CHECK(withPicture != glassy);
        // Readable whatever the picture: the veil keeps text clear on the glass.
        {
            QImage white(400, 300, QImage::Format_RGB32);
            white.fill(Qt::white);
            const QString whitePath = tmp + "/glass-white.png";
            CHECK(white.save(whitePath));
            GlassSettings dimless = glass.settings();
            dimless.dim = 0;
            dimless.transparency = 100;
            glass.setSettings(dimless);
            CHECK(glass.setPicture(whitePath, &err));
            wait(80);
            window.grab();   // (painted: the veil is worked out)
            const Palette& t = Theme::instance().base();
            const QColor seen = mix(mix(QColor(Qt::white), t.bg, glass.veil()), t.bg, glass.alpha(Glass::Layer::Chrome));
            CHECK(Theme::contrast(t.text, seen) >= 4.5);
            CHECK(!QFileInfo::exists(copied));                    // the one it replaced: shhh's copy only
            CHECK(QFileInfo::exists(picPath));
        }
        // Not a picture: refused, saying why.
        {
            QFile bad(tmp + "/not-a-picture.png");
            CHECK(bad.open(QIODevice::WriteOnly));
            bad.write("not an image");
            bad.close();
            QString why;
            CHECK(!glass.setPicture(tmp + "/not-a-picture.png", &why) && !why.isEmpty());
            CHECK(!glass.setPicture(tmp + "/missing.webp", &why) && !why.isEmpty());
            CHECK(pic.save(tmp + "/glass-backdrop.bmp"));
            CHECK(!glass.setPicture(tmp + "/glass-backdrop.bmp", &why) && why.contains("PNG"));
        }
        // WebP, through Windows' own codec (where Windows has it).
        {
            const QString webp = tmp + "/tiny.webp";
            QFile f(webp);
            CHECK(f.open(QIODevice::WriteOnly));
            f.write(QByteArray::fromBase64("UklGRhoAAABXRUJQVlA4TA0AAAAvAAAAEAcQERGIiP4HAA=="));   // 1×1, lossless
            f.close();
            QString why;
            const QImage img = Glass::readPicture(webp, &why);
            if (img.isNull()) std::printf("  (WebP: %s)\n", qPrintable(why));
            CHECK(!img.isNull() || why.contains("WebP"));        // read — or an honest reason
        }
        // An animated GIF moves only while wanted; too large, it shows still and says so.
        {
            // Two frames, written by hand (Qt writes no GIFs).
            const QByteArray gif = movingGif(2);
            const QString gifPath = tmp + "/moving.gif";
            QFile f(gifPath);
            CHECK(f.open(QIODevice::WriteOnly));
            f.write(gif);
            f.close();
            CHECK(glass.setPicture(gifPath, &err));
            CHECK(glass.animatedPicture() && glass.pictureInfo().startsWith("Animated GIF"));
            GlassSettings still = glass.settings();
            still.animate = false;
            glass.setSettings(still);
            CHECK(!glass.moving());
            still.animate = true;
            glass.setSettings(still);
            CHECK(glass.moving() == (QGuiApplication::applicationState() == Qt::ApplicationActive));   // only while shhh is in front
            // Too many frames to move smoothly: its first frame, still — and it says so.
            const QString bigPath = tmp + "/long.gif";
            QFile big(bigPath);
            CHECK(big.open(QIODevice::WriteOnly));
            big.write(movingGif(700));
            big.close();
            CHECK(glass.setPicture(bigPath, &err));
            CHECK(glass.hasPicture() && !glass.animatedPicture() && !glass.moving() && glass.pictureNote().contains("Too large"));
        }
        // The settings: every control there, the preview drawn; Reset puts it all back.
        window.go("settings", false);
        wait(120);
        auto* section = window.findChild<GlassSection*>("glassSettings");
        CHECK(section);
        for (const char* name : {"glassEnabled", "glassChoosePicture", "glassFit", "glassPosition", "glassScale", "glassOverall", "glassIntensity",
                                 "glassTransparency", "glassBlur", "glassBorders", "glassHighlights", "glassDim", "glassReset", "glassPreview"})
            CHECK(window.findChild<QWidget*>(name));
        if (auto* blur = window.findChild<Slider*>("glassBlur")) {
            blur->setValue(80);
            CHECK(glass.settings().blur == 80);                  // live
        }
        if (auto* fit = window.findChild<SegmentedControl*>("glassFit")) {
            fit->setIndex(1);
            CHECK(glass.settings().fit == GlassSettings::Fit::Fit);
        }
        clickInModal("Reset");
        window.findChild<QAbstractButton*>("glassReset")->click();
        wait(80);
        CHECK(!glass.active() && glass.settings() == GlassSettings::defaults() && !glass.hasPicture());
        CHECK(qApp->styleSheet() == sheetBefore);                // exactly as before
        CHECK(Theme::instance().base().bg == themeBefore.bg);
    }

    window.go("autoplayer", false);
    SheetStore::instance().remove(sid);
}

// ------------------------------------------------------------ not fullscreen: clipping
// Every page at 1000 × 700 (a window that isn't maximized): nothing wider than the page, and no
// label or button whose text doesn't fit it (cut off at the side, or wrapped lines cut off below).
// Labels that end in "…" on purpose (ElidedLabel) are left out: they show their whole text in a tooltip.
static QStringList clippedText(QWidget* root) {
    QStringList out;
    auto where = [root](QWidget* w) {
        QStringList path;
        for (QWidget* p = w; p && p != root; p = p->parentWidget())
            if (!p->objectName().isEmpty()) { path.prepend(p->objectName()); if (path.size() >= 3) break; }
        return path.join('/');
    };
    for (QLabel* l : root->findChildren<QLabel*>()) {
        if (!l->isVisibleTo(root) || qobject_cast<ElidedLabel*>(l) || l->text().isEmpty() || !l->pixmap().isNull()) continue;
        if (l->textFormat() == Qt::RichText || Qt::mightBeRichText(l->text())) continue;
        if (l->objectName() == "qtooltip_label" || l->width() <= 0) continue;
        const QRect cr = l->contentsRect();
        const int margin = l->margin() * 2 + l->indent() * 0;
        if (l->wordWrap()) {
            const int need = l->heightForWidth(l->width());
            if (need > l->height() + 2)
                out << QStringLiteral("%1 “%2” wraps to %3 px, has %4").arg(where(l), l->text().left(50)).arg(need).arg(l->height());
        } else {
            int widest = 0;
            for (const QString& line : l->text().split('\n')) widest = std::max(widest, l->fontMetrics().horizontalAdvance(line));
            if (widest > cr.width() - margin + 2)
                out << QStringLiteral("%1 “%2” needs %3 px, has %4").arg(where(l), l->text().left(50)).arg(widest).arg(cr.width());
        }
    }
    for (Button* b : root->findChildren<Button*>()) {
        if (!b->isVisibleTo(root) || b->text().isEmpty()) continue;
        if (b->width() + 1 < b->sizeHint().width())
            out << QStringLiteral("%1 button “%2” needs %3 px, has %4").arg(where(b), b->text()).arg(b->sizeHint().width()).arg(b->width());
    }
    return out;
}

static void testClippingAudit(const QString& tmp) {
    Q_UNUSED(tmp);
    section("Not fullscreen: every page at 1000 × 700 — nothing off the side, no text cut short");
    QString err;
    const QString sid = SheetStore::instance().create("Clipping check", "t y u i o p [qe] t\nq w e r t y u i o p", &err);
    CHECK(Autoplayer::instance().loadSheet(sid, &err));
    MainWindow window;
    window.askRecover = [](const RecoveryDraft&) { return 1; };
    window.resize(1000, 700);
    window.show();
    wait(250);
    const QString shots = qEnvironmentVariable("SHHH_SHOTS");
    auto shoot = [&shots](QWidget* w, const QString& name) {
        if (shots.isEmpty() || !w) return;
        QDir().mkpath(shots);
        wait(120);
        w->grab().save(shots + "/" + name + ".png");
    };
    int problems = 0;
    for (const QString& key : MainWindow::pageOrder()) {
        window.go(key, false);
        wait(250);
        Page* page = window.page(key);
        CHECK(page);
        if (!page) continue;
        const bool fits = page->widget()->width() <= page->viewport()->width();
        CHECK(fits);
        if (!fits) std::printf("  FAILINFO %s: content %d px wide in %d\n", qPrintable(key), page->widget()->width(), page->viewport()->width());
        QStringList clipped = clippedText(page->widget());
        if (!clipped.isEmpty()) {   // a list still being laid out (rows built a moment ago): once it has settled
            wait(600);
            clipped = clippedText(page->widget());
        }
        for (const QString& c : clipped) std::printf("  CLIPPED %s: %s\n", qPrintable(key), qPrintable(c));
        problems += int(clipped.size());
        shoot(&window, "clip_" + key);
        shoot(page->widget(), "clip_" + key + "_full");
    }
    // Autoplayer in each mode, and Natural's row: the gear, the modes and the view never overlap.
    window.go("autoplayer", false);
    for (auto m : {Autoplayer::Mode::Automatic, Autoplayer::Mode::Manual, Autoplayer::Mode::Natural}) {
        Autoplayer::instance().setMode(m);
        wait(150);
        const QStringList clipped = clippedText(window.page("autoplayer")->widget());
        for (const QString& c : clipped) std::printf("  CLIPPED autoplayer (mode %d): %s\n", int(m), qPrintable(c));
        problems += int(clipped.size());
    }
    shoot(&window, "clip_autoplayer_natural");
    Autoplayer::instance().setMode(Autoplayer::Mode::Manual);
    // The top bar and the sidebar too.
    {
        const QStringList clipped = clippedText(window.topBar()) + clippedText(window.sidebar());
        for (const QString& c : clipped) std::printf("  CLIPPED chrome: %s\n", qPrintable(c));
        problems += int(clipped.size());
    }
    CHECK_EQ(problems, 0);
    // The profile picker and a choice dialog, at their own size.
    if (!shots.isEmpty()) {
        ProfilePicker picker(&window);
        picker.show();
        wait(150);
        shoot(&picker, "dialog_profile_picker");
        picker.close();
        answerModal([&](QWidget* m) {
            if (m->objectName() != "choiceDialog") return false;
            shoot(m, "dialog_doubtful_notes");
            m->findChild<QAbstractButton*>("choice2")->click();
            return true;
        });
        Library::choose(&window, QStringLiteral("Doubtful notes"), QStringLiteral("12 notes are still marked doubtful."),
                        QStringLiteral("They were heard only faintly, or may be overtones or other sounds. Put them in the sheet anyway, or leave them out?"),
                        {{QStringLiteral("Keep them")}, {QStringLiteral("Leave them out"), {}, {}, true}, {QStringLiteral("Check them first")}}, 2);
        // A long menu, scrolled.
        Menu m(&window);
        for (int i = 0; i < 30; ++i) m.add(QStringLiteral("Sheet %1").arg(i + 1), i % 3 ? QString() : QStringLiteral("sheets"));
        m.popup(window.mapToGlobal(QPoint(300, 80)));
        wait(150);
        m.setActiveAction(m.actions().at(20));
        wait(100);
        shoot(&m, "menu_scrolling");
        m.close();
        // Glass on, with a picture, and its settings.
        QImage pic(1280, 720, QImage::Format_RGB32);
        {
            QPainter p(&pic);
            QLinearGradient lg(0, 0, 1280, 720);
            lg.setColorAt(0, QColor("#2b5876"));
            lg.setColorAt(0.5, QColor("#4e4376"));
            lg.setColorAt(1, QColor("#f7797d"));
            p.fillRect(pic.rect(), lg);
            p.setBrush(QColor(255, 255, 255, 60));
            p.setPen(Qt::NoPen);
            for (int i = 0; i < 12; ++i) p.drawEllipse(QPointF(100 + i * 100, 200 + (i % 3) * 140), 60.0 + i * 4, 60.0 + i * 4);
        }
        const QString picPath = tmp + "/glass-shot.png";
        pic.save(picPath);
        GlassSettings g = Glass::instance().settings();
        g.enabled = true;
        Glass::instance().setSettings(g);
        Glass::instance().setPicture(picPath, &err);
        window.resize(1280, 820);
        window.go("autoplayer", false);
        wait(300);
        shoot(&window, "glass_autoplayer");
        window.go("dashboard", false);
        wait(300);
        shoot(&window, "glass_dashboard");
        window.go("settings", false);
        emit Bus::instance().revealSetting("glass");
        if (auto* glassSection = window.findChild<GlassSection*>("glassSettings")) {
            wait(600);
            shoot(&window, "glass_settings");
            shoot(glassSection, "glass_settings_section");
        }
        Glass::instance().reset();
        wait(100);
    }
    SheetStore::instance().remove(sid);
}
