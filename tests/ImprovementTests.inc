#include "ui/Glass.h"
#include "ui/pages/GlassSection.h"
#include "ui/pages/ProfilePicker.h"
#include "ui/shell/CompactView.h"
#include <QInputDialog>
#include <QPainter>
#include <QPushButton>
#include <QToolTip>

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
    prefs.setTargetMode(Preferences::TargetMode::Window);
    prefs.setTarget("absent-piano.exe", "Absent Piano");
    bool back = false;
    ap.testTargetFocused = [&back] { return back; };
    const int grace = ap.resumeGraceMs;
    ap.resumeGraceMs = 100;
    QStringList notices;
    auto conn = QObject::connect(&ap, &Autoplayer::notice, [&](const QString& n) { notices << n; });
    prefs.setAutoResume(true);
    CHECK(onDisk("playback/autoResume").toBool());

    CHECK(ap.start(&err));
    wait(300);
    CHECK(ap.paused() && ap.interrupted() && sender.sent.isEmpty());
    CHECK(!notices.isEmpty() && notices.last().contains("plays on when you're back"));
    back = true;
    {
        QElapsedTimer t;
        t.start();
        while (ap.state() != Autoplayer::State::Finished && t.elapsed() < 4000) wait(30);
        wait(300);
    }
    CHECK(ap.state() == Autoplayer::State::Finished && sender.sent == (QStringList{"a", "s", "d", "f"}));
    CHECK(notices.filter("Resumed").size() == 1);
    ap.stop();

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

    back = true;
    sender.sent.clear();
    CHECK(ap.start(&err));
    wait(60);
    ap.pause();
    const QStringList sentAtPause = sender.sent;
    wait(700);
    CHECK(ap.paused() && !ap.interrupted() && sender.sent == sentAtPause);
    ap.stop();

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
    ap.testTargetFocused = nullptr;
    prefs.setTargetMode(Preferences::TargetMode::SystemWide);
    prefs.setTarget({}, {});
    SheetStore::instance().remove(id);
    HumanizerStore::instance().setActiveAuto(previousAuto);
    HumanizerStore::instance().removeAuto(autoId);
    sender.sent.clear();
}

static void testNaturalStrictness() {
    section("Natural: the right note enforced, the case forced, both cases in a chord, wrong notes ignored");
    {
        NaturalMode d;
        CHECK(d.assist.enforce && !d.forceCase && !d.chordCase && !d.ignoreWrong);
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
        CHECK(NaturalMode::fromJson(old).assist.enforce && !NaturalMode::fromJson(old).forceCase);
        CHECK(m.anyCaseMatches() && !d.anyCaseMatches());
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

    {
        NaturalMode nm;
        nm.assist.enabled = true;
        nm.assist.anyKey = false;
        nm.assist.missed = false;
        prefs.setNaturalMode(nm);
        load("Enforce", "t y [qe]");
        CHECK(ap.start(&err));
        CHECK(hookDown('P') && hookUp('P'));
        wait(120);
        CHECK(ap.position() == 1 && ap.noteStatus(0) == Autoplayer::NoteStatus::Assisted && sender.sent == QStringList{"t"});
        wait(80);
        CHECK(!hookDown('Y') && !hookUp('Y'));
        wait(80);
        CHECK(!hookDown('Q'));
        CHECK(hookDown('P'));
        wait(120);
        CHECK(ap.state() == Autoplayer::State::Finished && sender.sent == (QStringList{"t", "e"}));
        CHECK(ap.lastHeard().kind == Autoplayer::Heard::Assisted && ap.lastHeard().assisted == "e");
        CHECK(!hookUp('Q') && hookUp('P'));
        ap.stop();
        nm.assist.enforce = false;
        prefs.setNaturalMode(nm);
        sender.sent.clear();
        CHECK(ap.start(&err));
        CHECK(!hookDown('P') && !hookUp('P'));
        wait(120);
        CHECK(ap.position() == 0 && sender.sent.isEmpty());
        ap.stop();
    }

    {
        NaturalMode nm;
        nm.forceCase = true;
        prefs.setNaturalMode(nm);
        sender.sent.clear();
        load("Force case", "E t [Qe]");
        CHECK(ap.start(&err));
        CHECK(hookDown('E') && hookUp('E'));
        wait(120);
        CHECK(ap.position() == 1 && sender.sent == QStringList{"E"});
        CHECK(ap.noteStatus(0) == Autoplayer::NoteStatus::Assisted && ap.lastHeard().caseForced);
        wait(80);
        CHECK(hookDown('T', NaturalInput::Shift) && hookUp('T'));
        wait(120);
        CHECK(ap.position() == 2 && sender.sent == (QStringList{"E", "t"}));
        wait(80);
        CHECK(!hookDown('E') && hookDown('Q'));
        wait(120);
        CHECK(ap.state() == Autoplayer::State::Finished && sender.sent == (QStringList{"E", "t", "Q"}));
        hookUp('E');
        hookUp('Q');
        ap.stop();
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

    {
        NaturalMode nm;
        nm.chordCase = true;
        prefs.setNaturalMode(nm);
        sender.sent.clear();
        load("Chord case", "[oO] [eE] t");
        CHECK(ap.start(&err));
        CHECK(!hookDown('O'));
        wait(120);
        CHECK(ap.position() == 1 && ap.noteStatus(0) == Autoplayer::NoteStatus::Correct && sender.sent == QStringList{"O"});
        hookUp('O');
        wait(80);
        CHECK(!hookDown('E', NaturalInput::Shift));
        wait(120);
        CHECK(ap.position() == 2 && sender.sent == (QStringList{"O", "e"}));
        hookUp('E');
        ap.stop();
        prefs.setNaturalMode(NaturalMode{});
        sender.sent.clear();
        CHECK(ap.start(&err));
        CHECK(!hookDown('O') && !hookUp('O'));
        wait(150);
        CHECK(ap.position() == 0 && sender.sent.isEmpty());
        ap.stop();
    }

    {
        NaturalMode nm;
        nm.ignoreWrong = true;
        prefs.setNaturalMode(nm);
        sender.sent.clear();
        load("Ignore wrong", "t [qe] y");
        CHECK(ap.start(&err));
        CHECK(hookDown('P') && hookUp('P'));
        wait(120);
        CHECK(ap.position() == 0 && ap.noteStatus(0) != Autoplayer::NoteStatus::Wrong && sender.sent.isEmpty());
        CHECK(ap.lastHeard().kind == Autoplayer::Heard::Ignored);
        CHECK(!hookDown('T') && !hookUp('T'));
        wait(120);
        CHECK(ap.position() == 1 && ap.noteStatus(0) == Autoplayer::NoteStatus::Correct);
        wait(80);
        CHECK(!hookDown('Q') && hookDown('P') && !hookDown('E'));
        wait(120);
        CHECK(ap.position() == 2 && ap.noteStatus(1) == Autoplayer::NoteStatus::Correct && sender.sent.isEmpty());
        hookUp('Q');
        CHECK(hookUp('P'));
        hookUp('E');
        ap.stop();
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

static void testImprovementUi(const QString& tmp) {
    section("Interface: toolbar, profile picker, floater editing, recordings, menus, tooltips, navigator, Glass");
    auto& ap = Autoplayer::instance();
    auto& prefs = Preferences::instance();
    QString err;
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
        auto* viewGroup = window.findChild<QWidget*>("autoplayerViewGroup");
        auto* edit = window.findChild<QWidget*>("autoplayerEditSheet");
        auto* star = window.findChild<QWidget*>("autoplayerStar");
        auto* copy = player ? player->findChild<QWidget*>("copySheet") : nullptr;
        CHECK(modeGroup && tools && gear && view && viewGroup && edit && copy && gear->isVisible() && view->isVisible());
        if (modeGroup && tools && gear && view && viewGroup && edit && copy) {
            CHECK(!rectIn(modeGroup).intersects(rectIn(tools)) && !rectIn(modeGroup).intersects(rectIn(viewGroup)) && !rectIn(viewGroup).intersects(rectIn(tools)));
            CHECK(!rectIn(gear).intersects(rectIn(view)) && !rectIn(modes).intersects(rectIn(view)) && viewGroup->isAncestorOf(view));
            if (rectIn(viewGroup).top() == rectIn(modeGroup).top())
                CHECK(rectIn(viewGroup).left() > rectIn(gear).right());
            auto* bar = window.findChild<QWidget*>("autoplayerToolbar");
            CHECK(bar && std::abs(rectIn(tools).right() - rectIn(bar).right()) <= 1 && rectIn(modeGroup).left() == rectIn(bar).left());
            for (const char* name : {"autoplayerFloat", "autoplayerFocus"}) {
                auto* b = window.findChild<QWidget*>(name);
                CHECK(b && tools->isAncestorOf(b));
            }
            CHECK(!tools->isAncestorOf(edit) && std::abs(rectIn(edit).center().y() - rectIn(copy).center().y()) <= 4
                  && star && rectIn(star).left() > rectIn(edit).right() && rectIn(star).left() - rectIn(edit).right() <= 16
                  && rectIn(copy).left() > rectIn(star).right() && rectIn(copy).left() - rectIn(star).right() <= 16);
            auto* timeline = window.findChild<QWidget*>("timeline");
            CHECK(timeline && timeline->isVisible() && rectIn(copy).right() <= rectIn(timeline).right() && rectIn(timeline).bottom() < rectIn(window.findChild<QWidget*>("autoplayerControls")).top());
            auto* card = window.findChild<QWidget*>("playerBox");
            CHECK(card != nullptr);
            if (!card) return;
            auto topIn = [&](QWidget* w) { return w->mapTo(card, QPoint(0, 0)).y(); };
            const int naturalTop = topIn(tools), besideTop = topIn(viewGroup);
            CHECK(std::abs(rectIn(tools).center().y() - rectIn(viewGroup).center().y()) <= 2);
            for (const auto mode : {Autoplayer::Mode::Automatic, Autoplayer::Mode::Manual, Autoplayer::Mode::Natural}) {
                ap.setMode(mode);
                wait(60);
                CHECK(topIn(tools) == naturalTop && topIn(viewGroup) == besideTop);
            }
            ap.setMode(Autoplayer::Mode::Automatic);
            auto* tick = window.findChild<QWidget*>("autoScheduling");
            auto* timer = window.findChild<QWidget*>("schedule");
            wait(60);
            CHECK(tick && timer && timer->isVisible());
            if (tick && timer) {
                const QRect idle = rectIn(timer);
                for (const int seconds : {9, 45, 600, 3599}) {
                    CHECK(ap.scheduleStart(seconds));
                    wait(40);
                    CHECK(rectIn(timer) == idle && std::abs(idle.center().y() - rectIn(tick).center().y()) <= 2 && idle.left() > rectIn(tick).right());
                    if (seconds == 3599) {
                        player->ensureWidgetVisible(timer);
                        wait(60);
                        shootWidget(&window, QStringLiteral("autoplayer_scheduled_%1").arg(width));
                        player->verticalScrollBar()->setValue(0);
                    }
                    ap.cancelSchedule();
                }
            }
            auto* stateRow = window.findChild<QWidget*>("autoplayerStateRow");
            CHECK(stateRow != nullptr);
            if (stateRow) {
                const auto parts = stateRow->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly);
                for (QWidget* a : parts)
                    for (QWidget* b : parts)
                        if (a != b && a->isVisible() && b->isVisible()) CHECK(!a->geometry().intersects(b->geometry()));
                for (QWidget* a : parts) if (a->isVisible()) CHECK(stateRow->rect().contains(a->geometry()));
            }
            ap.setMode(Autoplayer::Mode::Natural);
            wait(60);
        }
        CHECK(player && player->widget()->width() <= player->viewport()->width());
    }
    window.resize(1440, 960);
    wait(150);
    ap.setMode(Autoplayer::Mode::Manual);

    auto* name = window.findChild<ElidedLabel*>("autoplayerSheetName");
    CHECK(name && name->toolTip().contains(longName));
    window.resize(1000, 860);
    wait(150);
    CHECK(name && name->elided() && name->width() <= name->parentWidget()->width());
    CHECK(SheetStore::instance().find(sid) && SheetStore::instance().find(sid)->name == longName);
    window.resize(1440, 960);
    wait(100);

    auto* resume = window.findChild<Toggle*>("autoResume");
    CHECK(resume && !resume->isChecked());
    if (resume) {
        resume->click();
        CHECK(prefs.autoResume());
        resume->click();
        CHECK(!prefs.autoResume());
    }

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
        CHECK(picker.findChild<QWidget*>("profileChoice-" + mine));
        CHECK(picker.findChildren<QWidget*>("profileChoice-" + mine).size() == 1);
        picker.select(mine);
        CHECK(picker.selected() == mine && prefs.activeProfileId() == before);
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

    {
        auto& rec = Recorder::instance();
        auto recorders = [] {
            int n = 0;
            for (FloaterWindow* w : FloaterManager::instance().openFloaters()) n += w->kindId() == "recorder";
            return n;
        };
        for (FloaterWindow* w : FloaterManager::instance().openFloaters()) if (w->kindId() == "recorder") w->close();
        wait(50);
        CHECK(Recordings::showFloaterOnStart());
        CHECK(rec.start(&err));
        wait(80);
        CHECK(recorders() == 1);
        rec.pause();
        rec.resume();
        wait(50);
        CHECK(recorders() == 1);
        rec.stop();
        CHECK(recorders() == 1);
        for (FloaterWindow* w : FloaterManager::instance().openFloaters()) if (w->kindId() == "recorder") w->hide();
        CHECK(rec.start(&err));
        wait(80);
        CHECK(recorders() == 1);
        for (FloaterWindow* w : FloaterManager::instance().openFloaters())
            if (w->kindId() == "recorder") CHECK(w->isVisible());
        rec.stop();
        Recordings::setShowFloaterOnStart(false);
        for (FloaterWindow* w : FloaterManager::instance().openFloaters()) if (w->kindId() == "recorder") w->close();
        wait(50);
        CHECK(rec.start(&err));
        wait(80);
        CHECK(recorders() == 0);
        rec.stop();
        Recordings::setShowFloaterOnStart(true);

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
                CHECK(dlg->textValue() == "Evening take");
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
            CHECK(save && !save->isVisible() && !Recordings::latestUnsaved());
            if (made) SheetStore::instance().remove(made->id);
            wait(30);
            CHECK(save && save->isVisible());
            f->close();
        }
        {
            auto* list = RecordingsDialog::showFor(&window);
            wait(80);
            CHECK(list->findChild<QWidget*>("recordingUnsaved") && list->findChild<QWidget*>("recordingSaveSheet"));
            list->close();
        }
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
        CHECK(active && active->text() == "Last");
        CHECK(m.actions().at(3)->isEnabled() == false);
        m.close();
        Menu shortMenu(&window);
        for (int i = 0; i < 4; ++i) shortMenu.add(QStringLiteral("Item %1").arg(i));
        shortMenu.popup(window.mapToGlobal(QPoint(200, 120)));
        wait(100);
        CHECK(shortMenu.isVisible() && !shortMenu.scrolls());
        shortMenu.close();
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

    {
        CHECK(qApp->styleSheet().contains("QToolTip") && qApp->styleSheet().contains("padding: 2px 6px"));
        const auto shownTip = []() -> QWidget* {
            for (QWidget* w : QApplication::topLevelWidgets())
                if (w->objectName() == "qtooltip_label" && w->isVisible()) return w;
            return nullptr;
        };
        const auto hover = [&](const QPointer<QWidget>& w, const QPoint& at) -> QRect {
            for (int round = 0; round < 3 && w; ++round) {
                QToolTip::hideText();
                waitUntil([&] { return !shownTip(); }, 2000);
                if (!w) break;
                QHelpEvent help(QEvent::ToolTip, at, w->mapToGlobal(at));
                QApplication::sendEvent(w, &help);
                wait(30);
                if (QWidget* tip = shownTip()) return tip->geometry();
            }
            return {};
        };
        const auto onGlobe = [](QWidget* w, const QRect& part = {}) {
            const QRect own = part.isValid() ? part : w->visibleRegion().boundingRect();
            return QRect(w->mapToGlobal(own.topLeft()), own.size());
        };
        const auto apart = [](const QRect& a, const QRect& b) {
            const int dx = std::max({0, b.left() - a.right() - 1, a.left() - b.right() - 1}), dy = std::max({0, b.top() - a.bottom() - 1, a.top() - b.bottom() - 1});
            return std::max(dx, dy);
        };
        const auto beside = [&](const QRect& tip, const QRect& element, const char* what) {
            const QRect screen = QGuiApplication::screenAt(element.center()) ? QGuiApplication::screenAt(element.center())->availableGeometry() : QRect();
            const bool good = tip.isValid() && apart(tip, element) <= 8 && !tip.intersects(element) && screen.contains(tip);
            if (!good) std::printf("  FAILINFO %s: tip %d,%d %dx%d, element %d,%d %dx%d\n", what, tip.x(), tip.y(), tip.width(), tip.height(), element.x(), element.y(), element.width(), element.height());
            return good;
        };
        const QRect screen = window.screen()->availableGeometry();
        const QRect was = window.geometry();
        const QString longTip = QString("A tooltip that runs on and on ").repeated(12);
        window.go("autoplayer", false);
        for (const QPoint& corner : {screen.topLeft() + QPoint(10, 40), QPoint(screen.right() - 900, screen.top() + 40), QPoint(screen.right() - 900, screen.bottom() - 560)}) {
            window.setGeometry(QRect(corner, QSize(880, 540)));
            wait(150);
            int tried = 0, good = 0;
            QVector<QPointer<QWidget>> all;
            for (QWidget* w : window.findChildren<QWidget*>()) all << w;
            for (const QPointer<QWidget>& w : std::as_const(all)) {
                if (!w || w->toolTip().isEmpty() || !w->isVisible() || w->visibleRegion().isEmpty() || w->height() > 64 || w->window() != &window) continue;
                const QRect seen = w->visibleRegion().boundingRect();
                if (seen.width() < 8 || seen.height() < 8) continue;
                const QString text = w->toolTip();
                for (const QString& t : {text, longTip}) {
                    w->setToolTip(t);
                    const QRect tip = hover(w, seen.center());
                    if (!w) break;
                    ++tried;
                    good += beside(tip, onGlobe(w), qPrintable(w->objectName() + " " + text.left(30)));
                }
                if (!w) continue;
                w->setToolTip(text);
                if (tried >= 40) break;
            }
            CHECK(tried >= 12);
            CHECK_EQ(good, tried);
        }
        window.setGeometry(was);
        wait(120);
        {
            QWidget low;
            low.setGeometry(screen.right() - 260, screen.bottom() - 80, 250, 70);
            QPushButton b("Low", &low);
            b.setGeometry(170, 34, 70, 30);
            b.setToolTip(longTip);
            low.show();
            wait(60);
            const QRect tip = hover(&b, QPoint(35, 15));
            CHECK(beside(tip, onGlobe(&b), "at the corner of the screen") && tip.bottom() < onGlobe(&b).top());
            low.move(screen.left() + 40, screen.top() + 120);
            wait(60);
            CHECK(!shownTip() || !shownTip()->isVisible());
            CHECK(beside(hover(&b, QPoint(35, 15)), onGlobe(&b), "after the window moved"));
        }
        {
            FloaterWindow* f = FloaterManager::instance().open("visual-viewer");
            f->move(screen.left() + 60, screen.bottom() - 260);
            wait(400);
            for (const char* name : {"viewerLayout", "floaterMenu", "floaterClose", "floatingPlay"}) {
                auto* b = f->findChild<QWidget*>(name);
                CHECK(b && beside(hover(b, b->rect().center()), onGlobe(b), name));
            }
            f->close();
        }
        {
            auto* tabs = new SegmentedControl({"One", "Two", "Three"}, 0, &window);
            tabs->setOptionTips({"The first", "The second", longTip});
            tabs->move(260, 200);
            tabs->show();
            tabs->raise();
            wait(30);
            for (int i = 0; i < 3; ++i) CHECK(beside(hover(tabs, tabs->optionRect(i).center()), onGlobe(tabs, tabs->optionRect(i)), "an option of a switch"));
            delete tabs;
            QWidget tall(&window);
            tall.setGeometry(200, 120, 400, 300);
            tall.setToolTip("A large surface");
            tall.show();
            tall.raise();
            wait(30);
            const QPoint at(333, 77);
            const QRect tip = hover(&tall, at);
            const QPoint pointer = tall.mapToGlobal(at);
            CHECK(tip.isValid() && !tip.contains(pointer) && apart(tip, QRect(pointer, QSize(1, 1))) <= 28);
        }
        {
            window.setCompact(true, false);
            wait(400);
            CompactWindow* cw = window.compactWindow();
            CHECK(cw && cw->isVisible());
            int tried = 0, good = 0;
            for (QWidget* w : cw->findChildren<QWidget*>()) {
                if (w->toolTip().isEmpty() || !w->isVisible() || w->visibleRegion().isEmpty() || w->height() > 64 || w->window() != cw) continue;
                ++tried;
                good += beside(hover(w, w->visibleRegion().boundingRect().center()), onGlobe(w), qPrintable("compact " + w->objectName() + " " + w->toolTip().left(30)));
                if (tried >= 25) break;
            }
            CHECK(tried >= 6);
            CHECK_EQ(good, tried);
            QToolTip::hideText();
            window.setCompact(false, false);
            wait(300);
        }
        QToolTip::hideText();
    }

    {
        bool listed = false;
        for (const Command& c : window.commands()) listed |= c.id.contains("config-history") || c.id.contains("config-compare");
        CHECK(!listed && !window.findChild<QWidget*>("configHistory"));
    }

    {
        auto y = [&](const char* key) { return window.sidebar()->item(key)->mapTo(&window, QPoint(0, 0)).y(); };
        CHECK(y("humanizer") < y("library") && y("collections") < y("midi") && y("audio") < y("history"));
    }

    {
        auto& glass = Glass::instance();
        CHECK(!glass.active() && !GlassSettings::forTheme(Theme::instance().currentId()).enabled);
        const Palette themeBefore = Theme::instance().base();
        const QString sheetBefore = qApp->styleSheet();
        window.go("autoplayer", false);
        wait(80);
        const QImage plain = window.grab().toImage();
        GlassSettings g = glass.settings();
        g.enabled = true;
        glass.setSettings(g);
        wait(150);
        CHECK(glass.active() && GlassSettings::forTheme(Theme::instance().currentId()).enabled);
        CHECK(glass.covers(&window) && glass.covers(window.findChild<Card*>()));
        CHECK(glass.surface(Theme::p().sheet, Glass::Layer::Workspace, &window).alphaF() < 1.0);
        CHECK(qApp->styleSheet().contains("#Root { background: transparent; }"));
        CHECK(Theme::instance().base().bg == themeBefore.bg && Theme::instance().base().border == themeBefore.border);
        CHECK(Theme::instance().find(themeBefore.id) && Theme::instance().find(themeBefore.id)->sheet == themeBefore.sheet);
        const QImage glassy = window.grab().toImage();
        CHECK(glassy.size() == plain.size() && glassy != plain);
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
            window.grab();
            const Palette& t = Theme::instance().base();
            const QColor seen = mix(mix(QColor(Qt::white), t.bg, glass.veil()), t.bg, glass.alpha(Glass::Layer::Chrome));
            CHECK(Theme::contrast(t.text, seen) >= 4.5);
            CHECK(!QFileInfo::exists(copied));
            CHECK(QFileInfo::exists(picPath));
        }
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
        {
            const QString webp = tmp + "/tiny.webp";
            QFile f(webp);
            CHECK(f.open(QIODevice::WriteOnly));
            f.write(QByteArray::fromBase64("UklGRhoAAABXRUJQVlA4TA0AAAAvAAAAEAcQERGIiP4HAA=="));
            f.close();
            QString why;
            const QImage img = Glass::readPicture(webp, &why);
            if (img.isNull()) std::printf("  (WebP: %s)\n", qPrintable(why));
            CHECK(!img.isNull() || why.contains("WebP"));
        }
        {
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
            CHECK(glass.moving() == (QGuiApplication::applicationState() == Qt::ApplicationActive));
            const QString bigPath = tmp + "/long.gif";
            QFile big(bigPath);
            CHECK(big.open(QIODevice::WriteOnly));
            big.write(movingGif(700));
            big.close();
            CHECK(glass.setPicture(bigPath, &err));
            CHECK(glass.hasPicture() && !glass.animatedPicture() && !glass.moving() && glass.pictureNote().contains("Too large"));
        }
        window.go("settings", false);
        wait(120);
        CHECK(!window.findChild<GlassSection*>("glassSettings"));
        emit Bus::instance().editTheme(QString());
        wait(400);
        if (auto* editor = window.findChild<ThemeEditor*>("themeCreator")) { editor->showSection(3); wait(200); }
        auto* section = window.findChild<GlassSection*>("editor-glassSettings");
        CHECK(section && section->isVisible());
        for (const char* name : {"editor-glassEnabled", "editor-glassChoosePicture", "editor-glassFit", "editor-glassPosition", "editor-glassScale",
                                 "editor-glassOverall", "editor-glassIntensity", "editor-glassTransparency", "editor-glassBlur", "editor-glassBorders",
                                 "editor-glassHighlights", "editor-glassDim", "editor-glassReset"})
            CHECK(window.findChild<QWidget*>(name));
        CHECK(window.findChild<QWidget*>("themePreview"));
        auto* editor = window.findChild<ThemeEditor*>("themeCreator");
        CHECK(editor);
        const GlassSettings shown = glass.settings();
        if (auto* blur = window.findChild<Slider*>("editor-glassBlur"); blur && editor) {
            blur->setValue(80);
            CHECK(editor->draftGlass().blur == 80 && editor->dirty() && glass.settings() == shown);
        }
        if (auto* fit = window.findChild<SegmentedControl*>("editor-glassFit"); fit && editor) {
            fit->setIndex(1);
            CHECK(editor->draftGlass().fit == GlassSettings::Fit::Fit && glass.settings() == shown);
        }
        window.findChild<QAbstractButton*>("editor-glassReset")->click();
        wait(80);
        CHECK(editor && editor->draftGlass() == GlassSettings::defaults() && glass.settings() == shown);
        if (editor) editor->discardChanges();
        CHECK(editor && !editor->dirty());
        glass.reset();
        wait(80);
        CHECK(!glass.active() && glass.settings() == GlassSettings::defaults() && !glass.hasPicture());
        CHECK(GlassSettings::forTheme(Theme::instance().currentId()) == GlassSettings::defaults());
        CHECK(qApp->styleSheet() == sheetBefore);
        CHECK(Theme::instance().base().bg == themeBefore.bg);
    }

    window.go("autoplayer", false);
    SheetStore::instance().remove(sid);
}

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
    section("Not fullscreen: every page at 1000 × 700: nothing off the side, no text cut short");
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
        const bool fits = waitUntil([&] { return page->widget()->width() <= page->viewport()->width(); }, 2000);
        CHECK(fits);
        if (!fits) std::printf("  FAILINFO %s: content %d px wide in %d\n", qPrintable(key), page->widget()->width(), page->viewport()->width());
        QStringList clipped = clippedText(page->widget());
        if (!clipped.isEmpty()) {
            wait(600);
            clipped = clippedText(page->widget());
        }
        for (const QString& c : clipped) std::printf("  CLIPPED %s: %s\n", qPrintable(key), qPrintable(c));
        problems += int(clipped.size());
        shoot(&window, "clip_" + key);
        shoot(page->widget(), "clip_" + key + "_full");
    }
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
    {
        const QStringList clipped = clippedText(window.topBar()) + clippedText(window.sidebar());
        for (const QString& c : clipped) std::printf("  CLIPPED chrome: %s\n", qPrintable(c));
        problems += int(clipped.size());
    }
    CHECK_EQ(problems, 0);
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
        Menu m(&window);
        for (int i = 0; i < 30; ++i) m.add(QStringLiteral("Sheet %1").arg(i + 1), i % 3 ? QString() : QStringLiteral("sheets"));
        m.popup(window.mapToGlobal(QPoint(300, 80)));
        wait(150);
        m.setActiveAction(m.actions().at(20));
        wait(100);
        shoot(&m, "menu_scrolling");
        m.close();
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
        emit Bus::instance().editTheme(QString());
        wait(400);
        if (auto* editor = window.findChild<ThemeEditor*>("themeCreator")) { editor->showSection(3); wait(300); }
        if (auto* glassSection = window.findChild<GlassSection*>("editor-glassSettings")) {
            wait(300);
            shoot(&window, "glass_settings");
            shoot(glassSection, "glass_settings_section");
        }
        Glass::instance().reset();
        wait(100);
    }
    SheetStore::instance().remove(sid);
}
