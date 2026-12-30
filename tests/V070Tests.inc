#include "core/humanize/Studio.h"
#include "ui/shell/CompactPages.h"
#include "ui/audio/EngineChoice.h"
#include "ui/components/BindingEditor.h"
#include "ui/components/MidiPanel.h"
#include "ui/components/VelocityPanel.h"
#include "ui/library/LibraryList.h"
#include <QProcess>

static void testSustainModes() {
    section("Sustain: Pedal and Always hold the pedal key while the target is in front, Inverted turns it around, nothing stays down");
    auto& ap = Autoplayer::instance();
    auto& prefs = Preferences::instance();
    auto& sender = KeySender::instance();
    const bool simulated = sender.simulate;
    sender.simulate = true;
    ap.allowSelfTarget = true;
    CHECK(prefs.sustainMode() == Preferences::SustainMode::Pedal && !prefs.sustainInverted() && prefs.pedalKey() == Keys::kSpace);
    CHECK(Preferences::sustainModeNames() == (QStringList{"Pedal", "Always", "Toggle"}));
    CHECK(Preferences::sustainModeFromKey("hold") == Preferences::SustainMode::Pedal && Preferences::sustainModeFromKey("nonsense") == Preferences::SustainMode::Pedal);
    CHECK(Preferences::sustainModeFromKey("always") == Preferences::SustainMode::Always && Preferences::sustainModeFromKey("toggle") == Preferences::SustainMode::Toggle);
    QString err;
    const QString id = SheetStore::instance().create("Sustain modes", "t y u [tu] o p a s", &err);
    CHECK(ap.loadSheet(id, &err));
    ap.setMode(Autoplayer::Mode::Automatic);
    prefs.setSustainCutoffMs(4000);
    auto begin = [&](Preferences::SustainMode mode, bool inverted) {
        prefs.setSustainMode(mode);
        prefs.setSustainInverted(inverted);
        prefs.setSimulateSustain(true);
        sender.flush();
        sender.pedalLog.clear();
        sender.sent.clear();
        CHECK(ap.start(&err));
    };
    auto end = [&] {
        ap.stop();
        CHECK(waitUntil([&] { return !sender.pedalHeld.load() && sender.keysDown() == 0; }, 1000));
        sender.flush();
    };

    begin(Preferences::SustainMode::Pedal, false);
    CHECK(waitUntil([&] { return sender.pedalHeld.load(); }, 2000));
    CHECK(waitUntil([&] { return ap.position() >= 5; }, 4000));
    sender.flush();
    CHECK(sender.pedalLog.value(0) == "down" && sender.pedalLog.count("up") >= 1 && sender.pedalLog.count("down") >= 2);
    CHECK(sender.pedalKey() == Keys::kSpace);
    end();
    CHECK(sender.pedalLog.last() == "up");

    begin(Preferences::SustainMode::Pedal, true);
    sender.flush();
    CHECK(sender.pedalLog.value(0) == "down");
    CHECK(waitUntil([&] { return ap.position() >= 2 && !sender.pedalHeld.load(); }, 3000));
    end();

    begin(Preferences::SustainMode::Always, false);
    CHECK(waitUntil([&] { return sender.pedalHeld.load() && ap.position() >= 1; }, 2000));
    sender.flush();
    CHECK(sender.pedalLog == QStringList{"down"});
    CHECK(waitUntil([&] { return ap.position() >= 5; }, 4000));
    sender.flush();
    CHECK(sender.pedalHeld.load() && sender.pedalLog == QStringList{"down"});
    ap.pause();
    CHECK(waitUntil([&] { return !sender.pedalHeld.load(); }, 1000));
    end();

    std::atomic<bool> inFront{true};
    ap.testTargetFocused = [&] { return inFront.load(); };
    prefs.setKeepMidiPlaying(false);
    ap.setMode(Autoplayer::Mode::Manual);
    begin(Preferences::SustainMode::Always, false);
    wait(120);
    CHECK(!sender.pedalHeld.load());
    KeyListener::instance().consume(prefs.keys(Preferences::Action::Trigger).value(0), 0, true, false);
    KeyListener::instance().act(prefs.keys(Preferences::Action::Trigger).value(0), true, false);
    CHECK(waitUntil([&] { return sender.pedalHeld.load(); }, 1000));
    KeyListener::instance().act(prefs.keys(Preferences::Action::Trigger).value(0), false, false);
    wait(150);
    CHECK(sender.pedalHeld.load() && ap.active());
    inFront = false;
    CHECK(waitUntil([&] { return !sender.pedalHeld.load(); }, 1000));
    CHECK(ap.active());
    inFront = true;
    CHECK(waitUntil([&] { return sender.pedalHeld.load(); }, 1000));
    end();
    ap.testTargetFocused = nullptr;
    prefs.setKeepMidiPlaying(true);
    ap.setMode(Autoplayer::Mode::Automatic);
    prefs.setSustainCutoffMs(300);

    begin(Preferences::SustainMode::Pedal, false);
    CHECK(waitUntil([&] { return sender.pedalHeld.load(); }, 2000));
    prefs.setSimulateSustain(false);
    CHECK(waitUntil([&] { return !sender.pedalHeld.load(); }, 1000));
    end();

    prefs.setPedalKey(0x78);
    begin(Preferences::SustainMode::Always, false);
    CHECK(waitUntil([&] { return sender.pedalHeld.load(); }, 2000) && sender.pedalKey() == 0x78u);
    end();
    prefs.setPedalKey(0);
    begin(Preferences::SustainMode::Always, false);
    CHECK(waitUntil([&] { return ap.position() >= 2; }, 3000));
    sender.flush();
    CHECK(!sender.pedalHeld.load() && sender.pedalLog.isEmpty());
    end();
    prefs.setPedalKey(Keys::kSpace);

    ap.setMode(Autoplayer::Mode::Natural);
    begin(Preferences::SustainMode::Pedal, false);
    sender.flush();
    CHECK(!sender.pedalHeld.load());
    ap.stop();
    prefs.setSustainMode(Preferences::SustainMode::Always);
    CHECK(ap.start(&err));
    sender.flush();
    CHECK(sender.pedalHeld.load());
    end();
    ap.setMode(Autoplayer::Mode::Automatic);

    prefs.setSustainMode(Preferences::SustainMode::Always);
    prefs.setSustainInverted(true);
    prefs.setPedalKey(0x79);
    QJsonObject saved = Config::capture();
    CHECK(saved.value("sustainMode").toString() == "always" && saved.value("sustainInverted").toBool() && saved.value("pedalKey").toInt() == 0x79);
    prefs.setSustainMode(Preferences::SustainMode::Pedal);
    prefs.setSustainInverted(false);
    prefs.setPedalKey(Keys::kSpace);
    Config::apply(saved);
    CHECK(prefs.sustainMode() == Preferences::SustainMode::Always && prefs.sustainInverted() && prefs.pedalKey() == 0x79u);
    saved["sustainMode"] = "hold";
    Config::apply(saved);
    CHECK(prefs.sustainMode() == Preferences::SustainMode::Pedal);
    prefs.setSustainMode(Preferences::SustainMode::Pedal);
    prefs.setSustainInverted(false);
    prefs.setPedalKey(Keys::kSpace);
    prefs.setSimulateSustain(false);
    prefs.setSustainCutoffMs(4000);
    SheetStore::instance().remove(id);
    ap.allowSelfTarget = false;
    sender.sent.clear();
    sender.pedalLog.clear();
    sender.simulate = simulated;
}

static void testSustainToggle() {
    section("Sustain, Toggle: the same pedal as Pedal mode, with one press of the key each time it goes down or comes up, each in the window it belongs to");
    auto& ap = Autoplayer::instance();
    auto& prefs = Preferences::instance();
    auto& sender = KeySender::instance();
    const bool simulated = sender.simulate;
    sender.simulate = true;
    ap.allowSelfTarget = true;
    std::atomic<quintptr> front{1};
    std::atomic<bool> inFront{true};
    QMutex guard;
    QStringList taps;
    QList<qint64> at;
    const auto seen = [&] { QMutexLocker lock(&guard); return taps; };
    sender.testFront = [&] { return front.load(); };
    sender.testTap = [&](quint32 vk, bool up) {
        QMutexLocker lock(&guard);
        taps << QStringLiteral("%1 %2 %3").arg(up ? "up" : "down").arg(vk).arg(front.load());
        at << PlaybackThread::nowUs();
    };
    const auto presses = [&] { return int(seen().size()) / 2; };
    ap.testTargetFocused = [&] { return inFront.load(); };
    const bool resumes = prefs.autoResume();
    prefs.setAutoResume(false);
    prefs.setKeepMidiPlaying(false);
    prefs.setSustainMode(Preferences::SustainMode::Toggle);
    prefs.setSustainInverted(true);
    prefs.setSustainCutoffMs(4000);
    prefs.setSimulateSustain(true);
    QString err;
    const QString id = SheetStore::instance().create("Sustain toggle", "t y u [tu] o p a s d f g h", &err);
    CHECK(ap.loadSheet(id, &err));
    ap.setMode(Autoplayer::Mode::Automatic);
    const QStringList once{"down 32 1", "up 32 1"};

    CHECK(ap.start(&err));
    CHECK(waitUntil([&] { return ap.position() >= 3; }, 5000));
    CHECK(seen() == once);
    CHECK(waitUntil([&] { return ap.position() >= 7; }, 5000));
    CHECK(seen() == once + once + once);
    {
        QMutexLocker lock(&guard);
        const qint64 tap = KeySender::kTapMs * 1000LL;
        CHECK(at.size() == 6 && at[1] - at[0] >= tap && at[3] - at[2] >= tap && at[4] - at[2] >= 2 * tap && at[4] - at[2] < 2 * tap + 30000);
    }
    ap.pause();
    CHECK(waitUntil([&] { return presses() == 4; }, 1000));
    wait(200);
    CHECK(seen().size() == 8);
    CHECK(ap.resume(&err));
    CHECK(waitUntil([&] { return presses() == 5; }, 2000));

    front = 2;
    inFront = false;
    wait(250);
    ap.stop();
    wait(250);
    CHECK(seen().size() == 10);
    front = 1;
    CHECK(waitUntil([&] { return presses() == 6; }, 2000));
    wait(250);
    CHECK(seen().size() == 12 && !sender.pedalOwed());

    inFront = true;
    prefs.setPedalKey(0x78);
    CHECK(ap.start(&err));
    CHECK(waitUntil([&] { return presses() == 7; }, 2000) && seen().last() == "up 120 1");
    prefs.setSustainMode(Preferences::SustainMode::Always);
    CHECK(waitUntil([&] { return presses() == 8; }, 1000) && sender.pedalHeld.load());
    ap.stop();
    CHECK(waitUntil([&] { return !sender.pedalHeld.load(); }, 1000));
    wait(200);
    CHECK(seen().size() == 16);

    prefs.setPedalKey(Keys::kSpace);
    prefs.setSustainMode(Preferences::SustainMode::Toggle);
    ap.setMode(Autoplayer::Mode::Natural);
    CHECK(sustainWarning().contains("only Always applies"));
    CHECK(ap.start(&err));
    wait(200);
    ap.stop();
    CHECK(seen().size() == 16 && !sender.pedalOwed());

    ap.setMode(Autoplayer::Mode::Automatic);
    prefs.setSustainMode(Preferences::SustainMode::Pedal);
    prefs.setSustainInverted(false);
    prefs.setSimulateSustain(false);
    prefs.setKeepMidiPlaying(true);
    prefs.setAutoResume(resumes);
    ap.testTargetFocused = nullptr;
    sender.testFront = nullptr;
    sender.testTap = nullptr;
    SheetStore::instance().remove(id);
    ap.allowSelfTarget = false;
    sender.sent.clear();
    sender.pedalLog.clear();
    sender.simulate = simulated;
}

static void testCurvePresets() {
    section("Velocity curve presets and Smooth: real shapes, still editable, smoothing heard in playback");
    using namespace Velocity;
    const QVector<Point> lin = presetCurve(Preset::Linear, 40, 120), lg = presetCurve(Preset::Log, 40, 120);
    const QVector<Point> ex = presetCurve(Preset::Exp, 40, 120), sc = presetCurve(Preset::SCurve, 40, 120);
    for (const auto& c : {lin, lg, ex, sc}) {
        CHECK(c.first().x == 0.0 && c.last().x == 1.0 && c.first().v == 40 && c.last().v == 120);
        bool rising = true;
        for (int i = 1; i <= 40; ++i) rising &= curveAt(c, i / 40.0) + 0.01 >= curveAt(c, (i - 1) / 40.0);
        CHECK(rising);
    }
    CHECK(curveAt(lg, 0.25) > curveAt(lin, 0.25) + 15 && curveAt(ex, 0.25) < curveAt(lin, 0.25) - 8);
    CHECK(curveAt(sc, 0.15) < curveAt(lin, 0.15) - 5 && curveAt(sc, 0.85) > curveAt(lin, 0.85) + 5);
    CHECK(std::abs(curveAt(lin, 0.5) - 80) < 1.5);
    CHECK(presetNames() == (QStringList{"Linear", "Log", "Exp", "S-curve"}));
    CHECK(presetOf(lg) == int(Preset::Log) && presetOf(sc) == int(Preset::SCurve));
    QVector<Point> edited = lg;
    edited[2].v += 9;
    CHECK(presetOf(edited) == -1);
    CHECK(presetCurve(Preset::Exp, edited).first().v == 40);
    CHECK(presetCurve(Preset::Linear, QVector<Point>{{0, 80}, {1, 85}}).first().v == 48);

    const QVector<Point> jump{{0, 30}, {0.48, 30}, {0.52, 120}, {1, 120}};
    const double raw = curveAt(jump, 0.52) - curveAt(jump, 0.48), smooth = curveAt(jump, 0.52, true) - curveAt(jump, 0.48, true);
    CHECK(smooth < raw * 0.6 && smooth > 10);
    CHECK(std::abs(curveAt(jump, 0.05, true) - 30) < 1.5 && std::abs(curveAt(jump, 0.95, true) - 120) < 1.5);
    CHECK(std::abs(curveAt(lin, 0.5, true) - curveAt(lin, 0.5)) < 1.0);
    Settings s;
    s.mode = Mode::Curve;
    s.curve = jump;
    const int plain = modeAt(s, 47, 101, 1, 64);
    s.curveSmooth = true;
    const int soft = modeAt(s, 47, 101, 1, 64);
    CHECK(plain == 30 && soft > plain + 3);
    CHECK(Settings::fromJson(s.toJson()).curveSmooth && !Settings::fromJson(Settings{}.toJson()).curveSmooth);

    VelocityCurveDialog d(Settings::defaultCurve(), false);
    d.show();
    wait(30);
    auto* preset = d.findChild<Dropdown*>("velocityCurvePreset");
    auto* smoothToggle = d.findChild<Toggle*>("velocityCurveSmooth");
    auto* curve = d.findChild<VelocityCurve*>("velocityCurveEditor");
    CHECK(preset && smoothToggle && curve && preset->options() == (QStringList{"Custom", "Linear", "Log", "Exp", "S-curve"}));
    if (preset && smoothToggle && curve) {
        preset->setCurrent("Exp", true);
        CHECK(d.points() == presetCurve(Preset::Exp, Settings::defaultCurve()));
        QVector<Point> mine = d.points();
        mine[1].v = std::min(127, mine[1].v + 20);
        curve->setPoints(mine);
        emit curve->changed();
        CHECK(preset->current() == "Custom" && d.points() == mine);
        smoothToggle->click();
        CHECK(d.smooth() && curve->smooth());
        shootWidget(&d, "velocity_curve_dialog");
    }
    d.close();
}

static void testViewerMigration() {
    section("The old floating viewers become Visual Viewer floaters, with their place, layout and options");
    QSettings& s = Paths::settings();
    const QStringList before = s.value("floaters/open").toStringList();
    s.setValue("floating/open", true);
    s.setValue("floating/geometry", QRect(120, 140, 330, 150));
    s.setValue("floating/opacity", 0.8);
    s.setValue("floating/onTop", false);
    s.setValue("floating/viewers/open", QStringList{"v2"});
    s.setValue("floating/viewers/v2/geometry", QRect(500, 300, 360, 170));
    s.setValue("floating/viewers/v2/layout", 2);
    VisualViewers::migrate();
    QStringList added;
    for (const QString& e : s.value("floaters/open").toStringList()) if (!before.contains(e)) added << e;
    CHECK(added.size() == 2 && added[0].startsWith("visual-viewer|") && added[1].endsWith("|2"));
    if (added.size() == 2) {
        const QString first = added[0].section('|', 1, 1), second = added[1].section('|', 1, 1);
        CHECK(s.value(FloaterWindow::settingKey(first, "geometry")).toRect() == QRect(120, 140, 330, 150));
        CHECK(std::abs(s.value(FloaterWindow::settingKey(first, "opacity")).toDouble() - 0.8) < 0.001 && !s.value(FloaterWindow::settingKey(first, "onTop")).toBool());
        CHECK(s.value(FloaterWindow::settingKey(second, "viewerLayout")).toInt() == 2);
        for (const QString& id : {first, second}) s.remove(QStringLiteral("floaters/%1").arg(id));
    }
    CHECK(!s.contains("floating/open") && !s.contains("floating/viewers") && !s.contains("floating/geometry"));
    s.setValue("floaters/open", before);
    VisualViewers::migrate();
    CHECK(s.value("floaters/open").toStringList() == before);
}

static QString testPicture(const QString& tmp, const QString& name) {
    QImage img(640, 360, QImage::Format_RGB32);
    QPainter p(&img);
    QLinearGradient g(0, 0, 640, 360);
    g.setColorAt(0, QColor(40, 70, 160));
    g.setColorAt(1, QColor(190, 60, 120));
    p.fillRect(img.rect(), g);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(250, 220, 120));
    p.drawEllipse(QPointF(320, 180), 90, 90);
    p.end();
    const QString path = QDir(tmp).filePath(name);
    img.save(path);
    return path;
}

static void testOriginalPlays() {
    section("Configured and Original: Original ignores every Note Configuration setting, Configured uses them");
    const SheetPlan::Prepared plain = SheetPlan::prepare("t y u [io] p", {}, 0);
    Timing::Input in;
    in.text = "t y u [io] p";
    in.sheet = &plain.played;
    in.automatic = HumanizerStore::builtinAuto().first();
    in.automatic.baseDelayMs = 50;
    in.automatic.tempoPercent = 100;
    const Timing::Plan configured = Timing::resolve(in);
    in.original = true;
    const Timing::Plan original = Timing::resolve(in);
    CHECK(configured.notes.size() == 5 && original.notes.size() == 5);
    bool apart = true;
    for (int i = 1; i < original.notes.size() && i < configured.notes.size(); ++i)
        apart &= original.notes[i].gapMs == 300 && configured.notes[i].gapMs == 50;
    CHECK(apart);
}

static void testCompactHeight(CompactWindow* cw) {
    QWidget* grip = cw->grip();
    CHECK(grip && grip->isVisible() && grip->cursor().shape() == Qt::SizeVerCursor);
    const QRect area = cw->screen()->availableGeometry();
    const int usual = cw->contentHeight(), width = cw->width();
    auto drag = [&](int by) {
        const QPointF from = grip->rect().center();
        const QPointF global = grip->mapToGlobal(from);
        QMouseEvent press(QEvent::MouseButtonPress, from, global, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(grip, &press);
        for (const double part : {0.5, 1.0}) {
            QMouseEvent move(QEvent::MouseMove, from, global + QPointF(0, by * part), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(grip, &move);
        }
        QMouseEvent release(QEvent::MouseButtonRelease, from, global + QPointF(0, by), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(grip, &release);
        wait(60);
    };
    const QPoint place = cw->pos();
    drag(-80);
    CHECK_EQ(cw->contentHeight(), std::max(usual - 80, cw->minimumHeight() - CompactWindow::kAround));
    CHECK(cw->width() == width && cw->pos() == place);
    CHECK_EQ(Paths::settings().value("compact/height").toInt(), cw->contentHeight());
    drag(-2000);
    CHECK_EQ(cw->height(), cw->minimumHeight());
    CHECK(cw->contentHeight() >= 260);
    drag(3000);
    CHECK(cw->contentHeight() <= CompactWindow::kMostContent && cw->y() + cw->height() - CompactWindow::kShadow <= area.bottom() + 1);
    const int tall = cw->contentHeight();
    CHECK(tall > cw->minimumHeight() - CompactWindow::kAround);
    cw->dismiss();
    cw->present();
    wait(80);
    CHECK_EQ(cw->contentHeight(), tall);
    QMouseEvent twice(QEvent::MouseButtonDblClick, grip->rect().center(), grip->mapToGlobal(QPointF(grip->rect().center())), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(grip, &twice);
    wait(60);
    CHECK(cw->contentHeight() == usual && cw->isVisible());
}

static void testCompactUnderFloaters(MainWindow& window) {
    section("Compact window: always under every floater, pinned or not, clicked, reopened and with a menu open");
    CompactWindow* cw = window.compactWindow();
    auto& fm = FloaterManager::instance();
    auto depth = [](QWidget* w) {
        struct Search { HWND wanted; int at, found; } s{reinterpret_cast<HWND>(w->winId()), 0, -1};
        EnumWindows([](HWND h, LPARAM p) -> BOOL {
            auto* search = reinterpret_cast<Search*>(p);
            if (h == search->wanted) search->found = search->at;
            ++search->at;
            return search->found < 0;
        }, reinterpret_cast<LPARAM>(&s));
        return s.found;
    };
    auto topmost = [](QWidget* w) { return bool(GetWindowLongPtrW(reinterpret_cast<HWND>(w->winId()), GWL_EXSTYLE) & WS_EX_TOPMOST); };
    auto toFront = [&] {
        SetWindowPos(reinterpret_cast<HWND>(cw->winId()), HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        cw->raise();
        cw->activateWindow();
        wait(60);
    };
    CHECK(fm.openFloaters().isEmpty() && cw->isVisible());
    cw->setPinned(true);
    FloaterWindow* a = fm.open("pitch");
    FloaterWindow* b = fm.open("next-note");
    CHECK(a && b);
    if (!a || !b) return;
    auto under = [&](const char* when) {
        const bool ok = waitUntil([&] { return depth(cw) > depth(a) && depth(cw) > depth(b); }, 1000);
        if (!ok) std::printf("  FAILINFO %s: compact %d, floaters %d and %d\n", when, depth(cw), depth(a), depth(b));
        return ok;
    };
    CHECK(under("opened") && topmost(cw));
    toFront();
    CHECK(under("pinned, brought forward") && topmost(cw));
    {
        QWidget menu(cw, Qt::Popup);
        menu.resize(120, 80);
        menu.show();
        wait(60);
        CHECK(under("a menu open") && depth(&menu) < depth(cw));
    }
    b->setOnTop(false);
    wait(60);
    CHECK(under("a floater not on top") && !b->onTop());
    toFront();
    CHECK(under("that floater, brought forward") && topmost(cw));
    fm.hideAll();
    fm.showAll();
    CHECK(under("shown again"));
    cw->showMinimized();
    CHECK(waitUntil([&] { return !topmost(b) && topmost(a); }, 1000));
    cw->showNormal();
    CHECK(under("restored"));
    cw->setPinned(false);
    CHECK(waitUntil([&] { return !topmost(cw) && !topmost(b) && topmost(a); }, 1000) && under("unpinned"));
    toFront();
    CHECK(under("unpinned, brought forward") && !topmost(cw) && !topmost(b));
    cw->setPinned(true);
    CHECK(under("pinned again") && topmost(cw));
    toFront();
    CHECK(under("pinned again, brought forward") && topmost(cw));
    window.setCompact(false, false);
    CHECK(waitUntil([&] { return !topmost(b) && topmost(a); }, 1000));
    window.setCompact(true, false);
    CHECK(under("reopened") && topmost(cw));
    a->close();
    b->close();
    wait(40);
    CHECK(topmost(cw) && fm.openFloaters().isEmpty());
}

static void testCompactWindow(MainWindow& window, const QString& tmp) {
    section("Compact window: its own fixed window with a floater title bar, without touching the session");
    auto& ap = Autoplayer::instance();
    auto& prefs = Preferences::instance();
    QString err;
    const QString id = SheetStore::instance().create("Compact sheet", "t y u i o p a s d f", &err);
    CHECK(ap.loadSheet(id, &err));
    ap.setMode(Autoplayer::Mode::Manual);
    CHECK(ap.start(&err) && ap.seek(3));
    window.showNormal();
    const QRect avail = window.screen()->availableGeometry();
    window.resize(std::min(1200, avail.width() - 80), std::min(780, avail.height() - 100));
    window.move(avail.topLeft() + QPoint(40, 40));
    wait(120);
    const QRect before = window.geometry();
    CompactWindow* cw = window.compactWindow();
    auto* button = window.topBar()->findChild<QAbstractButton*>("compactWindow");
    CHECK(cw && button && button->isVisible());
    if (!cw) return;
    if (button) clickButton(button);
    CHECK(waitUntil([&] { return window.compact() && cw->isVisible() && !window.isVisible(); }, 1500));
    wait(280);
    CHECK(cw->windowOpacity() > 0.99);
    CHECK(cw->minimumWidth() == cw->maximumWidth() && cw->width() <= 400 && cw->height() <= 640 && avail.height() >= cw->height());
    testCompactHeight(cw);
    CHECK(bool(cw->windowFlags() & Qt::FramelessWindowHint) && cw->testAttribute(Qt::WA_TranslucentBackground));
    CHECK(ap.inSession() && ap.position() == 3 && ap.mode() == Autoplayer::Mode::Manual && ap.sheetId() == id);
    CHECK(Paths::settings().value("window/compact").toBool());
    QWidget* bar = cw->titleBar();
    for (const char* name : {"compactLogo", "compactPin", "compactExpand", "compactMinimize", "compactClose"})
        CHECK(bar->findChild<QWidget*>(name) && bar->findChild<QWidget*>(name)->isVisible());
    auto* name = bar->findChild<QLabel*>("compactName");
    CHECK(name && name->text() == "shhh");
    CHECK(!cw->findChild<QWidget*>("compactState") && !cw->findChild<QWidget*>("compactStateDot"));
    auto* title = cw->findChild<QLabel*>("compactTitle");
    auto* play = cw->findChild<Button*>("compactPlay");
    auto* mode = cw->findChild<SegmentedControl*>("compactMode");
    auto* speed = cw->findChild<SliderField*>("compactSpeed");
    auto* sheets = cw->findChild<Dropdown*>("compactSheet");
    CHECK(title && play && mode && speed && sheets);
    if (title && play && mode && speed && sheets) {
        CHECK(title->text() == "Compact sheet" && play->text() == "Pause" && mode->index() == 1 && !sheets->isEnabled());
        CHECK(sheets->current().isEmpty() && sheets->options().contains("Compact sheet"));
        auto* detail = cw->findChild<QLabel*>("compactDetail");
        CHECK(detail->text() == "Listening · note 4 of 10");
        clickButton(play);
        CHECK(ap.paused() && play->text() == "Resume" && ap.position() == 3 && detail->text() == "Paused · note 4 of 10");
        CHECK(speed->spin()->isReadOnly() && speed->spin()->testAttribute(Qt::WA_TransparentForMouseEvents));
        speed->setValue(125, true);
        CHECK(prefs.speedPercent() == 125);
        speed->setValue(100, true);
        const QRect area = cw->rect().adjusted(CompactWindow::kShadow, CompactWindow::kShadow - 2, -CompactWindow::kShadow, -CompactWindow::kShadow);
        bool inside = true, apart = true;
        const int sheetTop = sheets->mapTo(cw, QPoint(0, 0)).y(), sheetBottom = sheetTop + sheets->height();
        QList<QWidget*> controls;
        for (const char* object : {"compactRestart", "compactBack", "compactPlay", "compactNext", "compactStop", "compactMode", "compactSpeed",
                                   "compactViewer", "compactSession", "compactImportMidi", "compactSheet", "compactExpand", "compactPin",
                                   "compactMinimize", "compactClose", "compactNotes"}) {
            QWidget* w = cw->findChild<QWidget*>(object);
            inside &= w && w->isVisible() && area.contains(QRect(w->mapTo(cw, QPoint(0, 0)), w->size()));
            if (!w) continue;
            controls << w;
        }
        auto topOf = [&](const char* object) {
            QWidget* w = cw->findChild<QWidget*>(object);
            return w ? w->mapTo(cw, QPoint(0, 0)).y() : -1;
        };
        const int buttonsTop = topOf("compactImportMidi");
        CHECK(buttonsTop > 0 && topOf("compactViewer") == buttonsTop && topOf("compactSession") == buttonsTop && buttonsTop < sheetTop);
        CHECK(topOf("compactPlayer") >= sheetBottom && topOf("compactMode") > topOf("compactPlayer") && topOf("compactSpeed") > topOf("compactMode"));
        QList<int> rows;
        for (const char* object : {"compactSustain", "compactNoDoubles", "compactFullKeyboard", "compactTranspose", "compactOctave", "compactSmartTranspose"})
            rows << topOf(object);
        CHECK(rows.first() > topOf("compactSpeed") && std::is_sorted(rows.cbegin(), rows.cend()) && QSet<int>(rows.cbegin(), rows.cend()).size() == rows.size());
        for (int i = 0; i < controls.size(); ++i)
            for (int j = i + 1; j < controls.size(); ++j)
                apart &= !QRect(controls[i]->mapTo(cw, QPoint(0, 0)), controls[i]->size())
                              .intersects(QRect(controls[j]->mapTo(cw, QPoint(0, 0)), controls[j]->size()));
        CHECK(inside && apart);
        const QString themeBefore = Theme::p().id;
        for (const char* theme : {"white", "onyx", "midnight"}) {
            Theme::instance().setTheme(QString::fromLatin1(theme));
            wait(60);
            shootWidget(cw, QStringLiteral("compact_%1").arg(QLatin1String(theme)));
        }
        Theme::instance().setTheme(themeBefore);
        GlassSettings glass = Glass::instance().settings();
        const GlassSettings was = glass;
        glass.enabled = true;
        glass.picture = Glass::importPicture(testPicture(tmp, "compact-back.png"));
        CHECK(!glass.picture.isEmpty());
        Glass::instance().show(glass);
        wait(120);
        CHECK(Glass::instance().covers(cw->view()));
        shootWidget(cw, QStringLiteral("compact_picture"));
        Glass::instance().show(was);
        wait(60);
        auto& notices = DesktopNotices::instance();
        const bool desktop = notices.enabled();
        notices.setEnabled(true);
        notices.closeAll();
        auto noticed = [&](const QString& text) {
            int n = 0;
            for (DesktopNotice* d : notices.shown()) n += d->message() == text;
            return n;
        };
        auto within = [](QWidget* w, const QString& text) {
            int n = 0;
            for (Toast* t : w->findChildren<Toast*>()) n += t->message() == text;
            return n;
        };
        cw->activateWindow();
        wait(60);
        toast("Compact toast");
        notifyError("Compact error");
        wait(60);
        CHECK(noticed("Compact toast") == 1 && noticed("Compact error") == 1);
        CHECK(cw->findChildren<Toast*>().isEmpty() && !cw->findChild<ToastHost*>() && !within(&window, "Compact toast"));
        notices.setEnabled(false);
        toast("Quiet toast");
        wait(30);
        CHECK(!noticed("Quiet toast") && cw->findChildren<Toast*>().isEmpty() && !within(&window, "Quiet toast"));
        notices.setEnabled(desktop);
        notices.closeAll();
    }
    auto* pin = bar->findChild<QAbstractButton*>("compactPin");
    const bool onTop = prefs.alwaysOnTop();
    auto topmost = [](QWidget* w) { return bool(GetWindowLongPtrW(reinterpret_cast<HWND>(w->winId()), GWL_EXSTYLE) & WS_EX_TOPMOST); };
    CHECK(!onTop && pin && pin->isChecked() && cw->pinned() && topmost(cw));
    if (pin) clickButton(pin);
    CHECK(!cw->pinned() && !topmost(cw) && prefs.alwaysOnTop() == onTop);
    window.show();
    CHECK(!window.isVisible() && cw->isVisible());
    window.showFromTray();
    CHECK(!window.isVisible() && cw->isVisible() && !cw->pinned() && !topmost(cw));
    window.setCompact(false, false);
    CHECK(!topmost(&window) && prefs.alwaysOnTop() == onTop);
    window.setCompact(true, false);
    CHECK(cw->pinned() && pin && pin->isChecked() && topmost(cw) && prefs.alwaysOnTop() == onTop);
    cw->showMinimized();
    wait(60);
    window.showFromTray();
    wait(60);
    CHECK(cw->isVisible() && !cw->isMinimized() && cw->pinned() && topmost(cw));
    testCompactUnderFloaters(window);
    CommandPalette* pal = window.palette();
    pal->open();
    CHECK(pal->runId("action:compact"));
    CHECK(waitUntil([&] { return !window.compact() && window.isVisible() && !cw->isVisible(); }, 1500));
    wait(80);
    CHECK(window.geometry() == before && window.topBar()->isVisible() && window.sidebar()->isVisible());
    CHECK(ap.paused() && ap.position() == 3 && ap.sheetId() == id);
    CHECK(!Paths::settings().value("window/compact").toBool());
    window.setCompact(true, false);
    CHECK(window.compact() && cw->isVisible());
    navigateTo("settings");
    CHECK(waitUntil([&] { return !window.compact() && window.current() == "settings" && window.isVisible() && !cw->isVisible(); }, 1500));
    window.setCompact(true, false);
    CHECK(cw->isVisible());
    window.setCompact(false, true);
    window.setCompact(true, false);
    wait(220);
    CHECK(cw->isVisible() && cw->windowOpacity() > 0.99 && !window.isVisible());
    const QJsonObject layout = window.captureLayout();
    CHECK(layout.value("compact").toBool());
    window.setCompact(false, false);
    window.applyLayout(layout);
    CHECK(window.compact() && !window.isVisible());
    window.setCompact(false, false);
    CHECK(!window.compact() && window.isVisible() && window.geometry() == before);
    if (window.geometry() != before)
        std::printf("  FAILINFO geometry %d,%d %dx%d, was %d,%d %dx%d\n", window.x(), window.y(), window.width(), window.height(), before.x(), before.y(),
                    before.width(), before.height());
    ap.stop();
    SheetStore::instance().remove(id);
}

static QStringList runsOver(QWidget* page) {
    QStringList out;
    for (QScrollArea* a : page->findChildren<QScrollArea*>())
        if (a->isVisible() && a->widget() && a->widget()->width() > a->viewport()->width() + 1)
            out << QStringLiteral("%1 %2 wide in %3").arg(a->objectName()).arg(a->widget()->width()).arg(a->viewport()->width());
    for (QWidget* w : page->findChildren<QWidget*>()) {
        if (!w->isVisible() || w->isWindow() || !w->width() || !w->height()) continue;
        const int left = w->mapTo(page, QPoint(0, 0)).x();
        if (left < 0 || left + w->width() > page->width())
            out << QStringLiteral("%1 %2 at %3 to %4 of %5").arg(QLatin1String(w->metaObject()->className()), w->objectName()).arg(left).arg(left + w->width()).arg(page->width());
    }
    return out;
}

static void checkFits(QWidget* page, const QString& what) {
    QStringList over = runsOver(page);
    for (QLabel* l : page->findChildren<QLabel*>())
        if (l->isVisible() && l->wordWrap() && !l->text().isEmpty() && l->height() + 1 < l->heightForWidth(l->width())) over << QStringLiteral("cut: ") + l->text();
    CHECK(over.isEmpty());
    if (!over.isEmpty()) std::printf("  FAILINFO %s: %s\n", qPrintable(what), qPrintable(over.mid(0, 4).join(" | ")));
}

static void testCompactListening(CompactWindow* cw, AudioReaderPage* reader) {
    using Hear = AudioReaderPage::Hear;
    auto* listen = cw->findChild<QAbstractButton*>("compactReaderListen");
    auto* views = cw->findChild<QStackedWidget*>("compactTranscribeViews");
    CHECK(listen && views);
    if (!listen || !views) return;
    const Hear before = reader->hear();
    for (const Hear hear : {Hear::Recording, Hear::Both, Hear::Notes}) {
        reader->setHear(hear);
        reader->seek(0);
        wait(120);
        clickButton(listen);
        CHECK(reader->playing() && reader->hear() == Hear::Notes);
        wait(260);
        if (hear == Hear::Both) shootWidget(cw, "tab_transcribe_listening");
        clickButton(listen);
        wait(160);
        CHECK(!reader->playing() && views->currentIndex() == 2);
        cw->showPage("settings");
        wait(40);
        CHECK(reader->hear() == hear);
        cw->showPage("transcribe");
        wait(60);
    }
    reader->setHear(Hear::Both);
    reader->seek(std::max(0.0, reader->length() - 0.5));
    clickButton(listen);
    CHECK(waitUntil([&] { return !reader->playing(); }, 4000));
    wait(200);
    CHECK(views->currentIndex() == 2 && cw->isVisible());
    cw->showPage("settings");
    cw->showPage("transcribe");
    reader->setHear(before);
    reader->seek(0);
    wait(60);
}

static void keepDoubtful() {
    answerModal([](QWidget* m) {
        auto* keep = m->objectName() == "choiceDialog" ? m->findChild<QAbstractButton*>("choice0") : nullptr;
        if (keep) keep->click();
        return keep != nullptr;
    });
}

static void testFloaterOpening() {
    section("Floaters: every kind fades and rises into place, and opens at once with Reduce motion on");
    auto& fm = FloaterManager::instance();
    const bool motion = Theme::motion();
    Theme::instance().setMotion(true);
    for (const FloaterKind& kind : fm.kinds()) {
        FloaterWindow* w = fm.open(kind.id);
        CHECK(w);
        if (!w) continue;
        const QPoint start = w->pos();
        CHECK(w->isVisible() && w->windowOpacity() < 0.05);
        QVector<double> shown;
        QVector<int> tops;
        QElapsedTimer clock;
        clock.start();
        while (clock.elapsed() < 3000 && (shown.isEmpty() || shown.last() < w->opacityLevel() - 0.005 || tops.last() == start.y())) {
            wait(8);
            shown << w->windowOpacity();
            tops << w->y();
        }
        const bool smooth = std::is_sorted(shown.begin(), shown.end()) && std::is_sorted(tops.rbegin(), tops.rend());
        const bool rested = w->x() == start.x() && start.y() - w->y() == 12 && std::abs(w->windowOpacity() - w->opacityLevel()) < 0.005;
        CHECK(smooth && rested);
        if (!smooth || !rested) std::printf("  FAILINFO %s: opacity %.2f, moved %d after %lld ms\n", qPrintable(kind.id), w->windowOpacity(), start.y() - w->y(), clock.elapsed());
        w->close();
        wait(20);
    }

    FloaterWindow* w = fm.open("pitch");
    CHECK(w);
    if (w) {
        CHECK(waitUntil([&] { return std::abs(w->windowOpacity() - w->opacityLevel()) < 0.005; }, 3000));
        wait(40);
        w->move(w->pos() + QPoint(-60, 30));
        wait(20);
        const QRect rest = w->geometry();
        fm.hideAll();
        CHECK(!w->isVisible());
        fm.showAll();
        w->saveState();
        CHECK_EQ(Paths::settings().value(QStringLiteral("floaters/%1/geometry").arg(w->instanceId())).toRect(), rest);
        fm.hideAll();
        fm.showAll();
        CHECK(waitUntil([&] { return w->geometry() == rest && std::abs(w->windowOpacity() - w->opacityLevel()) < 0.005; }, 3000));
        fm.hideAll();
        fm.showAll();
        w->setOpacityLevel(0.6);
        CHECK(w->geometry() == rest && std::abs(w->windowOpacity() - 0.6) < 0.005);
        wait(300);
        CHECK(w->geometry() == rest && std::abs(w->windowOpacity() - 0.6) < 0.005);

        Theme::instance().setMotion(false);
        fm.hideAll();
        fm.showAll();
        CHECK(w->isVisible() && w->geometry() == rest && std::abs(w->windowOpacity() - 0.6) < 0.005);
        w->close();
    }
    Theme::instance().setMotion(motion);
    wait(40);
}

static void testSessionIcons(MainWindow& window) {
    section("Session box: every titled group has its icon beside the title");
    window.go("autoplayer", false);
    wait(120);
    int seen = 0;
    for (FieldGroup* g : window.findChildren<FieldGroup*>()) {
        if (!g->objectName().startsWith("session") || g->titleLabel()->text().size() < 2) continue;
        ++seen;
        auto* icon = g->findChild<IconView*>("groupIcon");
        CHECK(icon);
        if (!icon) { std::printf("  FAILINFO no icon in %s\n", qPrintable(g->objectName())); continue; }
        g->layout()->activate();
        const QRect mark(icon->mapTo(g, QPoint(0, 0)), icon->size()), title(g->titleLabel()->mapTo(g, QPoint(0, 0)), g->titleLabel()->size());
        const bool beside = !g->isVisible() || (mark.right() < title.left() && std::abs(mark.center().y() - title.center().y()) <= 1);
        CHECK(beside);
        if (!beside) std::printf("  FAILINFO icon in %s: %d from the title's middle\n", qPrintable(g->objectName()), mark.center().y() - title.center().y());
    }
    CHECK(seen >= 13);
}

static void testToolbarLine(MainWindow& window) {
    section("Autoplayer: Float and Focus always show their words, and the bar stays on one line where there's room");
    auto& ap = Autoplayer::instance();
    window.go("autoplayer", false);
    const auto mode = ap.mode();
    const QSize size = window.size();
    for (const auto m : {Autoplayer::Mode::Automatic, Autoplayer::Mode::Manual, Autoplayer::Mode::Natural}) {
        ap.setMode(m);
        for (const int width : {560, 683, 760, 900, 1200}) {
            window.resize(width, 720);
            wait(200);
            auto* bar = window.findChild<QWidget*>("autoplayerToolbar");
            CHECK(bar);
            if (!bar) return;
            auto at = [&](const char* name) {
                auto* w = bar->findChild<QWidget*>(QString::fromLatin1(name));
                return w ? QRect(w->mapTo(bar, QPoint(0, 0)), w->size()) : QRect();
            };
            const bool settled = waitUntil([&] {
                const QRect modes = at("playMode"), view = at("autoplayerViewMode"), floats = at("autoplayerFloat"), focus = at("autoplayerFocus");
                const int mid = modes.center().y();
                const bool room = width >= 683;
                const bool line = std::abs(view.center().y() - floats.center().y()) <= 1 && std::abs(focus.center().y() - floats.center().y()) <= 1
                                  && (room ? std::abs(view.center().y() - mid) <= 1 : view.top() > modes.bottom());
                const bool sides = modes.left() == 0 && (room ? view.left() > modes.right() : view.left() == 0) && floats.left() > view.right()
                                   && focus.left() > floats.right() && std::abs(focus.right() + 1 - bar->width()) <= 1;
                return line && sides;
            }, 1500);
            CHECK(settled);
            if (!settled) std::printf("  FAILINFO toolbar at %d, mode %d: %d wide\n", width, int(m), bar->width());
            auto* tabs = window.findChild<TabBar*>("sessionTabs");
            CHECK(tabs && tabs->tabRect(tabs->count() - 1).right() <= tabs->width());
            const int over = window.findChild<AutoplayerPage*>()->horizontalScrollBar()->maximum();
            CHECK(over == 0);
            if (over) std::printf("  FAILINFO the page is %d too wide at %d\n", over, width);
            for (const char* name : {"autoplayerFloat", "autoplayerFocus"}) {
                auto* b = bar->findChild<Button*>(QString::fromLatin1(name));
                CHECK(b && b->isVisible() && b->text() == b->accessibleName() && b->width() >= b->sizeHint().width());
            }
            if (width == 683 || width == 1200 || width == 560) shootWidget(&window, QStringLiteral("autoplayer_%1_%2").arg(width).arg(int(m)));
        }
    }
    ap.setMode(mode);
    window.resize(size);
    wait(120);
}

static void testCompactTabs(MainWindow& window, const QString& tmp) {
    section("Compact window: five tabs over the same settings, library, readings and devices as the full window");
    auto& ap = Autoplayer::instance();
    auto& prefs = Preferences::instance();
    auto& store = SheetStore::instance();
    QString err;
    const QString theme = Theme::p().id;
    window.setCompact(true, false);
    CompactWindow* cw = window.compactWindow();
    CHECK(cw->tabs() && cw->tabs()->count() == 5);
    QStringList names;
    for (int i = 0; i < cw->tabs()->count(); ++i) names << cw->tabs()->tabText(i);
    CHECK(names == (QStringList{"Play", "Library", "Config", "Transcribe", "Settings"}));
    CHECK(cw->tabs()->width() >= cw->tabs()->sizeHint().width());

    SheetLibrary::boardList = {"https://trello.com/b/COMPACT1/compact"};
    auto& lib = SheetLibrary::instance();
    lib.forget();
    QDir(lib.folder()).removeRecursively();
    FakeTrello& fake = sharedFake();
    const QByteArray twoTracks = midiFile({noteTrack({{60, 0}, {62, 960}}, 240, "Right"), noteTrack({{48, 480}, {50, 960}}, 240, "Left", 60)});
    const QJsonArray mid{QJsonObject{{"name", "tune.mid"}, {"url", "https://trello.com/1/cards/m1/attachments/1/download/tune.mid"}, {"mimeType", "audio/mid"}, {"isUpload", true}}};
    QJsonArray cards{trelloCard("c1", "Morning Song", sheetOf(4, "qwe"), "l1", "2026-11-01T10:00:00.000Z"),
                     trelloCard("c2", "Evening Song", sheetOf(5, "rty"), "l2", "2026-11-02T10:00:00.000Z"),
                     trelloCard("m1", "Night Tune", "", "l1", "2026-11-03T10:00:00.000Z", mid)};
    fake.boards.insert("COMPACT1", trelloBoard("COMPACT1", "Compact Board", "Someone", {{"l1", "Anime"}, {"l2", "Pop/Rock"}}, cards, "2026-11-03T10:00:00.000Z"));
    useFake(&fake);
    lib.setAutoRefresh(false);
    lib.load();
    CHECK(lib.refresh() && lib.waitIdle(20000) && lib.entries().size() == 3);

    const QSize size = cw->size();
    QStringList changes;
    const auto link = QObject::connect(cw, &CompactWindow::pageChanged, cw, [&](const QString& key) { changes << key; });
    for (const char* key : {"library", "config", "transcribe", "settings", "player"}) {
        CHECK(cw->showPage(QString::fromLatin1(key)) && cw->page()->key() == QLatin1String(key) && cw->page()->isVisible() && cw->size() == size);
        CHECK(cw->tabs()->tabText(cw->tabs()->index()) == cw->page()->title());
        CHECK(Paths::settings().value("compact/tab").toString() == QLatin1String(key));
        CHECK(waitUntil([&] { return !cw->page()->graphicsEffect(); }, 1500));
        wait(60);
        checkFits(cw->page(), QString::fromLatin1(key));
        for (const char* look : {"white", "onyx", "midnight"}) {
            Theme::instance().setTheme(QString::fromLatin1(look));
            wait(60);
            shootWidget(cw, QStringLiteral("tab_%1_%2").arg(QLatin1String(key), QLatin1String(look)));
        }
        Theme::instance().setTheme(theme);
    }
    CHECK(changes == (QStringList{"library", "config", "transcribe", "settings", "player"}) && !cw->showPage("missing"));
    QObject::disconnect(link);
    cw->tabs()->setIndex(1);
    CHECK(cw->page()->key() == "library");
    cw->tabs()->setIndex(0);

    CompactView* view = cw->view();
    auto* doubles = view->findChild<Toggle*>("compactNoDoubles");
    CHECK(doubles && doubles->isVisible() && doubles->isChecked() == prefs.noDoubles());
    const bool noDoubles = prefs.noDoubles();
    if (doubles) {
        clickButton(doubles);
        CHECK(prefs.noDoubles() == !noDoubles);
        prefs.setNoDoubles(noDoubles);
        CHECK(doubles->isChecked() == noDoubles);
    }
    {
        auto* sustain = view->findChild<Toggle*>("compactSustain");
        auto* kind = view->findChild<SegmentedControl*>("compactSustainMode");
        auto* full = view->findChild<Toggle*>("compactFullKeyboard");
        auto* smart = view->findChild<Toggle*>("compactSmartTranspose");
        auto* transpose = view->findChild<NumberField*>("compactTranspose");
        auto* octave = view->findChild<NumberField*>("compactOctave");
        CHECK(sustain && kind && full && smart && transpose && octave);
        const bool sustained = prefs.simulateSustain(), wide = prefs.fullKeyboard(), clever = prefs.smartTranspose();
        const auto sustainMode = prefs.sustainMode();
        const int semitones = prefs.transpose(), octaves = prefs.octave();
        prefs.setSimulateSustain(false);
        CHECK(!sustain->isChecked() && !kind->isVisible());
        clickButton(sustain);
        wait(30);
        CHECK(prefs.simulateSustain() && kind->isVisible() && kind->options() == Preferences::sustainModeNames());
        checkFits(view, "play with sustain");
        shootWidget(cw, "tab_player_sustain");
        kind->setIndex(1);
        CHECK(prefs.sustainMode() == Preferences::SustainMode::Always);
        CHECK(view->findChild<QLabel*>("compactSustainText")->text() == "The pedal stays down until playing stops");
        prefs.setSustainMode(Preferences::SustainMode::Pedal);
        kind->setIndex(2);
        CHECK(prefs.sustainMode() == Preferences::SustainMode::Toggle && view->findChild<QLabel*>("compactSustainText")->text().startsWith("Like Pedal"));
        checkFits(view, "play with toggled sustain");
        prefs.setSustainMode(Preferences::SustainMode::Pedal);
        CHECK(kind->index() == 0 && view->findChild<QLabel*>("compactSustainText")->text() == "The pedal key follows the music and lifts at each chord");
        clickButton(full);
        clickButton(smart);
        CHECK(prefs.fullKeyboard() == !wide && prefs.smartTranspose() == !clever);
        transpose->setValue(5);
        octave->setValue(-1);
        CHECK(prefs.transpose() == 5 && prefs.octave() == -1 && transpose->spin()->text() == "+5");
        prefs.setTranspose(semitones);
        prefs.setOctave(octaves);
        prefs.setFullKeyboard(wide);
        prefs.setSmartTranspose(clever);
        CHECK(transpose->value() == semitones && octave->value() == octaves && full->isChecked() == wide && smart->isChecked() == clever);
        prefs.setSustainMode(sustainMode);
        prefs.setSimulateSustain(sustained);
        for (auto* row : view->findChildren<BriefRow*>()) CHECK(row->findChildren<QLabel*>().size() >= 2);
    }
    {
        using Humanize::ConfigStore;
        auto& humanize = Humanize::SettingsStore::instance();
        auto& configs = ConfigStore::instance();
        const Humanize::Settings kept = humanize.now();
        humanize.set({});
        auto* box = view->findChild<QWidget*>("compactHumanizeBox");
        auto* go = view->findChild<Button*>("compactHumanize");
        auto* settings = view->findChild<::Panel*>("compactSection-humanize");
        CHECK(box && box->isVisible() && go && go->text() == "Start" && settings);
        if (box && go && settings) {
            CHECK(go->isEnabled() == Humanize::Studio::instance().canStart());
            auto* every = view->findChild<Toggle*>("compactHumanizeEvery");
            CHECK(every && every->isVisible() && !every->isChecked());
            if (every) {
                clickButton(every);
                wait(30);
                CHECK(humanize.everySheet() && every->isChecked());
                clickButton(every);
                CHECK(!humanize.everySheet() && waitUntil([] { return !Humanize::Studio::instance().running(); }, 60000));
            }
            settings->setExpanded(true, false);
            wait(60);
            auto* pedal = view->findChild<Toggle*>("compactHumanizePedal");
            auto* random = view->findChild<Toggle*>("compactHumanizeRandom");
            auto* amount = view->findChild<SliderField*>("compactHumanizeAmount");
            auto* drift = view->findChild<SliderField*>("compactHumanizeDrift");
            auto* pick = view->findChild<Dropdown*>("compactHumanizeConfig");
            CHECK(pedal && random && amount && drift && pick && pedal->isChecked() && amount->isVisible() && amount->value() == 100 && drift->value() == 20 && !pick->isVisible());
            checkFits(view, "play with humanization");
            shootWidget(cw, "tab_player_humanize");
            clickButton(pedal);
            wait(30);
            CHECK(!humanize.now().pedal.on && !amount->isVisible() && view->findChild<QLabel*>("compactNow-humanize")->text() == "2 of 3 on");
            drift->setValue(0, true);
            CHECK(!humanize.now().random.drift.on && humanize.now().random.drift.amountMs == 20 && drift->spin()->text() == "Off");
            drift->setValue(35, true);
            CHECK(humanize.now().random.drift.on && humanize.now().random.drift.amountMs == 35 && drift->spin()->text().contains("35 ms"));
            const QString id = configs.save("Evening");
            wait(30);
            CHECK(pick->isVisible() && pick->current() == "Evening");
            checkFits(view, "play with a humanization config");
            pick->setCurrent("Default");
            wait(30);
            CHECK(humanize.now() == Humanize::Settings() && pedal->isChecked() && amount->isVisible() && drift->value() == 20);
            configs.remove(id);
            settings->setExpanded(false, false);
        }
        humanize.set(kept);
    }
    for (QScrollArea* area : cw->findChildren<QScrollArea*>())
        if (area->isVisible()) CHECK(area->verticalScrollBarPolicy() == Qt::ScrollBarAlwaysOff && area->viewport()->width() == area->width());
    CHECK(view->findChild<QAbstractButton*>("compactImportMidi"));
    const Midi::Conversion song = convertBytes(twoTracks, 61);
    const QString tracksId = store.create("Compact tracks", song.text, &err);
    CHECK(store.setTiming(tracksId, song.timing) && ap.loadSheet(tracksId, &err));
    wait(60);
    auto section = [&](const char* key) { return view->findChild<::Panel*>(QStringLiteral("compactSection-") + QLatin1String(key)); };
    auto* tracks = section("tracks");
    auto* velocity = section("velocity");
    auto* midi = section("midi");
    CHECK(tracks && velocity && midi);
    if (tracks && velocity && midi) {
        CHECK(view->findChild<QLabel*>("compactNow-tracks")->text() == "2 of 2 on");
        for (::Panel* p : {tracks, velocity, midi}) {
            p->setExpanded(true);
            wait(320);
            CHECK(p->expanded() && int(tracks->expanded()) + int(velocity->expanded()) + int(midi->expanded()) == 1);
            checkFits(view, p->objectName());
            auto* scroll = view->findChild<QScrollArea*>("compactPlayScroll");
            scroll->verticalScrollBar()->setValue(scroll->verticalScrollBar()->maximum());
            shootWidget(cw, QStringLiteral("tab_player_%1").arg(p->objectName().section('-', 1)));
            scroll->verticalScrollBar()->setValue(0);
        }
        tracks->setExpanded(true);
        wait(320);
        const auto boxes = tracks->findChildren<CheckBox*>();
        CHECK(boxes.size() == 2);
        if (boxes.size() == 2) {
            boxes.last()->click();
            wait(60);
            CHECK(SheetPlan::mutedTracks(store.find(tracksId)->timing).size() == 1 && view->findChild<QLabel*>("compactNow-tracks")->text() == "1 of 2 on");
        }
        CHECK(midi->findChild<MidiPanel*>() && velocity->findChild<VelocityPanel*>());
        const Velocity::Settings was = Velocity::current();
        Velocity::Settings other = was;
        other.mode = was.mode == Velocity::Mode::Curve ? Velocity::Mode::Constant : Velocity::Mode::Curve;
        prefs.setVelocity(other.toJson());
        CHECK(view->findChild<QLabel*>("compactNow-velocity")->text() == Velocity::modeName(other.mode));
        other.on = false;
        prefs.setVelocity(other.toJson());
        velocity->setExpanded(true);
        wait(320);
        CHECK(view->findChild<QLabel*>("compactNow-velocity")->text() == "Off");
        checkFits(view, velocity->objectName());
        shootWidget(cw, "tab_player_velocity_off");
        prefs.setVelocity(was.toJson());
        tracks->setExpanded(false);
    }

    ap.setMode(Autoplayer::Mode::Automatic);
    ap.allowSelfTarget = true;
    const QString longId = store.create("Compact long", QStringLiteral("t y u i o p a s d f ").repeated(12), &err);
    CHECK(ap.loadSheet(longId, &err) && ap.start(&err));
    CHECK(waitUntil([&] { return ap.position() >= 2; }, 5000));

    cw->showPage("library");
    wait(200);
    auto* list = cw->page()->findChild<LibraryList*>();
    auto* search = cw->page()->findChild<QLineEdit*>("compactLibrarySearch");
    auto* onlyMidi = cw->page()->findChild<Toggle*>("compactLibraryMidiOnly");
    auto* genre = cw->page()->findChild<Dropdown*>("compactLibraryGenre");
    auto entry = [&](const char* id) { return cw->findChild<QAbstractButton*>(QStringLiteral("compactLibrary-COMPACT1/") + QLatin1String(id)); };
    CHECK(list && search && onlyMidi && genre);
    if (list && search && onlyMidi && genre) {
        CHECK(list->found() == 3 && entry("c1") && entry("c2") && entry("m1"));
        search->setText("evening");
        CHECK(waitUntil([&] { return list->found() == 1; }, 2000) && entry("c2"));
        search->clear();
        CHECK(waitUntil([&] { return list->found() == 3; }, 2000));
        clickButton(onlyMidi);
        CHECK(list->found() == 1 && entry("m1"));
        clickButton(onlyMidi);
        genre->setCurrent("Anime");
        wait(20);
        CHECK(list->found() == 2 && !entry("c2"));
        genre->setCurrent("All genres");
        CHECK(list->found() == 3);
        auto* star = cw->findChild<QAbstractButton*>("compactLibraryStar-COMPACT1/c1");
        if (star) clickButton(star);
        CHECK(star && lib.isFavorite("COMPACT1/c1"));
        CHECK(cw->findChild<QAbstractButton*>("compactLibraryActions-COMPACT1/c1"));
        CHECK(ap.active() && ap.sheetId() == longId);
        QStringList items;
        QTimer::singleShot(150, cw, [&] {
            if (auto* menu = qobject_cast<Menu*>(QApplication::activePopupWidget())) {
                for (QAction* a : menu->actions()) items << a->text();
                menu->close();
            }
        });
        window.findChild<LibraryPage*>()->menuFor("COMPACT1/m1", search, {cw, {}, {}});
        CHECK(!items.isEmpty() && window.compact());
        ap.stop();
        if (entry("c1")) clickButton(entry("c1"));
        CHECK(waitUntil([&] { return cw->page()->key() == "player"; }, 3000) && window.compact());
        CHECK(ap.sheetId() == lib.mySheetFor("COMPACT1/c1") && !ap.sheetId().isEmpty());
    }

    cw->showPage("config");
    wait(200);
    auto* config = cw->page()->findChild<HumanizerPage*>();
    auto* fullConfig = window.findChild<HumanizerPage*>();
    CHECK(config && fullConfig && config != fullConfig);
    if (config) {
        auto* timing = config->findChild<SegmentedControl*>("quickTiming");
        CHECK(timing && timing->isVisible() && !config->findChild<QWidget*>("quickTranspose") && !config->findChild<QWidget*>("configurationKind"));
        const bool original = prefs.originalTiming();
        prefs.setOriginalTiming(!original);
        CHECK(timing && timing->index() == (original ? 0 : 1));
        prefs.setOriginalTiming(original);
        const auto level = prefs.detailLevel();
        const auto mode = ap.mode();
        for (const auto m : {Autoplayer::Mode::Automatic, Autoplayer::Mode::Manual, Autoplayer::Mode::Natural}) {
            cw->showPage("player");
            ap.setMode(m);
            prefs.setDetailLevel(Preferences::DetailLevel::Expert);
            cw->showPage("config");
            wait(200);
            const QString what = QStringLiteral("config %1").arg(int(m));
            CHECK(config->findChild<QLabel*>("compactConfigModeName")->text() == Preferences::modeName(m) + " playback");
            CHECK(timing->isVisible() == (m != Autoplayer::Mode::Natural));
            for (const char* gone : {"detailLevel", "configurationInactive", "switchPlayback", "configurationSide", "panel-preview", "panel-presets", "panel-patterns", "panel-velocity"}) {
                QWidget* w = config->findChild<QWidget*>(QString::fromLatin1(gone));
                CHECK(!w || !w->isVisible());
            }
            shootWidget(cw, QStringLiteral("tab_config_mode%1").arg(int(m)));
            for (const bool written : {true, false}) {
                prefs.setOriginalTiming(written);
                for (::Panel* p : config->findChildren<::Panel*>()) p->setExpanded(true, false);
                wait(200);
                QWidget* settings = config->findChild<QWidget*>(m == Autoplayer::Mode::Automatic ? "panel-pace" : "panel-presses");
                if (m != Autoplayer::Mode::Natural) CHECK(settings && settings->isVisible() == !written);
                if (written && m == Autoplayer::Mode::Automatic) shootWidget(cw, "tab_config_original");
                checkFits(config, what);
            }
            CHECK(prefs.detailLevel() == Preferences::DetailLevel::Expert);
        }
        prefs.setOriginalTiming(original);
        ap.setMode(Autoplayer::Mode::Manual);
        wait(60);
        CHECK(cw->page()->key() == "config" && !config->showingAutomatic() && !config->showingNaturalMode() && config->findChild<QWidget*>("panel-presses"));
        ap.setMode(Autoplayer::Mode::Automatic);
        wait(60);
        CHECK(config->showingAutomatic() && config->findChild<QWidget*>("panel-pace"));
        {
            auto* human = config->findChild<QWidget*>("panel-natural");
            auto* pace = config->findChild<QWidget*>("panel-pace");
            CHECK(human && pace && human->mapTo(config->widget(), QPoint(0, 0)).y() < pace->mapTo(config->widget(), QPoint(0, 0)).y());
        }
        ap.setMode(Autoplayer::Mode::Automatic);
        prefs.setDetailLevel(Preferences::DetailLevel::Basic);
        cw->showPage("player");
        cw->showPage("config");
        wait(120);
        AutoProfile profile = HumanizerStore::instance().automatic();
        const int delay = profile.baseDelayMs;
        profile.baseDelayMs = delay + 37;
        HumanizerStore::instance().saveAuto(profile);
        wait(80);
        CHECK(HumanizerStore::instance().automatic().baseDelayMs == delay + 37);
        prefs.setDetailLevel(level);
        ap.setMode(mode);
    }

    cw->showPage("transcribe");
    wait(120);
    auto* reader = window.findChild<AudioReaderPage*>();
    auto* views = cw->findChild<QStackedWidget*>("compactTranscribeViews");
    CHECK(reader && views && views->currentIndex() == 0);
    if (reader && views && Audio::NoteModel::available()) {
        const auto engine = reader->engineChoice()->engine();
        auto* pick = cw->findChild<Dropdown*>("compactReaderEngine");
        pick->setCurrent(Audio::engineTitle(Audio::Engine::Legacy));
        CHECK(reader->engineChoice()->engine() == Audio::Engine::Legacy && cw->findChild<Button*>("compactReaderChoose")->isEnabled());
        std::vector<float> tune(size_t(44100 * 40), 0.f);
        const int notes[] = {60, 64, 67, 72, 67, 64, 60, 64};
        for (int i = 0; i < 64; ++i) addTone(tune, 44100, 0.4 + i * 0.6, 0.5, notes[i % 8]);
        QDir().mkpath(tmp + "/compact");
        const QString wav = tmp + "/compact/little tune.wav";
        CHECK(writeWav(wav, tune, 44100, 1));
        auto sheetText = [&](const char* name) {
            auto* box = cw->findChild<QPlainTextEdit*>(QString::fromLatin1(name));
            return box ? box->toPlainText().simplified() : QString();
        };
        CHECK(reader->startFile(wav, &err) && views->currentIndex() == 1);
        QString draft;
        CHECK(waitUntil([&] {
            if (views->currentIndex() == 1) draft = sheetText("compactReaderDraftText").isEmpty() ? draft : sheetText("compactReaderDraftText");
            return views->currentIndex() == 2 || !draft.isEmpty();
        }, 120000));
        CHECK(!draft.isEmpty());
        checkFits(cw->page(), "reading");
        shootWidget(cw, "tab_transcribe_reading");
        cw->showPage("settings");
        cw->showPage("transcribe");
        CHECK(waitUntil([&] { return views->currentIndex() == 2; }, 120000) && window.compact());
        wait(120);
        checkFits(cw->page(), "result");
        shootWidget(cw, "tab_transcribe_result");
        CHECK(cw->findChild<QLabel*>("compactReaderName")->text() == "little tune" && !reader->transcription().notes.isEmpty());
        CHECK(!cw->findChild<QWidget*>("compactReaderHear") && !cw->findChild<QWidget*>("compactReaderPlayIt"));
        CHECK(!sheetText("compactReaderSheetText").isEmpty());
        testCompactListening(cw, reader);
        const int sheetsBefore = int(store.all().size());
        const QString loadedBefore = ap.sheetId();
        keepDoubtful();
        clickButton(cw->findChild<Button*>("compactReaderLoad"));
        CHECK(waitUntil([&] { return cw->page()->key() == "player"; }, 3000) && window.compact());
        const QString madeId = ap.sheetId();
        CHECK(int(store.all().size()) == sheetsBefore + 1 && !madeId.isEmpty() && madeId != loadedBefore);
        cw->showPage("transcribe");
        wait(80);
        CHECK(views->currentIndex() == 2);
        keepDoubtful();
        clickButton(cw->findChild<Button*>("compactReaderLoad"));
        CHECK(waitUntil([&] { return cw->page()->key() == "player"; }, 3000) && ap.sheetId() == madeId && int(store.all().size()) == sheetsBefore + 1);
        cw->showPage("transcribe");
        clickButton(cw->findChild<QAbstractButton*>("compactReaderAnother"));
        wait(60);
        const QString reading = reader->store().all().value(0).id;
        CHECK(views->currentIndex() == 0 && cw->findChild<QWidget*>(QStringLiteral("compactReading-") + reading));
        checkFits(cw->page(), "recent");
        shootWidget(cw, "tab_transcribe_recent");
        if (auto* row = cw->findChild<QAbstractButton*>(QStringLiteral("compactReading-") + reading)) clickButton(row);
        CHECK(waitUntil([&] { return views->currentIndex() == 2; }, 2000) && reader->recordId() == reading);
        reader->closeReview();
        reader->store().remove(reading);
        reader->setEngine(engine);
        store.remove(madeId);
    }

    cw->showPage("settings");
    wait(120);
    auto* wide = cw->findChild<Toggle*>("compactSystemWide");
    auto* resume = cw->findChild<Toggle*>("compactAutoResume");
    auto* target = cw->findChild<QWidget*>("compactTargetRow");
    CHECK(wide && resume && target && cw->page()->findChildren<BindingEditor*>().size() == 6);
    if (wide && resume && target) {
        const auto where = prefs.targetMode();
        const bool resumes = prefs.autoResume();
        prefs.setTargetMode(Preferences::TargetMode::SystemWide);
        CHECK(wide->isChecked() && !target->isVisible());
        clickButton(wide);
        CHECK(prefs.targetMode() == Preferences::TargetMode::Window && target->isVisible());
        checkFits(cw->page(), "settings with a target");
        shootWidget(cw, "tab_settings_target");
        clickButton(resume);
        CHECK(prefs.autoResume() == !resumes);
        prefs.setAutoResume(resumes);
        CHECK(resume->isChecked() == resumes);
        prefs.setTargetMode(where);
        const QList<quint32> bound = prefs.keys(Preferences::Action::Restart);
        for (const quint32 key : {quint32(VK_F13), quint32(VK_F14), quint32(VK_F15)})
            if (prefs.keys(Preferences::Action::Restart).size() < Preferences::kMaxKeys) CHECK(prefs.addKey(Preferences::Action::Restart, key).isEmpty());
        wait(60);
        checkFits(cw->page(), "settings with three keys");
        CHECK(cw->findChild<KeyRecorder*>(QStringLiteral("bind-%1-2").arg(int(Preferences::Action::Restart))));
        while (prefs.keys(Preferences::Action::Restart).size() > bound.size())
            prefs.removeKey(Preferences::Action::Restart, int(prefs.keys(Preferences::Action::Restart).size()) - 1);
        CHECK(prefs.keys(Preferences::Action::Restart) == bound);
        clickButton(cw->findChild<Button*>("compactAllSettings"));
        CHECK(!window.compact() && window.current() == "settings");
        window.setCompact(true, false);
        CHECK(cw->page()->key() == "settings");
    }
    cw->showPage("player");
    window.setCompact(false, false);
    window.go("dashboard", false);
    ap.stop();
    ap.allowSelfTarget = false;
    const QString fromLibrary = lib.mySheetFor("COMPACT1/c1");
    for (const QString& id : {tracksId, longId, fromLibrary}) if (!id.isEmpty()) store.remove(id);
    lib.forget();
    noNetwork();
}

static void typeKey(QWidget* into, int key, const QString& text = {}) {
    for (const auto type : {QEvent::KeyPress, QEvent::KeyRelease}) {
        QKeyEvent e(type, key, Qt::NoModifier, text);
        QApplication::sendEvent(into, &e);
    }
}

static void testCompactFocus(MainWindow& window) {
    section("Compact window: its controls leave the keyboard with the window underneath, typing borrows it, and the pedal key is held there");
    auto& ap = Autoplayer::instance();
    auto& prefs = Preferences::instance();
    auto& sender = KeySender::instance();
    const QString log = QDir::temp().filePath(QStringLiteral("shhh-focus-%1.txt").arg(QCoreApplication::applicationPid()));
    QFile::remove(log);
    QProcess other;
    other.start("powershell", {"-NoProfile", "-WindowStyle", "Hidden", "-Command",
                               QStringLiteral("Add-Type -AssemblyName System.Windows.Forms; $f = New-Object Windows.Forms.Form; $f.Text = 'shhh focus target'; "
                                              "$f.Width = 420; $f.Height = 300; $f.StartPosition = 'CenterScreen'; $f.KeyPreview = $true; "
                                              "$f.Add_KeyDown({ [IO.File]::AppendAllText('%1', 'down ' + [int]$_.KeyCode + ' ') }); "
                                              "$f.Add_KeyUp({ [IO.File]::AppendAllText('%1', 'up ' + [int]$_.KeyCode + ' ') }); "
                                              "$g = New-Object Windows.Forms.Form; $g.Text = 'shhh overlay'; $g.TopMost = $true; $g.StartPosition = 'Manual'; "
                                              "$g.SetBounds(20, 20, 200, 120); $g.Show(); "
                                              "$f.Add_Shown({ $f.Activate() }); [Windows.Forms.Application]::Run($f)").arg(QDir::toNativeSeparators(log))});
    auto target = [] {
        for (const WindowInfo& w : Windows::list()) if (w.title == "shhh focus target") return w;
        return WindowInfo{};
    };
    auto heard = [&] {
        QFile f(log);
        return f.open(QIODevice::ReadOnly) ? QString::fromLatin1(f.readAll()) : QString();
    };
    auto there = [] { return Windows::foreground().title == "shhh focus target"; };
    QString err, notes;
    for (int i = 0; i < 60; ++i) notes += QStringLiteral("t y u i o p ");
    const QString id = SheetStore::instance().create("Focus sheet", notes, &err);
    CHECK(ap.loadSheet(id, &err));
    const auto mode = ap.mode();
    const auto where = prefs.targetMode();
    const QString exe = prefs.targetExe(), title = prefs.targetTitle();
    const bool countdown = prefs.autoScheduling(), self = ap.allowSelfTarget, simulated = sender.simulate;
    const bool sustained = prefs.simulateSustain(), resumes = prefs.autoResume(), noDoubles = prefs.noDoubles();
    const auto sustainMode = prefs.sustainMode();
    const quint32 pedal = prefs.pedalKey();
    const int transpose = prefs.transpose(), speedWas = prefs.speedPercent();
    ap.allowSelfTarget = false;
    prefs.setTargetMode(Preferences::TargetMode::SystemWide);
    prefs.setAutoScheduling(false);
    prefs.setSimulateSustain(false);
    ap.setMode(Autoplayer::Mode::Automatic);
    window.setCompact(true, false);
    CompactWindow* cw = window.compactWindow();
    cw->showPage("player");
    auto* play = cw->findChild<Button*>("compactPlay");
    auto* speed = cw->findChild<SliderField*>("compactSpeed");
    auto* shift = cw->findChild<NumberField*>("compactTranspose");
    auto* doubles = cw->findChild<Toggle*>("compactNoDoubles");
    auto* column = cw->findChild<QScrollArea*>("compactPlayScroll");
    CHECK(play && speed && shift && doubles && column);
    const HWND own = reinterpret_cast<HWND>(cw->winId());
    auto settles = [](HWND h) {
        return waitUntil([&] { return GetForegroundWindow() == h; }, 1500) && !waitUntil([&] { return GetForegroundWindow() != h; }, 300);
    };
    auto comeForward = [&] {
        for (int go = 0; go < 5; ++go) {
            const DWORD front = GetWindowThreadProcessId(GetForegroundWindow(), nullptr), mine = GetCurrentThreadId();
            const bool joined = front && front != mine && AttachThreadInput(mine, front, TRUE);
            SetForegroundWindow(own);
            cw->activateWindow();
            if (joined) AttachThreadInput(mine, front, FALSE);
            if (settles(own)) return true;
        }
        return false;
    };
    auto comeOverTarget = [&] {
        if (!comeForward()) return false;
        const HWND under = reinterpret_cast<HWND>(target().handle);
        SetForegroundWindow(under);
        settles(under);
        return comeForward();
    };
    for (HWND h : {own})
        for (UINT button : {WM_LBUTTONDOWN, WM_RBUTTONDOWN})
            CHECK(SendMessageW(h, WM_MOUSEACTIVATE, WPARAM(h), MAKELPARAM(HTCLIENT, button)) == MA_NOACTIVATE);
    const auto style = [&](LONG_PTR bit) { return bool(GetWindowLongPtrW(own, GWL_EXSTYLE) & bit); };
    CHECK(style(WS_EX_NOACTIVATE) && style(WS_EX_APPWINDOW) && !style(WS_EX_TOOLWINDOW));
    bool kept = true;
    auto press = [&](const QPoint& at, HWND expected, bool twice = false) {
        const HWND front = GetForegroundWindow();
        const QPoint was = QCursor::pos();
        QCursor::setPos(at);
        wait(30);
        POINT real{};
        GetCursorPos(&real);
        const HWND under = GetAncestor(WindowFromPoint(real), GA_ROOT);
        const double k = cw->devicePixelRatioF();
        const bool safe = under == expected && std::abs(real.x - at.x() * k) < 4 && std::abs(real.y - at.y() * k) < 4;
        if (safe) {
            const int left = GetSystemMetrics(SM_XVIRTUALSCREEN), top = GetSystemMetrics(SM_YVIRTUALSCREEN);
            const int across = std::max(1, GetSystemMetrics(SM_CXVIRTUALSCREEN) - 1), down = std::max(1, GetSystemMetrics(SM_CYVIRTUALSCREEN) - 1);
            QVector<INPUT> clicks;
            for (int i = 0; i < (twice ? 2 : 1); ++i)
                for (const DWORD button : {MOUSEEVENTF_LEFTDOWN, MOUSEEVENTF_LEFTUP}) {
                    INPUT in{};
                    in.type = INPUT_MOUSE;
                    in.mi.dx = LONG(std::lround((real.x - left) * 65535.0 / across));
                    in.mi.dy = LONG(std::lround((real.y - top) * 65535.0 / down));
                    in.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK | button;
                    clicks << in;
                }
            SendInput(UINT(clicks.size()), clicks.data(), sizeof(INPUT));
        }
        kept = true;
        for (int i = 0; i < 16; ++i) {
            kept &= GetForegroundWindow() == front;
            wait(10);
        }
        QCursor::setPos(was);
        return safe;
    };
    auto pressOn = [&](QWidget* w, bool twice = false) {
        if (column->widget()->isAncestorOf(w)) column->ensureWidgetVisible(w, 0, 40);
        wait(60);
        return press(w->mapToGlobal(w->rect().center()), reinterpret_cast<HWND>(w->window()->winId()), twice);
    };
    if (play && speed && shift && doubles && column && waitUntil([&] { return target().handle != 0; }, 15000)) {
        wait(300);
        if (comeOverTarget()) {
            CHECK(Windows::behind(quintptr(own)).title == "shhh focus target");
            if (Windows::behind(quintptr(own)).title != "shhh focus target") std::printf("  FAILINFO in between: %s\n", qPrintable(Windows::behind(quintptr(own)).exe));
            clickButton(play);
            CHECK(there() && ap.active());
            if (!there()) std::printf("  FAILINFO in front: %s\n", qPrintable(Windows::foreground().exe));
            CHECK(waitUntil([&] { return ap.position() >= 2; }, 4000) && ap.active());
            CHECK(cw->isVisible() && bool(GetWindowLongPtrW(own, GWL_EXSTYLE) & WS_EX_TOPMOST));

            const QList<IconButton*> steppers = shift->findChildren<IconButton*>();
            CHECK(steppers.size() == 2);
            if (there() && steppers.size() == 2 && pressOn(steppers[1])) {
                CHECK(kept && prefs.transpose() == transpose + 1 && there() && ap.active());
                const int at = ap.position();
                CHECK(waitUntil([&] { return ap.position() >= at + 2; }, 3000) && ap.active());
                CHECK(pressOn(steppers[0]) && kept && prefs.transpose() == transpose && there() && ap.active());
                CHECK(pressOn(doubles) && kept && prefs.noDoubles() != noDoubles && there() && ap.active());
                CHECK(pressOn(speed->slider()) && kept && there() && ap.active());
                prefs.setAutoResume(true);
                for (QWidget* over : {static_cast<QWidget*>(cw), static_cast<QWidget*>(&window)}) {
                    int asked = 0;
                    const auto once = QObject::connect(doubles, &QAbstractButton::clicked, cw, [&] {
                        if (asked++) return;
                        QTimer::singleShot(400, cw, [] {
                            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                            CHECK(dialog && GetForegroundWindow() == reinterpret_cast<HWND>(dialog->winId()));
                            if (dialog) dialog->reject();
                        });
                        CHECK(!Library::askText(over, "Focus", "Name", "x"));
                    });
                    CHECK(pressOn(doubles) && asked == 1);
                    QObject::disconnect(once);
                    CHECK(waitUntil([&] { return there(); }, 1500) && style(WS_EX_NOACTIVATE));
                    CHECK(waitUntil([&] { return ap.active(); }, 3000));
                    int separate = 0;
                    for (const QWidget* w : over->findChildren<QWidget*>()) separate += !w->isWindow() && w->testAttribute(Qt::WA_NativeWindow);
                    CHECK_EQ(separate, 0);
                }
                prefs.setAutoResume(resumes);
                cw->showPage("library");
                wait(120);
                auto* sort = cw->page()->findChild<Dropdown*>();
                auto* search = cw->page()->findChild<QLineEdit*>();
                CHECK(sort && search);
                if (sort) {
                    QTimer::singleShot(260, cw, [&] {
                        QWidget* menu = QApplication::activePopupWidget();
                        CHECK(menu && there() && !QGuiApplication::focusWindow());
                        if (!menu) return;
                        const HWND h = reinterpret_cast<HWND>(menu->winId());
                        CHECK(SendMessageW(h, WM_MOUSEACTIVATE, WPARAM(h), MAKELPARAM(HTCLIENT, WM_LBUTTONDOWN)) == MA_NOACTIVATE);
                        RECT r{};
                        const HWND t = reinterpret_cast<HWND>(target().handle);
                        GetWindowRect(t, &r);
                        const double k = cw->devicePixelRatioF();
                        if (!press(QPoint(int((r.left + 60) / k), int((r.bottom - 40) / k)), t)) menu->close();
                    });
                    CHECK(pressOn(sort) && kept);
                    CHECK(waitUntil([] { return !QApplication::activePopupWidget(); }, 1500) && there());
                    const QString order = sort->current();
                    QTimer::singleShot(260, cw, [&] {
                        QWidget* menu = QApplication::activePopupWidget();
                        CHECK(menu);
                        if (menu) CHECK(press(menu->mapToGlobal(QPoint(menu->width() / 2, menu->height() - 20)), reinterpret_cast<HWND>(menu->winId())) && kept);
                    });
                    CHECK(pressOn(sort) && kept);
                    CHECK(waitUntil([&] { return !QApplication::activePopupWidget() && sort->current() != order; }, 1500) && there());
                    while (QWidget* menu = QApplication::activePopupWidget()) menu->close();
                }
                if (search) {
                    CHECK(pressOn(search) && cw->keeper()->typing());
                    CHECK(waitUntil([&] { return GetForegroundWindow() == own; }, 1000) && search->hasFocus() && !style(WS_EX_NOACTIVATE));
                    for (const QChar c : QStringLiteral("moon")) typeKey(search, c.toUpper().unicode(), c);
                    CHECK(search->text() == "moon");
                    typeKey(search, Qt::Key_Return);
                    CHECK(waitUntil([&] { return there(); }, 1500) && !cw->keeper()->typing() && style(WS_EX_NOACTIVATE));
                    search->clear();
                }
                cw->showPage("player");
                wait(120);
                auto* number = shift->spin()->findChild<QLineEdit*>();
                CHECK(number && pressOn(shift->spin()) && cw->keeper()->typing());
                CHECK(waitUntil([&] { return GetForegroundWindow() == own; }, 1000));
                if (number) {
                    number->selectAll();
                    typeKey(number, Qt::Key_3, "3");
                }
                CHECK(waitUntil([&] { return there(); }, FocusKeeper::kIdleMs + 1500) && !cw->keeper()->typing() && prefs.transpose() == 3);
                prefs.setTranspose(transpose);
            } else std::printf("  SKIPPED the real clicks: another window was in the way\n");
            ap.stop();

            prefs.setTarget("powershell.exe", "shhh focus target");
            prefs.setTargetMode(Preferences::TargetMode::Window);
            prefs.setAutoResume(true);
            prefs.setPedalKey(VK_F9);
            prefs.setSustainMode(Preferences::SustainMode::Always);
            prefs.setSimulateSustain(true);
            sender.simulate = false;
            if (comeForward()) {
                const auto count = [&](const QString& what) { return heard().count(what); };
                const auto notesHeard = [&] { return count(QStringLiteral("down %1 ").arg(int('T'))); };
                const auto before = notesHeard();
                clickButton(play);
                CHECK(there() && ap.active());
                CHECK(waitUntil([&] { return count("down 120 ") >= 1; }, 3000));
                CHECK(waitUntil([&] { return notesHeard() > before + 1; }, 4000));
                CHECK(count("up 120 ") == 0);
                if (comeForward()) {
                    CHECK(waitUntil([&] { return !sender.pedalHeld.load(); }, 1500));
                    CHECK(FocusKeeper::stepAside() && waitUntil([&] { return there(); }, 1000));
                    CHECK(waitUntil([&] { return count("up 120 ") >= 1; }, 2000));
                    CHECK(waitUntil([&] { return ap.active() && sender.pedalHeld.load(); }, 4000));
                }
                ap.stop();
                CHECK(waitUntil([&] { const QString all = heard(); return all.lastIndexOf("up 120 ") > all.lastIndexOf("down 120 "); }, 2000));
                CHECK(!(GetAsyncKeyState(VK_F9) & 0x8000));
            }
            sender.simulate = simulated;
        } else std::printf("  SKIPPED: the compact window couldn't take the focus\n");
    } else std::printf("  SKIPPED: no other window to test with\n");
    ap.stop();
    sender.simulate = simulated;
    other.kill();
    other.waitForFinished(3000);
    QFile::remove(log);
    window.setCompact(false, false);
    ap.setMode(mode);
    ap.allowSelfTarget = self;
    prefs.setAutoScheduling(countdown);
    prefs.setAutoResume(resumes);
    prefs.setNoDoubles(noDoubles);
    prefs.setTranspose(transpose);
    prefs.setSpeedPercent(speedWas);
    prefs.setSimulateSustain(sustained);
    prefs.setSustainMode(sustainMode);
    prefs.setPedalKey(pedal);
    prefs.setTarget(exe, title);
    prefs.setTargetMode(where);
    SheetStore::instance().remove(id);
}

static void testRecorderLook() {
    section("Recorder floater: the theme's accent, no red, and each state told apart without color");
    auto& rec = Recorder::instance();
    auto& store = RecordingStore::instance();
    const bool floaterFirst = Recordings::showFloaterOnStart();
    Recordings::setShowFloaterOnStart(false);
    FloaterWindow* f = FloaterManager::instance().open("recorder");
    CHECK(f);
    if (!f) return;
    f->present();
    wait(80);
    auto* button = f->findChild<QWidget*>("recorderRecord");
    auto* display = f->findChild<QWidget*>("recorderDisplay");
    auto* pause = f->findChild<Button*>("recorderPause");
    auto* save = f->findChild<Button*>("recorderSaveSheet");
    auto* list = f->findChild<Button*>("recorderRecordings");
    CHECK(button && display && pause && save && list);
    if (!button || !display || !pause || !save || !list) return;
    const QString theme = Theme::p().id;
    auto red = [](QWidget* w) {
        const QImage img = w->grab().toImage().convertToFormat(QImage::Format_ARGB32);
        int n = 0;
        for (int y = 0; y < img.height(); ++y) {
            int run = 0;
            for (int x = 0; x < img.width(); ++x) {
                const QColor c = img.pixelColor(x, y);
                run = c.alpha() > 60 && c.red() > 120 && c.red() - c.green() > 60 && c.red() - c.blue() > 60 ? run + 1 : 0;
                n += run >= 2;
            }
        }
        return n;
    };
    auto look = [&](const QString& state, const QString& words) {
        CHECK(display->accessibleName() == words);
        for (const char* id : {"white", "onyx", "midnight"}) {
            Theme::instance().setTheme(QString::fromLatin1(id));
            wait(40);
            CHECK_EQ(red(f), 0);
            if (state == "recording") {
                const QImage disc = button->grab().toImage();
                const double k = disc.devicePixelRatio();
                CHECK(disc.pixelColor(int((button->width() / 2.0 - 17) * k), int(button->height() / 2.0 * k)).name() == Theme::p().accent.name());
            }
            shootWidget(f, QStringLiteral("recorder_%1_%2").arg(state, QLatin1String(id)));
        }
        bool inside = true;
        for (QWidget* w : std::initializer_list<QWidget*>{button, display, pause, save, list})
            if (w->isVisible()) inside &= f->rect().contains(QRect(w->mapTo(f, QPoint(0, 0)), w->size()));
        CHECK(inside);
        return button->grab().toImage();
    };
    const QImage ready = look("ready", "Ready");
    CHECK(pause->isVisible() && !pause->isEnabled() && !save->isVisible());
    QString err;
    CHECK(rec.start(&err));
    wait(120);
    const QImage recording = look("recording", "Recording");
    CHECK(pause->isEnabled() && pause->text() == "Pause");
    rec.pause();
    wait(60);
    const QImage paused = look("paused", "Paused");
    CHECK(pause->text() == "Resume");
    CHECK(ready != recording && recording != paused && paused != ready);
    rec.stop();
    Recording kept;
    kept.id = QStringLiteral("look-rec");
    kept.name = QStringLiteral("Evening take");
    kept.created = QDateTime::currentDateTime();
    kept.duration = 72400;
    for (int i = 0; i < 4; ++i) {
        RecordedNote n;
        n.start = i * 250;
        n.length = 200;
        n.key = QChar("tyui"[i]);
        n.pitch = 60 + i * 2;
        kept.notes << n;
    }
    CHECK(store.save(kept, &err));
    wait(60);
    look("stopped", "Stopped");
    CHECK(save->isVisible() && !pause->isVisible() && list->isVisible());
    store.remove(kept.id);
    wait(40);
    CHECK(!save->isVisible() && pause->isVisible() && display->accessibleName() == "Ready");
    Theme::instance().setTheme(theme);
    f->close();
    Recordings::setShowFloaterOnStart(floaterFirst);
    wait(30);
}

static void testMenuWidth() {
    section("Menus: long items are shortened to a fixed width, with the whole text in a tooltip");
    Menu m;
    const QString longName = QStringLiteral("A very long sheet name that goes on and on, Chopin Waltz in A Minor arranged for two hands and a pedal");
    QAction* a = m.add(longName, "sheets");
    QAction* b = m.add("Short");
    auto* sub = new Menu(&m);
    sub->setTitle(longName);
    QAction* subAction = m.addMenu(sub);
    m.ensurePolished();
    CHECK(a->text().endsWith(QStringLiteral("…")) && a->text().size() < longName.size() && a->toolTip() == longName);
    CHECK(b->text() == "Short" && subAction->text().endsWith(QStringLiteral("…")));
    CHECK(m.sizeHint().width() <= Menu::kMaxWidth + 8);
    a->setEnabled(false);
    CHECK(a->text().endsWith(QStringLiteral("…")) && a->toolTip() == longName);
}

static void testViewerOpensFull() {
    section("A Visual Viewer floater opens at the size of its layout, so the Expanded one isn't tiny");
    FloatingSettings f = FloatingSettings::load();
    const FloatingSettings was = f;
    f.layout = FloatingSettings::Expanded;
    f.save();
    FloaterWindow* w = VisualViewers::openNew();
    CHECK(w);
    if (w) {
        wait(60);
        const QSize want = VisualViewerPane::sizeFor(FloatingSettings::Expanded);
        CHECK(w->size() == want || (w->width() >= want.width() - 1 && w->height() >= want.height() - 1));
        CHECK(VisualViewers::pane(w) && VisualViewers::pane(w)->layoutMode() == FloatingSettings::Expanded);
        w->close();
        wait(30);
    }
    f.layout = FloatingSettings::Mini;
    f.save();
    w = VisualViewers::openNew();
    CHECK(w && w->size() == VisualViewerPane::sizeFor(FloatingSettings::Mini));
    if (w) w->close();
    was.save();
    wait(30);
}

static void testThemeGlassExport(MainWindow& window, const QString& tmp) {
    section("Theme export: the theme's glass and its picture go with it, and come back on import");
    auto* themes = window.findChild<ThemesPage*>();
    CHECK(themes);
    if (!themes) return;
    GlassSettings glass;
    glass.enabled = true;
    glass.overall = 82;
    glass.blur = 70;
    glass.fit = GlassSettings::Fit::Fit;
    glass.focusX = 30;
    glass.picture = Glass::importPicture(testPicture(tmp, "export-back.png"));
    CHECK(!glass.picture.isEmpty());
    const GlassSettings onyxWas = GlassSettings::forTheme("onyx");
    glass.saveFor("onyx");
    const QString path = QDir(tmp).filePath("onyx-glass.shhhtheme");
    CHECK(themes->exportTheme("onyx", path));
    QFile f(path);
    CHECK(f.open(QIODevice::ReadOnly));
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    f.close();
    const QJsonObject g = o.value("glass").toObject();
    CHECK(g.value("enabled").toBool() && g.value("overall").toInt() == 82 && g.value("fit").toString() == "fit");
    CHECK(!g.value("picture").toObject().value("data").toString().isEmpty());
    QFile::remove(QDir(QDir(Paths::dataDir()).filePath("backgrounds")).filePath(glass.picture));
    const QStringList ids = themes->importThemeFiles({path});
    CHECK(ids.size() == 1);
    if (ids.size() == 1) {
        const GlassSettings back = GlassSettings::forTheme(ids.first());
        CHECK(back == glass);
        CHECK(!Glass::readPicture(QDir(QDir(Paths::dataDir()).filePath("backgrounds")).filePath(back.picture)).isNull());
        Theme::instance().removeCustom(ids.first());
    }
    onyxWas.saveFor("onyx");
    GlassSettings plain;
    plain.saveFor("white");
    const QString bare = QDir(tmp).filePath("white.shhhtheme");
    CHECK(themes->exportTheme("white", bare));
    QFile w(bare);
    CHECK(w.open(QIODevice::ReadOnly) && !QJsonDocument::fromJson(w.readAll()).object().contains("glass"));
}

static void testSustainPanel(MainWindow& window) {
    section("Session › Sound › Sustain: mode, pedal key and Inverted fit the Session box, and say what they do");
    auto& prefs = Preferences::instance();
    window.go("autoplayer", false);
    auto* tabs = window.findChild<TabBar*>("sessionTabs");
    CHECK(tabs);
    if (!tabs) return;
    tabs->setIndex(1);
    prefs.setSimulateSustain(true);
    for (const int width : {1200, 640}) {
        window.resize(width, 780);
        wait(250);
        auto* group = window.findChild<QWidget*>("sessionSustainGroup");
        auto* scroll = group ? group->parentWidget() : nullptr;
        while (scroll && !scroll->inherits("QScrollArea")) scroll = scroll->parentWidget();
        if (auto* area = qobject_cast<QScrollArea*>(scroll)) area->ensureWidgetVisible(group);
        wait(60);
        bool inside = true;
        for (const char* name : {"simulateSustain", "sustainMode", "pedalKey", "sustainInverted", "sustainCutoff"}) {
            QWidget* w = group ? group->findChild<QWidget*>(name) : nullptr;
            inside &= w && w->isVisible() && QRect(QPoint(0, 0), group->size()).contains(QRect(w->mapTo(group, QPoint(0, 0)), w->size()));
        }
        CHECK(inside);
        auto* modeList = group ? group->findChild<QWidget*>("sustainMode") : nullptr;
        auto* onSwitch = group ? group->findChild<QWidget*>("simulateSustain") : nullptr;
        CHECK(modeList && onSwitch && modeList->parentWidget() == onSwitch->parentWidget() && modeList->geometry().right() < onSwitch->geometry().left()
              && std::abs(modeList->geometry().center().y() - onSwitch->geometry().center().y()) <= 1);
        for (int i = 0; i < tabs->count(); ++i) {
            tabs->setIndex(i);
            wait(180);
            auto* box = window.findChild<QWidget*>("sessionBox");
            checkFits(box, QStringLiteral("session tab %1 at %2").arg(i).arg(width));
            for (BriefRow* row : box->findChildren<BriefRow*>())
                if (row->isVisible()) CHECK(!row->titleLabel()->text().isEmpty() && row->findChildren<QLabel*>().size() >= 2);
        }
        tabs->setIndex(1);
        wait(180);
        shootWidget(window.findChild<QWidget*>("sessionBox"), QStringLiteral("session_sustain_%1").arg(width));
    }
    auto* note = window.findChild<QLabel*>("sustainNote");
    CHECK(note && !note->isVisible());
    CHECK(tabs->toolTip().isEmpty());
    QSet<QString> tips;
    for (int i = 0; i < tabs->count(); ++i) tips.insert(tabs->tip(i));
    CHECK(tips.size() == tabs->count() && !tips.contains(QString()));
    const quint32 pedal = prefs.pedalKey();
    prefs.setPedalKey(0);
    wait(30);
    CHECK(note && note->isVisible() && note->text().startsWith("No pedal key"));
    prefs.setPedalKey(pedal);
    wait(30);
    CHECK(note && !note->isVisible());
    auto* mode = window.findChild<Dropdown*>("sustainMode");
    CHECK(mode && mode->options() == Preferences::sustainModeNames());
    if (mode) {
        mode->setCurrent("Always", true);
        wait(30);
        CHECK(prefs.sustainMode() == Preferences::SustainMode::Always && !window.findChild<QWidget*>("sustainInverted")->isVisible());
        CHECK(!note->isVisible());
        mode->setCurrent("Pedal", true);
        wait(30);
        CHECK(window.findChild<QWidget*>("sustainInverted")->isVisible());
    }
    prefs.setSimulateSustain(false);
    wait(30);
    CHECK(note && !note->isVisible());
    for (const char* name : {"pedalKey", "sustainInverted", "sustainCutoff"}) CHECK(!window.findChild<QWidget*>(name)->isVisible());
    CHECK(mode && mode->isVisible());
    tabs->setIndex(0);
    window.resize(1200, 780);
    wait(100);
}

static void testV070(const QString& tmp, bool compactOnly = false) {
    if (!compactOnly) {
        testCurvePresets();
        testViewerMigration();
        testSustainModes();
        testSustainToggle();
        testOriginalPlays();
        testMenuWidth();
        testViewerOpensFull();
    }
    auto& sender = KeySender::instance();
    const bool simulated = sender.simulate;
    sender.simulate = true;
    {
        StrayWindowWatch stray;
        qApp->installEventFilter(&stray);
        MainWindow window;
        window.tray()->hide();
        window.askRecover = [](const RecoveryDraft&) { return 1; };
        window.resize(1200, 780);
        window.show();
        wait(200);
        CHECK_EQ(stray.seen.join(", "), QString());
        testCompactWindow(window, tmp);
        testCompactTabs(window, tmp);
        CHECK_EQ(stray.seen.join(", "), QString());
        qApp->removeEventFilter(&stray);
        testCompactFocus(window);
        if (compactOnly) return;
        testRecorderLook();
        testThemeGlassExport(window, tmp);
        testSustainPanel(window);
        testToolbarLine(window);
        testSessionIcons(window);
    }
    testFloaterOpening();
    sender.sent.clear();
    sender.simulate = simulated;
}
