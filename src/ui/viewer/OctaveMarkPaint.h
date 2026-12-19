#pragma once
#include "core/OctaveMarks.h"
#include "ui/Theme.h"
#include "ui/components/Controls.h"
#include <QFontMetricsF>
#include <QPainter>

namespace OctaveMarks {

inline QFont superscriptFont(double textPx) { return uiFont(int(std::round(std::max(7.0, textPx * 0.6))), QFont::DemiBold); }

inline double superscriptWidth(int offset, double textPx) {
    const QString text = label(offset);
    return text.isEmpty() ? 0.0 : std::ceil(QFontMetricsF(superscriptFont(textPx)).horizontalAdvance(text) + 2.0);
}

inline void superscript(QPainter& p, double x, double baseline, int offset, double textPx, const QColor& color) {
    const QString text = label(offset);
    if (text.isEmpty()) return;
    p.save();
    p.setRenderHint(QPainter::TextAntialiasing);
    p.setFont(superscriptFont(textPx));
    p.setPen(color);
    p.drawText(QPointF(x + 1.0, baseline - textPx * 0.42), text);
    p.restore();
}

}
