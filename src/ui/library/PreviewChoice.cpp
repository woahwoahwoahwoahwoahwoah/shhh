#include "PreviewChoice.h"
#include "ui/Theme.h"

#include <QPainter>
#include <QTextLayout>

PreviewChoice::PreviewChoice(const QString& title, const QString& detail, bool current, QWidget* parent)
    : Interactive(parent), m_title(title), m_detail(detail), m_current(current) {
    setFixedSize(kWidth, kHeight);
    setCursor(current ? Qt::ArrowCursor : Qt::PointingHandCursor);
    setFocusPolicy(current ? Qt::NoFocus : Qt::TabFocus);
    setAccessibleName(current ? QStringLiteral("%1, %2, shown now").arg(title, detail) : QStringLiteral("%1, %2").arg(title, detail));
}

void PreviewChoice::paintEvent(QPaintEvent*) {
    QPainter p(this);
    begin(p);
    const Palette& t = Theme::p();
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const double radius = Corner::Row * t.radius;
    const QColor fill = m_current ? withAlpha(t.accent, t.dark ? 0.16 : 0.1) : mix(t.panel, t.hover, m_hover);
    const QColor edge = m_current ? t.accent : mix(t.border, t.borderStrong, m_hover);
    p.setPen(QPen(edge, m_current ? 1.5 : 1.0));
    p.setBrush(fill);
    p.drawRoundedRect(r, radius, radius);
    const QRectF inner = r.adjusted(9, 7, -9, -7);
    const QFont titleFont = uiFont(12, QFont::DemiBold), detailFont = uiFont(11, QFont::Medium);
    const QFontMetricsF tm(titleFont), dm(detailFont);
    const QString tag = m_current ? QStringLiteral("Shown now") : QString();
    double y = inner.top();
    QTextLayout layout(m_title, titleFont);
    layout.beginLayout();
    QStringList lines;
    int start = 0;
    for (int n = 0; n < 2; ++n) {
        QTextLine line = layout.createLine();
        if (!line.isValid()) break;
        line.setLineWidth(inner.width());
        const int end = line.textStart() + line.textLength();
        lines << m_title.mid(start, end - start).trimmed();
        start = end;
    }
    layout.endLayout();
    if (start < m_title.size() && !lines.isEmpty()) lines.last() = tm.elidedText(lines.last() + QChar(0x2026), Qt::ElideRight, inner.width());
    p.setFont(titleFont);
    p.setPen(t.text);
    for (const QString& l : std::as_const(lines)) {
        p.drawText(QRectF(inner.left(), y, inner.width(), tm.height()), Qt::AlignLeft | Qt::AlignTop, l);
        y += tm.height();
    }
    p.setFont(detailFont);
    p.setPen(m_current ? t.accent : t.text3);
    const QString bottom = m_current ? tag : m_detail;
    p.drawText(QRectF(inner.left(), inner.bottom() - dm.height(), inner.width(), dm.height()), Qt::AlignLeft | Qt::AlignBottom,
               dm.elidedText(bottom, Qt::ElideRight, inner.width()));
    drawFocus(p, r, Corner::Row);
}
