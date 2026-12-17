#include "FloatingViewer.h"
#include "ActivityTimeline.h"
#include "Floaters.h"
#include "RollView.h"
#include "ViewerStyle.h"
#include "core/Autoplayer.h"
#include "core/Preferences.h"
#include "core/Bus.h"
#include "core/Paths.h"
#include "ui/Icons.h"
#include "ui/SheetEditor.h"
#include "ui/Theme.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/library/LibraryWidgets.h"
#include "ui/Glass.h"

#include <QCloseEvent>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QSizeGrip>
#include <QToolTip>
#include <algorithm>

// ------------------------------------------------------------ settings
namespace {
// Where a viewer's own settings live: the first one's where they always were.
QString viewerKey(const QString& viewer, const char* name) {
    return viewer == QLatin1String("main") ? QStringLiteral("floating/%1").arg(QLatin1String(name))
                                           : QStringLiteral("floating/viewers/%1/%2").arg(viewer, QLatin1String(name));
}
} // namespace

FloatingSettings FloatingSettings::load(const QString& viewer) {
    QSettings& s = Paths::settings();
    FloatingSettings f;
    // A new viewer starts with the first one's layout.
    f.layout = Layout(std::clamp(s.value(viewerKey(viewer, "layout"), s.value("floating/layout", int(Mini))).toInt(), 0, 2));
    f.opacity = std::clamp(s.value("floating/opacity", 1.0).toDouble(), 0.3, 1.0);
    f.showPrevious = s.value("floating/showPrevious", true).toBool();
    f.showUpcoming = s.value("floating/showUpcoming", true).toBool();
    f.showControls = s.value("floating/showControls", true).toBool();
    f.showTimeline = s.value("floating/showTimeline", true).toBool();
    f.onTop = s.value("floating/onTop", true).toBool();
    f.locked = s.value("floating/locked", false).toBool();
    f.clickThrough = s.value("floating/clickThrough", false).toBool();
    f.hideFromCapture = s.value("floating/hideFromCapture", false).toBool();
    f.density = std::clamp(s.value("floating/density", 1).toInt(), 0, 2);
    f.corner = s.value("floating/corner", "top-right").toString();
    f.geometry = s.value(viewerKey(viewer, "geometry")).toRect();
    f.keyboard = s.value(viewerKey(viewer, "keyboard"), false).toBool();
    return f;
}

void FloatingSettings::save(const QString& viewer) const {
    QSettings& s = Paths::settings();
    s.setValue(viewerKey(viewer, "layout"), int(layout));
    s.setValue("floating/opacity", opacity);
    s.setValue("floating/showPrevious", showPrevious);
    s.setValue("floating/showUpcoming", showUpcoming);
    s.setValue("floating/showControls", showControls);
    s.setValue("floating/showTimeline", showTimeline);
    s.setValue("floating/onTop", onTop);
    s.setValue("floating/locked", locked);
    s.setValue("floating/clickThrough", clickThrough);
    s.setValue("floating/hideFromCapture", hideFromCapture);
    s.setValue("floating/density", density);
    s.setValue("floating/corner", corner);
    if (geometry.isValid()) s.setValue(viewerKey(viewer, "geometry"), geometry);
    else s.remove(viewerKey(viewer, "geometry"));
    s.setValue(viewerKey(viewer, "keyboard"), keyboard);
}

QStringList FloatingSettings::layoutNames() { return {"Playback bar", "Mini sheet", "Expanded"}; }

namespace {
constexpr int kGrip = 28;
constexpr int kMargin = 6;

// Chips for the notes around the current one: previous ones dim, the next one bright.
class CompactStrip : public QWidget {
public:
    CompactStrip(const FloatingSettings* s, bool big) : m_settings(s), m_big(big) {
        setMouseTracking(true);
        setMinimumHeight(big ? 40 : 30);
        auto& ap = Autoplayer::instance();
        connect(&ap, &Autoplayer::progressChanged, this, qOverload<>(&QWidget::update));
        connect(&ap, &Autoplayer::sheetChanged, this, qOverload<>(&QWidget::update));
        connect(&ap, &Autoplayer::stateChanged, this, qOverload<>(&QWidget::update));
        connect(&ap, &Autoplayer::statusChanged, this, qOverload<>(&QWidget::update));
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        const auto& ap = Autoplayer::instance();
        const auto& ev = ap.sheet().events;
        m_hits.clear();
        if (ev.isEmpty()) {
            p.setPen(t.text3);
            p.setFont(uiFont(12));
            p.drawText(rect(), Qt::AlignCenter, ap.sheetName().isEmpty() ? "No sheet loaded" : "No notes");
            return;
        }
        const int pos = ap.state() == Autoplayer::State::Finished ? int(ev.size()) : ap.position();
        const int density = m_settings->density;
        const int fontPx = (m_big ? 15 : 13) - density;
        p.setFont(sheetFont(fontPx));
        const QFontMetrics fm(p.font());
        const double cw = fm.horizontalAdvance(QLatin1Char('M'));
        const double h = std::min(double(height()) - 4, m_big ? 32.0 : 24.0);
        const double y = (height() - h) / 2;
        const double gap = 6 - density * 1.5, pad = 14 - density * 3;
        auto chipW = [&](int i) { return std::min<qsizetype>(ev[i].display().size(), 12) * cw + pad; };
        // The current note sits a little left of center: previous notes before it, upcoming after.
        double x = 4;
        int from = pos;
        if (m_settings->showPrevious) {
            double room = width() * 0.3;
            while (from > 0 && room > chipW(from - 1) + gap) { room -= chipW(from - 1) + gap; --from; }
        }
        for (int i = from; i < ev.size(); ++i) {
            if (i > pos && !m_settings->showUpcoming) break;
            const double w = chipW(i);
            if (x + w > width() - 2) break;
            const bool played = i < pos, current = i == pos;
            const QRectF chip(x + 0.5, y + 0.5, w - 1, h - 1);
            m_hits.push_back({chip, i});
            // Natural: how each note went, as Visual Feedback says.
            QColor mark;
            if (ap.natural()) {
                const NaturalMode& nm = Preferences::instance().naturalMode();
                switch (ap.noteStatus(i)) {
                case Autoplayer::NoteStatus::Wrong: if (nm.showWrong) mark = t.danger; break;
                case Autoplayer::NoteStatus::Correct: if (nm.showDone) mark = t.success; break;
                case Autoplayer::NoteStatus::Assisted: if (nm.showAssist) mark = t.info; break;
                case Autoplayer::NoteStatus::Skipped: if (nm.showDone) mark = t.text3; break;
                case Autoplayer::NoteStatus::Pending: break;
                }
            }
            if (mark.isValid()) roundRect(p, chip, 7, withAlpha(mark, current ? 0.18 : 0.10), current ? mark : withAlpha(mark, 0.7));
            else if (current) roundRect(p, chip, 7, withAlpha(t.accent, 0.16), t.accent);
            else roundRect(p, chip, 7, played ? QColor() : t.raised, played ? t.border : t.borderStrong);
            QString text = ev[i].display();
            if (text.size() > 12) text = text.left(11) + QStringLiteral("…");
            const Notation::Sheet parsed = Notation::parse(ev[i].display());
            double cx = chip.left() + pad / 2;
            for (int c = 0; c < text.size(); ++c) {
                QColor col = syntaxColor(parsed.syntax.value(c, Notation::Syntax::Note));
                if (played) col = withAlpha(col, 0.4);
                p.setPen(col);
                p.drawText(QRectF(cx, chip.top(), cw, chip.height()), Qt::AlignVCenter | Qt::AlignLeft, QString(text[c]));
                cx += cw;
            }
            x += w + gap;
        }
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        int hit = -1;
        for (const auto& [r, i] : m_hits) if (r.contains(e->position())) hit = i;
        setCursor(hit >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
        if (hit >= 0) QToolTip::showText(e->globalPosition().toPoint(), QStringLiteral("Note %1 — click to play from here").arg(hit + 1), this);
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        for (const auto& [r, i] : m_hits) if (r.contains(e->position())) { Autoplayer::instance().seek(i); return; }
    }
private:
    const FloatingSettings* m_settings;
    bool m_big;
    QVector<QPair<QRectF, int>> m_hits;
};

class ThinProgress : public QWidget {
public:
    ThinProgress() {
        setFixedHeight(4);
        connect(&Autoplayer::instance(), &Autoplayer::progressChanged, this, qOverload<>(&QWidget::update));
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        const auto& ap = Autoplayer::instance();
        roundRect(p, rect(), 2, t.raised);
        const double v = ap.total() ? double(ap.state() == Autoplayer::State::Finished ? ap.total() : ap.position()) / ap.total() : 0;
        if (v > 0) roundRect(p, QRectF(0, 0, width() * v, height()), 2, t.accent);
    }
};
} // namespace

// ------------------------------------------------------------- the window
FloatingViewer::FloatingViewer(const QString& instanceId, int number, QWidget* parent)
    : QWidget(parent, Qt::Tool | Qt::FramelessWindowHint), m_id(instanceId), m_number(std::max(1, number)) {
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setWindowTitle(QStringLiteral("shhh — %1").arg(title()));
    setObjectName("floatingViewer");
    setProperty("shhhFloater", true);   // dialogs it opens are placed for it (FloaterPopups)
    FloaterPopups::install();
    setMinimumSize(220, 60);
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(kMargin + 4, kMargin, kMargin + 4, kMargin + 4);
    v->setSpacing(4);

    // Title strip: the drag handle, with the window's few controls.
    m_grip = new QWidget;
    m_grip->setFixedHeight(kGrip);
    m_grip->setCursor(Qt::SizeAllCursor);
    auto* gh = new QHBoxLayout(m_grip);
    gh->setContentsMargins(2, 0, 0, 0);
    gh->setSpacing(4);
    gh->addWidget(new LogoMark(16));
    m_title = makeLabel("", 12, QFont::DemiBold);
    m_title->setMinimumWidth(40);
    gh->addWidget(m_title, 1);
    auto add = [&](const QString& icon, const QString& tip, std::function<void()> fn) {
        auto* b = new IconButton(icon, tip, 22, 13);
        b->setFocusPolicy(Qt::NoFocus);
        connect(b, &QAbstractButton::clicked, this, std::move(fn));
        gh->addWidget(b);
        return b;
    };
    add("grid", "Layout: playback bar, mini sheet or expanded", [this] {
        setLayoutMode(FloatingSettings::Layout((int(m_settings.layout) + 1) % 3));
    });
    add("more", "Viewer options", [this] { showMenu(QCursor::pos()); });
    add("arrow-up-right", "Open the full Visual Viewer", [this] { emit expandRequested(); });
    add("x", "Close the floating viewer", [this] { close(); });
    v->addWidget(m_grip);

    auto* bodyHost = new QWidget;
    m_body = new QVBoxLayout(bodyHost);
    m_body->setContentsMargins(0, 0, 0, 0);
    m_body->setSpacing(6);
    v->addWidget(bodyHost, 1);
    m_sizeGrip = new QSizeGrip(this);
    m_sizeGrip->resize(14, 14);

    m_saveGeometry.setSingleShot(true);
    m_saveGeometry.setInterval(400);
    connect(&m_saveGeometry, &QTimer::timeout, this, [this] {
        m_settings.geometry = geometry();
        m_settings.save(m_id);
    });
    auto& ap = Autoplayer::instance();
    connect(&ap, &Autoplayer::stateChanged, this, &FloatingViewer::refresh);
    connect(&ap, &Autoplayer::progressChanged, this, &FloatingViewer::refresh);
    connect(&ap, &Autoplayer::sheetChanged, this, &FloatingViewer::refresh);
    connect(&ap, &Autoplayer::modeChanged, this, &FloatingViewer::rebuildBody);
    connect(&ap, &Autoplayer::countdownChanged, this, &FloatingViewer::refresh);
    connect(&ap, &Autoplayer::armedChanged, this, &FloatingViewer::refresh);
    connect(&ap, &Autoplayer::scheduleChanged, this, &FloatingViewer::refresh);
    connect(&ap, &Autoplayer::planChanged, this, &FloatingViewer::refresh);
    connect(&Theme::instance(), &Theme::changed, this, [this] { update(); });
    applySettings();
}

void FloatingViewer::applySettings() {
    m_settings = FloatingSettings::load(m_id);
    const bool visible = isVisible();
    Qt::WindowFlags f = Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus;
    if (m_settings.onTop) f |= Qt::WindowStaysOnTopHint;
    if (m_settings.clickThrough) f |= Qt::WindowTransparentForInput;
    if (windowFlags() != f) {
        setWindowFlags(f);
        if (visible) showViewer();
    }
    setWindowOpacity(m_settings.opacity);
    applyCapture();
    m_grip->setCursor(m_settings.locked ? Qt::ArrowCursor : Qt::SizeAllCursor);
    m_sizeGrip->setVisible(!m_settings.locked);
    rebuildBody();
}

QString FloatingViewer::title() const {
    return m_number > 1 ? QStringLiteral("Visual Viewer %1").arg(m_number) : QStringLiteral("Visual Viewer");
}

void FloatingViewer::setKeyboard(bool on) {
    if (on == m_settings.keyboard) return;
    m_settings.keyboard = on;
    m_settings.save(m_id);
    rebuildBody();
}

void FloatingViewer::setLayoutMode(FloatingSettings::Layout l) {
    m_settings.layout = l;
    m_settings.save(m_id);
    rebuildBody();
    // Each layout has its own natural height; keep the width the user chose.
    const int h = l == FloatingSettings::Bar ? 96 : l == FloatingSettings::Mini ? 150 : 300;
    resize(width(), std::max(minimumHeight(), h));
}

void FloatingViewer::rebuildBody() {
    Library::clearLayout(m_body);
    m_strip = nullptr;
    m_controls = nullptr;
    const auto layout = m_settings.layout;
    m_status = makeLabel("", 11, QFont::Medium, "3");
    m_status->setObjectName("floatingStatus");
    if (layout == FloatingSettings::Expanded) {
        auto* roll = new RollView(true);
        roll->setClickJumps(true);
        roll->setShowDelays(false);
        roll->fit();
        m_strip = roll;
        m_body->addWidget(roll, 1);
    } else {
        m_strip = new CompactStrip(&m_settings, layout == FloatingSettings::Mini);
        m_body->addWidget(m_strip, layout == FloatingSettings::Mini ? 1 : 0);
    }
    // The piano along the side of the notes (the Expanded layout's note view).
    if (auto* roll = qobject_cast<RollView*>(m_strip)) roll->setKeyboard(m_settings.keyboard);
    if (layout != FloatingSettings::Bar) {
        if (m_settings.showTimeline) {
            auto* mini = new ActivityTimeline(true);
            mini->setObjectName("miniTimeline");
            mini->setFocusPolicy(Qt::NoFocus);
            m_body->addWidget(mini);
        } else {
            m_body->addWidget(new ThinProgress);
        }
    }

    auto* row = new QHBoxLayout;
    row->setSpacing(2);
    row->addWidget(m_status, 1);
    if (m_settings.showControls) {
        auto& ap = Autoplayer::instance();
        auto add = [&](const QString& icon, const QString& tip, std::function<void()> fn) {
            auto* b = new IconButton(icon, tip, 24, 14);
            b->setFocusPolicy(Qt::NoFocus);
            connect(b, &QAbstractButton::clicked, this, std::move(fn));
            row->addWidget(b);
            return b;
        };
        auto* mode = new Button(ap.automatic() ? "Auto" : ap.natural() ? "Natural" : "Manual",
                                ap.automatic() ? "play" : ap.natural() ? "piano" : "keyboard", Button::Ghost, true);
        mode->setFocusPolicy(Qt::NoFocus);
        mode->setToolTip("Switch playback mode: Automatic, Manual, Natural");
        connect(mode, &QAbstractButton::clicked, this, [] {
            auto& a = Autoplayer::instance();
            a.setMode(Preferences::modeAt((Preferences::modeIndex(a.mode()) + 1) % 3));
        });
        row->addWidget(mode);
        add("skip-back", "Previous note", [] { Autoplayer::instance().stepBack(); });
        auto* play = add(ap.active() ? "pause" : "play", ap.active() ? "Pause" : ap.paused() ? "Resume" : "Start", [] {
            auto& a = Autoplayer::instance();
            QString err;
            if (a.active()) a.pause();
            else if (!(a.paused() ? a.resume(&err) : a.start(&err))) notifyError(err);
        });
        play->setObjectName("floatingPlay");
        add("chevron-right", ap.natural() ? "Skip this note" : "Next note", [] {
            auto& a = Autoplayer::instance();
            QString err;
            // Natural, while listening: passes over the note (marked skipped), as the trigger key does.
            if (a.natural() && a.active()) { if (!a.skip(&err) && !err.isEmpty()) notifyError(err); return; }
            if (a.total()) a.seek(std::min(a.position() + 1, a.total() - 1));
        });
        add("refresh", "Back to the start", [] { Autoplayer::instance().restart(); });
        add("stop", "Stop", [] { Autoplayer::instance().stop(); });
        m_controls = play;
    }
    if (layout == FloatingSettings::Bar) {
        // One line: notes and controls side by side.
        auto* line = new QHBoxLayout;
        line->setSpacing(8);
        m_body->removeWidget(m_strip);
        line->addWidget(m_strip, 1);
        line->addLayout(row);
        m_body->addLayout(line);
    } else {
        m_body->addLayout(row);
    }
    refresh();
}

void FloatingViewer::refresh() {
    const auto& ap = Autoplayer::instance();
    m_title->setText(QFontMetrics(m_title->font()).elidedText(ap.sheetName().isEmpty() ? QStringLiteral("No sheet loaded") : ap.sheetName(),
                                                              Qt::ElideRight, std::max(40, m_title->width())));
    QString state = ap.scheduled() ? QStringLiteral("Starts in %1:%2").arg(ap.scheduledIn() / 60).arg(ap.scheduledIn() % 60, 2, 10, QLatin1Char('0'))
                  : ap.armed() ? QStringLiteral("Press %1 to begin").arg(Preferences::instance().keyNames(Preferences::Action::Pause))
                  : ap.countdown() > 0 ? QStringLiteral("Starting in %1").arg(ap.countdown())
                  : ap.active() ? (ap.automatic() ? QStringLiteral("Playing") : ap.natural() ? QStringLiteral("Following you") : QStringLiteral("Listening"))
                  : ap.paused() ? QStringLiteral("Paused") : ap.state() == Autoplayer::State::Finished ? QStringLiteral("Finished")
                                                                                                      : QStringLiteral("Stopped");
    if (ap.speedPercent() != 100) state += QStringLiteral(" · %1%").arg(ap.speedPercent());
    if (m_status)
        m_status->setText(ap.total() ? QStringLiteral("%1 · %2/%3").arg(state).arg(std::min(ap.position() + 1, ap.total())).arg(ap.total()) : state);
    // The play button's icon follows the state.
    if (m_shownState != int(ap.state()) && m_controls) {
        m_shownState = int(ap.state());
        QTimer::singleShot(0, this, &FloatingViewer::rebuildBody);
    }
    update();
}

void FloatingViewer::placeInitially() {
    QScreen* screen = QGuiApplication::primaryScreen();
    const QRect area = screen ? screen->availableGeometry() : QRect(0, 0, 1280, 720);
    if (m_settings.geometry.isValid() && area.intersects(m_settings.geometry)) {
        setGeometry(m_settings.geometry);
        return;
    }
    const QSize size(360, m_settings.layout == FloatingSettings::Bar ? 96 : m_settings.layout == FloatingSettings::Mini ? 150 : 300);
    const int m = 16 + (m_number - 1) * 30;   // another viewer: a step further in, so none hides another
    QPoint at(area.right() - size.width() - m, area.top() + m);   // top right
    if (m_settings.corner == "top-left") at = QPoint(area.left() + m, area.top() + m);
    else if (m_settings.corner == "bottom-right") at = QPoint(area.right() - size.width() - m, area.bottom() - size.height() - m);
    else if (m_settings.corner == "bottom-left") at = QPoint(area.left() + m, area.bottom() - size.height() - m);
    setGeometry(QRect(at, size));
}

void FloatingViewer::showViewer() {
    if (!isVisible()) placeInitially();
    show();
    if (m_id == QLatin1String("main")) Paths::settings().setValue("floating/open", true);
    emit Bus::instance().floatingViewerChanged(true);
}

QRect FloatingViewer::snapped(const QRect& r) const {
    QScreen* screen = QGuiApplication::screenAt(r.center());
    if (!screen) screen = QGuiApplication::primaryScreen();
    if (!screen) return r;
    const QRect area = screen->availableGeometry();
    QRect out = r;
    constexpr int snap = 18;
    if (std::abs(r.left() - area.left()) < snap) out.moveLeft(area.left());
    if (std::abs(r.right() - area.right()) < snap) out.moveRight(area.right());
    if (std::abs(r.top() - area.top()) < snap) out.moveTop(area.top());
    if (std::abs(r.bottom() - area.bottom()) < snap) out.moveBottom(area.bottom());
    return out;
}

void FloatingViewer::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    if (CaptureExclusion::isOpaque(this)) {
        // Hidden from capture: no transparent margin for a shadow (Windows 11 draws its own).
        Glass::instance().paint(p, this, rect(), 0, t.menu, QColor(), Glass::Layer::Floating);
        p.setPen(t.borderStrong);
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5));
        if (m_settings.locked) Icons::draw(p, "shield", t.text3, width() - 18, height() - 18, 11);
        return;
    }
    const QRectF body = QRectF(rect()).adjusted(kMargin, kMargin / 2.0, -kMargin, -kMargin);
    p.setPen(Qt::NoPen);
    for (int i = kMargin; i > 0; i -= 2) {
        p.setBrush(withAlpha(Qt::black, t.dark ? 0.05 : 0.02));
        p.drawRoundedRect(body.adjusted(-i / 2.0, 0, i / 2.0, i), 12 + i / 2.0, 12 + i / 2.0);
    }
    Glass::instance().paint(p, this, body.adjusted(0.5, 0.5, -0.5, -0.5), 12, t.menu, t.borderStrong, Glass::Layer::Floating);
    if (m_settings.locked) Icons::draw(p, "shield", t.text3, body.right() - 16, body.bottom() - 16, 11);
}

bool FloatingViewer::inGrip(const QPoint& p) const { return m_grip->geometry().contains(p); }

void FloatingViewer::mousePressEvent(QMouseEvent* e) {
    if (e->button() == Qt::LeftButton && inGrip(e->position().toPoint()) && !m_settings.locked) {
        m_dragging = true;
        m_dragOffset = e->globalPosition().toPoint() - frameGeometry().topLeft();
    }
}

void FloatingViewer::mouseMoveEvent(QMouseEvent* e) {
    if (m_dragging) move(e->globalPosition().toPoint() - m_dragOffset);
}

void FloatingViewer::mouseReleaseEvent(QMouseEvent*) {
    if (!m_dragging) return;
    m_dragging = false;
    setGeometry(snapped(geometry()));
}

void FloatingViewer::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    m_sizeGrip->move(width() - m_sizeGrip->width() - kMargin - 2, height() - m_sizeGrip->height() - kMargin - 2);
    m_sizeGrip->raise();
    if (isVisible()) m_saveGeometry.start();
    refresh();
}

void FloatingViewer::moveEvent(QMoveEvent* e) {
    QWidget::moveEvent(e);
    if (isVisible()) m_saveGeometry.start();
}

void FloatingViewer::contextMenuEvent(QContextMenuEvent* e) { showMenu(e->globalPos()); }

void FloatingViewer::showMenu(const QPoint& globalPos) {
    Menu m(this);
    for (int i = 0; i < 3; ++i)
        m.add(FloatingSettings::layoutNames()[i], int(m_settings.layout) == i ? "check" : QString(), {},
              [this, i] { setLayoutMode(FloatingSettings::Layout(i)); }, false, true);
    m.addSeparator();
    auto toggle = [&](const QString& text, bool FloatingSettings::* field, const QString& done) {
        m.add(text, m_settings.*field ? "check" : QString(), {}, [this, field, done] {
            m_settings.*field = !(m_settings.*field);
            m_settings.save(m_id);
            emit Bus::instance().floatingSettingsChanged();   // shared by every Visual Viewer floater
            if (!done.isEmpty()) notifyInfo(done, "window");
        }, false, true);
    };
    toggle("Show previous notes", &FloatingSettings::showPrevious, {});
    toggle("Show upcoming notes", &FloatingSettings::showUpcoming, {});
    toggle("Show controls", &FloatingSettings::showControls, {});
    toggle("Show the mini timeline", &FloatingSettings::showTimeline, {});
    toggle("Always on top", &FloatingSettings::onTop, {});
    toggle("Lock position", &FloatingSettings::locked, {});
    toggle("Let clicks pass through", &FloatingSettings::clickThrough,
           "Clicks now go to the window underneath. Turn this off from the tray menu or Settings.");
    if (CaptureExclusion::supported())
        toggle("Hide from screen capture", &FloatingSettings::hideFromCapture, {});
    auto* op = new Menu(&m);
    op->setTitle("Opacity");
    for (int pct : {100, 90, 75, 60, 45})
        op->add(QStringLiteral("%1%").arg(pct), qRound(m_settings.opacity * 100) == pct ? "check" : QString(), {}, [this, pct] {
            m_settings.opacity = pct / 100.0;
            m_settings.save(m_id);
            emit Bus::instance().floatingSettingsChanged();
        }, false, true);
    m.addMenu(op);
    m.addSeparator();
    QAction* keys = m.add("Piano beside the notes", m_settings.keyboard ? "check" : QString(), {}, [this] { setKeyboard(!m_settings.keyboard); }, false, true);
    keys->setEnabled(m_settings.layout == FloatingSettings::Expanded);
    if (m_settings.layout != FloatingSettings::Expanded) keys->setToolTip("In the Expanded layout, beside its notes. For notes falling onto a piano, open a Piano floater");
    m.add("Another Visual Viewer", "plus", {}, [this] { emit anotherRequested(); });
    m.addSeparator();
    m.add("Open the full Visual Viewer", "arrow-up-right", {}, [this] { emit expandRequested(); });
    m.add("Hide", "eye-off", {}, [this] { FloatingViewers::instance().hide(this); });
    m.add("Close", "x", {}, [this] { close(); });
    m.exec(globalPos);
}

// A new native window (flags changed, shown again) needs the capture setting applied again.
void FloatingViewer::showEvent(QShowEvent* e) {
    QWidget::showEvent(e);
    applyCapture();
}

void FloatingViewer::applyCapture() {
    if (!windowHandle()) return;
    QString why;
    const bool ok = CaptureExclusion::apply(this, m_settings.hideFromCapture, &why);
    // Said once for each new reason, not on every refresh.
    if (m_settings.hideFromCapture && !ok && !why.isEmpty() && why != m_captureWhy)
        notifyInfo(QStringLiteral("The floating viewer can't be hidden from capture: %1").arg(why), "shield");
    m_captureWhy = ok || !m_settings.hideFromCapture ? QString() : why;
}

void FloatingViewer::closeEvent(QCloseEvent* e) {
    m_settings.geometry = geometry();
    m_settings.save(m_id);
    if (m_id == QLatin1String("main")) Paths::settings().setValue("floating/open", false);
    emit closed();   // FloatingViewers forgets it and says whether any is left
    e->accept();
}

// ============================================================ FloatingViewers
FloatingViewers& FloatingViewers::instance() {
    static FloatingViewers v;
    return v;
}

QVector<FloatingViewer*> FloatingViewers::viewers() const {
    QVector<FloatingViewer*> out;
    for (const auto& v : m_viewers) if (v) out << v.data();
    return out;
}

FloatingViewer* FloatingViewers::first() const {
    const QVector<FloatingViewer*> all = viewers();
    for (FloatingViewer* v : all) if (v->instanceId() == QLatin1String("main")) return v;
    return all.isEmpty() ? nullptr : all.first();
}

FloatingViewer* FloatingViewers::make(const QString& id) {
    for (FloatingViewer* v : viewers()) if (v->instanceId() == id) return v;
    const int number = id == QLatin1String("main") ? 1 : std::max(2, id.mid(1).toInt());
    auto* v = new FloatingViewer(id, number);   // a window of its own: no parent, so hiding shhh's window leaves it up
    v->setAttribute(Qt::WA_DeleteOnClose);
    connect(v, &FloatingViewer::closed, this, [this, v] {
        m_viewers.removeIf([v](const QPointer<FloatingViewer>& p) { return !p || p == v; });
        m_hidden.remove(v->instanceId());
        if (m_shuttingDown) return;
        remember();
        emit changed();
        emit Bus::instance().floatingViewerChanged(!viewers().isEmpty());
    });
    connect(v, &FloatingViewer::expandRequested, this, [this] { if (onExpand) onExpand(); });
    connect(v, &FloatingViewer::anotherRequested, this, [this] { openNew(); });
    m_viewers << v;
    v->showViewer();
    remember();
    emit changed();
    emit Bus::instance().floatingViewerChanged(true);
    return v;
}

FloatingViewer* FloatingViewers::show() {
    if (FloatingViewer* v = first()) {
        if (!v->isVisible()) { m_hidden.remove(v->instanceId()); v->showViewer(); emit changed(); }
        v->raise();
        return v;
    }
    return make(QStringLiteral("main"));
}

FloatingViewer* FloatingViewers::openNew() {
    QSet<QString> open;
    for (FloatingViewer* v : viewers()) open.insert(v->instanceId());
    if (!open.contains(QStringLiteral("main"))) return make(QStringLiteral("main"));
    int n = 2;
    while (open.contains(QStringLiteral("v%1").arg(n))) ++n;
    return make(QStringLiteral("v%1").arg(n));
}

void FloatingViewers::close(FloatingViewer* v) { if (v) v->close(); }

void FloatingViewers::closeAll() {
    for (FloatingViewer* v : viewers()) v->close();
}

void FloatingViewers::shutdown() {
    remember();   // what's open now comes back next time
    m_shuttingDown = true;
    for (FloatingViewer* v : viewers()) { v->hide(); delete v; }
    m_viewers.clear();
    m_hidden.clear();
    m_shuttingDown = false;
}

void FloatingViewers::remember() const {
    QStringList others;
    for (FloatingViewer* v : viewers()) if (v->instanceId() != QLatin1String("main")) others << v->instanceId();
    Paths::settings().setValue("floating/viewers/open", others);
}

void FloatingViewers::restore() {
    // Read both first: opening one records what's open, which would overwrite the list.
    const bool main = Paths::settings().value("floating/open", false).toBool();
    const QStringList others = Paths::settings().value("floating/viewers/open").toStringList();
    if (main) make(QStringLiteral("main"));
    for (const QString& id : others)
        if (id.startsWith('v') && id.mid(1).toInt() >= 2) make(id);
}

void FloatingViewers::applySettings() {
    for (FloatingViewer* v : viewers()) v->applySettings();
}

void FloatingViewers::hide(FloatingViewer* v) {
    if (!v || !v->isVisible()) return;
    v->hide();
    m_hidden.insert(v->instanceId());
    emit changed();
}

void FloatingViewers::hideAll() {
    for (FloatingViewer* v : viewers()) if (v->isVisible()) { v->hide(); m_hidden.insert(v->instanceId()); }
    emit changed();
}

void FloatingViewers::showAll() {
    for (FloatingViewer* v : viewers()) if (m_hidden.contains(v->instanceId()) || !v->isVisible()) v->showViewer();
    m_hidden.clear();
    emit changed();
}

bool FloatingViewers::anyShown() const {
    for (FloatingViewer* v : viewers()) if (v->isVisible()) return true;
    return false;
}

int FloatingViewers::hiddenCount() const {
    int n = 0;
    for (FloatingViewer* v : viewers()) n += !v->isVisible();
    return n;
}
