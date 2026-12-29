#include "core/PlaybackThread.h"
#include "ui/library/BracketOptions.h"

static void blockMainThread(int ms) {
    QElapsedTimer t;
    t.start();
    volatile double x = 1.0;
    while (t.elapsed() < ms) for (int i = 0; i < 2000; ++i) x = std::sqrt(x + i);
}

static void testPlaybackThread() {
    section("playback thread: notes on time while the window is busy, keys answered at once, loops, pausing, speed");
    auto& ap = Autoplayer::instance();
    auto& prefs = Preferences::instance();
    auto& sender = KeySender::instance();
    auto& kl = KeyListener::instance();
    auto& thread = PlaybackThread::instance();
    CHECK(!thread.onThread());
    bool there = false;
    thread.run([&] { there = thread.onThread(); });
    CHECK(there);
    {
        QVector<int> order;
        qint64 late = 0;
        thread.run([&] {
            const qint64 now = PlaybackThread::nowUs();
            thread.at(now + 20000, PlaybackThread::Stroke, [&, now] { order << 2; late = PlaybackThread::nowUs() - now - 20000; });
            thread.at(now + 10000, PlaybackThread::Stroke, [&] { order << 1; });
            thread.at(now + 15000, PlaybackThread::Program, [&] { order << 9; });
            thread.cancel(PlaybackThread::Program);
        });
        blockMainThread(60);
        thread.run([] {});
        CHECK(order == (QVector<int>{1, 2}));
        CHECK(late >= 0 && late < 15000);
        std::printf("    a timer 20 ms away went off %.2f ms late%s\n", late / 1000.0, thread.highResolution() ? "" : " (no high-resolution timer here)");
    }

    sender.simulate = true;
    ap.allowSelfTarget = true;
    ap.stop();
    const int speed = prefs.speedPercent();
    prefs.setSpeedPercent(100);
    const bool holdNote = prefs.holdNote();
    prefs.setTargetMode(Preferences::TargetMode::SystemWide);
    AutoProfile quick = HumanizerStore::instance().automatic();
    quick.baseDelayMs = 40;
    quick.countdownSec = 0;
    quick.dashPauseMs = quick.linePauseMs = 0;
    const QString previousAuto = HumanizerStore::instance().activeAutoId();
    const QString autoId = HumanizerStore::instance().saveAuto(quick);
    HumanizerStore::instance().setActiveAuto(autoId);
    QString err, text;
    const QString scale = "asdfghjkl";
    for (int i = 0; i < 40; ++i) text += QString(scale[i % 9]) + ' ';
    const QString id = SheetStore::instance().create("Thread test", text.trimmed(), &err);
    ap.setMode(Autoplayer::Mode::Automatic);
    CHECK(ap.loadSheet(id, &err) && ap.total() == 40);
    auto reset = [&] { sender.sent.clear(); sender.sentAt.clear(); };

    reset();
    CHECK(ap.start(&err));
    blockMainThread(1300);
    CHECK_EQ(ap.position(), 0);
    wait(700);
    CHECK(ap.state() == Autoplayer::State::Finished);
    CHECK_EQ(sender.sent.join(' '), text.trimmed());
    CHECK(sender.sentAt.size() == 40);
    if (sender.sentAt.size() == 40) {
        double worst = 0;
        qint64 due = sender.sentAt[0];
        for (int i = 1; i < 40; ++i) {
            due += ap.plan().notes[i].gapMs * 1000LL;
            worst = std::max(worst, std::abs(double(sender.sentAt[i] - due)) / 1000.0);
        }
        const auto st = ap.timingStats();
        std::printf("    40 notes with the window blocked: worst %.2f ms off the plan (late by %.2f ms on average, %.2f at most)\n", worst, st.averageMs, st.worstMs);
        CHECK(worst < 12);
        CHECK_EQ(st.notes, 40);
    }
    CHECK(!PlaybackHistory::instance().all().isEmpty() && PlaybackHistory::instance().all().first().notesPlayed == 40
          && PlaybackHistory::instance().all().first().completed);

    ap.setLoop(2, 4);
    ap.setLoopCount(3);
    ap.seek(0);
    reset();
    int told = 0;
    auto conn = QObject::connect(&ap, &Autoplayer::noteStarted, [&](int) { ++told; });
    CHECK(ap.start(&err));
    blockMainThread(900);
    wait(1500);
    CHECK(ap.state() == Autoplayer::State::Finished);
    CHECK_EQ(sender.sent.size(), 46);
    CHECK_EQ(told, 46);
    CHECK_EQ(sender.sent.mid(0, 14).join(""), QString("asdfgdfgdfghjk"));
    QObject::disconnect(conn);
    ap.setLoopCount(0);
    ap.clearLoop();

    prefs.setLoop(true);
    CHECK(ap.start(&err));
    wait(1750);
    CHECK(ap.active() && ap.position() < 12 && sender.sent.size() > 80);
    ap.stop();
    const int stoppedAt = int(sender.sent.size());
    CHECK_EQ(sender.keysDown(), 0);
    wait(200);
    CHECK_EQ(int(sender.sent.size()), stoppedAt);
    prefs.setLoop(false);

    reset();
    CHECK(ap.start(&err));
    wait(300);
    prefs.setSpeedPercent(200);
    wait(200);
    prefs.setSpeedPercent(60);
    wait(150);
    prefs.setSpeedPercent(300);
    wait(900);
    CHECK(ap.state() == Autoplayer::State::Finished);
    CHECK_EQ(sender.sent.join(' '), text.trimmed());
    prefs.setSpeedPercent(100);

    const quint32 pauseVk = prefs.keys(Preferences::Action::Pause).first();
    auto key = [&](quint32 vk, bool down) { thread.run([&] { kl.act(vk, down, false); }); };
    reset();
    CHECK(ap.start(&err));
    wait(300);
    key(pauseVk, true);
    blockMainThread(250);
    const int atPause = ap.position();
    sender.flush();
    const int sentAtPause = int(sender.sent.size());
    emit kl.pressed(pauseVk, false, 0, KeyListener::nowMs());
    key(pauseVk, false);
    emit kl.released(pauseVk);
    CHECK(ap.paused() && ap.position() >= atPause && ap.position() == sentAtPause);
    wait(150);
    CHECK_EQ(int(sender.sent.size()), sentAtPause);
    CHECK(ap.resume(&err));
    wait(2000);
    CHECK(ap.state() == Autoplayer::State::Finished && sender.sent.join(' ') == text.trimmed());

    ap.setMode(Autoplayer::Mode::Manual);
    prefs.setHoldNote(true);
    const quint32 trigger = prefs.keys(Preferences::Action::Trigger).first();
    reset();
    CHECK(ap.start(&err));
    const qint64 pressed = PlaybackThread::nowUs();
    key(trigger, true);
    CHECK_EQ(sender.keysDown(), 1);
    blockMainThread(120);
    CHECK_EQ(sender.keysDown(), 1);
    key(trigger, false);
    CHECK_EQ(sender.keysDown(), 0);
    key(trigger, true);
    key(trigger, false);
    sender.flush();
    CHECK(sender.sent == (QStringList{"a", "s"}));
    CHECK(sender.sentAt.first() - pressed < 5000);
    std::printf("    trigger key to note: %.2f ms\n", (sender.sentAt.first() - pressed) / 1000.0);
    for (int i = 0; i < 2; ++i) { emit kl.pressed(trigger, false, 0, KeyListener::nowMs()); emit kl.released(trigger); }
    CHECK_EQ(ap.position(), 2);
    wait(60);
    CHECK(ap.position() == 2 && sender.sent.size() == 2 && ap.notesHeld() == 0);
    CHECK(ap.seek(7));
    key(trigger, true);
    key(trigger, false);
    sender.flush();
    CHECK_EQ(sender.sent.last(), QString("k"));
    emit kl.pressed(trigger, false, 0, KeyListener::nowMs());
    emit kl.released(trigger);
    CHECK_EQ(ap.position(), 8);
    ap.stop();

    prefs.setHoldNote(holdNote);
    prefs.setSpeedPercent(speed);
    ap.setMode(Autoplayer::Mode::Manual);
    ap.unload();
    SheetStore::instance().remove(id);
    HumanizerStore::instance().setActiveAuto(previousAuto);
    HumanizerStore::instance().removeAuto(autoId);
    ap.allowSelfTarget = false;
    reset();
}

static void testLongNotes() {
    section("long notes: on the piano and the note view for their whole length, gone when they're let go");
    auto& ap = Autoplayer::instance();
    auto& sender = KeySender::instance();
    auto& prefs = Preferences::instance();
    sender.simulate = true;
    ap.allowSelfTarget = true;
    ap.stop();
    prefs.setTargetMode(Preferences::TargetMode::SystemWide);
    prefs.setSpeedPercent(100);
    QString err;
    const QString id = SheetStore::instance().create("Long note", "t y u i", &err);
    CHECK(ap.loadSheet(id, &err));
    const QString delays = DelayStore::instance().create("Long first note");
    DelayProfile dp = *DelayStore::instance().find(delays);
    NoteOverride o;
    o.holdMs = 5000;
    dp.notes.insert(ap.noteIds().first(), o);
    CHECK(DelayStore::instance().save(dp));
    SheetState st = SheetStateStore::instance().get(id);
    st.autoDelays = delays;
    SheetStateStore::instance().set(id, st);
    CHECK(ap.plan().notes[0].customHold && ap.plan().notes[0].durationMs == 5000);
    PianoLook look = PianoLook::current();
    const PianoLook before = look;
    look.motion = PianoLook::Falling;
    PianoLooks::instance().set(look);
    PianoKeyboard piano;
    piano.setFill(true);
    piano.resize(900, 420);
    piano.show();
    ap.setMode(Autoplayer::Mode::Automatic);
    CHECK(ap.start(&err));
    wait(60);
    auto lit = [&] {
        const int pitch = Notation::pitchOf('t');
        const QRectF keys = piano.keysRect();
        const QPoint p(int(piano.layout().center(pitch)), int(keys.top() - 8));
        const QImage img = piano.grab().toImage();
        const int empty = int(piano.layout().center(Notation::pitchOf('1')));
        return img.pixelColor(p) != img.pixelColor(QPoint(empty, p.y()));
    };
    CHECK(lit());
    QElapsedTimer t;
    t.start();
    wait(2600);
    CHECK(piano.noteRect(0).height() > 10);
    CHECK(lit());
    CHECK(SoundingKeys::instance().isActive(Notation::pitchOf('t')));
    wait(int(std::max<qint64>(0, 5600 - t.elapsed())));
    CHECK(!SoundingKeys::instance().isActive(Notation::pitchOf('t')));
    CHECK(!lit());
    ap.stop();
    ap.setMode(Autoplayer::Mode::Manual);
    const bool holdNote = prefs.holdNote();
    prefs.setHoldNote(true);
    CHECK(ap.seek(1) && ap.start(&err));
    const quint32 trigger = prefs.keys(Preferences::Action::Trigger).first();
    emit KeyListener::instance().pressed(trigger, false, 0, KeyListener::nowMs());
    wait(1800);
    CHECK(piano.noteRect(1).height() >= 10);
    emit KeyListener::instance().released(trigger);
    wait(120);
    CHECK(piano.noteRect(1).height() < 10);
    ap.stop();
    prefs.setHoldNote(holdNote);
    PianoLooks::instance().set(before);
    DelayStore::instance().remove(delays);
    SheetStateStore::instance().set(id, SheetState{});
    ap.unload();
    SheetStore::instance().remove(id);
    ap.allowSelfTarget = false;
    sender.sent.clear();
}

static void wheelOver(QWidget* w, int delta) {
    const QPointF at(w->width() / 2.0, w->height() / 2.0);
    QWheelEvent e(at, w->mapToGlobal(at), {}, QPoint(0, delta), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(w, &e);
}

static void testMenus() {
    section("menus: every row of a long one reached with the wheel, the arrows and the keys; never off the screen");
    QWidget window;
    window.resize(600, 400);
    window.show();
    wait(60);
    const QRect screen = window.screen()->availableGeometry();
    for (int kind = 0; kind < 2; ++kind) {
        Menu m(&window);
        for (int i = 0; i < 40; ++i) {
            if (kind == 0) m.add(QStringLiteral("Item %1").arg(i + 1));
            else m.addChoice(QStringLiteral("Choice %1").arg(i + 1), QStringLiteral("What choice number %1 does, said in a line").arg(i + 1), i == 2, {});
        }
        const bool pointerLeft = QCursor::pos().x() < screen.center().x();
        const QPoint at(pointerLeft ? screen.center().x() + 60 : screen.left() + 40, screen.bottom() - 120);
        m.popup(at);
        wait(150);
        CHECK(m.scrolls() && screen.contains(m.geometry()));
        CHECK(m.geometry().adjusted(-8, -8, 8, 8).contains(at));
        CHECK(!m.moreAbove() && m.moreBelow());
        auto* up = m.findChild<QWidget*>("menuScrollUp");
        auto* down = m.findChild<QWidget*>("menuScrollDown");
        CHECK(up && down && down->isVisible() && !up->isVisible());
        if (!up || !down) { m.close(); continue; }
        const int first = m.actionGeometry(m.actions().first()).top();
        wheelOver(&m, -120);
        CHECK(m.actionGeometry(m.actions().first()).top() < first - 40);
        CHECK(up->isVisible());
        for (int i = 0; i < 40 && m.moreBelow(); ++i) wheelOver(&m, -120);
        CHECK(!m.moreBelow() && m.rect().contains(m.actionGeometry(m.actions().last())) && !down->isVisible());
        QEnterEvent in(QPointF(5, 5), QPointF(5, 5), up->mapToGlobal(QPointF(5, 5)));
        QApplication::sendEvent(up, &in);
        for (int i = 0; i < 100 && m.moreAbove(); ++i) wait(60);
        CHECK(!m.moreAbove() && !up->isVisible() && m.rect().contains(m.actionGeometry(m.actions().first())));
        m.close();
    }
    Menu big(&window);
    auto* panel = new QWidget;
    panel->setMinimumSize(260, screen.height() + 600);
    big.addWidget(panel);
    big.popup(screen.topLeft() + QPoint(100, 100));
    wait(150);
    auto* area = big.findChild<QScrollArea*>("menuPanelScroll");
    CHECK(area && screen.contains(big.geometry()) && area->verticalScrollBar()->maximum() > 0);
    big.close();
}

static void testSessionBox() {
    section("the Session box: one height in every tab and mode, tabs across its width, the tempo in full");
    auto& ap = Autoplayer::instance();
    auto& prefs = Preferences::instance();
    QString err;
    const QString id = SheetStore::instance().create("Session box", "t y u i o p t y u i o p", &err);
    CHECK(ap.loadSheet(id, &err));
    KeySender::instance().simulate = true;
    ap.allowSelfTarget = true;
    prefs.setTargetMode(Preferences::TargetMode::SystemWide);
    MainWindow window;
    window.askRecover = [](const RecoveryDraft&) { return 1; };
    window.resize(1280, 800);
    window.show();
    window.go("autoplayer", false);
    wait(250);
    auto* box = window.findChild<QWidget*>("sessionBox");
    auto* tabs = window.findChild<TabBar*>("sessionTabs");
    auto* bpm = window.findChild<QSpinBox*>("bpm");
    auto* speed = window.findChild<QSpinBox*>("speed");
    CHECK(box && tabs && bpm && speed);
    if (!box || !tabs || !bpm || !speed) return;
    QSet<int> heights;
    for (const QSize size : {QSize(1280, 800), QSize(900, 640), QSize(1700, 1000)}) {
        window.resize(size);
        wait(250);
        heights.clear();
        int least = INT_MAX, most = 0;
        for (int i = 0; i < tabs->count(); ++i) { least = std::min(least, tabs->tabRect(i).width()); most = std::max(most, tabs->tabRect(i).width()); }
        CHECK(most - least <= 1 && tabs->tabRect(0).left() == 0 && tabs->tabRect(tabs->count() - 1).right() == tabs->width() - 1);
        for (auto m : {Autoplayer::Mode::Automatic, Autoplayer::Mode::Manual, Autoplayer::Mode::Natural}) {
            ap.setMode(m);
            for (int i = 0; i < tabs->count(); ++i) {
                tabs->setIndex(i);
                wait(30);
                heights << box->height();
                auto* area = qobject_cast<QScrollArea*>(box->findChild<QStackedWidget*>("sessionPages")->currentWidget());
                CHECK(area && area->widget()->width() <= area->viewport()->width());
            }
        }
        CHECK_EQ(heights.size(), 1);
    }
    window.resize(1280, 800);
    heights.clear();
    ap.setMode(Autoplayer::Mode::Automatic);
    tabs->setIndex(1);
    wait(200);
    CHECK(ap.start(&err));
    for (const int v : {100, 250, 35, 400}) {
        speed->setValue(v);
        wait(60);
        CHECK(bpm->isVisible());
        const int need = bpm->fontMetrics().horizontalAdvance(bpm->text());
        auto* edit = bpm->findChild<QLineEdit*>();
        CHECK(edit && edit->width() >= need);
        CHECK(bpm->mapTo(box, QPoint(bpm->width(), 0)).x() <= box->width() - 12);
        CHECK(speed->mapTo(box, QPoint(speed->width(), 0)).x() <= box->width() - 12);
        heights << box->height();
    }
    CHECK_EQ(heights.size(), 1);
    ap.stop();
    speed->setValue(100);
    ap.setMode(Autoplayer::Mode::Manual);
    ap.unload();
    SheetStore::instance().remove(id);
    ap.allowSelfTarget = false;
    KeySender::instance().sent.clear();
}

static void testProbe() {
    struct Log : QObject {
        QElapsedTimer t;
        QWidget* canvas = nullptr;
        int lines = 0;
        bool eventFilter(QObject* o, QEvent* e) override {
            if (!canvas || lines > 1500) return false;
            const auto ty = e->type();
            if (ty == QEvent::Timer || ty == QEvent::LayoutRequest || (ty == QEvent::Resize && (o == canvas || o->objectName().startsWith("configuration") || o == canvas->parentWidget()))) {
                ++lines;
                QObject* up = o->parent();
                std::printf("    %.1f %s %s '%s' in %s '%s' canvas %d", t.nsecsElapsed() / 1e6, ty == QEvent::Timer ? "TIMER" : ty == QEvent::Resize ? "RESIZE" : "LAYOUT", o->metaObject()->className(),
                            qPrintable(o->objectName()), up ? up->metaObject()->className() : "-", up ? qPrintable(up->objectName()) : "", canvas->height());
                if (ty == QEvent::Resize) std::printf(" to %d", static_cast<QResizeEvent*>(e)->size().height());
                std::printf("\n");
            }
            return false;
        }
    } log;
    MainWindow window;
    window.askRecover = [](const RecoveryDraft&) { return 1; };
    window.show();
    window.resize(1280, 760);
    window.go("humanizer", false);
    wait(800);
    auto* page = static_cast<HumanizerPage*>(window.page("humanizer"));
    page->showAutomatic(true);
    wait(1500);
    qApp->installEventFilter(&log);
    log.canvas = page->widget();
    log.t.start();
    page->showAutomatic(false);
    std::printf("    %.1f --- back from the change\n", log.t.nsecsElapsed() / 1e6);
    while (log.t.elapsed() < 600) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        std::printf("  pass at %lld: canvas %d wants %d, %d clipped\n", log.t.elapsed(), log.canvas->height(), log.canvas->heightForWidth(log.canvas->width()), int(clippedText(log.canvas).size()));
        QThread::msleep(5);
    }
    log.canvas = nullptr;
    qApp->removeEventFilter(&log);
}

static int misfits(Page* page, const QString& where) {
    for (int i = 0; i < 2; ++i) {
        if (i) wait(600);
        if (page->widget()->width() <= page->viewport()->width() && clippedText(page->widget()).isEmpty()) return 0;
    }
    int wrong = 0;
    if (page->widget()->width() > page->viewport()->width()) {
        ++wrong;
        std::printf("  TOO WIDE %s: %d px in %d\n", qPrintable(where), page->widget()->width(), page->viewport()->width());
        for (const QWidget* w : page->widget()->findChildren<QWidget*>()) {
            const int need = std::max(w->minimumWidth(), w->minimumSizeHint().width());
            if (!w->isVisible() || need < page->viewport()->width() * 2 / 5) continue;
            bool inner = true;
            for (const QWidget* c : w->findChildren<QWidget*>()) inner &= !(c->isVisible() && std::max(c->minimumWidth(), c->minimumSizeHint().width()) >= need - 60);
            if (!inner) continue;
            QString text;
            if (auto* own = qobject_cast<const QLabel*>(w)) text = own->text();
            for (const QLabel* l : w->findChildren<QLabel*>()) if (text.isEmpty() && l->isVisible()) text = l->text();
            for (const QAbstractButton* b : w->findChildren<QAbstractButton*>()) if (text.isEmpty() && b->isVisible()) text = b->text();
            std::printf("    %s '%s' in '%s' needs %d, has %d  \"%s\"\n", w->metaObject()->className(), qPrintable(w->objectName()), qPrintable(w->parentWidget()->objectName()), need, w->width(), qPrintable(text.left(40)));
        }
    }
    for (const QString& c : clippedText(page->widget())) { ++wrong; std::printf("  CLIPPED %s: %s\n", qPrintable(where), qPrintable(c)); }
    for (const QLabel* l : page->widget()->findChildren<QLabel*>()) {
        if (!l->isVisible() || !l->wordWrap() || l->text().isEmpty() || l->heightForWidth(l->width()) <= l->height() + 2) continue;
        for (const QWidget* w = l; w && w != page->widget(); w = w->parentWidget())
            std::printf("      %s '%s' %d x %d wants %d, at least %d\n", w->metaObject()->className(), qPrintable(w->objectName()), w->width(), w->height(), w->heightForWidth(w->width()), w->minimumSizeHint().height());
    }
    return wrong;
}

static void testResizing() {
    section("resizing: every page in windows of every size, with and without the navigation bar: nothing cut off");
    QString err;
    const QString sid = SheetStore::instance().create("Resizing check", "t y u i o p [qe] t\nq w e r t y u i o p", &err);
    CHECK(Autoplayer::instance().loadSheet(sid, &err));
    const QVariant midiHistory = Paths::settings().value("midi/history");
    QJsonObject imported{{"sheet", sid}, {"file", "a-rather-long-file-name-for-the-check.mid"}, {"at", QDateTime::currentDateTime().toString(Qt::ISODate)}};
    Paths::settings().setValue("midi/history", QString::fromUtf8(QJsonDocument(QJsonArray{imported, imported}).toJson(QJsonDocument::Compact)));
    MainWindow window;
    window.askRecover = [](const RecoveryDraft&) { return 1; };
    window.show();
    const QString shots = qEnvironmentVariable("SHHH_SHOTS");
    int problems = 0;
    for (const QSize size : {QSize(520, 400), QSize(640, 480), QSize(900, 640), QSize(1080, 700), QSize(1280, 760), QSize(1600, 900)})
        for (const bool folded : {false, true}) {
            window.resize(size);
            window.sidebar()->setCollapsed(folded, false);
            wait(200);
            for (const QString& key : MainWindow::pageOrder()) {
                window.go(key, false);
                wait(140);
                Page* page = window.page(key);
                if (!page) continue;
                const QString where = QStringLiteral("%1 at %2 × %3%4").arg(key).arg(size.width()).arg(size.height()).arg(folded ? "" : ", navigation open");
                problems += misfits(page, where);
                if (!shots.isEmpty()) {
                    QDir().mkpath(shots);
                    window.grab().save(QStringLiteral("%1/size_%2_%3_%4.png").arg(shots, key).arg(size.width()).arg(folded ? "folded" : "open"));
                }
                if (key == "humanizer") {
                    for (const bool automatic : {false, true}) {
                        static_cast<HumanizerPage*>(page)->showAutomatic(automatic);
                        wait(120);
                        auto* left = page->findChild<QWidget*>("configurationSettings");
                        auto* side = page->findChild<QWidget*>("configurationSide");
                        CHECK(left && side);
                        if (!left || !side) continue;
                        auto* row = qobject_cast<ResponsiveRow*>(left->parentWidget());
                        if (row && row->horizontal()) CHECK(side->geometry().left() > left->geometry().right() && side->y() == left->y());
                        else CHECK(side->geometry().top() > left->geometry().bottom() && side->x() == left->x());
                        CHECK(size.width() < 900 || (row && row->horizontal()));
                        CHECK(side->geometry().right() <= side->parentWidget()->width());
                        problems += misfits(page, where + (automatic ? " (automatic)" : " (manual)"));
                        if (!shots.isEmpty()) window.grab().save(QStringLiteral("%1/config_%2_%3_%4.png").arg(shots).arg(automatic ? "auto" : "manual").arg(size.width()).arg(folded ? "folded" : "open"));
                    }
                }
            }
        }
    auto grab = [&](const QString& name) { if (!shots.isEmpty()) { wait(120); window.grab().save(shots + "/" + name + ".png"); } };
    for (const QSize size : {QSize(520, 400), QSize(640, 480), QSize(900, 640), QSize(1080, 700)}) {
        window.resize(size);
        window.sidebar()->setCollapsed(size.width() < 820, false);
        window.go("settings", false);
        auto* settings = static_cast<SettingsPage*>(window.page("settings"));
        for (const QString& c : SettingsPage::categoryKeys()) {
            settings->showCategory(c);
            wait(250);
            problems += misfits(settings, QStringLiteral("settings › %1 at %2").arg(c).arg(size.width()));
            grab(QStringLiteral("settings_%1_%2").arg(c).arg(size.width()));
        }
        settings->showCategory("appearance");
        emit Bus::instance().editTheme(QString());
        wait(400);
        auto* ed = window.findChild<ThemeEditor*>("themeCreator");
        CHECK(ed && ed->isVisible());
        for (int s = 0; ed && s < 4; ++s) {
            ed->showSection(s);
            wait(200);
            problems += misfits(settings, QStringLiteral("theme editor, section %1 at %2").arg(s).arg(size.width()));
            grab(QStringLiteral("editor_%1_%2").arg(s).arg(size.width()));
        }
        settings->showCategory("playback");
        window.go("sheets", false);
        auto* sheets = static_cast<SheetsPage*>(window.page("sheets"));
        emit Bus::instance().openSheet(sid);
        wait(200);
        CHECK(sheets->beginEdit());
        for (const auto mode : {SheetsPage::EditMode::Visual, SheetsPage::EditMode::Text, SheetsPage::EditMode::InteractiveText}) {
            sheets->setEditMode(mode);
            wait(250);
            problems += misfits(sheets, QStringLiteral("sheets, editing (%1) at %2").arg(int(mode)).arg(size.width()));
            grab(QStringLiteral("editing_%1_%2").arg(int(mode)).arg(size.width()));
        }
        sheets->cancelEdit();
        wait(100);
    }
    CHECK_EQ(problems, 0);
    window.sidebar()->setCollapsed(false, false);
    if (midiHistory.isValid()) Paths::settings().setValue("midi/history", midiHistory);
    else Paths::settings().remove("midi/history");
    Autoplayer::instance().unload();
    SheetStore::instance().remove(sid);
}

static QVector<QPair<qint64, QString>> keyTimes(const Midi::Conversion& conv, int speed = 100) {
    static SheetPlan::Prepared prep;
    prep = SheetPlan::prepare(conv.text, conv.timing, 0);
    Timing::Input in;
    in.text = conv.text;
    in.sheet = &prep.played;
    in.source = prep.source;
    in.sourceIndex = prep.sourceIndex;
    in.automatic = HumanizerStore::builtinAuto().first();
    in.original = true;
    in.speedPercent = speed;
    const Timing::Plan plan = Timing::resolve(in);
    QVector<QPair<qint64, QString>> out;
    for (int i = 0; i < plan.notes.size() && i < prep.played.events.size(); ++i) {
        const auto& n = plan.notes[i];
        const auto& steps = prep.played.events[i].steps;
        for (int s = 0; s < steps.size(); ++s)
            for (int k = 0; k < steps[s].keys.size(); ++k)
                out.append({n.startMs + n.automatic.stepOffsetMs.value(s) + n.automatic.keyOffsetMs.value(s).value(k), QString(steps[s].keys[k])});
    }
    std::stable_sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    return out;
}

static void testBrackets() {
    section("brackets: [ ] and { } each on or off, in every importer: the notes, their order and their times the same");
    Midi::File f;
    f.division = 500;
    f.tempos = {{0, 500000}};
    Midi::Track tr;
    auto add = [&](qint64 at, int pitch, qint64 length) {
        Midi::Note n;
        n.tick = at;
        n.endTick = at + length;
        n.pitch = pitch;
        n.velocity = 80;
        f.notes << n;
        tr.channels << 0;
        ++tr.notes;
    };
    for (int p : {60, 64, 67}) add(0, p, 700);
    add(1000, 60, 900); add(1040, 64, 860); add(1080, 67, 820); add(1120, 72, 780);
    add(2500, 69, 300);
    for (int i = 0; i < 24; ++i) add(4000 + i * 50, 60 + i, 45);
    f.tracks << tr;
    f.lastTick = 6000;
    auto with = [&](bool chords, bool runs, int gap = Midi::Brackets::kRunGap) {
        Midi::Options o;
        o.lineBreakPerBar = false;
        o.brackets.chords = chords;
        o.brackets.runs = runs;
        o.brackets.runGapMs = gap;
        return Midi::convert(f, o, "brackets.mid");
    };
    CHECK(Midi::Options{}.brackets.chords && !Midi::Options{}.brackets.runs);
    const auto usual = with(true, false), both = with(true, true), none = with(false, false), only = with(false, true);
    CHECK(usual.text.contains("[tuo]") && !usual.text.contains('{') && usual.chords == 1 && usual.runs == 0);
    CHECK(both.text.contains("[tuo]") && both.text.contains("{tuos}") && both.runs == 1);
    CHECK(both.text.count('{') == 1);
    CHECK(!none.text.contains('[') && !none.text.contains('{') && none.chords == 0 && none.runs == 0);
    CHECK(!only.text.contains('['));
    CHECK(!with(true, true, 20).text.contains('{'));
    auto bare = [](QString s) { return s.remove(QRegularExpression("[\\[\\]{}\\s]")); };
    const auto times = keyTimes(usual);
    CHECK_EQ(int(times.size()), int(f.notes.size()));
    for (const auto* c : {&both, &none, &only}) {
        CHECK_EQ(bare(c->text), bare(usual.text));
        CHECK_EQ(c->notes, usual.notes);
        for (int speed : {100, 50, 150}) {
            const auto a = keyTimes(usual, speed), b = keyTimes(*c, speed);
            bool same = a.size() == b.size();
            for (int i = 0; i < a.size() && same; ++i) same = std::llabs(a[i].first - b[i].first) <= 1 && (a[i].second == b[i].second || a[i].first == a.value(i + 1).first || a[i].first == a.value(i - 1).first);
            CHECK(same);
        }
    }
    CHECK(std::llabs(keyTimes(both).value(4).first - 1040) <= 1 && std::llabs(keyTimes(both).value(6).first - 1120) <= 1);
    Midi::Brackets b;
    b.chords = false;
    b.runs = true;
    b.runGapMs = 95;
    const Midi::Brackets before = Midi::Brackets::load("audioReader");
    b.save("audioReader");
    CHECK(Midi::Brackets::load("audioReader") == b && !(Midi::Brackets::load("transcribe") == b));
    before.save("audioReader");
    BracketOptions rows(Midi::Brackets{});
    auto* chords = rows.findChild<Toggle*>("bracketChords");
    auto* runs = rows.findChild<Toggle*>("bracketRuns");
    auto* gap = rows.findChild<QWidget*>("bracketRunGap");
    CHECK(chords && runs && gap);
    if (chords && runs && gap) {
        int told = 0;
        Midi::Brackets last;
        QObject::connect(&rows, &BracketOptions::changed, &rows, [&](const Midi::Brackets& v) { ++told; last = v; });
        CHECK(chords->isChecked() && !runs->isChecked() && gap->parentWidget()->isHidden());
        runs->click();
        CHECK(told == 1 && last.runs && last.chords && !gap->parentWidget()->isHidden());
        chords->click();
        CHECK(told == 2 && last.runs && !last.chords);
        rows.setValue(Midi::Brackets{});
        CHECK(told == 2 && chords->isChecked() && !runs->isChecked());
    }
}

static void testGlass(const QString& tmp) {
    section("glass: every theme and look readable, settings in the Theme Editor, quick while dragged, menus and panels on it");
    auto& glass = Glass::instance();
    auto& th = Theme::instance();
    const QString wasTheme = th.currentId();
    {
        QSettings& st = Paths::settings();
        const QString inUse = st.value("appearance/theme", Theme::kDefault).toString();
        const GlassSettings keepInUse = GlassSettings::forTheme(inUse), keepOnyx = GlassSettings::forTheme("onyx");
        st.setValue("glass/inThemes", false);
        st.setValue("glass/enabled", true);
        st.setValue("glass/blur", 77);
        st.setValue("glass/themes", QStringList{"onyx"});
        const GlassSettings moved = GlassSettings::forTheme("onyx");
        CHECK(moved.enabled && moved.blur == 77 && st.value("glass/inThemes").toBool());
        CHECK(inUse == "onyx" || (!GlassSettings::forTheme(inUse).enabled && GlassSettings::forTheme(inUse).blur == 77));
        for (const char* key : {"glass/enabled", "glass/blur", "glass/themes"}) st.remove(key);
        keepOnyx.saveFor("onyx");
        keepInUse.saveFor(inUse);
    }
    glass.reset();
    const QString shots = qEnvironmentVariable("SHHH_SHOTS");
    QImage pic(1600, 1000, QImage::Format_RGB32);
    {
        QPainter p(&pic);
        QLinearGradient g(0, 0, 1600, 1000);
        g.setColorAt(0, QColor("#ffffff"));
        g.setColorAt(0.35, QColor("#f5a04a"));
        g.setColorAt(0.7, QColor("#3b4fd8"));
        g.setColorAt(1, QColor("#000000"));
        p.fillRect(pic.rect(), g);
        for (int i = 0; i < 60; ++i) p.fillRect((i * 173) % 1600, (i * 97) % 1000, 60, 60, QColor::fromHsv(i * 6, 200, i % 2 ? 250 : 40));
    }
    const QString path = tmp + "/update-glass.png";
    CHECK(pic.save(path));
    QString err;
    GlassSettings s = glass.settings();
    s.enabled = true;
    glass.setSettings(s);
    CHECK(glass.setPicture(path, &err));

    {
        int unreadable = 0;
        for (const Palette& t : th.themes()) {
            for (const auto& look : GlassSettings::looks()) {
                GlassSettings n = glass.settings();
                n.use(look);
                glass.setSettings(n);
                const double v = glass.veil(t);
                for (const QColor& light : {QColor(Qt::white), QColor(Qt::black)}) {
                    if (t.dark != (light == QColor(Qt::white))) continue;
                    auto over = [&](const QColor& below, const QColor& base, Glass::Layer l) {
                        QColor c = glass.tint(base, l, t);
                        const double a = c.alphaF();
                        c.setAlphaF(1.0f);
                        return mix(below, c, a);
                    };
                    const QColor under = mix(light, t.bg, v);
                    const QColor chrome = over(under, t.bg, Glass::Layer::Chrome), page = over(chrome, t.sheet, Glass::Layer::Workspace);
                    const QList<QPair<QColor, QColor>> seen = {{chrome, t.bg}, {page, t.sheet}, {over(page, t.panel, Glass::Layer::Card), t.panel},
                                                               {over(under, t.menu, Glass::Layer::Floating), t.menu}};
                    for (const auto& [on, plain] : seen) {
                        const double need = std::min(4.5, Theme::contrast(t.text, plain) * 0.85);
                        if (Theme::contrast(t.text, on) < need) {
                            ++unreadable;
                            std::printf("    UNREADABLE %s, %s: %.1f, needs %.1f\n", qPrintable(t.name), look.name, Theme::contrast(t.text, on), need);
                        }
                    }
                }
            }
        }
        CHECK_EQ(unreadable, 0);
    }
    for (const QSize window : {QSize(820, 620), QSize(1280, 800), QSize(1920, 1080), QSize(2560, 900)})
        for (const QSize image : {QSize(1600, 1000), QSize(800, 2000), QSize(300, 200)}) {
            GlassSettings n = GlassSettings::defaults();
            const double shape = double(image.width()) / image.height();
            const QRectF all(QPointF(0, 0), QSizeF(window));
            n.fit = GlassSettings::Fit::Fill;
            QRectF r = Glass::placement(image, window, n, 1.0);
            CHECK(std::abs(r.width() / r.height() - shape) < 0.01 && r.adjusted(-0.5, -0.5, 0.5, 0.5).contains(all));
            CHECK(std::abs(r.center().x() - all.center().x()) < 1 && std::abs(r.center().y() - all.center().y()) < 1);
            for (auto fit : {GlassSettings::Fit::Fit, GlassSettings::Fit::Center}) {
                n.fit = fit;
                r = Glass::placement(image, window, n, 1.0);
                CHECK(std::abs(r.width() / r.height() - shape) < 0.01 && all.adjusted(-0.5, -0.5, 0.5, 0.5).contains(r));
            }
        }

    MainWindow window;
    window.askRecover = [](const RecoveryDraft&) { return 1; };
    window.resize(1440, 900);
    window.show();
    wait(300);
    GlassSettings n = glass.settings();
    n.use(GlassSettings::looks()[1]);
    glass.setSettings(n);
    window.go("settings", false);
    emit Bus::instance().revealSetting("glass");
    wait(400);
    CHECK(!window.findChild<GlassSection*>("glassSettings"));
    emit Bus::instance().editTheme(QString());
    wait(500);
    if (auto* editor = window.findChild<ThemeEditor*>("themeCreator")) { editor->showSection(3); wait(300); }
    auto shoot = [&](QWidget* w, const QString& name) {
        if (shots.isEmpty()) return;
        QDir().mkpath(shots);
        w->grab().save(shots + "/" + name + ".png");
    };
    auto spent = [] {
        FILETIME made, ended, kernel, user;
        GetThreadTimes(GetCurrentThread(), &made, &ended, &kernel, &user);
        auto ms = [](const FILETIME& f) { return double((quint64(f.dwHighDateTime) << 32) | f.dwLowDateTime) / 1e4; };
        return ms(kernel) + ms(user);
    };
    auto reference = [&] {
        QImage img(1200, 760, QImage::Format_ARGB32_Premultiplied);
        const double before = spent();
        for (int round = 0; round < 40; ++round) {
            QPainter p(&img);
            p.setRenderHint(QPainter::Antialiasing);
            QLinearGradient g(0, 0, 1200, 760);
            g.setColorAt(0, QColor(20, 24, 30));
            g.setColorAt(1, QColor(60, 70, 90));
            p.fillRect(img.rect(), g);
            for (int i = 0; i < 400; ++i) {
                p.setBrush(QColor::fromHsv((i * 37 + round) % 360, 120, 200, 140));
                p.setPen(QColor(255, 255, 255, 60));
                p.drawRoundedRect(QRectF((i * 53) % 1100, (i * 29) % 700, 90, 40), 8, 8);
            }
            p.setFont(uiFont(13, QFont::Normal));
            for (int i = 0; i < 120; ++i) p.drawText(QPointF((i * 71) % 1100, 20 + (i * 13) % 720), QStringLiteral("Reference text %1").arg(i));
        }
        return std::max(1.0, (spent() - before) / 40);
    };
    auto paced = [&](const char* what, int steps, double most, const std::function<void(int)>& step) {
        QVector<double> took;
        step(steps);
        window.repaint();
        QCoreApplication::processEvents();
        const double before = spent();
        for (int i = 0; i < steps; ++i) {
            QElapsedTimer t;
            t.start();
            step(i);
            QCoreApplication::sendPostedEvents();
            window.repaint();
            QCoreApplication::processEvents();
            took << t.nsecsElapsed() / 1e6;
        }
        const double work = (spent() - before) / steps;
        std::sort(took.begin(), took.end());
        const double ref = reference();
        std::printf("    %-34s %5.1f ms of work a step; by the clock %.1f ms (slowest %.1f); the reference drawing %.1f ms\n", what, work, took[took.size() / 2], took.last(), ref);
        CHECK(work < most * std::max(1.0, ref / 11.0));
    };
    auto* section_ = window.findChild<GlassSection*>("editor-glassSettings");
    CHECK(section_ && section_->isVisible());
    struct Bar { const char* name; double most; };
    for (const Bar& b : {Bar{"editor-glassBlur", 60}, Bar{"editor-glassDim", 50}, Bar{"editor-glassTransparency", 50}, Bar{"editor-glassScale", 60}})
        if (auto* bar = window.findChild<Slider*>(b.name)) {
            const int was = bar->value();
            paced(b.name, 24, b.most, [&](int i) { bar->setValue(bar->minimum() + (i * 7) % (bar->maximum() - bar->minimum())); });
            bar->setValue(was);
            glass.commit();
        } else CHECK(false);
    {
        int sliders = 0, fixed = 0;
        for (Slider* bar : section_ ? section_->findChildren<Slider*>() : QList<Slider*>()) {
            ++sliders;
            for (QLabel* l : bar->parentWidget()->findChildren<QLabel*>(Qt::FindDirectChildrenOnly))
                if (l->text().endsWith(QLatin1Char('%')) && l->minimumSize() == l->maximumSize()) { ++fixed; break; }
        }
        CHECK(sliders >= 7 && fixed == sliders);
        if (fixed != sliders) std::printf("  FAILINFO %d of %d glass slider numbers have a fixed size\n", fixed, sliders);
    }
    if (auto* chip = window.findChild<QAbstractButton*>("editor-glassLook-Frosted"); chip && window.findChild<ThemeEditor*>("themeCreator")) {
        auto* editor = window.findChild<ThemeEditor*>("themeCreator");
        chip->click();
        CHECK(editor->draftGlass().lookIndex() == 2 && chip->isChecked());
        chip->click();
        CHECK(chip->isChecked());
        window.findChild<Slider*>("editor-glassIntensity")->setValue(12);
        CHECK(editor->draftGlass().lookIndex() == -1 && !chip->isChecked());
        editor->discardChanges();
    } else CHECK(false);
    shoot(&window, "glass_settings_window");

    th.setTheme("midnight");
    emit Bus::instance().editTheme(QString());
    wait(500);
    auto* ed = window.findChild<ThemeEditor*>("themeCreator");
    CHECK(ed && ed->isVisible());
    if (ed) {
        ed->showSection(3);
        wait(200);
        auto* bar = window.findChild<Slider*>("editor-glassTransparency");
        CHECK(bar && bar->isVisible());
        if (bar) {
            const GlassSettings saved = glass.settings();
            CHECK(saved == GlassSettings::forTheme("midnight") && ed->draftGlass() == saved && !ed->dirty());
            bar->setValue(35);
            CHECK(ed->draftGlass().transparency == 35 && ed->dirty() && ed->modified("glass"));
            CHECK(glass.settings() == saved && GlassSettings::forTheme("midnight") == saved);
            ed->setLivePreview(true);
            wait(300);
            CHECK(glass.settings().transparency == 35 && GlassSettings::forTheme("midnight") == saved);
            ed->setLivePreview(false);
            wait(60);
            CHECK(glass.settings() == saved);
            ed->discardChanges();
            CHECK(!ed->dirty() && ed->draftGlass() == saved);
            bar->setValue(35);
            ed->setName(th.uniqueName("Glass check"));
            QString why;
            CHECK(ed->save(true, &why));
            const QString made = ed->editingId();
            CHECK(!made.isEmpty() && th.currentId() == made);
            CHECK(GlassSettings::forTheme(made).transparency == 35 && glass.settings().transparency == 35);
            CHECK(GlassSettings::forTheme("midnight") == saved && !ed->dirty());
            th.setTheme("midnight");
            wait(60);
            CHECK(glass.settings() == saved);
            th.setTheme(made);
            wait(60);
            CHECK(glass.settings().transparency == 35);
            th.setTheme("midnight");
            CHECK(th.removeCustom(made) && GlassSettings::forTheme(made) == GlassSettings::defaults());
            emit Bus::instance().editTheme(QString());
            wait(300);
            ed->showSection(3);
            wait(100);
        }
        auto* preview = window.findChild<QWidget*>("themePreview");
        CHECK(preview);
        if (preview) {
            const QImage on = preview->grab().toImage();
            GlassSettings off = ed->draftGlass();
            off.enabled = !off.enabled;
            ed->setGlass(off);
            wait(60);
            CHECK(preview->grab().toImage() != on && glass.settings() == GlassSettings::forTheme("midnight"));
            ed->discardChanges();
            wait(60);
        }
        shoot(&window, "theme_editor_glass");
        for (const bool on : {true, false}) {
            GlassSettings g = ed->draftGlass();
            g.enabled = on;
            ed->setGlass(g);
            ed->showSection(0);
            ed->setLivePreview(true);
            wait(300);
            CHECK(glass.active() == on);
            paced(on ? "theme color, live, glass on" : "theme color, live, glass off", 30, 60, [&](int i) {
                ed->setColor("accent", QColor::fromHsv((i * 12) % 360, 180, 230));
                ed->setColor("text", QColor::fromHsv((i * 9) % 360, 20, 235 - i));
                wait(16);
            });
            QElapsedTimer rest;
            rest.start();
            th.preview(ed->draft());
            const double settling = rest.nsecsElapsed() / 1e6;
            std::printf("    settled in %.0f ms (%d widgets)\n", settling, int(QApplication::allWidgets().size()));
            CHECK(settling < 400);
            wait(500);
            CHECK(th.settled());
            const QColor wanted = ed->draft().text;
            auto* label = new QLabel("X", &window);
            label->ensurePolished();
            CHECK(label->palette().color(QPalette::WindowText).rgb() == wanted.rgb());
            delete label;
            int wrong = 0;
            for (QLabel* l : window.findChildren<QLabel*>())
                if (l->isVisible() && l->styleSheet().isEmpty() && l->property("tone").toString() == QLatin1String("1")
                    && l->palette().color(QPalette::WindowText).rgb() != wanted.rgb()) ++wrong;
            CHECK_EQ(wrong, 0);
            ed->setLivePreview(false);
            ed->discardChanges();
            wait(100);
            CHECK(Theme::p().text.rgb() == th.find("midnight")->text.rgb());
            const QColor back = Theme::p().text;
            for (QLabel* l : window.findChildren<QLabel*>())
                if (l->isVisible() && l->styleSheet().isEmpty() && l->property("tone").toString() == QLatin1String("1")
                    && l->palette().color(QPalette::WindowText).rgb() != back.rgb()) ++wrong;
            CHECK_EQ(wrong, 0);
        }
    }
    {
        for (const QString& key : MainWindow::pageOrder()) { window.go(key, false); wait(60); }
        window.go("dashboard", false);
        wait(400);
        for (const char* to : {"white", "midnight"}) {
            QElapsedTimer t;
            t.start();
            th.setTheme(to);
            const double took = t.nsecsElapsed() / 1e6;
            std::printf("    to %s in %.0f ms (%d widgets)\n", to, took, int(QApplication::allWidgets().size()));
            CHECK(took < 600);
            window.go("humanizer", false);
            int wrong = 0, seen = 0;
            for (QLabel* l : window.findChildren<QLabel*>())
                if (l->isVisible() && l->styleSheet().isEmpty() && l->property("tone").toString() == QLatin1String("2")) {
                    ++seen;
                    wrong += l->palette().color(QPalette::WindowText).rgb() != Theme::p().text2.rgb();
                }
            CHECK(seen > 5 && wrong == 0);
            window.go("dashboard", false);
            wait(1500);
            for (QLabel* l : window.findChildren<QLabel*>())
                if (l->testAttribute(Qt::WA_WState_Polished) && l->styleSheet().isEmpty() && l->property("tone").toString() == QLatin1String("2"))
                    wrong += l->palette().color(QPalette::WindowText).rgb() != Theme::p().text2.rgb();
            CHECK_EQ(wrong, 0);
        }
        Palette round = *th.find("midnight");
        round.radius = 1.5;
        auto* field = new QLineEdit(&window);
        field->show();
        wait(20);
        th.preview(round);
        CHECK(field->styleSheet().contains("border-radius: 5px"));
        auto* later = new QLineEdit(&window);
        later->show();
        wait(20);
        CHECK(later->styleSheet().contains("border-radius: 5px"));
        th.endPreview();
        CHECK(field->styleSheet().isEmpty() && later->styleSheet().isEmpty());
        delete field;
        delete later;
        wait(100);
    }
    {
        GlassSettings g = glass.settings();
        g.enabled = true;
        g.use(GlassSettings::looks()[3]);
        glass.setSettings(g);
        wait(100);
        Menu m(&window);
        m.add("One", "note");
        m.add("Two", "note");
        m.popup(window.mapToGlobal(QPoint(400, 300)));
        wait(250);
        const QImage img = m.grab().toImage().convertToFormat(QImage::Format_ARGB32);
        const QColor middle = img.pixelColor(img.width() - 12, img.height() / 2);
        CHECK(middle.alpha() == 255 && middle.rgb() != Theme::p().menu.rgb());
        m.close();
        for (const char* theme : {"midnight", "white"}) {
            if (!th.find(theme)) continue;
            th.setTheme(theme);
            window.go("dashboard", false);
            wait(300);
            shoot(&window, QStringLiteral("glass_dashboard_%1").arg(theme));
            window.go("autoplayer", false);
            window.topBar()->openControlPanel();
            wait(500);
            shoot(&window, QStringLiteral("glass_panel_%1").arg(theme));
            window.topBar()->openControlPanel();
            wait(300);
        }
    }
    glass.reset();
    th.setTheme(wasTheme);
    wait(100);
}

#include "CheckTests.inc"
#include "ChordTests.inc"

static void testUpdate(const QString& tmp, const QString& only = {}) {
    auto want = [&](const char* name) { return only.isEmpty() || only == QLatin1String(name); };
    if (want("thread")) testPlaybackThread();
    if (want("long")) testLongNotes();
    if (want("chords")) testChordLengths();
    if (want("menus")) testMenus();
    if (want("session")) testSessionBox();
    if (want("resize")) testResizing();
    if (want("brackets")) testBrackets();
    if (want("glass")) testGlass(tmp);
    if (want("logo")) testLogo();
    if (want("youtube")) testNoYouTube(tmp);
    if (want("audiocheck")) testAudioCheck(tmp);
    if (want("pdfcheck")) testScoreCheck(tmp);
    if (only == "probe") testProbe();
}
