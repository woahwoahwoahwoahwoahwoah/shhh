#include "CategoryTabs.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

#include <QHBoxLayout>
#include <QPainter>

namespace {
constexpr int kTabHeight = 38;
constexpr int kIcon = 15;
QFont tabFont(bool on) { return uiFont(13, on ? QFont::DemiBold : QFont::Medium); }
}

CategoryTab::CategoryTab(const QString& text, const QString& icon, QWidget* parent) : Interactive(parent), m_icon(icon) {
    setText(text);
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::TabFocus);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
}

QSize CategoryTab::sizeHint() const {
    const QFontMetrics fm(tabFont(true));
    return {kIcon + 6 + fm.horizontalAdvance(text()) + 28, kTabHeight};
}

QSize CategoryTab::minimumSizeHint() const { return {kIcon + 40, kTabHeight}; }

void CategoryTab::paintEvent(QPaintEvent*) {
    QPainter p(this);
    begin(p);
    const Palette& t = Theme::p();
    const bool on = isChecked();
    const QRectF r = QRectF(rect()).adjusted(1, 3, -1, -3);
    if (!on && m_hover > 0) {
        p.setPen(Qt::NoPen);
        p.setBrush(withAlpha(t.text, 0.05 * m_hover));
        p.drawRoundedRect(r, 6 * t.radius, 6 * t.radius);
    }
    const QString full = text();
    const int split = int(full.indexOf(QStringLiteral("  ")));
    const QString name = split < 0 ? full : full.left(split);
    const QString count = split < 0 ? QString() : full.mid(split + 2);
    const QFont nameFont = tabFont(on), countFont = uiFont(12, QFont::Medium);
    const QFontMetricsF nm(nameFont), cm(countFont);
    const double room = width() - 20.0 - kIcon - 6;
    const double countW = count.isEmpty() ? 0 : cm.horizontalAdvance(count) + 6;
    const bool showCount = !count.isEmpty() && nm.horizontalAdvance(name) + countW <= room;
    const QString shown = nm.elidedText(name, Qt::ElideRight, room - (showCount ? countW : 0));
    const double total = kIcon + 6 + nm.horizontalAdvance(shown) + (showCount ? countW : 0);
    double x = std::max(10.0, (width() - total) / 2);
    const QColor ink = on ? t.text : mix(t.text2, t.text, m_hover);
    if (!m_icon.isEmpty()) Icons::draw(p, m_icon, on ? t.accent : mix(t.text3, t.text2, m_hover), x, (height() - kIcon) / 2.0, kIcon);
    x += kIcon + 6;
    p.setFont(nameFont);
    p.setPen(ink);
    p.drawText(QRectF(x, 0, nm.horizontalAdvance(shown) + 1, height()), Qt::AlignVCenter | Qt::AlignLeft, shown);
    x += nm.horizontalAdvance(shown) + 6;
    if (showCount) {
        p.setFont(countFont);
        p.setPen(on ? t.text2 : t.text3);
        p.drawText(QRectF(x, 0, countW, height()), Qt::AlignVCenter | Qt::AlignLeft, count);
    }
    if (on) {
        p.setPen(Qt::NoPen);
        p.setBrush(t.accent);
        p.drawRoundedRect(QRectF(8, height() - 2.5, width() - 16, 2.5), 1.25, 1.25);
    }
    drawFocus(p, r, 6);
}

CategoryTabs::CategoryTabs(QWidget* parent) : QWidget(parent) {
    m_row = new QHBoxLayout(this);
    m_row->setContentsMargins(0, 0, 0, 0);
    m_row->setSpacing(2);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void CategoryTabs::add(CategoryTab* tab) { m_row->addWidget(tab, 1); }

void CategoryTabs::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(QRectF(0, height() - 1, width(), 1), Theme::p().border);
}
