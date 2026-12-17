// The session recorder, recordings, and the sheets folder. Included by tests.cpp.
#include "core/Recorder.h"

static void testRecorderCore(const QString& tmp) {
    section("Recorder: notes from shhh and from your keys, timing, pauses, recordings");
    auto& rec = Recorder::instance();
    rec.ownKeysHere = [] { return true; };
    QString err;
    const qint64 t0 = KeyListener::nowMs();
    CHECK(rec.start(&err) && rec.state() == Recorder::State::Recording && !rec.start(&err) && !err.isEmpty());
    CHECK(KeyListener::instance().kept());
    const qint64 s = KeyListener::nowMs();
    // shhh plays a chord, then a note.
    rec.shhhDown("tu", s + 100);
    rec.shhhUp('t', s + 300);
    rec.shhhUp('u', s + 350);
    // Your own key Q (the note q), held 200 ms; its auto-repeat isn't a new note.
    rec.keyEvent(0x51, 0, true, false, false, s + 500);
    rec.keyEvent(0x51, 0, true, true, false, s + 550);
    rec.keyEvent(0x51, 0, false, false, false, s + 700);
    // A key shhh kept from the game never played; a shortcut (Ctrl) isn't a note; the trigger isn't.
    rec.keyEvent(0x57, 0, true, false, true, s + 800);
    rec.keyEvent(0x57, 0, false, false, true, s + 850);
    rec.keyEvent(0x45, NaturalInput::Ctrl, true, false, false, s + 900);
    const quint32 trigger = Preferences::instance().keys(Preferences::Action::Trigger).value(0, 0);
    if (trigger) rec.keyEvent(trigger, 0, true, false, false, s + 950);
    // The same key from both: one note until both let go.
    rec.keyEvent(0x52, 0, true, false, false, s + 1000);   // r
    rec.shhhDown("r", s + 1010);
    rec.keyEvent(0x52, 0, false, false, false, s + 1100);
    rec.shhhUp('r', s + 1200);
    // Shift: a black key (Q with Shift is Q, a sharp).
    rec.keyEvent(0x51, NaturalInput::Shift, true, false, false, s + 1300);
    rec.keyEvent(0x51, 0, false, false, false, s + 1400);
    // Still held when it stops: it ends there.
    rec.shhhDown("p", s + 1500);
    wait(std::max<qint64>(0, s + 1600 - KeyListener::nowMs()));
    const Recording r = rec.stop();
    CHECK(rec.state() == Recorder::State::Idle && !KeyListener::instance().kept());
    QStringList keys;
    for (const RecordedNote& n : r.notes) keys << QString(n.key);
    CHECK_EQ(keys.join(""), QString("tuqrQp"));
    if (r.notes.size() == 6) {
        // Times as given, from wherever the clock stood at the start (a millisecond may pass there).
        const qint64 b = r.notes[0].start - 100;
        CHECK(b >= 0 && b <= 5);
        CHECK(r.notes[0].start - b == 100 && r.notes[0].length == 200 && r.notes[0].byShhh);
        CHECK(r.notes[1].start - b == 100 && r.notes[1].length == 250);
        CHECK(r.notes[2].start - b == 500 && r.notes[2].length == 200 && !r.notes[2].byShhh);
        CHECK(r.notes[3].start - b == 1000 && r.notes[3].length == 200);   // until the last of both let go
        CHECK(r.notes[4].pitch == 36 + Notation::pitchOf('Q') && r.notes[4].length == 100);
        CHECK(r.notes[5].length >= 90 && r.duration >= r.notes[5].start + r.notes[5].length - 1);
    }
    CHECK(r.fromShhh() == 3 && r.fromKeys() == 3 && r.chords(30) == 1);   // r began with your key
    Q_UNUSED(t0);

    // Pausing: notes held end at the pause; nothing is recorded while paused; time doesn't run.
    CHECK(rec.start(&err));
    rec.shhhDown("a", KeyListener::nowMs());
    wait(120);
    rec.pause();
    CHECK(rec.state() == Recorder::State::Paused);
    const qint64 atPause = rec.elapsedMs();
    rec.shhhDown("s", KeyListener::nowMs());
    rec.shhhUp('a', KeyListener::nowMs());
    wait(200);
    CHECK(std::abs(rec.elapsedMs() - atPause) <= 2);
    rec.resume();
    rec.shhhDown("d", KeyListener::nowMs());
    wait(60);
    rec.shhhUp('d', KeyListener::nowMs());
    const Recording p = rec.stop();
    CHECK(p.notes.size() == 2 && p.notes[0].key == 'a' && p.notes[1].key == 'd');
    if (p.notes.size() == 2) {
        CHECK(std::abs(p.notes[0].length - atPause) <= 15);
        CHECK(p.notes[1].start >= atPause && p.notes[1].start - atPause < 40);   // the pause took no time
    }

    // Through shhh's real key layer: what KeySender plays is recorded, held as long as sent.
    auto& keysOut = KeySender::instance();
    const bool wasSim = keysOut.simulate;
    keysOut.simulate = true;
    CHECK(rec.start(&err));
    keysOut.press("sd", 150);
    wait(260);
    const Recording k = rec.stop();
    keysOut.simulate = wasSim;
    CHECK(k.notes.size() == 2 && k.notes[0].byShhh && std::abs(k.notes[0].length - 150) < 60 && k.notes[0].start == k.notes[1].start);

    // A recording kept, as MIDI exactly, and as a sheet through shhh's MIDI import.
    Recording keep = r;
    keep.name = "Test recording";
    auto& store = RecordingStore::instance();
    CHECK(store.save(keep, &err) && store.find(keep.id) && store.find(keep.id)->notes.size() == keep.notes.size());
    store.reload();
    CHECK(store.find(keep.id) && store.find(keep.id)->name == "Test recording");
    const Recording back = Recording::fromJson(keep.toJson());
    CHECK(back.notes.size() == keep.notes.size() && back.toJson() == keep.toJson());
    Midi::File f;
    CHECK(Midi::parse(keep.toMidi(), &f, &err) && f.notes.size() == keep.notes.size());
    if (f.notes.size() == keep.notes.size())
        for (int i = 0; i < f.notes.size(); ++i) {
            CHECK(f.tickToUs(f.notes[i].tick) == keep.notes[i].start * 1000 || f.notes[i].pitch != keep.notes[i].pitch);
        }
    const RecordingSheet sheet = makeSheet(keep, "Recorded sheet", 30);
    CHECK(sheet.ok && SheetStore::instance().find(sheet.sheetId) && Notation::parse(SheetStore::instance().find(sheet.sheetId)->text).playable());
    if (sheet.ok) {
        const Notation::Sheet parsed = Notation::parse(SheetStore::instance().find(sheet.sheetId)->text);
        CHECK(parsed.events.first().display() == "[tu]");   // the chord stays a chord
        CHECK(store.setSheet(keep.id, sheet.sheetId) && store.find(keep.id)->sheetId == sheet.sheetId);
        SheetStore::instance().remove(sheet.sheetId);
    }
    CHECK(!makeSheet(Recording{}, "x").ok);
    // Trimming.
    const qint64 b0 = keep.notes[0].start - 100;
    const Recording cut = keep.trimmed(400 + b0, 1250 + b0);
    CHECK(cut.duration == 850 && cut.notes.size() == 2 && cut.notes[0].start == 100 && cut.notes[1].length == 200);
    CHECK(keep.withoutSilence().notes.first().start == 0);
    CHECK(store.rename(keep.id, "Renamed", &err) && store.find(keep.id)->name == "Renamed" && !store.rename(keep.id, "  ", &err));
    CHECK(store.uniqueName("Renamed") == "Renamed (2)");
    CHECK(store.remove(keep.id) && !store.find(keep.id) && !QFile::exists(QDir(store.folder()).filePath(keep.id + ".json")));
    rec.ownKeysHere = {};
    Q_UNUSED(tmp);
}

static void testSheetsFolder(const QString& tmp) {
    section("Sheets folder: moving it, using another, back to the default");
    auto& store = SheetStore::instance();
    QString err;
    const QString a = store.create("Folder test A", "a s d", &err);
    const QString b = store.create("Folder test B", "[as] d", &err);
    CHECK(!a.isEmpty() && !b.isEmpty() && store.saveVersion(a, "v1"));
    const int count = int(store.all().size());
    const QString before = Paths::sheetsDir();
    CHECK(before == QDir::cleanPath(Paths::defaultSheetsDir()) || before == Paths::defaultSheetsDir());
    // Move: everything arrives, then the old copies go; the library is the same.
    const QString moved = tmp + "/my sheets";
    int n = 0;
    CHECK(store.changeFolder(moved, true, &err, &n));
    CHECK(n == count && QDir::cleanPath(Paths::sheetsDir()) == QDir::cleanPath(moved) && Paths::sheetsDirIsCustom());
    CHECK(QFile::exists(moved + "/" + a + ".json") && !QFile::exists(before + "/" + a + ".json"));
    CHECK(QDir(moved + "/versions/" + a).exists() && !QDir(before + "/versions/" + a).exists());
    CHECK(int(store.all().size()) == count && store.find(a) && store.find(b));
    CHECK(!store.versions(a).isEmpty());
    // Not the same folder again; a folder with different files of the same names is refused, unchanged.
    CHECK(!store.changeFolder(moved, true, &err) && !err.isEmpty());
    const QString clash = tmp + "/clash";
    QDir().mkpath(clash);
    writeFile(clash + "/" + a + ".json", "{\"name\":\"Something else\",\"text\":\"q\"}");
    CHECK(!store.changeFolder(clash, true, &err) && err.contains("already has"));
    CHECK(QDir::cleanPath(Paths::sheetsDir()) == QDir::cleanPath(moved) && store.find(a)->name == "Folder test A");
    // Use another folder as it is: its sheets (here, the stranger one), yours left where they are.
    CHECK(store.changeFolder(clash, false, &err) && store.all().size() == 1 && store.find(a) && store.find(a)->name == "Something else");
    CHECK(QFile::exists(moved + "/" + b + ".json"));
    CHECK(store.changeFolder(moved, false, &err) && int(store.all().size()) == count);
    // Back to the default, moving them home.
    CHECK(store.changeFolder(QString(), true, &err) && !Paths::sheetsDirIsCustom() && int(store.all().size()) == count);
    CHECK(QFile::exists(Paths::defaultSheetsDir() + "/" + a + ".json") && !QFile::exists(moved + "/" + a + ".json"));
    store.remove(a);
    store.remove(b);
}

#include "ui/recording/RecordingDialogs.h"
#include <QSizeGrip>
#include <QScrollArea>
#include <QScrollBar>
#include "ui/components/Pager.h"
#include "ui/shell/ControlPanel.h"
#include "ui/shell/TopBar.h"
#include "ui/viewer/Floaters.h"
#include "ui/viewer/SessionFloaters.h"

namespace {
template <typename T> T* topLevel() {
    for (QWidget* w : QApplication::topLevelWidgets())
        if (auto* t = qobject_cast<T*>(w); t && t->isVisible()) return t;
    return nullptr;
}
void clickButton(QAbstractButton* b) {
    if (!b) return;
    b->click();
    wait(30);
}
} // namespace

static void testRecordingUi(const QString& tmp) {
    section("Recorder, Current sheet floater, Control Panel, sheets folder: the UI");
    const QString shots = qEnvironmentVariable("SHHH_RECORDING_SHOTS");
    auto shoot = [&shots](QWidget* w, const QString& name) {
        if (shots.isEmpty() || !w) return;
        QDir().mkpath(shots);
        wait(150);
        w->grab().save(shots + "/" + name + ".png");
    };
    auto& rec = Recorder::instance();
    rec.ownKeysHere = [] { return false; };   // the test machine's own keys aren't part of it
    auto& keysOut = KeySender::instance();
    const bool wasSim = keysOut.simulate;
    keysOut.simulate = true;
    MainWindow window;
    window.askRecover = [](const RecoveryDraft&) { return 1; };
    window.resize(1400, 900);
    window.show();
    wait(150);
    auto& fm = FloaterManager::instance();
    CHECK(fm.kind("recorder") && fm.kind("current-sheet"));

    // The Current sheet floater: the loaded sheet in its own lines; follows playback; click to seek.
    QString err;
    const QString sid = SheetStore::instance().create("Floater sheet", "a s d f\ng [hj] k", &err);
    CHECK(Library::loadIntoAutoplayer(sid, &window, false));
    FloaterWindow* cs = fm.open("current-sheet");
    wait(80);
    auto* view = cs ? cs->findChild<CurrentSheetView*>() : nullptr;
    CHECK(view && !view->noteRect(4).isNull());
    if (view) {
        CHECK(view->noteRect(4).top() > view->noteRect(3).top() + 10);   // "g" begins the sheet's second line
        CHECK(view->noteRect(1).top() == view->noteRect(0).top() && view->noteRect(1).left() > view->noteRect(0).left());
        CHECK(view->lineCount() == 2 && view->noteRect(5).width() > view->noteRect(4).width());   // "[hj]" wider than "g"
        // Only for reading: a click on it does nothing.
        CHECK(view->testAttribute(Qt::WA_TransparentForMouseEvents) && !view->hasMouseTracking());
        // It follows playback.
        Autoplayer::instance().seek(5);
        wait(30);
        auto* where = cs->findChild<QLabel*>("currentSheetPosition");
        CHECK(where && where->text().endsWith("6 / 7"));
        auto* name = cs->findChild<QLabel*>("currentSheetName");
        CHECK(name && name->text() == "Floater sheet");
        // A long line wraps (at a space) in a narrow floater, and scrolls.
        cs->resize(260, 200);
        wait(40);
        CHECK(view->lineCount() >= 2);
    }
    shoot(cs, "floater_current_sheet");

    // The Recorder floater: Record, notes from shhh, Stop opens the review; Save as sheet.
    FloaterWindow* rf = fm.open("recorder");
    wait(80);
    auto* recordButton = rf ? rf->findChild<QAbstractButton*>("recorderRecord") : nullptr;
    CHECK(recordButton);
    // A designed face: always its own size, no size grip.
    CHECK(rf && rf->minimumSize() == rf->maximumSize() && rf->size() == fm.kind("recorder")->size);
    if (auto* grip = rf ? rf->findChild<QSizeGrip*>() : nullptr) CHECK(!grip->isVisible());
    clickButton(recordButton);
    CHECK(rec.state() == Recorder::State::Recording);
    keysOut.press("sd", 120);
    wait(200);
    keysOut.press("f", 80);
    wait(150);
    shoot(rf, "floater_recorder");
    clickButton(rf->findChild<Button*>("recorderPause"));
    CHECK(rec.state() == Recorder::State::Paused);
    clickButton(rf->findChild<Button*>("recorderPause"));
    CHECK(rec.state() == Recorder::State::Recording);
    clickButton(recordButton);
    CHECK(rec.state() == Recorder::State::Idle);
    wait(60);
    auto* review = topLevel<RecordingReview>();
    CHECK(review);
    if (review) {
        CHECK(review->result().notes.size() == 3 && review->result().notes.first().start == 0);   // trimmed to its notes
        shoot(review, "recording_review");
        review->setName("UI take");
        const RecordingSheet s = review->saveAsSheet(false);
        CHECK(s.ok && review->kept() && SheetStore::instance().find(s.sheetId));
        CHECK(RecordingStore::instance().find(review->keptId()) && RecordingStore::instance().find(review->keptId())->sheetId == s.sheetId);
        CHECK(Notation::parse(SheetStore::instance().find(s.sheetId)->text).events.first().display() == "[sd]");
        review->close();
        wait(30);
        SheetStore::instance().remove(s.sheetId);
    }
    // Closed without a choice: kept, not lost.
    const int kept = int(RecordingStore::instance().all().size());
    CHECK(rec.start(&err));
    keysOut.press("g", 60);
    wait(120);
    Recordings::stopAndReview(&window);
    wait(60);
    if (auto* r2 = topLevel<RecordingReview>()) { r2->close(); wait(40); }
    CHECK(int(RecordingStore::instance().all().size()) == kept + 1);
    // Stopping with nothing played: no review, nothing kept.
    CHECK(rec.start(&err));
    Recordings::stopAndReview(&window);
    wait(40);
    CHECK(!topLevel<RecordingReview>() && int(RecordingStore::instance().all().size()) == kept + 1);
    if (topLevel<RecordingReview>() || int(RecordingStore::instance().all().size()) != kept + 1)
        std::printf("  FAILINFO review open %d, recordings %d (kept %d)\n", topLevel<RecordingReview>() != nullptr, int(RecordingStore::instance().all().size()), kept);
    // Recordings: the list.
    auto* list = RecordingsDialog::showFor(&window);
    wait(60);
    CHECK(list && list->findChildren<QWidget*>("recordingRow").size() == int(RecordingStore::instance().all().size()));
    shoot(list, "recordings");
    if (list) list->close();
    wait(30);

    // The Control Panel (once "Local profile"): sections, recording, floaters, quick actions.
    auto* avatar = window.findChild<QAbstractButton*>("controlPanelButton");
    CHECK(avatar && avatar->toolTip().startsWith("Control Panel"));
    ControlPanel* panel = window.topBar()->openControlPanel();
    wait(300);
    CHECK(panel && panel->isVisible());
    if (panel) {
        // Inside the window, under its button, all of it on screen — and in a window this tall, all
        // of its content without scrolling.
        CHECK(!panel->isWindow() && panel->window() == &window && window.rect().contains(panel->geometry()));
        if (auto* sa = panel->findChild<QScrollArea*>()) {
            // (A window too short for it — a small screen — lets it scroll, reaching the window's foot.)
            const bool fits = sa->verticalScrollBar()->maximum() == 0 || panel->geometry().bottom() >= window.height() - 12;
            CHECK(fits);
            if (!fits)
                std::printf("  FAILINFO panel %dx%d viewport %dx%d content %dx%d hint %d min %d\n", panel->width(), panel->height(), sa->viewport()->width(),
                            sa->viewport()->height(), sa->widget()->width(), sa->widget()->height(), sa->widget()->sizeHint().height(),
                            sa->widget()->minimumSizeHint().height());
        }
        // Its button again closes it; Esc too.
        CHECK(!window.topBar()->openControlPanel() && panel->closing());
        wait(300);
        panel = window.topBar()->openControlPanel();
        wait(300);
        QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(panel, &esc);
        CHECK(panel->closing());
        wait(300);
        panel = window.topBar()->openControlPanel();
        wait(300);
        auto* sheetLabel = panel->findChild<QLabel*>("panelSheet");
        CHECK(sheetLabel && sheetLabel->text() == "Floater sheet");
        CHECK(panel->findChild<QAbstractButton*>("panelFloater-recorder") && panel->findChild<QAbstractButton*>("panelFloater-current-sheet")
              && panel->findChild<QAbstractButton*>("panelExit") && panel->findChild<QAbstractButton*>("panelSheetsFolder"));
        shoot(panel, "control_panel");
        // Record from the panel: it stays open, saying so; Stop closes it and opens the review.
        clickButton(panel->findChild<Button*>("panelRecord"));
        CHECK(rec.state() == Recorder::State::Recording && panel->isVisible());
        wait(300);
        CHECK(panel->findChild<QLabel*>("panelRecordState")->text().startsWith("Recording"));
        keysOut.press("a", 50);
        wait(100);
        clickButton(panel->findChild<Button*>("panelRecord"));
        CHECK(rec.state() == Recorder::State::Idle);
        wait(60);
        if (auto* r3 = topLevel<RecordingReview>()) { r3->save(); r3->close(); wait(30); }
    }
    // A floater opened from the panel; the panel closes.
    wait(300);
    const int floaters = int(fm.openFloaters().size());
    panel = window.topBar()->openControlPanel();
    wait(300);
    CHECK(panel);
    if (panel) {
        clickButton(panel->findChild<QAbstractButton*>("panelFloater-current-sheet"));
        CHECK(int(fm.openFloaters().size()) == floaters + 1 && panel->closing());
    }
    wait(300);
    // A short window: the panel fits in it (its content scrolls).
    window.resize(1100, 660);
    wait(100);
    panel = window.topBar()->openControlPanel();
    wait(300);
    CHECK(panel && panel->geometry().bottom() <= window.height());
    if (panel) panel->dismiss();
    wait(300);
    window.resize(1400, 900);
    // Pagination: one middle line, no outlines (pictures for checking by eye).
    if (!shots.isEmpty()) {
        window.go("library", false);
        wait(200);
        if (auto* pager = window.findChild<Pager*>()) shoot(pager, "pager");
    }
    // The palette: recording commands.
    CHECK(window.palette()->runId("record") && rec.state() == Recorder::State::Recording);
    CHECK(window.palette()->runId("record") && rec.state() == Recorder::State::Idle);

    // Settings and the Sheet Library: the sheets folder; the recorder's own-key setting.
    CHECK(window.findChild<QAbstractButton*>("sheetsFolderOpen") && window.findChild<QAbstractButton*>("sheetsFolderChange"));
    CHECK(window.findChild<QAbstractButton*>("openSheetsFolder") && window.findChild<Dropdown*>("recorderOwnKeys"));
    window.findChild<Dropdown*>("recorderOwnKeys")->setCurrent("Anywhere");
    CHECK(rec.ownKeys() == Recorder::OwnKeys::Anywhere);
    window.findChild<Dropdown*>("recorderOwnKeys")->setCurrent("In your game");
    CHECK(rec.ownKeys() == Recorder::OwnKeys::InGame);

    fm.closeAll();
    keysOut.simulate = wasSim;
    rec.ownKeysHere = {};
    for (const Recording& r : QVector<Recording>(RecordingStore::instance().all())) RecordingStore::instance().remove(r.id);
    Autoplayer::instance().unload();
    SheetStore::instance().remove(sid);
    Q_UNUSED(tmp);
}
