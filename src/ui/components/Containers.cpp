#include "Containers.h"
#include "Access.h"
#include "ui/Glass.h"
#include <QHBoxLayout>
#include "Controls.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

#include <QCoreApplication>
#include <QFontMetrics>
#include <QGridLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>

namespace {
QColor toneColor(const char* tone) {
    const Palette& t = Theme::p();
    if (qstrcmp(tone, "1") == 0) return t.text;
    if (qstrcmp(tone, "2") == 0) return t.text2;
    if (qstrcmp(tone, "accent") == 0) return t.accent;
    if (qstrcmp(tone, "danger") == 0) return t.danger;
    if (qstrcmp(tone, "warning") == 0) return t.warning;
    return t.text3;
}
}

IconView::IconView(const QString& icon, int size, const char* tone, QWidget* parent)
    : QWidget(parent), m_icon(icon), m_size(size), m_tone(tone) {
    setFixedSize(size, size);
}

void IconView::paintEvent(QPaintEvent*) {
    QPainter p(this);
    Icons::draw(p, m_icon, toneColor(m_tone), 0, (height() - m_size) / 2.0, m_size, m_size <= 12 ? 1.8 : 1.6);
}

Card::Card(QMargins padding, bool interactive, int spacing, QWidget* parent) : QFrame(parent), m_interactive(interactive) {
    m_body = new QVBoxLayout(this);
    m_body->setContentsMargins(padding);
    m_body->setSpacing(spacing);
    if (interactive) {
        m_tween = new Tween(this, [this](double v) { m_hover = v; emit hoverChanged(v); update(); }, 160);
        setCursor(Qt::PointingHandCursor);
    }
}

bool deepBoxes(const QWidget* w) {
    for (const QWidget* up = w; up; up = up->parentWidget())
        if (up->property("deepBoxes").toBool()) return true;
    return inCompactWindow(w);
}

QColor headFill(const QWidget* w) {
    const Palette& t = Theme::p();
    const bool glass = Glass::instance().active();
    if (t.dark && !deepBoxes(w)) return withAlpha(t.bg, glass ? 0.2 : 0.45);
    return glass ? withAlpha(t.bg, t.dark ? 0.32 : 0.38) : t.bg;
}

void headStrip(QPainter& p, const QWidget* on, const QRectF& r, double corner) {
    const Palette& t = Theme::p();
    const QColor fill = headFill(on);
    p.save();
    p.setClipRect(r, Qt::IntersectClip);
    if (corner > 0) roundRect(p, r.adjusted(0, 0, 0, 24), corner, fill);
    else p.fillRect(r, fill);
    p.fillRect(QRectF(r.left(), r.bottom() - 1, r.width(), 1), t.border);
    p.restore();
}

QHBoxLayout* Card::addHead(const QString& title, int inset) {
    if (m_head) {
        m_headLabel->setText(title);
        return m_headExtras;
    }
    m_head = new QWidget(this);
    const QMargins inner = m_body->contentsMargins();
    auto* row = new QHBoxLayout(m_head);
    row->setContentsMargins(std::max({14, inner.left(), inset}) - 1, 0, 8, 0);
    row->setSpacing(8);
    m_headLabel = new SectionLabel(title, SectionLabel::Strip);
    row->addWidget(m_headLabel, 0, Qt::AlignVCenter);
    m_headExtras = new QHBoxLayout;
    m_headExtras->setSpacing(4);
    row->addLayout(m_headExtras, 1);
    m_head->setGeometry(1, 1, std::max(0, width() - 2), kHead - 1);
    m_body->setContentsMargins(inner.left(), inner.top() + kHead, inner.right(), inner.bottom());
    return m_headExtras;
}

void Card::resizeEvent(QResizeEvent* e) {
    QFrame::resizeEvent(e);
    if (m_head) m_head->setGeometry(1, 1, std::max(0, width() - 2), kHead - 1);
}

void Card::enterEvent(QEnterEvent* e) {
    if (m_tween) m_tween->to(m_hover, 1.0);
    QFrame::enterEvent(e);
}

void Card::leaveEvent(QEvent* e) {
    if (m_tween) m_tween->to(m_hover, 0.0);
    QFrame::leaveEvent(e);
}

void Card::mousePressEvent(QMouseEvent* e) {
    m_pressed = m_interactive && e->button() == Qt::LeftButton;
    QFrame::mousePressEvent(e);
}

void Card::mouseReleaseEvent(QMouseEvent* e) {
    if (m_pressed && rect().contains(e->position().toPoint())) emit clicked();
    m_pressed = false;
    QFrame::mouseReleaseEvent(e);
}

void Card::paintEvent(QPaintEvent*) {
    if (m_clear) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const double corner = cornerFor(this, Corner::Card, 10);
    Glass::instance().paint(p, this, r, corner, mix(t.panel, mix(t.panel, t.hover, 0.35), m_hover), QColor(), Glass::Layer::Card);
    if (m_head) headStrip(p, this, QRectF(1, 1, width() - 2, kHead), corner - 0.5);
    paintDecoration(p, r);
    roundRect(p, r, corner, QColor(), mix(t.border, t.borderStrong, m_hover));
    if (t.edgeLight > 0) {
        p.setClipRect(QRectF(0, 0, width(), cornerFor(this, 4, 8)));
        roundRect(p, r, corner, QColor(), withAlpha(Qt::white, t.edgeLight + 0.03 * m_hover));
    }
}

ElidedLabel::ElidedLabel(QWidget* parent) : QLabel(parent) {
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
}

void ElidedLabel::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setPen(palette().color(foregroundRole()));
    p.drawText(rect(), int((alignment() & Qt::AlignHorizontal_Mask) | Qt::AlignVCenter), fontMetrics().elidedText(text(), m_mode, width()));
}

bool ElidedLabel::elided() const { return fontMetrics().horizontalAdvance(text()) > width(); }

SectionLabel::SectionLabel(const QString& text, Level level, QWidget* parent) : QLabel(text, parent) {
    setFont(level == Page ? uiFont(16, QFont::DemiBold, true, -0.1) : uiFont(level == Strip ? 13 : 12, QFont::DemiBold));
    setProperty("tone", level == Caption ? "2" : "1");
}

Tag::Tag(const QString& text, Tone tone, bool dot, QWidget* parent) : QWidget(parent), m_tone(tone), m_dot(dot) {
    setText(text);
}

void Tag::setText(const QString& text) {
    m_text = text;
    const QFontMetrics fm(uiFont(m_bare ? 13 : 11, QFont::Medium));
    setFixedSize(fm.horizontalAdvance(text) + (m_bare ? 2 : 16) + (m_dot ? (m_bare ? 14 : 12) : 0), 22);
    update();
}

void Tag::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    QColor c;
    switch (m_tone) {
    case Success: c = t.success; break;
    case Warning: c = t.warning; break;
    case Danger: c = t.danger; break;
    case Info: c = t.info; break;
    case Accent: c = t.accent; break;
    default: break;
    }
    if (m_bare) {
        if (m_dot) {
            p.setPen(Qt::NoPen);
            p.setBrush(m_dotColor.isValid() ? m_dotColor : c.isValid() ? c : t.text3);
            p.drawEllipse(QRectF(0.5, height() / 2.0 - 3.5, 7, 7));
        }
        p.setFont(uiFont(13, QFont::Medium));
        p.setPen(t.text);
        p.drawText(QRectF(m_dot ? 14 : 0, 0, width(), height()), Qt::AlignVCenter, m_text);
        return;
    }
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const double corner = cornerFor(this, Corner::Tag, 5);
    if (c.isValid()) roundRect(p, r, corner, withAlpha(c, t.dark ? 0.14 : 0.12));
    else { c = t.text2; roundRect(p, r, corner, withAlpha(t.text, t.dark ? 0.08 : 0.06)); }
    double x = 8;
    if (m_dot) {
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        p.drawEllipse(QRectF(x, height() / 2.0 - 3, 6, 6));
        x += 12;
    }
    p.setFont(uiFont(11, QFont::Medium));
    p.setPen(c);
    p.drawText(QRectF(x, 0, width() - x, height()), Qt::AlignVCenter, m_text);
}

Kbd::Kbd(const QString& keys, QWidget* parent) : QWidget(parent), m_keys(keys.split(' ')) {
    const QFontMetrics fm(uiFont(11, QFont::Medium));
    int total = 0;
    for (const auto& k : m_keys) {
        m_widths << std::max(18, fm.horizontalAdvance(k) + 10);
        total += m_widths.last();
    }
    setFixedSize(total + 3 * (int(m_keys.size()) - 1), 20);
}

void Kbd::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    p.setFont(uiFont(11, QFont::Medium));
    double x = 0.5;
    for (int i = 0; i < m_keys.size(); ++i) {
        const QRectF r(x, 0.5, m_widths[i] - 1, height() - 1);
        keyCap(p, r);
        p.setPen(t.text2);
        p.drawText(r.adjusted(0, 0, 0, -2), Qt::AlignCenter, m_keys[i]);
        x += m_widths[i] + 3;
    }
}

Divider::Divider(bool vertical, int inset, QWidget* parent) : QWidget(parent), m_vertical(vertical), m_inset(inset) {
    vertical ? setFixedWidth(1) : setFixedHeight(1);
}

void Divider::paintEvent(QPaintEvent*) {
    QPainter p(this);
    const Palette& t = Theme::p();
    if (m_vertical) p.fillRect(0, m_inset, 1, height() - 2 * m_inset, t.borderStrong);
    else p.fillRect(m_inset, 0, width() - 2 * m_inset, 1, t.border);
}

IconTile::IconTile(const QString& icon, int size, int iconSize, QWidget* parent)
    : QWidget(parent), m_icon(icon), m_iconSize(iconSize) {
    setFixedSize(size > 44 ? size : iconSize + 4, size);
}

void IconTile::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    Icons::draw(p, m_icon, mix(t.text2, t.accent, m_emphasis), (width() - m_iconSize) / 2.0,
                (height() - m_iconSize) / 2.0, m_iconSize);
}

PageHeader::PageHeader(const QString& crumb, const QString& title, const QString& subtitle, QWidget* parent)
    : QWidget(parent) {
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(10);

    m_crumbs = new QWidget;
    auto* crumbs = new QHBoxLayout(m_crumbs);
    crumbs->setContentsMargins(0, 0, 0, 0);
    crumbs->setSpacing(6);
    const QStringList parts = crumb.split('/');
    for (int i = 0; i < parts.size(); ++i) {
        const bool last = i == parts.size() - 1;
        crumbs->addWidget(makeLabel(parts[i].trimmed(), 12, QFont::Medium, last ? "2" : "3"));
        if (!last) crumbs->addWidget(new IconView("chevron-right", 12, "3"));
    }
    crumbs->addStretch();
    outer->addWidget(m_crumbs);

    outer->setSizeConstraint(QLayout::SetNoConstraint);
    m_row = new QBoxLayout(QBoxLayout::LeftToRight);
    m_row->setSpacing(16);
    m_text = new QVBoxLayout;
    auto* text = m_text;
    text->setSpacing(4);
    m_heading = makeLabel(title, 24, QFont::DemiBold, "1", false, true, -0.3);
    m_heading->setWordWrap(true);
    text->addWidget(m_heading);
    m_subtitle = makeLabel(subtitle, 13, QFont::Normal, "2", true);
    text->addWidget(m_subtitle);
    m_row->addLayout(text, 1);
    m_side = new ChipFlow;
    m_side->setOneRowHint(true);
    m_side->setSpacing(8, 8);
    QSizePolicy side(QSizePolicy::Maximum, QSizePolicy::Maximum);
    side.setHeightForWidth(true);
    m_side->setSizePolicy(side);
    m_row->addWidget(m_side, 0, Qt::AlignBottom);
    outer->addLayout(m_row);
}

ElidedLabel* PageHeader::useName() {
    auto* name = new ElidedLabel;
    name->setElideMode(Qt::ElideRight);
    name->setFont(m_heading->font());
    name->setMinimumHeight(QFontMetrics(name->font()).height() + 2);
    delete m_text->replaceWidget(m_heading, name);
    delete m_heading;
    m_heading = name;
    m_named = true;
    m_crumbs->hide();
    m_subtitle->hide();
    m_side->setLeastAtWidth(true);
    m_row->setAlignment(m_side, Qt::AlignVCenter);
    return name;
}

void PageHeader::showSide(bool on) {
    m_side->setVisible(on);
    place();
}

void PageHeader::add(QWidget* w) { m_side->add(w); }

QSize PageHeader::minimumSizeHint() const {
    const int words = m_named ? 0 : m_heading->minimumSizeHint().width();
    return {std::max(m_side->isHidden() ? 0 : m_side->minimumSizeHint().width(), words), QWidget::minimumSizeHint().height()};
}

void PageHeader::place() {
    if (!placeBeside(m_row, m_side, width(), m_side->count() ? 250 : 0, 16)) return;
    const bool below = m_row->direction() == QBoxLayout::TopToBottom;
    m_row->setSpacing(below ? 14 : 16);
    m_row->setAlignment(m_side, below ? Qt::AlignLeft : m_named ? Qt::AlignVCenter : Qt::AlignBottom);
    updateGeometry();
}

void PageHeader::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    place();
}

bool PageHeader::event(QEvent* e) {
    if (e->type() == QEvent::LayoutRequest) place();
    return QWidget::event(e);
}

ResponsiveGrid::ResponsiveGrid(int minColumn, int maxColumns, int spacing, QWidget* parent)
    : QWidget(parent), m_min(minColumn), m_max(maxColumns) {
    m_grid = new QGridLayout(this);
    m_grid->setContentsMargins(0, 0, 0, 0);
    m_grid->setSpacing(spacing);
    m_grid->setSizeConstraint(QLayout::SetNoConstraint);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
}

int ResponsiveGrid::columnMin() const {
    int w = m_min;
    for (QWidget* item : m_items) if (!item->isHidden()) w = std::max(w, item->minimumSizeHint().width());
    return w;
}

QSize ResponsiveGrid::minimumSizeHint() const {
    int widest = 0;
    for (QWidget* item : m_items) if (!item->isHidden()) widest = std::max(widest, item->minimumSizeHint().width());
    return {widest, m_grid->minimumSize().height()};
}

void ResponsiveGrid::add(QWidget* w) {
    m_items << w;
    relayout(true);
}

void ResponsiveGrid::setGap(int across, int down) {
    m_grid->setHorizontalSpacing(across);
    m_grid->setVerticalSpacing(down);
    relayout(true);
}

void ResponsiveGrid::clear() {
    for (QWidget* w : m_items) w->deleteLater();
    m_items.clear();
    relayout(true);
}

void ResponsiveGrid::relayout(bool force) {
    const int sp = m_grid->horizontalSpacing();
    const int colMin = columnMin();
    const int w = width() > 0 ? width() : colMin * m_max;
    const int cols = std::clamp((w + sp) / (colMin + sp), 1, m_max);
    if (cols == m_cols && !force) return;
    m_cols = cols;
    for (QWidget* item : m_items) m_grid->removeWidget(item);
    for (int i = 0; i < m_items.size(); ++i) m_grid->addWidget(m_items[i], i / cols, i % cols, m_align);
    for (int c = 0; c < m_max; ++c) m_grid->setColumnStretch(c, c < cols ? 1 : 0);
}

void ResponsiveGrid::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    relayout();
}

static constexpr int kSettle = 16;

SteadyScroll::SteadyScroll(QWidget* parent) : QScrollArea(parent) { setFocusPolicy(Qt::ClickFocus); }

bool SteadyScroll::eventFilter(QObject* o, QEvent* e) {
    if (o != widget() || e->type() != QEvent::Resize) return QScrollArea::eventFilter(o, e);
    if (m_depth >= 5 && !m_held && verticalScrollBarPolicy() == Qt::ScrollBarAsNeeded) {
        m_held = true;
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
        return false;
    }
    if (m_depth >= 10) return false;
    ++m_depth;
    const bool done = QScrollArea::eventFilter(o, e);
    --m_depth;
    return done;
}

bool SteadyScroll::event(QEvent* e) {
    if (m_held && m_depth == 0 && e->type() == QEvent::Resize) {
        m_held = false;
        setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    }
    return QScrollArea::event(e);
}

OverlayScrollBar::OverlayScrollBar(QScrollArea* area, QWidget* host) : QWidget(host ? host : area), m_area(area) {
    area->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area->installEventFilter(this);
    setCursor(Qt::ArrowCursor);
    m_tween = new Tween(this, [this](double v) { m_wide = v; update(); }, 140);
    connect(area->verticalScrollBar(), &QScrollBar::rangeChanged, this, &OverlayScrollBar::place);
    connect(area->verticalScrollBar(), &QScrollBar::valueChanged, this, qOverload<>(&QWidget::update));
    place();
}

void OverlayScrollBar::place() {
    const QScrollBar* bar = m_area->verticalScrollBar();
    QWidget* host = parentWidget();
    const int top = host == m_area ? 0 : m_area->mapTo(host, QPoint(0, 0)).y();
    setGeometry(host->width() - 11, top + 2, 11, std::max(0, m_area->height() - 4));
    setVisible(bar->maximum() > bar->minimum() && (host == m_area || m_area->isVisibleTo(host)));
    raise();
    update();
}

bool OverlayScrollBar::eventFilter(QObject* o, QEvent* e) {
    if (o == m_area && (e->type() == QEvent::Resize || e->type() == QEvent::Move || e->type() == QEvent::Show || e->type() == QEvent::Hide)) place();
    return QWidget::eventFilter(o, e);
}

QRectF OverlayScrollBar::thumb() const {
    const QScrollBar* bar = m_area->verticalScrollBar();
    const double range = bar->maximum() - bar->minimum();
    if (range <= 0) return {};
    const double tall = std::max(28.0, height() * bar->pageStep() / (range + bar->pageStep()));
    const double wide = 3.0 + 3.0 * m_wide;
    return {width() - wide - 3.0, (height() - tall) * (bar->value() - bar->minimum()) / range, wide, tall};
}

void OverlayScrollBar::paintEvent(QPaintEvent*) {
    const QRectF r = thumb();
    if (r.isEmpty()) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(withAlpha(Theme::p().text, 0.20 + 0.18 * m_wide));
    const double corner = cornerFor(this, 1.5, r.width() / 2);
    p.drawRoundedRect(r, corner, corner);
}

void OverlayScrollBar::enterEvent(QEnterEvent*) { m_tween->to(m_wide, 1.0); }
void OverlayScrollBar::leaveEvent(QEvent*) { if (m_grab < 0) m_tween->to(m_wide, 0.0); }

void OverlayScrollBar::mousePressEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return;
    const QRectF r = thumb();
    const double y = e->position().y();
    m_grab = y >= r.top() && y <= r.bottom() ? y - r.top() : r.height() / 2;
    mouseMoveEvent(e);
}

void OverlayScrollBar::mouseMoveEvent(QMouseEvent* e) {
    if (m_grab < 0) return;
    QScrollBar* bar = m_area->verticalScrollBar();
    const double room = height() - thumb().height();
    if (room > 0) bar->setValue(bar->minimum() + qRound((e->position().y() - m_grab) / room * (bar->maximum() - bar->minimum())));
}

void OverlayScrollBar::mouseReleaseEvent(QMouseEvent*) {
    m_grab = -1.0;
    if (!underMouse()) m_tween->to(m_wide, 0.0);
}

void layOutNow(QWidget* page, const QList<QLayout*>& changed) {
    if (!page->isVisible()) return;
    const bool painting = page->updatesEnabled();
    if (painting) page->setUpdatesEnabled(false);
    for (QLayout* l : changed)
        for (int i = 0; i < l->count(); ++i)
            if (QWidget* w = l->itemAt(i)->widget(); w && w->isHidden() && !w->testAttribute(Qt::WA_WState_ExplicitShowHide)) w->show();
    for (int round = 0; round < 4; ++round) QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
    if (painting) page->setUpdatesEnabled(true);
}

ResponsiveRow::ResponsiveRow(int breakpoint, int spacing, QWidget* parent) : QWidget(parent), m_bp(breakpoint) {
    m_box = new QBoxLayout(QBoxLayout::LeftToRight, this);
    m_box->setContentsMargins(0, 0, 0, 0);
    m_box->setSpacing(spacing);
    m_box->setSizeConstraint(QLayout::SetNoConstraint);
}

QSize ResponsiveRow::minimumSizeHint() const {
    int w = 0, h = 0, n = 0;
    for (int i = 0; i < m_box->count(); ++i) {
        QLayoutItem* it = m_box->itemAt(i);
        if (it->isEmpty()) continue;
        const QSize m = it->minimumSize();
        w = std::max(w, m.width());
        h += m.height();
        ++n;
    }
    if (m_box->direction() == QBoxLayout::LeftToRight) return {w, m_box->minimumSize().height()};
    return {w, h + std::max(0, n - 1) * m_box->spacing()};
}

void ResponsiveRow::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    updateDirection();
}

void ResponsiveRow::addSide(QWidget* w, int stretch, Qt::Alignment wide, int indent) {
    m_box->addWidget(w, stretch);
    m_sides.append({w, wide, indent});
    placeSides();
}

void ResponsiveRow::placeSides() {
    const bool across = horizontal();
    for (const Side& s : m_sides) {
        m_box->setAlignment(s.w, across ? s.wide : Qt::AlignLeft);
        if (s.indent) s.w->setContentsMargins(across ? 0 : s.indent, 0, 0, 0);
    }
}

void ResponsiveRow::setItemStretch(QWidget* w, int stretch) {
    const int i = m_box->indexOf(w);
    if (i < 0) return;
    if (horizontal()) m_box->setStretch(i, stretch);
    else if (stretch) m_sideStretch.insert(m_box->itemAt(i), stretch);
    else m_sideStretch.remove(m_box->itemAt(i));
}

void ResponsiveRow::updateDirection() {
    const int needed = m_bp + (m_box->direction() == QBoxLayout::TopToBottom && !m_forceVertical ? kSettle : 0);
    const auto d = (width() >= needed && !m_forceVertical) ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom;
    if (m_box->direction() == d) return;
    if (d == QBoxLayout::TopToBottom) {
        m_sideStretch.clear();
        for (int i = 0; i < m_box->count(); ++i) {
            if (const int f = m_box->stretch(i)) {
                m_sideStretch.insert(m_box->itemAt(i), f);
                m_box->setStretch(i, 0);
            }
        }
    } else {
        for (int i = 0; i < m_box->count(); ++i) {
            const auto it = m_sideStretch.constFind(m_box->itemAt(i));
            if (it != m_sideStretch.constEnd()) m_box->setStretch(i, it.value());
        }
        m_sideStretch.clear();
    }
    m_box->setDirection(d);
    placeSides();
    emit directionChanged(d == QBoxLayout::LeftToRight);
}

EmptyState::EmptyState(const QString& icon, const QString& title, const QString& description,
                       const QList<QWidget*>& actions, QWidget* parent)
    : QWidget(parent) {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(24, 40, 24, 40);
    v->setSpacing(0);
    v->addWidget(new IconView(icon, 26, "3"), 0, Qt::AlignHCenter);
    v->addSpacing(14);
    auto* t = makeLabel(title, 16, QFont::DemiBold, "1", false, true);
    t->setAlignment(Qt::AlignCenter);
    v->addWidget(t);
    v->addSpacing(6);
    auto* d = makeLabel(description, 13, QFont::Normal, "2", true);
    d->setAlignment(Qt::AlignCenter);
    d->setMinimumWidth(150);
    d->setMaximumWidth(380);
    d->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    auto* centered = new QHBoxLayout;
    centered->setSpacing(0);
    centered->addStretch(1);
    centered->addWidget(d, 100);
    centered->addStretch(1);
    v->addLayout(centered);
    if (!actions.isEmpty()) {
        v->addSpacing(20);
        auto* row = new QHBoxLayout;
        row->setSpacing(8);
        row->addStretch();
        for (QWidget* a : actions) row->addWidget(a);
        row->addStretch();
        v->addLayout(row);
    }
}

class PanelHeader : public Interactive {
public:
    PanelHeader(const QString& icon, const QString& title, const QString& subtitle) {
        setAccessibleName(title);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
        auto* h = new QHBoxLayout(this);
        m_row = h;
        h->setContentsMargins(17, 9, 10, 10);
        h->setSpacing(10);
        m_mark = new IconView(icon, 16, "2");
        m_mark->setObjectName("panelIcon");
        h->addWidget(m_mark, 0, Qt::AlignTop);
        auto* titles = new QVBoxLayout;
        titles->setSpacing(1);
        m_name = makeLabel(title, 13, QFont::DemiBold, "1", true);
        titles->addWidget(m_name);
        m_mark->setFixedHeight(m_name->fontMetrics().height());
        if (!subtitle.isEmpty()) {
            m_sub = makeLabel(subtitle, 12, QFont::Normal, "3", true);
            titles->addWidget(m_sub);
        }
        h->addLayout(titles, 1);
        m_extras = new QHBoxLayout;
        m_extras->setSpacing(6);
        h->addLayout(m_extras);
        m_chevron = new IconView("chevron-down", 16, "3");
        h->addWidget(m_chevron, 0, Qt::AlignVCenter);
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    }
    void setIcon(const QString& icon) { m_mark->setIcon(icon); }
    QHBoxLayout* extras() const { return m_extras; }
    void setDense(bool on) {
        m_dense = on;
        m_row->setContentsMargins(on ? 13 : 17, 9, 10, on ? 9 : 10);
        m_row->setSpacing(on ? 9 : 10);
        m_mark->setVisible(!on);
        if (m_sub) m_sub->setFont(uiFont(on ? 11 : 12));
        updateGeometry();
    }
    void setBare() {
        m_bare = true;
        m_row->setContentsMargins(0, 9, 0, 9);
        m_name->setFont(uiFont(13, QFont::Medium));
    }
    void setOpen(bool open) { m_chevron->setIcon(open ? "chevron-down" : "chevron-right"); }
    void setFoldable(bool on) {
        m_chevron->setVisible(on);
        setCursor(on ? Qt::PointingHandCursor : Qt::ArrowCursor);
        setFocusPolicy(on ? Qt::TabFocus : Qt::NoFocus);
        setEnabled(true);
    }
    QSize sizeHint() const override { return layout()->sizeHint(); }
    QSize minimumSizeHint() const override { return layout()->minimumSize(); }
    bool hasHeightForWidth() const override { return layout()->hasHeightForWidth(); }
    int heightForWidth(int w) const override { return layout()->totalHeightForWidth(w); }
protected:
    void paintEvent(QPaintEvent*) override {
        if (!m_chevron->isVisible()) return;
        QPainter p(this);
        begin(p);
        const QRectF r = m_dense ? QRectF(rect()).adjusted(2, 2, -2, -2) : QRectF(rect());
        const double corner = m_dense ? 8 : Corner::Card;
        if (!m_bare) roundRect(p, r, m_dense ? corner : corner - 1, withAlpha(Theme::p().hover, 0.55 * m_hover));
        drawFocus(p, r, corner);
    }
private:
    bool m_bare = false, m_dense = false;
    QHBoxLayout* m_row;
    IconView* m_mark;
    QLabel* m_name;
    QLabel* m_sub = nullptr;
    QHBoxLayout* m_extras;
    IconView* m_chevron;
};

Panel::Panel(const QString& icon, const QString& title, const QString& subtitle, QWidget* parent) : QFrame(parent), m_title(title) {
    setProperty("deepBoxes", true);
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(1, 1, 1, 1);
    v->setSpacing(0);
    m_header = new PanelHeader(icon, title, subtitle);
    v->addWidget(m_header);
    m_content = new QWidget;
    m_body = new QVBoxLayout(m_content);
    m_body->setContentsMargins(17, 4, 17, 14);
    m_body->setSpacing(2);
    v->addWidget(m_content);
    m_tween = new Tween(this, [this](double h) { m_content->setMaximumHeight(qRound(h)); }, 220);
    connect(m_tween, &Tween::finished, this, [this] {
        if (m_expanded) m_content->setMaximumHeight(QWIDGETSIZE_MAX);
        else m_content->hide();
    });
    connect(m_header, &QAbstractButton::clicked, this, [this] { if (m_collapsible) setExpanded(!m_expanded); });
}

void Panel::addHeaderWidget(QWidget* w) { m_header->extras()->addWidget(w, 0, Qt::AlignVCenter); }

void Panel::setDense(bool on) {
    m_dense = on;
    m_header->setDense(on);
    m_body->setContentsMargins(on ? 13 : 17, on ? 0 : 4, on ? 13 : 17, on ? 5 : 14);
    m_body->setSpacing(on ? 0 : 2);
}

void Panel::setAiry() {
    const QMargins m = m_body->contentsMargins();
    m_body->setContentsMargins(m.left(), 14, m.right(), m.bottom());
}

void Panel::setBare(bool lined) {
    setDense(true);
    m_bare = true;
    m_lined = lined;
    m_header->setBare();
    layout()->setContentsMargins(0, lined ? 1 : 0, 0, 0);
    m_body->setContentsMargins(0, 0, 0, 12);
}

void Panel::setCollapsible(bool on) {
    m_collapsible = on;
    m_header->setFoldable(on);
    if (!on && !m_expanded) setExpanded(true, false);
}

void Panel::setExpanded(bool on, bool animate) {
    if (on == m_expanded && (on ? m_content->isVisible() || !isVisible() : m_content->isHidden())) {
        m_header->setOpen(on);
        return;
    }
    m_expanded = on;
    m_header->setOpen(on);
    emit toggled(on);
    if (!animate || !isVisible() || !Theme::motion()) {
        m_content->setMaximumHeight(QWIDGETSIZE_MAX);
        m_content->setVisible(on);
        return;
    }
    const int full = m_content->layout()->hasHeightForWidth() ? m_content->layout()->totalHeightForWidth(m_content->width())
                                                              : m_content->sizeHint().height();
    if (on) {
        m_content->setMaximumHeight(0);
        m_content->show();
        m_tween->to(0, full);
    } else {
        m_tween->to(m_content->height(), 0);
    }
}

void Panel::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    if (m_bare) {
        if (m_lined) p.fillRect(QRectF(0, 0, width(), 1), t.border);
        return;
    }
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    if (m_dense) {
        Glass::instance().paint(p, this, r, 10, t.panel, t.border, Glass::Layer::Card);
        if (t.edgeLight > 0) {
            p.setClipRect(QRectF(0, 0, width(), 8));
            roundRect(p, r, 10, QColor(), withAlpha(Qt::white, t.edgeLight));
            p.setClipping(false);
        }
        if (m_expanded && m_content->isVisible() && m_content->height() > 4)
            p.fillRect(QRectF(14, m_header->geometry().bottom() + 0.5, width() - 28, 1), t.border);
        return;
    }
    const bool open = m_content->isVisible() && m_content->height() > 0;
    Glass::instance().paint(p, this, r, Corner::Card, t.panel, QColor(), Glass::Layer::Card);
    const double strip = m_header->geometry().bottom() + 1;
    if (open) headStrip(p, this, QRectF(1, 1, width() - 2, strip), Corner::Card - 0.5);
    else roundRect(p, r, Corner::Card, headFill(this));
    roundRect(p, r, Corner::Card, QColor(), t.border);
    if (t.edgeLight > 0) {
        p.setClipRect(QRectF(0, 0, width(), 4));
        roundRect(p, r, Corner::Card, QColor(), withAlpha(Qt::white, t.edgeLight));
        p.setClipping(false);
    }
}

QString Help::tooltip(const QString& title) const {
    if (what.isEmpty()) return {};
    QString html = QStringLiteral("<b>%1</b><br>%2").arg(title.toHtmlEscaped(), what.toHtmlEscaped());
    if (!lower.isEmpty()) html += QStringLiteral("<br><br><b>Lower:</b> %1").arg(lower.toHtmlEscaped());
    if (!higher.isEmpty()) html += QStringLiteral("<br><b>Higher:</b> %1").arg(higher.toHtmlEscaped());
    if (!example.isEmpty()) html += QStringLiteral("<br><br><i>%1</i>").arg(example.toHtmlEscaped());
    return QStringLiteral("<div style='max-width:340px'>%1</div>").arg(html);
}

ControlRow::ControlRow(const QString& title, const QString& description, QWidget* control, const Help& help, QWidget* parent)
    : QWidget(parent), m_control(control) {
    auto* h = new QBoxLayout(QBoxLayout::LeftToRight, this);
    m_row = h;
    h->setContentsMargins(0, 9, 0, 9);
    h->setSpacing(20);
    h->setSizeConstraint(QLayout::SetNoConstraint);
    auto* text = new QVBoxLayout;
    text->setSpacing(2);
    auto* name = new QHBoxLayout;
    name->setSpacing(6);
    m_name = makeLabel(title, 13, QFont::Medium);
    name->addWidget(m_name);
    const QString tip = help.tooltip(title);
    if (!tip.isEmpty()) {
        auto* info = new IconView("info", 13, "3");
        info->setToolTip(tip);
        info->setCursor(Qt::WhatsThisCursor);
        name->addWidget(info, 0, Qt::AlignVCenter);
        control->setToolTip(control->toolTip().isEmpty() ? tip : control->toolTip());
    }
    name->addStretch();
    text->addLayout(name);
    m_description = makeLabel(description, 12, QFont::Normal, "3", true);
    text->addWidget(m_description);
    h->addLayout(text, 1);
    h->addWidget(control, 0, Qt::AlignVCenter);
    if (description.isEmpty()) m_description->hide();
    nameControl(control, title);
}

namespace { constexpr int kRowText = 170; }

bool placeBeside(QBoxLayout* row, QWidget* control, int width, int text, int gap) {
    const bool under = row->direction() == QBoxLayout::TopToBottom;
    const int wide = std::max(control->minimumWidth(), std::min(control->sizeHint().width(), control->maximumWidth()));
    const QMargins m = row->contentsMargins();
    const int needed = m.left() + m.right() + text + gap + wide + (under ? kSettle : 0);
    const bool down = width > 0 && width < needed;
    if (down == under) return false;
    row->setDirection(down ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    row->setSpacing(down ? 8 : gap);
    row->setStretch(0, down ? 0 : 1);
    row->setAlignment(control, down ? Qt::AlignLeft : Qt::AlignVCenter);
    return true;
}

QSize narrowestRow(const QBoxLayout* row, const QWidget* control, int title) {
    const QMargins m = row->contentsMargins();
    return {m.left() + m.right() + std::max(std::max(control->minimumWidth(), control->minimumSizeHint().width()), title), row->minimumSize().height()};
}

EndsRow::EndsRow(int spacing, QWidget* parent) : QWidget(parent), m_spacing(spacing) {
    m_row = new QBoxLayout(QBoxLayout::LeftToRight, this);
    m_row->setContentsMargins(0, 0, 0, 0);
    m_row->setSpacing(spacing);
    auto side = [this](QHBoxLayout** box) {
        auto* w = new QWidget(this);
        *box = new QHBoxLayout(w);
        (*box)->setContentsMargins(0, 0, 0, 0);
        (*box)->setSpacing(m_spacing);
        return w;
    };
    QWidget* l = side(&m_left);
    l->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
    m_rightSide = side(&m_right);
    m_rightSide->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
    m_row->addWidget(l, 1, Qt::AlignLeft | Qt::AlignVCenter);
    m_row->addWidget(m_rightSide, 0, Qt::AlignVCenter);
}

QSize EndsRow::minimumSizeHint() const { return narrowestRow(m_row, m_rightSide, m_left->minimumSize().width()); }

void EndsRow::place() {
    if (placeBeside(m_row, m_rightSide, width(), m_left->sizeHint().width(), m_spacing)) updateGeometry();
}

void EndsRow::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    place();
}

bool EndsRow::event(QEvent* e) {
    if (e->type() == QEvent::LayoutRequest) place();
    return QWidget::event(e);
}

bool ControlRow::stacked() const { return m_row && m_row->direction() == QBoxLayout::TopToBottom; }

QSize ControlRow::minimumSizeHint() const { return !m_row ? QWidget::minimumSizeHint() : narrowestRow(m_row, m_control, m_name->minimumSizeHint().width() + 24); }

void ControlRow::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    place();
}

void ControlRow::place() {
    if (!m_row) return;
    if (placeBeside(m_row, m_control, width(), std::max(kRowText, m_name->minimumSizeHint().width() + 24), 20)) updateGeometry();
}

void ControlRow::setBlocked(const QString& reason) {
    m_control->setEnabled(false);
    m_control->setToolTip(reason);
    m_description->setText(m_description->text().isEmpty() ? reason : m_description->text() + QStringLiteral(" ") + reason);
    m_description->show();
}

constexpr int kSlidingText = 132;
constexpr int kTightText = 110;
constexpr int kRowGap = 14;

BriefRow::BriefRow(const QString& title, const QString& description, QWidget* control, const QString& tip, bool under, QWidget* parent)
    : ControlRow(control, parent) {
    auto* words = new QWidget;
    auto* text = new QVBoxLayout(words);
    text->setContentsMargins(0, 0, 0, 0);
    text->setSpacing(1);
    m_title = makeLabel(title, 13, QFont::Medium, "1", true);
    text->addWidget(m_title);
    m_text = makeLabel(description, 11, QFont::Normal, "3", true);
    text->addWidget(m_text);
    if (description.isEmpty()) m_text->hide();
    words->setToolTip(tip);
    if (control->accessibleName().isEmpty()) control->setAccessibleName(title);
    nameControl(control, title);
    if (auto* value = qobject_cast<ValueControl*>(control)) {
        auto* whole = new QVBoxLayout(this);
        whole->setContentsMargins(0, 10, 0, 7);
        value->setHeading(words);
        whole->addWidget(value);
        return;
    }
    if (control->toolTip().isEmpty()) control->setToolTip(tip);
    auto* row = new QBoxLayout(under ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight, this);
    row->setContentsMargins(0, 10, 0, 10);
    row->setSpacing(under ? 8 : kRowGap);
    m_slides = !under && (qobject_cast<RangeControl*>(control) || qobject_cast<SliderField*>(control));
    if (m_slides) words->setFixedWidth(kSlidingText);
    row->addWidget(words, under || m_slides ? 0 : 1);
    if (under) control->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    row->addWidget(control, m_slides ? 1 : 0, under ? Qt::Alignment() : Qt::AlignVCenter);
    if (under) return;
    row->setSizeConstraint(QLayout::SetNoConstraint);
    m_words = words;
    m_line = row;
}

int BriefRow::narrow() const {
    return m_slides ? kSlidingText + kRowGap + control()->minimumSizeHint().width() : kTightText + kRowGap + control()->sizeHint().width();
}

QSize BriefRow::minimumSizeHint() const {
    const QSize least = QWidget::minimumSizeHint();
    if (!m_line || plainControls(this)) return least;
    const int wide = m_slides ? control()->minimumSizeHint().width() : control()->sizeHint().width();
    return {std::min(least.width(), std::max(kTightText, wide)), least.height()};
}

void BriefRow::resizeEvent(QResizeEvent* e) {
    ControlRow::resizeEvent(e);
    if (!m_line || plainControls(this)) return;
    const bool under = m_line->direction() == QBoxLayout::TopToBottom;
    const bool down = width() < narrow() + (under ? 6 : 0);
    if (down == under) return;
    m_line->setDirection(down ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    m_line->setSpacing(down ? 8 : kRowGap);
    m_line->setStretch(0, down || m_slides ? 0 : 1);
    if (m_slides) {
        m_words->setMinimumWidth(down ? 0 : kSlidingText);
        m_words->setMaximumWidth(down ? QWIDGETSIZE_MAX : kSlidingText);
        m_line->setStretch(1, down ? 0 : 1);
    }
    m_line->setAlignment(control(), down ? (m_slides ? Qt::Alignment() : Qt::AlignLeft) : Qt::AlignVCenter);
    updateGeometry();
}

void BriefRow::setDescription(const QString& text) {
    if (m_text->text() != text) m_text->setText(text);
    m_text->setVisible(!text.isEmpty());
}

void BriefRow::setBlocked(const QString& reason) {
    if (auto* value = qobject_cast<ValueControl*>(control())) {
        value->slider()->hide();
        value->field()->hide();
    } else {
        control()->setEnabled(false);
    }
    setDescription(reason);
}

void BriefRow::paintEvent(QPaintEvent*) {
    int top = -1;
    if (const auto* group = qobject_cast<const FieldGroup*>(parentWidget())) {
        if (group->plain()) return;
        top = group->rowsTop();
    }
    else if (const auto* card = qobject_cast<const Card*>(parentWidget()); card && card->headLabel()) top = card->headBottom();
    if (top >= 0 && y() <= top + 1) return;
    QPainter p(this);
    p.fillRect(QRectF(0, 0, width(), 1), Theme::p().border);
}

RowBox::RowBox(const QString& title, QWidget* parent) : Card(QMargins(14, 10, 14, 3), false, 0, parent) {
    body()->addWidget(makeLabel(title, 13, QFont::DemiBold, "1"));
    body()->addSpacing(9);
}

BriefRow* RowBox::add(const QString& title, const QString& description, QWidget* control, const QString& tip, bool under) {
    auto* row = new BriefRow(title, description, control, tip, under);
    body()->addWidget(row);
    return row;
}

FieldGroup::FieldGroup(const QString& title, const QString& icon, const QString& subtitle, QWidget* parent) : QFrame(parent) {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    m_strip = new QWidget;
    m_strip->setObjectName("groupStrip");
    m_head = new QHBoxLayout(m_strip);
    m_head->setContentsMargins(kSide, subtitle.isEmpty() ? 3 : 8, kSide - 6, subtitle.isEmpty() ? 3 : 8);
    m_head->setSpacing(6);
    auto* words = new QVBoxLayout;
    words->setContentsMargins(0, 0, 0, 0);
    words->setSpacing(1);
    m_title = makeLabel(title, 13, QFont::DemiBold, "1");
    m_subtitle = makeLabel(subtitle, 11, QFont::Normal, "3", true);
    words->addWidget(m_title);
    words->addWidget(m_subtitle);
    if (subtitle.isEmpty()) m_subtitle->hide();
    if (!icon.isEmpty()) {
        constexpr int kIcon = 14;
        const bool centered = subtitle.isEmpty();
        auto* view = new IconView(icon, kIcon, "2");
        view->setObjectName("groupIcon");
        auto* mark = new QVBoxLayout;
        mark->setContentsMargins(0, centered ? 0 : std::max(0, (m_title->sizeHint().height() - kIcon + 1) / 2), 2, 0);
        mark->addWidget(view, 0, centered ? Qt::AlignVCenter : Qt::AlignTop);
        m_head->addLayout(mark);
    }
    m_head->addLayout(words, 1);
    m_strip->setMinimumHeight(34);
    v->addWidget(m_strip);
    if (title.isEmpty()) {
        m_title->hide();
        m_strip->hide();
    }
    m_body = new QVBoxLayout;
    m_body->setContentsMargins(kSide, 1, kSide, 6);
    m_body->setSpacing(0);
    v->addLayout(m_body);
}

void FieldGroup::setPlain(bool first) {
    m_plain = true;
    m_lined = !first;
    layout()->setContentsMargins(0, first ? 8 : 30, 0, 0);
    m_head->setContentsMargins(0, 0, 0, 4);
    m_body->setContentsMargins(0, 0, 0, 0);
    m_strip->setMinimumHeight(28);
    m_title->setFont(uiFont(14, QFont::DemiBold));
    update();
}

void FieldGroup::addHeaderWidget(QWidget* w) { m_head->addWidget(w, 0, Qt::AlignVCenter); }

void FieldGroup::adoptHead(QWidget* w) {
    if (auto* inner = w->layout()) inner->setContentsMargins(0, 0, 0, 0);
    for (int i = 0; i < m_head->count(); ++i) m_head->setStretch(i, 0);
    m_head->addWidget(w, 1);
    m_strip->show();
}

int FieldGroup::rowsTop() const { return m_strip->isHidden() ? 0 : m_strip->geometry().bottom() + 1; }

BriefRow* FieldGroup::addRow(const QString& title, const QString& description, QWidget* control, const QString& tip, bool under) {
    auto* row = new BriefRow(title, description, control, tip, under);
    m_body->addWidget(row);
    return row;
}

void FieldGroup::addPlain(QWidget* w) {
    m_body->addSpacing(10);
    m_body->addWidget(w);
    m_body->addSpacing(8);
}

QLabel* FieldGroup::addNote(const QString& text) {
    auto* note = makeLabel(text, 11, QFont::Normal, "3", true);
    note->setContentsMargins(0, 0, 0, 8);
    m_body->addWidget(note);
    return note;
}

void FieldGroup::setSubtitle(const QString& text) {
    if (m_subtitle->text() != text) m_subtitle->setText(text);
    m_subtitle->setVisible(!text.isEmpty());
}

void FieldGroup::paintEvent(QPaintEvent*) {
    QPainter p(this);
    if (m_plain) {
        if (m_lined) p.fillRect(QRectF(0, layout()->contentsMargins().top() * 13 / 30, width(), 1), Theme::p().borderStrong);
        return;
    }
    if (!m_strip->isHidden()) headStrip(p, this, QRectF(0, 0, width(), rowsTop()));
    if (y() > 0) p.fillRect(QRectF(0, 0, width(), 1), Theme::p().border);
}
