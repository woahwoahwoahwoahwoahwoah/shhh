#include "Page.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"

#include <QEvent>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QScrollBar>
#include <QVBoxLayout>

Page::Page(const QString& key, const QString& title, const QString& subtitle, int maxWidth, QWidget* parent)
    : SteadyScroll(parent), m_key(key), m_title(title), m_maxWidth(maxWidth) {
    setWidgetResizable(true);
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    viewport()->setAutoFillBackground(false);

    auto* canvas = new QWidget;
    canvas->setAutoFillBackground(false);
    m_outer = new QHBoxLayout(canvas);
    m_outer->setContentsMargins(m_side, Top, m_side, 48);
    auto* column = new QWidget;
    column->setMaximumWidth(maxWidth);
    m_outer->addStretch(1);
    m_outer->addWidget(column, 1000);
    m_outer->addStretch(1);
    setWidget(canvas);

    m_body = new QVBoxLayout(column);
    m_body->setContentsMargins(0, 0, 0, 0);
    m_body->setSpacing(28);
    m_header = new PageHeader("shhh / " + title, title, subtitle);
    m_body->addWidget(m_header);

    m_enter = new Tween(this, [this](double v) { setEnter(v); }, 240);
    connect(m_enter, &Tween::finished, this, [this] {
        setGraphicsEffect(nullptr);
        m_fx = nullptr;
        m_outer->setContentsMargins(m_side, m_top, m_side, m_bottom);
    });
}

void Page::setCompact() {
    m_compact = true;
    m_side = 14;
    m_top = 12;
    m_bottom = 14;
    m_header->hide();
    m_body->setSpacing(10);
    m_outer->setContentsMargins(m_side, m_top, m_side, m_bottom);
    new OverlayScrollBar(this);
}

void Page::finish() { m_body->addStretch(1); }

void Page::setTight() {
    m_bottom = 24;
    m_body->setSpacing(18);
    m_outer->setContentsMargins(m_side, m_top, m_side, m_bottom);
}

void Page::setFull() {
    m_full = true;
    m_side = 20;
    m_top = 16;
    m_bottom = 14;
    m_header->hide();
    m_outer->setStretch(0, 0);
    m_outer->setStretch(2, 0);
    m_outer->setContentsMargins(m_side, m_top, m_side, m_bottom);
}

QVBoxLayout* Page::addFooter() {
    m_footer = new QWidget(this);
    m_footer->setAutoFillBackground(false);
    m_footerRow = new QHBoxLayout(m_footer);
    m_footerRow->setContentsMargins(m_side, 0, m_side, 16);
    auto* column = new QWidget;
    column->setMaximumWidth(m_maxWidth);
    m_footerRow->addStretch(1);
    m_footerRow->addWidget(column, 1000);
    m_footerRow->addStretch(1);
    auto* v = new QVBoxLayout(column);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    m_bottom = 10;
    m_outer->setContentsMargins(m_side, m_top, m_side, m_bottom);
    m_footer->installEventFilter(this);
    return v;
}

void Page::placeFooter() {
    if (!m_footer) return;
    m_footerRow->setContentsMargins(m_side, 0, m_side, 16);
    const int least = std::max(1, width() - verticalScrollBar()->sizeHint().width());
    const int tall = m_footerRow->hasHeightForWidth() ? m_footerRow->totalHeightForWidth(least) : m_footerRow->totalSizeHint().height();
    m_footer->setGeometry(0, height() - tall, viewport()->width(), tall);
    if (tall == m_footerHeight) return;
    m_footerHeight = tall;
    setViewportMargins(0, 0, 0, tall);
}

bool Page::eventFilter(QObject* o, QEvent* e) {
    if (m_footer && o == m_footer && e->type() == QEvent::LayoutRequest) placeFooter();
    return SteadyScroll::eventFilter(o, e);
}

void Page::animateIn() {
    m_fx = new QGraphicsOpacityEffect(this);
    m_fx->setOpacity(0.0);
    setGraphicsEffect(m_fx);
    m_enter->to(0.0, 1.0);
}

void Page::setEnter(double v) {
    if (m_fx) m_fx->setOpacity(v);
    m_outer->setContentsMargins(m_side, int(m_top + 10 * (1 - v)), m_side, m_bottom);
}

void Page::resizeEvent(QResizeEvent* e) {
    QScrollArea::resizeEvent(e);
    if (m_compact) return;
    placeFooter();
    const int side = m_full ? (width() > 760 ? 20 : 12) : width() > 760 ? 40 : width() > 560 ? 24 : 16;
    if (side != m_side) {
        m_side = side;
        const QMargins m = m_outer->contentsMargins();
        m_outer->setContentsMargins(side, m.top(), side, m.bottom());
        placeFooter();
    }
}
