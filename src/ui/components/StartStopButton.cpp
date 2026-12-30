#include "StartStopButton.h"
#include "ui/Glass.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>

namespace {
constexpr double kStartCorner = 8;
}

StartStopButton::StartStopButton(QWidget* parent) : Interactive(parent) {
    setFixedSize(200, 56);
    setFocusPolicy(Qt::StrongFocus);
    setAccessibleName("Start");
}

void StartStopButton::setWords(const QString& start, const QString& stop) {
    m_start = start;
    m_stop = stop;
    setAccessibleName(m_active ? m_stop : m_start);
    update();
}

void StartStopButton::setMark(const QString& icon) {
    m_mark = icon;
    update();
}

void StartStopButton::setActive(bool on) {
    if (on == m_active) return;
    m_active = on;
    setAccessibleName(on ? m_stop : m_start);
    update();
}

void StartStopButton::setCaption(const QString& c) {
    if (c == m_caption) return;
    m_caption = c;
    update();
}

void StartStopButton::setActiveCaption(const QString& c) {
    if (c == m_activeCaption) return;
    m_activeCaption = c;
    update();
}

void StartStopButton::setPaused(bool on) {
    if (on == m_paused) return;
    m_paused = on;
    update();
}

void StartStopButton::paintEvent(QPaintEvent*) {
    QPainter p(this);
    begin(p);
    const Palette& t = Theme::p();
    const double lift = m_active ? 0.0 : isDown() ? 0.5 : -1.0 * m_hover;
    const QRectF body = QRectF(0, 3, width() - 2, height() - 9).translated(0, lift);
    const double corner = kStartCorner * t.radius;

    const Glass& glass = Glass::instance();
    if (glass.active()) {
        p.setPen(Qt::NoPen);
        for (int i = 0; i < 4; ++i) {
            p.setBrush(withAlpha(Qt::black, (t.dark ? 0.10 : 0.05) * (0.6 + 0.4 * m_hover)));
            p.drawRoundedRect(body.adjusted(1 - i * 0.5, 2 + i, -1 + i * 0.5, 1.5 + i * 1.2), corner, corner);
        }
    }

    QColor fg, sub;
    if (!m_active) {
        if (glass.active()) {
            const QColor edge = t.dark ? QColor(Qt::black) : QColor(Qt::white);
            QLinearGradient g(body.topLeft(), body.bottomLeft());
            g.setColorAt(0, glass.pane(mix(t.accent, t.dark ? QColor(Qt::white) : QColor(0x3A, 0x3B, 0x40), 0.10 * m_hover + (t.dark ? 0 : 0.10)), m_hover, t.onAccent));
            g.setColorAt(1, glass.pane(mix(t.accent, edge, t.dark ? 0.11 : 0.0), m_hover, t.onAccent));
            p.setBrush(g);
            p.setPen(QPen(mix(t.accent, edge, 0.18), 1));
            p.drawRoundedRect(body.adjusted(0.5, 0.5, -0.5, -0.5), corner, corner);
            p.save();
            p.setClipRect(QRectF(body.left(), body.top(), body.width(), 7));
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor(255, 255, 255, t.dark ? 120 : 60), 1));
            p.drawRoundedRect(body.adjusted(1, 1, -1, -1), corner - 1, corner - 1);
            p.restore();
            if (m_hover > 0.01) {
                QPainterPath clip;
                clip.addRoundedRect(body, corner, corner);
                p.save();
                p.setClipPath(clip);
                const double x = body.left() - 60 + (body.width() + 120) * m_hover;
                QLinearGradient sheen(x - 40, 0, x + 40, 0);
                sheen.setColorAt(0, QColor(255, 255, 255, 0));
                sheen.setColorAt(0.5, QColor(255, 255, 255, t.dark ? 70 : 40));
                sheen.setColorAt(1, QColor(255, 255, 255, 0));
                p.fillRect(body, sheen);
                p.restore();
            }
        } else {
            p.setPen(Qt::NoPen);
            p.setBrush(mix(t.accent, t.dark ? QColor(Qt::black) : QColor(Qt::white), isDown() ? 0.18 : 0.10 * m_hover));
            p.drawRoundedRect(body, corner, corner);
        }
        fg = t.onAccent;
        sub = withAlpha(t.onAccent, 0.6);
    } else {
        p.setBrush(Glass::instance().pane(mix(t.raised, t.hover, m_hover), m_hover));
        p.setPen(QPen(mix(t.borderStrong, t.borderHover, m_hover), 1));
        p.drawRoundedRect(body.adjusted(0.5, 0.5, -0.5, -0.5), corner, corner);
        fg = t.text;
        sub = t.text2;
    }
    drawFocus(p, body, kStartCorner, m_active ? QColor() : t.accent);

    const QPointF c(body.left() + 24, body.center().y());
    if (m_active) {
        p.setPen(Qt::NoPen);
        p.setBrush(fg);
        p.drawRoundedRect(QRectF(c.x() - 6, c.y() - 6, 12, 12), 2, 2);
    } else if (!m_mark.isEmpty()) {
        Icons::draw(p, m_mark, fg, c.x() - 10, c.y() - 10, 20, 1.7);
    } else {
        QPainterPath triangle;
        triangle.moveTo(c.x() - 5, c.y() - 7.5);
        triangle.lineTo(c.x() + 7.5, c.y());
        triangle.lineTo(c.x() - 5, c.y() + 7.5);
        triangle.closeSubpath();
        p.setPen(QPen(fg, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(fg);
        p.drawPath(triangle);
    }

    const double tx = c.x() + 22;
    const QFont title = uiFont(15, QFont::DemiBold);
    const QFont small = uiFont(11, QFont::Medium);
    p.setFont(title);
    p.setPen(fg);
    p.drawText(QRectF(tx, body.top() + 8, body.right() - tx - 12, 20), Qt::AlignLeft | Qt::AlignVCenter,
               m_active ? m_stop : m_start);
    p.setFont(small);
    p.setPen(sub);
    const QString caption = m_active ? (m_paused ? QStringLiteral("Paused") : m_activeCaption) : m_caption;
    p.drawText(QRectF(tx, body.top() + 26, body.right() - tx - 12, 16), Qt::AlignLeft | Qt::AlignVCenter,
               QFontMetrics(small).elidedText(caption, Qt::ElideRight, int(body.right() - tx - 12)));
}
