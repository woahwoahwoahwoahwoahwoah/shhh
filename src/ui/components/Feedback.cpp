#include "Feedback.h"
#include "core/Bus.h"
#include "Containers.h"
#include "Controls.h"
#include "ui/Glass.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

#include <QApplication>
#include <QCursor>
#include <QEvent>
#include <QLabel>
#include <QGuiApplication>
#include <QScreen>
#include <QScrollArea>
#include <QWheelEvent>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPropertyAnimation>
#include <QSignalBlocker>
#include <QStyle>
#include <QTimer>
#include <QWidgetAction>
#include <algorithm>
#include <private/qmenu_p.h>

// --------------------------------------------------------------------- Menu
Menu::Menu(QWidget* parent) : QMenu(parent) {
    setWindowFlags(windowFlags() | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
    setAttribute(Qt::WA_TranslucentBackground);
    setMinimumWidth(200);
    // It scrolls (by scrollTo): without this QMenu would lay its rows out in columns.
    if (auto* d = QMenuPrivate::get(this); !d->scroll) d->scroll = new QMenuPrivate::QMenuScroller;
    updateCap();
}

namespace {
// The arrow at the top or bottom of a menu that scrolls: rows go by while the pointer rests on it,
// and a click goes most of a page. It lies over the rows, whatever they are (a choice with its
// description, a panel), so none shows through or takes the pointer there.
class ScrollBand : public QWidget {
public:
    ScrollBand(Menu* menu, bool up) : QWidget(menu), m_menu(menu), m_up(up) {
        setObjectName(up ? "menuScrollUp" : "menuScrollDown");
        setMouseTracking(true);
        m_timer.setInterval(55);
        QObject::connect(&m_timer, &QTimer::timeout, this, [this] { m_menu->scrollRows(m_up ? -1 : 1); });
        hide();
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        QColor base = Glass::instance().active() ? Glass::instance().tint(t.menu, Glass::Layer::Floating) : t.menu;
        base.setAlpha(255);
        p.fillRect(rect(), base);
        Icons::draw(p, m_up ? "chevron-up" : "chevron-down", underMouse() ? t.text : t.text2, width() / 2.0 - 7, (height() - 14) / 2.0, 14, 1.8);
        p.fillRect(QRectF(0, m_up ? height() - 1 : 0, width(), 1), t.border);
    }
    void enterEvent(QEnterEvent*) override { m_timer.start(); update(); }
    void leaveEvent(QEvent*) override { m_timer.stop(); update(); }
    void hideEvent(QHideEvent*) override { m_timer.stop(); }
    void mousePressEvent(QMouseEvent* e) override { m_menu->scrollRows(m_up ? -8 : 8); e->accept(); }
    void mouseReleaseEvent(QMouseEvent* e) override { e->accept(); }
    void mouseMoveEvent(QMouseEvent* e) override { e->accept(); }
private:
    Menu* m_menu;
    bool m_up;
    QTimer m_timer;
};

QRect availableFor(const QWidget* w) {
    const QScreen* s = w->screen();
    if (!s) s = QGuiApplication::primaryScreen();
    return s ? s->availableGeometry() : QRect(0, 0, 1280, 720);
}
} // namespace

// The tallest it gets: kMaxRows plain rows (with its frame), or the screen; the rest scrolls.
void Menu::updateCap() {
    const int row = std::max(fontMetrics().height(), 16) + 16;   // the item's padding and margin
    const int screen = std::max(120, availableFor(this).height() - 16);
    setMaximumHeight(m_hasPanel ? screen : std::min(kMaxRows * row + 2 * 6, screen));
}

QSize Menu::sizeHint() const {
    // (Scrolled, QMenu counts only the rows from there on.)
    const QSize s = QMenu::sizeHint();
    return {s.width(), std::min(s.height() - scrollOffset(), maximumHeight())};
}

QAction* Menu::edgeRow(bool last) const {
    QAction* found = nullptr;
    for (QAction* a : actions()) {
        if (!a->isVisible()) continue;
        found = a;
        if (!last) break;
    }
    return found;
}

// The space between the frame and the first row, as the style sets it (the rows know, unscrolled).
int Menu::margin() const {
    QAction* a = edgeRow(false);
    return a ? std::max(0, actionGeometry(a).top() - scrollOffset()) : 6;
}

int Menu::scrollOffset() const {
    const auto* d = QMenuPrivate::get(const_cast<Menu*>(this));
    return d->scroll ? d->scroll->scrollOffset : 0;
}

bool Menu::moreAbove() const { return scrollOffset() < 0; }

bool Menu::moreBelow() const {
    QAction* a = edgeRow(true);
    return a && actionGeometry(a).bottom() > height() - margin();
}

// The rows moved, the menu where it is. (QMenu has scrolling of its own, but it first makes the
// menu taller, up the screen; kept to fewer rows than the screen has room for, it would only move.)
void Menu::scrollTo(int offset) {
    auto* d = QMenuPrivate::get(this);
    QAction *first = edgeRow(false), *last = edgeRow(true);
    if (!d->scroll || !first) return;
    d->scroll->scrollFlags = QMenuPrivate::QMenuScroller::ScrollNone;   // its own scrolling stays out of it
    d->scroll->scrollTimer.stop();
    const int rows = actionGeometry(last).bottom() + 1 - actionGeometry(first).top();
    offset = std::clamp(offset, std::min(0, height() - 2 * margin() - rows), 0);
    const int delta = offset - d->scroll->scrollOffset;
    if (delta) {
        const QList<QAction*> all = actions();
        for (int i = 0; i < d->actionRects.size() && i < all.size(); ++i) {
            QRect& r = d->actionRects[i];
            r.moveTop(r.top() + delta);
            if (QWidget* w = d->widgetItems.value(all[i])) w->setGeometry(r);
        }
        d->scroll->scrollOffset = offset;
        update();
    }
    updateBands();
}

void Menu::scrollRows(int rows) {
    QAction* first = edgeRow(false);
    if (!first || rows == 0) return;
    scrollTo(scrollOffset() - rows * std::clamp(actionGeometry(first).height(), 16, 60));
}

void Menu::ensureVisible(QAction* a) {
    if (!a) return;
    const QRect r = actionGeometry(a);
    // Clear of the arrows, unless it's the first or last row (then there's no arrow there).
    const int band = m_up ? m_up->height() : 0, m = margin();
    const int top = m + (a == edgeRow(false) ? 0 : band), bottom = height() - m - (a == edgeRow(true) ? 0 : band);
    if (r.top() < top) scrollTo(scrollOffset() + top - r.top());
    else if (r.bottom() >= bottom) scrollTo(scrollOffset() - (r.bottom() + 1 - bottom));
    else updateBands();
}

// Three rows a notch; a touchpad's small steps add up.
void Menu::wheelEvent(QWheelEvent* e) {
    e->accept();
    if (!scrolls()) return;
    const int d = e->angleDelta().y();
    if ((d > 0) != (m_wheel > 0)) m_wheel = 0;
    m_wheel += d;
    const int rows = m_wheel / 40;
    m_wheel -= rows * 40;
    if (rows) scrollRows(-rows);
}

void Menu::keyPressEvent(QKeyEvent* e) {
    // A page at a time, and to either end: by rows that can be chosen.
    if (const int k = e->key(); scrolls() && (k == Qt::Key_PageUp || k == Qt::Key_PageDown || k == Qt::Key_Home || k == Qt::Key_End)) {
        QList<QAction*> rows;
        for (QAction* a : actions()) if (a->isVisible() && a->isEnabled() && !a->isSeparator()) rows << a;
        if (!rows.isEmpty()) {
            const int at = std::max(0, int(rows.indexOf(activeAction())));
            const int page = std::max(1, (height() - 2 * margin()) / std::max(16, actionGeometry(rows.first()).height()) - 2);
            const int to = k == Qt::Key_Home ? 0 : k == Qt::Key_End ? int(rows.size()) - 1
                         : std::clamp(at + (k == Qt::Key_PageDown ? page : -page), 0, int(rows.size()) - 1);
            const int was = scrollOffset();
            setActiveAction(rows[to]);   // (it centers the row on its own: back first, then just into view)
            scrollTo(was);
            ensureVisible(rows[to]);
        }
        e->accept();
        return;
    }
    const QPointer<Menu> self(this);   // (Enter or Esc can end it)
    QMenu::keyPressEvent(e);
    if (self) ensureVisible(activeAction());
}

void Menu::resizeEvent(QResizeEvent* e) {
    QMenu::resizeEvent(e);
    updateBands();
}

void Menu::updateBands() {
    const bool up = moreAbove(), down = moreBelow();
    if ((up || down) && !m_up) {
        m_up = new ScrollBand(this, true);
        m_down = new ScrollBand(this, false);
    }
    if (!m_up) return;
    const int band = std::max(20, style()->pixelMetric(QStyle::PM_MenuScrollerHeight, nullptr, this) + 2);
    m_up->setGeometry(6, 3, width() - 12, band);
    m_down->setGeometry(6, height() - 3 - band, width() - 12, band);
    for (auto [w, on] : {std::pair(m_up, up), std::pair(m_down, down)}) {
        if (w->isHidden() == !on) continue;
        w->setVisible(on);
        if (on) w->raise();
    }
}

bool Menu::event(QEvent* e) {
    const bool done = QMenu::event(e);
    if (e->type() == QEvent::Polish || e->type() == QEvent::FontChange || e->type() == QEvent::StyleChange) {
        if (auto* d = QMenuPrivate::get(this); !d->scroll) d->scroll = new QMenuPrivate::QMenuScroller;
        updateCap();
    }
    return done;
}

bool Menu::scrolls() const { return moreAbove() || moreBelow(); }

void Menu::paintEvent(QPaintEvent* e) {
    // Its surface — with Glass on, its own piece of the backdrop; the rows are drawn over it.
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        Glass::instance().paint(p, this, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 10, t.menu, t.borderStrong, Glass::Layer::Floating);
    }
    QMenu::paintEvent(e);
}

QAction* Menu::add(const QString& text, const QString& icon, const QString& shortcut, std::function<void()> callback,
                   bool danger, bool reserveIcon) {
    const Palette& t = Theme::p();
    const QString label = shortcut.isEmpty() ? text : text + '\t' + shortcut;
    QAction* a;
    if (!icon.isEmpty()) {
        const QColor c = danger ? t.danger : (icon == "check" ? t.accent : t.text2);
        a = addAction(Icons::icon(icon, c, 16), label);
    } else if (reserveIcon) {
        a = addAction(Icons::blank(16), label);
    } else {
        a = addAction(label);
    }
    if (callback) connect(a, &QAction::triggered, this, [callback] { callback(); });
    return a;
}

namespace {
// One choice of a menu with its description: highlighted under the pointer or the keyboard.
class ChoiceRow : public QWidget {
public:
    ChoiceRow(Menu* menu, QAction* action, const QString& title, const QString& description, bool current)
        : m_menu(menu), m_action(action), m_title(title), m_description(description), m_current(current) {
        setMouseTracking(true);
        setAttribute(Qt::WA_Hover);
        const QFontMetrics fm(uiFont(12));
        const int lines = std::max(1, int(std::ceil(fm.horizontalAdvance(description) / 250.0)));
        setMinimumWidth(300);
        setFixedHeight(30 + lines * (fm.height() + 1));
        setToolTip(description);
        QObject::connect(menu, &QMenu::hovered, this, [this] { update(); });
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        const bool hot = underMouse() || m_menu->activeAction() == m_action;
        if (hot) roundRect(p, QRectF(rect()).adjusted(4, 1, -4, -1), 6, t.hover);
        if (m_current) Icons::draw(p, "check", t.accent, 14, 9, 16, 2);
        p.setFont(uiFont(13, m_current ? QFont::DemiBold : QFont::Medium));
        p.setPen(t.text);
        p.drawText(QRectF(40, 6, width() - 52, 20), Qt::AlignLeft | Qt::AlignVCenter, m_title);
        p.setFont(uiFont(12));
        p.setPen(t.text3);
        p.drawText(QRectF(40, 26, width() - 52, height() - 30), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, m_description);
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        if (e->button() != Qt::LeftButton) return;
        m_action->trigger();
        m_menu->close();
    }
    void leaveEvent(QEvent*) override { update(); }
    void enterEvent(QEnterEvent*) override { update(); }
private:
    Menu* m_menu;
    QAction* m_action;
    QString m_title, m_description;
    bool m_current;
};
} // namespace

QAction* Menu::addChoice(const QString& title, const QString& description, bool current, std::function<void()> callback) {
    auto* wa = new QWidgetAction(this);
    wa->setText(title);
    wa->setDefaultWidget(new ChoiceRow(this, wa, title, description, current));
    if (callback) connect(wa, &QAction::triggered, this, [callback] { callback(); });
    addAction(wa);
    return wa;
}

void Menu::showEvent(QShowEvent* e) {
    QMenu::showEvent(e);
    // Qt lets a menu cover the taskbar: it keeps clear of it.
    const QRect area = availableFor(this);
    if (QRect g = geometry(); !area.contains(g)) {
        if (g.bottom() > area.bottom()) g.moveBottom(area.bottom());
        if (g.top() < area.top()) g.moveTop(area.top());
        if (g.right() > area.right()) g.moveRight(area.right());
        if (g.left() < area.left()) g.moveLeft(area.left());
        move(g.topLeft());
    }
    scrollTo(scrollOffset());
    ensureVisible(activeAction());
    if (!Theme::motion()) return;
    // A quick fade in: enough to feel smooth, never in the way.
    setWindowOpacity(0.0);
    auto* fade = new QPropertyAnimation(this, "windowOpacity", this);
    fade->setDuration(120);
    fade->setStartValue(0.0);
    fade->setEndValue(1.0);
    fade->setEasingCurve(QEasingCurve::OutCubic);
    fade->start(QAbstractAnimation::DeleteWhenStopped);
}

QWidgetAction* Menu::addWidget(QWidget* w) {
    auto* wa = new QWidgetAction(this);
    // A panel with more in it than the screen is high scrolls inside the menu: QMenu scrolls
    // whole rows, and it is one.
    w->ensurePolished();
    const int room = std::max(120, availableFor(this).height() - 40);
    const QSize wants = w->sizeHint().expandedTo(w->minimumSizeHint()).expandedTo(w->minimumSize());
    if (wants.height() > room) {
        auto* area = new QScrollArea;
        area->setObjectName("menuPanelScroll");
        area->setFrameShape(QFrame::NoFrame);
        area->setWidgetResizable(true);
        area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        area->viewport()->setAutoFillBackground(false);
        area->setWidget(w);
        w->setAutoFillBackground(false);
        area->setMinimumWidth(wants.width() + 14);
        area->setFixedHeight(room);
        w = area;
    }
    wa->setDefaultWidget(w);
    addAction(wa);
    m_hasPanel = true;   // rows' worth of height doesn't limit a panel: only the screen does
    updateCap();
    return wa;
}

void Menu::popupBelow(QWidget* anchor, bool alignRight) {
    ensurePolished();
    adjustSize();
    QSize size = sizeHint();
    const QPoint top = anchor->mapToGlobal(QPoint(0, 0));
    QPoint pos(top.x(), top.y() + anchor->height() + 6);
    if (alignRight) pos.rx() += anchor->width() - size.width();
    if (const QScreen* screen = anchor->screen()) {
        const QRect area = screen->availableGeometry();
        // Not enough room below and more above: it opens upward, its foot just over the anchor.
        const int below = area.bottom() - pos.y(), above = top.y() - 6 - area.top();
        // Too tall for either side: as tall as the roomier one lets it be, and it scrolls.
        if (const int room = std::max(below, above) - 4; size.height() > room && room >= 120) {
            setMaximumHeight(room);
            size.setHeight(room);
        }
        if (size.height() > below && above > below) pos.setY(std::max(area.top(), top.y() - 6 - size.height()));
        pos.setX(std::clamp(pos.x(), area.left() + 4, std::max(area.left() + 4, area.right() - size.width() - 4)));
    }
    exec(pos);
}

// ------------------------------------------------------------ TooltipKeeper
void TooltipKeeper::install() {
    static TooltipKeeper* keeper = nullptr;
    if (keeper || !qApp) return;
    keeper = new TooltipKeeper(qApp);
    qApp->installEventFilter(keeper);
}

bool TooltipKeeper::eventFilter(QObject* o, QEvent* e) {
    if ((e->type() == QEvent::Show || e->type() == QEvent::Resize || e->type() == QEvent::Move) && !m_fitting && o->isWidgetType()
        && o->objectName() == QLatin1String("qtooltip_label"))
        fit(static_cast<QWidget*>(o));
    return false;
}

void TooltipKeeper::fit(QWidget* tip) {
    auto* label = qobject_cast<QLabel*>(tip);
    if (!label || !tip->isVisible()) return;
    // The shhh window it's for: the one under the pointer (or the active one).
    const QPoint cursor = QCursor::pos();
    QWidget* under = QApplication::widgetAt(cursor);
    QWidget* window = under && under != tip ? under->window() : QApplication::activeWindow();
    if (!window || window == tip || !window->isVisible()) return;
    const QRect area = window->frameGeometry().adjusted(4, 4, -4, -4);
    if (area.width() < 80 || area.height() < 40) return;
    QRect r = tip->geometry();
    // Wider than the window: it wraps to fit — when it then fits (a tiny floater keeps Windows'
    // own placement, on the screen, rather than a tip taller than itself).
    if (r.width() > area.width()) {
        const bool wrapped = label->wordWrap();
        label->setWordWrap(true);
        const int h = label->heightForWidth(area.width());
        if (h <= 0 || h > area.height()) { label->setWordWrap(wrapped); return; }
        r.setSize(QSize(area.width(), h));
        m_fitting = true;
        tip->resize(r.size());
        m_fitting = false;
    }
    if (r.height() > area.height()) return;
    m_fitting = true;
    // Over an edge: in from the side; from the bottom, above the pointer instead.
    if (r.right() > area.right()) r.moveRight(area.right());
    if (r.left() < area.left()) r.moveLeft(area.left());
    if (r.bottom() > area.bottom()) {
        const int aboveY = cursor.y() - 6 - r.height();
        r.moveTop(aboveY >= area.top() ? aboveY : std::max(area.top(), area.bottom() - r.height()));
    }
    if (r.top() < area.top()) r.moveTop(area.top());
    if (r.topLeft() != tip->pos()) tip->move(r.topLeft());
    m_fitting = false;
}

// -------------------------------------------------------------------- Toast
Toast::Toast(QWidget* parent, int kind, const QString& message, const QString& icon)
    : QWidget(parent), m_kind(kind), m_message(message), m_icon(icon) {
    if (m_icon.isEmpty()) m_icon = kind == Bus::Success ? "check" : kind == Bus::Error ? "x" : "info";
    const QFontMetrics fm(uiFont(13, QFont::Medium));
    setFixedSize(std::min(fm.horizontalAdvance(message), 460) + 70 + 2 * Shadow, 44 + 2 * Shadow);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAccessibleName(message);
    auto* fx = new QGraphicsOpacityEffect(this);
    fx->setOpacity(0.0);
    setGraphicsEffect(fx);
    tween = new Tween(this, [this, fx](double v) {
        progress = v;
        fx->setOpacity(v);
        if (auto* host = qobject_cast<ToastHost*>(parentWidget())) host->relayout();
    }, 220);
    life = new QTimer(this);
    life->setSingleShot(true);
}

void Toast::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    const QRectF body(Shadow, Shadow, width() - 2 * Shadow, height() - 2 * Shadow);
    p.setPen(Qt::NoPen);
    for (int i = Shadow; i > 0; i -= 2) {
        p.setBrush(withAlpha(Qt::black, t.dark ? 0.035 : 0.012));
        p.drawRoundedRect(body.adjusted(-i, -i + 4, i, i + 4), 10 + i, 10 + i);
    }
    // The kind shows in the icon's color and a faint tint of the edge; the message stays plain.
    const QColor tone = m_kind == Bus::Success ? t.success : m_kind == Bus::Warning ? t.warning
                      : m_kind == Bus::Error ? t.danger : t.text2;
    Glass::instance().paint(p, this, body.adjusted(0.5, 0.5, -0.5, -0.5), 10, t.menu,
                            m_kind == Bus::Info ? t.borderStrong : mix(t.borderStrong, tone, 0.35), Glass::Layer::Floating);
    const QPointF c(body.left() + 23, body.center().y());
    p.setPen(Qt::NoPen);
    p.setBrush(withAlpha(tone, 0.14));
    p.drawEllipse(c, 12, 12);
    Icons::draw(p, m_icon, tone, c.x() - 8, c.y() - 8, 16, 1.9);
    p.setFont(uiFont(13, QFont::Medium));
    p.setPen(t.text);
    const QFontMetrics fm(p.font());
    p.drawText(body.adjusted(48, 0, -14, 0), Qt::AlignVCenter,
               fm.elidedText(m_message, Qt::ElideRight, int(body.width() - 62)));
}

// ---------------------------------------------------------------- ToastHost
ToastHost::ToastHost(QWidget* parent) : QWidget(parent) {
    setAttribute(Qt::WA_TransparentForMouseEvents);
    parent->installEventFilter(this);
    setGeometry(parent->rect());
}

bool ToastHost::eventFilter(QObject* o, QEvent* e) {
    if (o == parentWidget() && e->type() == QEvent::Resize) {
        setGeometry(parentWidget()->rect());
        relayout();
    }
    return false;
}

int ToastHost::lifetime(int kind) {
    switch (kind) {
    case Bus::Success: return 2600;
    case Bus::Warning: return 4200;
    case Bus::Error: return 5200;
    default: return 3200;
    }
}

void ToastHost::showToast(int kind, const QString& message, const QString& icon) {
    for (const auto& existing : m_toasts) {
        if (existing && existing->message() == message && existing->kind() == kind) {
            existing->life->start(lifetime(kind));   // same message again: keep it up, don't stack
            return;
        }
    }
    auto* t = new Toast(this, kind, message, icon);
    m_toasts << t;
    while (m_toasts.size() > 3) dismiss(m_toasts.first(), true);
    t->show();
    raise();
    QWidget::show();
    t->tween->to(0.0, 1.0);
    QPointer<Toast> guard(t);
    connect(t->life, &QTimer::timeout, this, [this, guard] { if (guard) dismiss(guard); });
    t->life->start(lifetime(kind));
}

void ToastHost::dismiss(Toast* t, bool fast) {
    const int idx = int(m_toasts.indexOf(t));
    if (idx < 0) return;
    m_toasts.removeAt(idx);
    connect(t->tween, &Tween::finished, t, &QObject::deleteLater);
    t->tween->to(t->progress, 0.0, fast ? 80 : 200);
    relayout();
}

void ToastHost::relayout() {
    int y = height() - 12;
    for (int i = int(m_toasts.size()) - 1; i >= 0; --i) {
        Toast* t = m_toasts[i];
        if (!t) continue;
        y -= t->height() - Toast::Shadow;
        t->move(width() - t->width() - 12, int(y + (1.0 - t->progress) * 10));
    }
}
