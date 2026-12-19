#include "Containers.h"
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

namespace {
QColor toneColor(const char* tone) {
    const Palette& t = Theme::p();
    if (qstrcmp(tone, "1") == 0) return t.text;
    if (qstrcmp(tone, "2") == 0) return t.text2;
    if (qstrcmp(tone, "accent") == 0) return t.accent;
    return t.text3;
}
}

IconView::IconView(const QString& icon, int size, const char* tone, QWidget* parent)
    : QWidget(parent), m_icon(icon), m_size(size), m_tone(tone) {
    setFixedSize(size, size);
}

void IconView::paintEvent(QPaintEvent*) {
    QPainter p(this);
    Icons::draw(p, m_icon, toneColor(m_tone), 0, 0, m_size, m_size <= 12 ? 1.8 : 1.6);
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
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    Glass::instance().paint(p, this, r, 10, mix(t.panel, mix(t.panel, t.hover, 0.35), m_hover), QColor(), Glass::Layer::Card);
    paintDecoration(p, r);
    roundRect(p, r, 10, QColor(), mix(t.border, t.borderStrong, m_hover));
    if (t.edgeLight > 0) {
        p.setClipRect(QRectF(0, 0, width(), 8));
        roundRect(p, r, 10, QColor(), withAlpha(Qt::white, t.edgeLight + 0.03 * m_hover));
    }
}

ElidedLabel::ElidedLabel(QWidget* parent) : QLabel(parent) {
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
}

void ElidedLabel::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setPen(palette().color(foregroundRole()));
    p.drawText(rect(), Qt::AlignLeft | Qt::AlignVCenter, fontMetrics().elidedText(text(), m_mode, width()));
}

bool ElidedLabel::elided() const { return fontMetrics().horizontalAdvance(text()) > width(); }

SectionLabel::SectionLabel(const QString& text, QWidget* parent) : QLabel(text.toUpper(), parent) {
    setFont(uiFont(11, QFont::DemiBold, false, 0.8));
    setProperty("tone", "3");
}

Tag::Tag(const QString& text, Tone tone, bool dot, QWidget* parent) : QWidget(parent), m_tone(tone), m_dot(dot) {
    setText(text);
}

void Tag::setText(const QString& text) {
    m_text = text;
    const QFontMetrics fm(uiFont(11, QFont::Medium));
    setFixedSize(fm.horizontalAdvance(text) + 16 + (m_dot ? 12 : 0), 22);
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
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    if (c.isValid()) roundRect(p, r, 6, withAlpha(c, 0.10), withAlpha(c, 0.22));
    else { c = t.text2; roundRect(p, r, 6, controlFill(t.raised, this), t.borderStrong); }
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
        roundRect(p, r, 4.5, controlFill(t.raised, this), t.borderStrong);
        p.setPen(t.text3);
        p.drawText(r, Qt::AlignCenter, m_keys[i]);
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
    setFixedSize(size, size);
}

void IconTile::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    roundRect(p, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 8, controlFill(mix(t.raised, t.hover, m_emphasis), this),
              mix(t.borderStrong, withAlpha(t.accent, 0.4), m_emphasis));
    Icons::draw(p, m_icon, mix(t.text2, t.accent, m_emphasis), (width() - m_iconSize) / 2.0,
                (height() - m_iconSize) / 2.0, m_iconSize);
}

PageHeader::PageHeader(const QString& crumb, const QString& title, const QString& subtitle, QWidget* parent)
    : QWidget(parent) {
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(10);

    auto* crumbs = new QHBoxLayout;
    crumbs->setSpacing(6);
    const QStringList parts = crumb.split('/');
    for (int i = 0; i < parts.size(); ++i) {
        const bool last = i == parts.size() - 1;
        crumbs->addWidget(makeLabel(parts[i].trimmed(), 12, QFont::Medium, last ? "2" : "3"));
        if (!last) crumbs->addWidget(new IconView("chevron-right", 12, "3"));
    }
    crumbs->addStretch();
    outer->addLayout(crumbs);

    outer->setSizeConstraint(QLayout::SetNoConstraint);
    m_row = new QBoxLayout(QBoxLayout::LeftToRight);
    m_row->setSpacing(16);
    auto* text = new QVBoxLayout;
    text->setSpacing(4);
    m_heading = makeLabel(title, 24, QFont::DemiBold, "1", false, true, -0.3);
    m_heading->setWordWrap(true);
    text->addWidget(m_heading);
    m_subtitle = makeLabel(subtitle, 13, QFont::Normal, "2", true);
    text->addWidget(m_subtitle);
    m_row->addLayout(text, 1);
    m_side = new QWidget;
    m_side->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Maximum);
    m_controls = new QHBoxLayout(m_side);
    m_controls->setContentsMargins(0, 0, 0, 0);
    m_controls->setSpacing(8);
    m_row->addWidget(m_side, 0, Qt::AlignBottom);
    outer->addLayout(m_row);
}

QSize PageHeader::minimumSizeHint() const {
    return {std::max(m_side->minimumSizeHint().width(), m_heading->minimumSizeHint().width()), QWidget::minimumSizeHint().height()};
}

void PageHeader::place() {
    if (!placeBeside(m_row, m_side, width(), m_controls->count() ? 250 : 0, 16)) return;
    const bool below = m_row->direction() == QBoxLayout::TopToBottom;
    m_row->setSpacing(below ? 14 : 16);
    m_row->setAlignment(m_side, below ? Qt::AlignLeft : Qt::AlignBottom);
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

void ResponsiveGrid::clear() {
    for (QWidget* w : m_items) w->deleteLater();
    m_items.clear();
    relayout(true);
}

void ResponsiveGrid::relayout(bool force) {
    const int sp = m_grid->spacing();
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
    emit directionChanged(d == QBoxLayout::LeftToRight);
}

namespace {
class GlowTile : public QWidget {
public:
    explicit GlowTile(const QString& icon) : m_icon(icon) { setFixedSize(88, 88); }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        const QColor ring = t.dark ? QColor(Qt::white) : QColor(Qt::black);
        for (int i = 0; i < 2; ++i) {
            const double inset = 4 + i * 14;
            p.setPen(QPen(withAlpha(ring, i == 0 ? 0.05 : 0.08), 1));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(QRectF(inset, inset, 88 - 2 * inset, 88 - 2 * inset), 16 - i * 3, 16 - i * 3);
        }
        roundRect(p, QRectF(26.5, 26.5, 35, 35), 10, controlFill(t.raised, this), t.borderStrong);
        Icons::draw(p, m_icon, t.accent, 35, 35, 18);
    }
private:
    QString m_icon;
};
}

EmptyState::EmptyState(const QString& icon, const QString& title, const QString& description,
                       const QList<QWidget*>& actions, QWidget* parent)
    : QWidget(parent) {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(24, 40, 24, 40);
    v->setSpacing(0);
    v->addWidget(new GlowTile(icon), 0, Qt::AlignHCenter);
    v->addSpacing(20);
    auto* t = makeLabel(title, 16, QFont::DemiBold, "1", false, true);
    t->setAlignment(Qt::AlignCenter);
    v->addWidget(t);
    v->addSpacing(6);
    auto* d = makeLabel(description, 13, QFont::Normal, "2", true);
    d->setAlignment(Qt::AlignCenter);
    d->setFixedWidth(380);
    d->setFixedHeight(d->heightForWidth(380));
    v->addWidget(d, 0, Qt::AlignHCenter);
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
        h->setContentsMargins(16, 12, 12, 12);
        h->setSpacing(12);
        h->addWidget(new IconTile(icon, 32, 16), 0, Qt::AlignVCenter);
        auto* titles = new QVBoxLayout;
        titles->setSpacing(1);
        titles->addWidget(makeLabel(title, 14, QFont::DemiBold, "1", true));
        if (!subtitle.isEmpty()) titles->addWidget(makeLabel(subtitle, 12, QFont::Normal, "3", true));
        h->addLayout(titles, 1);
        m_extras = new QHBoxLayout;
        m_extras->setSpacing(6);
        h->addLayout(m_extras);
        m_chevron = new IconView("chevron-down", 16, "3");
        h->addWidget(m_chevron, 0, Qt::AlignVCenter);
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    }
    QHBoxLayout* extras() const { return m_extras; }
    void setOpen(bool open) { m_chevron->setIcon(open ? "chevron-down" : "chevron-right"); }
    void setFoldable(bool on) { m_chevron->setVisible(on); setCursor(on ? Qt::PointingHandCursor : Qt::ArrowCursor); setEnabled(true); }
    QSize sizeHint() const override { return layout()->sizeHint(); }
    QSize minimumSizeHint() const override { return layout()->minimumSize(); }
    bool hasHeightForWidth() const override { return layout()->hasHeightForWidth(); }
    int heightForWidth(int w) const override { return layout()->totalHeightForWidth(w); }
protected:
    void paintEvent(QPaintEvent*) override {
        if (!m_chevron->isVisible()) return;
        QPainter p(this);
        begin(p);
        const QRectF r = QRectF(rect()).adjusted(2, 2, -2, -2);
        roundRect(p, r, 9, withAlpha(Theme::p().hover, 0.55 * m_hover));
        drawFocus(p, r, 9);
    }
private:
    QHBoxLayout* m_extras;
    IconView* m_chevron;
};

Panel::Panel(const QString& icon, const QString& title, const QString& subtitle, QWidget* parent) : QFrame(parent), m_title(title) {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(1, 1, 1, 1);
    v->setSpacing(0);
    m_header = new PanelHeader(icon, title, subtitle);
    v->addWidget(m_header);
    m_content = new QWidget;
    m_body = new QVBoxLayout(m_content);
    m_body->setContentsMargins(18, 2, 18, 16);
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
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    Glass::instance().paint(p, this, r, 12, t.panel, t.border, Glass::Layer::Card);
    if (t.edgeLight > 0) {
        p.setClipRect(QRectF(0, 0, width(), 8));
        roundRect(p, r, 12, QColor(), withAlpha(Qt::white, t.edgeLight));
        p.setClipping(false);
    }
    if (m_expanded && m_content->isVisible() && m_content->height() > 4)
        p.fillRect(QRectF(16, m_header->geometry().bottom() + 0.5, width() - 32, 1), t.border);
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

bool ControlRow::stacked() const { return m_row->direction() == QBoxLayout::TopToBottom; }

QSize ControlRow::minimumSizeHint() const { return narrowestRow(m_row, m_control, m_name->minimumSizeHint().width() + 24); }

void ControlRow::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    place();
}

void ControlRow::place() {
    if (placeBeside(m_row, m_control, width(), std::max(kRowText, m_name->minimumSizeHint().width() + 24), 20)) updateGeometry();
}

void ControlRow::setBlocked(const QString& reason) {
    m_control->setEnabled(false);
    m_control->setToolTip(reason);
    m_description->setText(m_description->text().isEmpty() ? reason : m_description->text() + QStringLiteral(" ") + reason);
    m_description->show();
}

FieldGroup::FieldGroup(const QString& title, const QString& icon, QWidget* parent) : QFrame(parent) {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(12, 10, 12, 12);
    v->setSpacing(10);
    m_head = new QHBoxLayout;
    m_head->setContentsMargins(0, 0, 0, 0);
    m_head->setSpacing(6);
    if (!icon.isEmpty()) m_head->addWidget(new IconView(icon, 14, "2"), 0, Qt::AlignVCenter);
    m_title = makeLabel(title, 13, QFont::DemiBold, "1");
    m_head->addWidget(m_title, 0, Qt::AlignVCenter);
    m_head->addStretch(1);
    if (!title.isEmpty() || !icon.isEmpty()) v->addLayout(m_head);
    else m_title->hide();
    m_body = new QVBoxLayout;
    m_body->setContentsMargins(0, 0, 0, 0);
    m_body->setSpacing(10);
    v->addLayout(m_body);
}

void FieldGroup::addHeaderWidget(QWidget* w) { m_head->addWidget(w, 0, Qt::AlignVCenter); }

QWidget* FieldGroup::addRow(const QString& label, QWidget* control, const QString& tip) {
    auto* row = new QWidget;
    auto* h = new QHBoxLayout(row);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(10);
    auto* name = makeLabel(label, 12, QFont::Medium, "2");
    if (!tip.isEmpty()) {
        name->setToolTip(tip);
        if (control->toolTip().isEmpty()) control->setToolTip(tip);
    }
    h->addWidget(name, 1);
    h->addWidget(control, 0, Qt::AlignRight | Qt::AlignVCenter);
    m_body->addWidget(row);
    return row;
}

QLabel* FieldGroup::addNote(const QString& text) {
    auto* note = makeLabel(text, 11, QFont::Normal, "3", true);
    m_body->addWidget(note);
    return note;
}

void FieldGroup::addDivider() { m_body->addWidget(new Divider); }

void FieldGroup::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    roundRect(p, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 9, withAlpha(t.raised, t.dark ? 0.30 : 0.55), t.border);
}
