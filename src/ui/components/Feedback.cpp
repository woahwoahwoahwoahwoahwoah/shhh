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
#include <QHelpEvent>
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
#include <QToolTip>
#include <QActionEvent>
#include <QWidgetAction>
#include <algorithm>
#include <private/qmenu_p.h>

Menu::Menu(QWidget* parent) : QMenu(parent), m_compact(inCompactWindow(parent)) {
    setWindowFlags(windowFlags() | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
    setAttribute(Qt::WA_TranslucentBackground);
    setProperty("compact", m_compact);
    setMinimumWidth(m_compact ? 200 : 120);
    if (auto* d = QMenuPrivate::get(this); !d->scroll) d->scroll = new QMenuPrivate::QMenuScroller;
    updateCap();
    if (!m_compact) connect(this, &QMenu::aboutToShow, this, &Menu::settleIcons);
}

namespace {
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
}

void Menu::updateCap() {
    const int row = std::max(fontMetrics().height(), 16) + (m_compact ? 16 : 9);
    const int screen = std::max(120, availableFor(this).height() - 16);
    setMaximumHeight(m_hasPanel ? screen : std::min((m_compact ? kCompactRows : kMaxRows) * row + 2 * 6, screen));
}

QSize Menu::sizeHint() const {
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

int Menu::margin() const {
    QAction* a = edgeRow(false);
    return a ? std::max(0, actionGeometry(a).top() - scrollOffset()) : m_compact ? 6 : 4;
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

void Menu::scrollTo(int offset) {
    auto* d = QMenuPrivate::get(this);
    QAction *first = edgeRow(false), *last = edgeRow(true);
    if (!d->scroll || !first) return;
    d->scroll->scrollFlags = QMenuPrivate::QMenuScroller::ScrollNone;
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
    const int band = m_up ? m_up->height() : 0, m = margin();
    const int top = m + (a == edgeRow(false) ? 0 : band), bottom = height() - m - (a == edgeRow(true) ? 0 : band);
    if (r.top() < top) scrollTo(scrollOffset() + top - r.top());
    else if (r.bottom() >= bottom) scrollTo(scrollOffset() - (r.bottom() + 1 - bottom));
    else updateBands();
}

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
    if (const int k = e->key(); scrolls() && (k == Qt::Key_PageUp || k == Qt::Key_PageDown || k == Qt::Key_Home || k == Qt::Key_End)) {
        QList<QAction*> rows;
        for (QAction* a : actions()) if (a->isVisible() && a->isEnabled() && !a->isSeparator()) rows << a;
        if (!rows.isEmpty()) {
            const int at = std::max(0, int(rows.indexOf(activeAction())));
            const int page = std::max(1, (height() - 2 * margin()) / std::max(16, actionGeometry(rows.first()).height()) - 2);
            const int to = k == Qt::Key_Home ? 0 : k == Qt::Key_End ? int(rows.size()) - 1
                         : std::clamp(at + (k == Qt::Key_PageDown ? page : -page), 0, int(rows.size()) - 1);
            const int was = scrollOffset();
            setActiveAction(rows[to]);
            scrollTo(was);
            ensureVisible(rows[to]);
        }
        e->accept();
        return;
    }
    const QPointer<Menu> self(this);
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
    const int side = m_compact ? 6 : 4, edge = m_compact ? 3 : 2;
    m_up->setGeometry(side, edge, width() - 2 * side, band);
    m_down->setGeometry(side, height() - edge - band, width() - 2 * side, band);
    for (auto [w, on] : {std::pair(m_up, up), std::pair(m_down, down)}) {
        if (w->isHidden() == !on) continue;
        w->setVisible(on);
        if (on) w->raise();
    }
}

bool Menu::event(QEvent* e) {
    const bool done = QMenu::event(e);
    if (e->type() == QEvent::ActionAdded || e->type() == QEvent::ActionChanged) fit(static_cast<QActionEvent*>(e)->action());
    if (e->type() == QEvent::Polish || e->type() == QEvent::FontChange || e->type() == QEvent::StyleChange) {
        if (auto* d = QMenuPrivate::get(this); !d->scroll) d->scroll = new QMenuPrivate::QMenuScroller;
        updateCap();
    }
    return done;
}

void Menu::settleIcons() {
    QList<QAction*> rows;
    int pictured = 0;
    for (QAction* a : actions()) {
        if (!a->isVisible() || a->isSeparator() || qobject_cast<QWidgetAction*>(a) || a->property("menuCaption").toBool()) continue;
        rows << a;
        if (!a->icon().isNull() && !a->property("menuBlank").toBool()) ++pictured;
    }
    const bool column = pictured * 2 > rows.size();
    for (QAction* a : rows) {
        const bool empty = a->icon().isNull();
        if (!column && !empty) {
            a->setIcon({});
            a->setProperty("menuBlank", false);
        } else if (column && empty) {
            a->setIcon(Icons::blank(16));
            a->setProperty("menuBlank", true);
        }
    }
}

void Menu::fit(QAction* a) {
    if (m_fitting || !a || a->isSeparator() || qobject_cast<QWidgetAction*>(a)) return;
    const QString text = a->text();
    if (text.isEmpty() || text == a->property("menuShortText").toString()) return;
    const int tab = int(text.indexOf(QLatin1Char('\t')));
    const QString name = tab >= 0 ? text.left(tab) : text;
    const QString keys = tab >= 0 ? text.mid(tab) : QString();
    const QFontMetrics fm(font());
    int room = std::max(m_compact ? int(kCompactWidth) : int(kMaxWidth), minimumWidth()) - (m_compact ? 76 : 58) - (a->menu() ? m_compact ? 16 : 14 : 0);
    if (!keys.isEmpty()) room -= fm.horizontalAdvance(keys.mid(1)) + (m_compact ? 24 : 20);
    const QString shown = fm.elidedText(name, Qt::ElideRight, std::max(80, room));
    if (shown == name) return;
    m_fitting = true;
    const QString tip = a->toolTip();
    if (tip.isEmpty() || tip == QString(text).remove(QLatin1Char('&')).trimmed() || tip == QString(name).remove(QLatin1Char('&')).trimmed())
        a->setToolTip(QString(name).replace(QStringLiteral("&&"), QStringLiteral("&")));
    a->setProperty("menuShortText", shown + keys);
    a->setText(shown + keys);
    m_fitting = false;
    setToolTipsVisible(true);
}

bool Menu::scrolls() const { return moreAbove() || moreBelow(); }

void Menu::paintEvent(QPaintEvent* e) {
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        Glass::instance().paint(p, this, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), m_compact ? 10 : Corner::Menu, t.menu, t.borderStrong, Glass::Layer::Floating);
    }
    QMenu::paintEvent(e);
    if (m_compact) return;
    QPainter p(this);
    for (QAction* a : actions()) {
        if (!a->property("menuTick").toBool() || !a->isVisible()) continue;
        const QRect r = actionGeometry(a);
        if (!r.intersects(e->rect())) continue;
        Icons::draw(p, "check", a->isEnabled() ? Theme::p().accent : Theme::p().text3, r.right() - 16, r.top() + (r.height() - 12) / 2.0, 12, 2.4);
    }
}

QAction* Menu::add(const QString& text, const QString& icon, const QString& shortcut, std::function<void()> callback,
                   bool danger, bool reserveIcon) {
    const Palette& t = Theme::p();
    const QString label = shortcut.isEmpty() ? text : text + '\t' + shortcut;
    const bool tick = icon == QLatin1String("check"), ticks = !m_compact && reserveIcon && (icon.isEmpty() || tick);
    const QIcon picture = ticks ? QIcon() : !icon.isEmpty() ? Icons::icon(icon, danger ? t.danger : m_compact && tick ? t.accent : t.text2, 16)
                        : m_compact && reserveIcon ? Icons::blank(16) : QIcon();
    QAction* a = picture.isNull() ? addAction(label) : addAction(picture, label);
    if (ticks && tick) a->setProperty("menuTick", true);
    if (callback) connect(a, &QAction::triggered, this, [callback] { callback(); });
    return a;
}

QAction* Menu::addCaption(const QString& text) {
    QAction* a = addAction(text);
    a->setProperty("menuCaption", true);
    a->setEnabled(false);
    return a;
}

namespace {
class ChoiceRow : public QWidget {
public:
    ChoiceRow(Menu* menu, QAction* action, const QString& title, const QString& description, bool current)
        : m_menu(menu), m_action(action), m_title(title), m_description(description), m_current(current) {
        setMouseTracking(true);
        setAttribute(Qt::WA_Hover);
        QObject::connect(menu, &QMenu::hovered, this, [this] { update(); });
        if (menu->compact()) {
            const QFontMetrics fm(uiFont(12));
            const int lines = std::max(1, int(std::ceil(fm.horizontalAdvance(description) / 250.0)));
            setMinimumWidth(300);
            setFixedHeight(30 + lines * (fm.height() + 1));
            setToolTip(description);
            return;
        }
        const QFontMetrics fm(uiFont(11));
        const int text = fm.boundingRect(QRect(0, 0, kWidth - 2 * kSide - kTick, 1000), Qt::TextWordWrap, description).height();
        setMinimumWidth(kWidth);
        setFixedHeight(description.isEmpty() ? 26 : 23 + text + 6);
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        const bool hot = underMouse() || m_menu->activeAction() == m_action;
        if (m_menu->compact()) {
            if (hot) roundRect(p, QRectF(rect()).adjusted(4, 1, -4, -1), 6, t.hover);
            if (m_current) Icons::draw(p, "check", t.accent, 14, 9, 16, 2);
            p.setFont(uiFont(13, m_current ? QFont::DemiBold : QFont::Medium));
            p.setPen(t.text);
            p.drawText(QRectF(40, 6, width() - 52, 20), Qt::AlignLeft | Qt::AlignVCenter, m_title);
            p.setFont(uiFont(12));
            p.setPen(t.text3);
            p.drawText(QRectF(40, 26, width() - 52, height() - 30), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, m_description);
            return;
        }
        if (hot) roundRect(p, QRectF(rect()), Corner::MenuRow, t.hover);
        if (m_current) Icons::draw(p, "check", t.accent, width() - 17, 7, 12, 2.4);
        const double room = width() - 2 * kSide - kTick;
        p.setFont(uiFont(13, m_current ? QFont::DemiBold : QFont::Medium));
        p.setPen(t.text);
        p.drawText(QRectF(kSide, 3, room, 20), Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(p.font()).elidedText(m_title, Qt::ElideRight, int(room)));
        p.setFont(uiFont(11));
        p.setPen(t.text3);
        p.drawText(QRectF(kSide, 23, room, height() - 26), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, m_description);
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        if (e->button() != Qt::LeftButton) return;
        m_action->trigger();
        m_menu->close();
    }
    void leaveEvent(QEvent*) override { update(); }
    void enterEvent(QEnterEvent*) override { update(); }
private:
    static constexpr int kWidth = 250, kSide = 8, kTick = 14;
    Menu* m_menu;
    QAction* m_action;
    QString m_title, m_description;
    bool m_current;
};
}

QAction* Menu::addChoice(const QString& title, const QString& description, bool current, std::function<void()> callback) {
    auto* wa = new QWidgetAction(this);
    wa->setText(title);
    wa->setDefaultWidget(new ChoiceRow(this, wa, title, description, current));
    if (callback) connect(wa, &QAction::triggered, this, [callback] { callback(); });
    addAction(wa);
    return wa;
}

static void fadeIn(QWidget* window) {
    if (!Theme::motion()) return;
    window->setWindowOpacity(0.0);
    auto* fade = new QPropertyAnimation(window, "windowOpacity", window);
    fade->setDuration(120);
    fade->setStartValue(0.0);
    fade->setEndValue(1.0);
    fade->setEasingCurve(QEasingCurve::OutCubic);
    fade->start(QAbstractAnimation::DeleteWhenStopped);
}

void Menu::showEvent(QShowEvent* e) {
    QMenu::showEvent(e);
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
    fadeIn(this);
}

QWidgetAction* Menu::addWidget(QWidget* w) {
    auto* wa = new QWidgetAction(this);
    w->ensurePolished();
    const int room = std::max(120, availableFor(this).height() - 40);
    const QSize wants = w->sizeHint().expandedTo(w->minimumSizeHint()).expandedTo(w->minimumSize());
    if (wants.height() > room) {
        auto* area = new QScrollArea;
        area->setObjectName("menuPanelScroll");
        area->setFocusPolicy(Qt::ClickFocus);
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
    m_hasPanel = true;
    updateCap();
    return wa;
}

void Menu::popupBelow(QWidget* anchor, bool alignRight) {
    ensurePolished();
    adjustSize();
    QSize size = sizeHint();
    const int gap = m_compact ? 6 : 4;
    const QPoint top = anchor->mapToGlobal(QPoint(0, 0));
    QPoint pos(top.x(), top.y() + anchor->height() + gap);
    if (alignRight) pos.rx() += anchor->width() - size.width();
    if (const QScreen* screen = anchor->screen()) {
        const QRect area = screen->availableGeometry();
        const int below = area.bottom() - pos.y(), above = top.y() - gap - area.top();
        if (const int room = std::max(below, above) - 4; size.height() > room && room >= 120) {
            setMaximumHeight(room);
            size.setHeight(room);
        }
        if (size.height() > below && above > below) pos.setY(std::max(area.top(), top.y() - gap - size.height()));
        pos.setX(std::clamp(pos.x(), area.left() + 4, std::max(area.left() + 4, area.right() - size.width() - 4)));
    }
    exec(pos);
}

void TooltipKeeper::install() {
    static TooltipKeeper* keeper = nullptr;
    if (keeper || !qApp) return;
    keeper = new TooltipKeeper(qApp);
    qApp->installEventFilter(keeper);
    QApplication::setEffectEnabled(Qt::UI_FadeTooltip, false);
    QApplication::setEffectEnabled(Qt::UI_AnimateTooltip, false);
}

namespace {
struct TipPoint {
    QPointer<QWidget> owner;
    QPoint pointer;
    QRect part;
} g_tip;

QRect elementOf(const QWidget* owner, const QPoint& pointer, const QRect& part, int low) {
    const QRect seen = owner->visibleRegion().boundingRect(), own = part.isValid() ? part & owner->rect() : seen.isEmpty() ? owner->rect() : seen;
    if (own.isValid() && (part.isValid() || own.height() <= low)) return {owner->mapToGlobal(own.topLeft()), own.size()};
    return {pointer - QPoint(4, 4), QSize(16, 24)};
}
}

void TooltipKeeper::point(QWidget* owner, const QPoint& pointer, const QRect& part) { g_tip = {owner, pointer, part}; }

void showTip(QWidget* owner, const QPoint& pointer, const QString& text, const QRect& part) {
    TooltipKeeper::point(owner, pointer, part);
    if (text.isEmpty()) QToolTip::hideText();
    else QToolTip::showText(pointer, text, owner, part);
}

bool TooltipKeeper::eventFilter(QObject* o, QEvent* e) {
    switch (e->type()) {
    case QEvent::ToolTip:
        if (o->isWidgetType()) {
            auto* w = static_cast<QWidget*>(o);
            const auto* help = static_cast<QHelpEvent*>(e);
            QRect part;
            if (const auto* menu = qobject_cast<QMenu*>(w)) part = menu->actionGeometry(menu->actionAt(help->pos()));
            point(w, help->globalPos(), part);
        }
        break;
    case QEvent::Polish:
        if (o->isWidgetType() && o->inherits("QTipLabel")) dress(static_cast<QWidget*>(o));
        break;
    case QEvent::Show:
    case QEvent::Resize:
    case QEvent::Move:
        if (!o->isWidgetType() || m_placing) break;
        if (o->objectName() == QLatin1String("qtooltip_label")) {
            m_tip = static_cast<QWidget*>(o);
            place(m_tip);
            if (e->type() == QEvent::Show) fadeIn(m_tip);
        } else if (e->type() != QEvent::Show && m_tip && m_tip->isVisible() && g_tip.owner && o == g_tip.owner->window()) {
            m_tip->hide();
        }
        break;
    default: break;
    }
    return false;
}

void TooltipKeeper::dress(QWidget* tip) {
    if (!tip->testAttribute(Qt::WA_WState_Created)) tip->setAttribute(Qt::WA_TranslucentBackground);
}

void TooltipKeeper::place(QWidget* tip) {
    auto* label = qobject_cast<QLabel*>(tip);
    if (!label || !tip->isVisible()) return;
    const bool known = g_tip.owner && g_tip.owner->isVisible();
    const QPoint pointer = known ? g_tip.pointer : QCursor::pos();
    const QWidget* owner = known ? g_tip.owner.data() : QApplication::widgetAt(pointer);
    if (owner == tip) owner = nullptr;
    const QRect on = owner ? elementOf(owner, pointer, known ? g_tip.part : QRect(), kLow) : QRect(pointer - QPoint(4, 4), QSize(16, 24));
    const QScreen* screen = QGuiApplication::screenAt(on.center());
    if (!screen) screen = owner ? owner->screen() : tip->screen();
    const QRect all = screen->availableGeometry().adjusted(2, 2, -2, -2);
    const bool listed = qobject_cast<const QMenu*>(owner);
    const QRect window = owner && !listed ? owner->window()->frameGeometry().adjusted(4, 4, -4, -4) & all : all;

    const bool compact = inCompactWindow(owner);
    const int most = std::min(all.width(), compact ? std::max(200, owner->window()->width() - 8) : int(kMaxWidth));
    QSize size = tip->size();
    if (size.width() > most) {
        label->setWordWrap(true);
        const int h = label->heightForWidth(most);
        if (h > 0) {
            int narrow = compact ? most : most / 2, wide = most;
            while (wide - narrow > 3) {
                const int middle = (narrow + wide) / 2;
                (label->heightForWidth(middle) > h ? narrow : wide) = middle;
            }
            size = QSize(wide, h);
        }
    }

    const auto within = [](int at, int length, int from, int to) { return std::clamp(at, from, std::max(from, to - length + 1)); };
    QPoint at;
    if (listed) {
        const QRect menu = owner->frameGeometry();
        const bool right = menu.right() + kGap + size.width() <= all.right();
        at = QPoint(right ? menu.right() + kGap : menu.left() - kGap - size.width(), on.center().y() - size.height() / 2);
        at = QPoint(within(at.x(), size.width(), all.left(), all.right()), within(at.y(), size.height(), all.top(), all.bottom()));
    } else {
        const QRect across = size.width() <= window.width() ? window : all;
        const int middle = on.width() <= size.width() ? on.center().x() : std::clamp(pointer.x(), on.left() + size.width() / 2, on.right() - size.width() / 2);
        at.setX(within(middle - size.width() / 2, size.width(), across.left(), across.right()));
        const int below = on.bottom() + kGap, above = on.top() - kGap - size.height();
        const auto fits = [&](int y, const QRect& area) { return y >= area.top() && y + size.height() - 1 <= area.bottom(); };
        if (fits(below, window)) at.setY(below);
        else if (fits(above, window)) at.setY(above);
        else if (fits(below, all)) at.setY(below);
        else if (fits(above, all)) at.setY(above);
        else {
            const bool right = on.right() + kGap + size.width() <= all.right();
            at = QPoint(within(right ? on.right() + kGap : on.left() - kGap - size.width(), size.width(), all.left(), all.right()),
                        within(on.center().y() - size.height() / 2, size.height(), all.top(), all.bottom()));
        }
    }
    m_placing = true;
    if (tip->size() != size) tip->resize(size);
    if (tip->pos() != at) tip->move(at);
    m_placing = false;
}

Toast::Toast(QWidget* parent, int kind, const QString& message, const QString& icon)
    : QWidget(parent), m_kind(kind), m_message(message), m_icon(icon) {
    if (m_icon.isEmpty()) m_icon = kind == Bus::Success ? "check" : kind == Bus::Error ? "x" : "info";
    const QFontMetrics fm(uiFont(13, QFont::Medium));
    const int room = parent ? std::max(100, parent->width() - 104) : 460;
    setFixedSize(std::min({fm.horizontalAdvance(message), 460, room}) + 54 + 2 * Shadow, 38 + 2 * Shadow);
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
        p.drawRoundedRect(body.adjusted(-i, -i + 4, i, i + 4), Corner::Card + i, Corner::Card + i);
    }
    const QColor tone = m_kind == Bus::Success ? t.success : m_kind == Bus::Warning ? t.warning
                      : m_kind == Bus::Error ? t.danger : t.text2;
    Glass::instance().paint(p, this, body.adjusted(0.5, 0.5, -0.5, -0.5), Corner::Card, t.menu,
                            m_kind == Bus::Info ? t.borderStrong : mix(t.borderStrong, tone, 0.35), Glass::Layer::Floating);
    Icons::draw(p, m_icon, tone, body.left() + 13, body.center().y() - 8, 16, 2.0);
    p.setFont(uiFont(13, QFont::Medium));
    p.setPen(t.text);
    const QFontMetrics fm(p.font());
    p.drawText(body.adjusted(38, 0, -14, 0), Qt::AlignVCenter,
               fm.elidedText(m_message, Qt::ElideRight, int(body.width() - 52)));
}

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
            existing->life->start(lifetime(kind));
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
