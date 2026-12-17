#include "KeyboardView.h"
#include "core/audio/Transcription.h"   // noteName
#include "ui/Theme.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

using Video::Keyboard;

QColor handColor(int hand) {
    static const QColor colors[] = {QColor(0x4C, 0xC9, 0xF0), QColor(0xFF, 0x7A, 0xB6), QColor(0xFF, 0xC8, 0x57), QColor(0x7B, 0xE4, 0x95),
                                    QColor(0xB7, 0x9C, 0xFF), QColor(0xFF, 0x9B, 0x54), QColor(0x5E, 0xE0, 0xD0), QColor(0xF2, 0x6D, 0x6D)};
    return colors[std::max(0, hand) % 8];
}

KeyboardView::KeyboardView(bool editable, QWidget* parent) : QWidget(parent), m_editable(editable) {
    setMouseTracking(true);
    setFocusPolicy(editable ? Qt::StrongFocus : Qt::NoFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setAccessibleName(editable ? QStringLiteral("The video's picture with its keys' points") : QStringLiteral("The video's picture"));
}

void KeyboardView::setPicture(const QImage& image, double seconds) {
    const bool first = m_image.isNull();
    m_image = image;
    m_seconds = seconds;
    m_message.clear();
    if (first || m_part.isEmpty()) { m_fitKeyboard ? showKeyboard() : showAll(); }
    look();
    update();
}

void KeyboardView::setMessage(const QString& text) {
    m_message = text;
    if (!text.isEmpty()) { m_image = QImage(); m_part = QRectF(); m_lit.clear(); }
    update();
}

void KeyboardView::setKeyboard(const Keyboard& k) {
    m_keyboard = k;
    if (m_selected >= 0 && !k.contains(m_selected)) select(-1);
    if (m_part.isEmpty()) showAll();
    else if (m_fitKeyboard && m_grip.grip == Grip::None) showKeyboard();
    look();
    update();
}

void KeyboardView::setRest(const QImage& rest) { m_rest = rest; look(); update(); }
void KeyboardView::setShowKeys(bool on) { m_showKeys = on; update(); }
void KeyboardView::setNotes(const QHash<int, int>& sounding) { if (sounding == m_notes) return; m_notes = sounding; update(); }

void KeyboardView::select(int midi) {
    if (midi == m_selected) return;
    m_selected = midi;
    emit selectionChanged(midi);
    update();
}

void KeyboardView::setPicking(bool on) {
    m_picking = on;
    setCursor(on ? Qt::CrossCursor : Qt::ArrowCursor);
    update();
}

void KeyboardView::look() {
    if (!m_editable) return;
    const QVector<Video::Lit> before = m_lit;
    m_lit = m_image.isNull() || !m_keyboard.isValid() ? QVector<Video::Lit>() : Video::litIn(m_image, m_rest, m_keyboard);
    bool same = before.size() == m_lit.size();
    for (int i = 0; same && i < m_lit.size(); ++i) same = before[i].midi == m_lit[i].midi && before[i].hand == m_lit[i].hand;
    if (!same) emit litChanged();
}

// ==================================================================== where
QRectF KeyboardView::target() const {
    const QRectF all = QRectF(rect()).adjusted(1, 1, -1, -1);
    if (m_part.isEmpty()) return all;
    const double scale = std::min(all.width() / m_part.width(), all.height() / m_part.height());
    const QSizeF size(m_part.width() * scale, m_part.height() * scale);
    return {all.center().x() - size.width() / 2, all.center().y() - size.height() / 2, size.width(), size.height()};
}

// (A pixel's middle is its whole number: pixel 3 is drawn from 3 to 4, its middle at 3.5.)
QPointF KeyboardView::toWidget(const QPointF& v) const {
    const QRectF t = target();
    const double s = m_part.width() > 0 ? t.width() / m_part.width() : 1;
    return {t.left() + (v.x() + 0.5 - m_part.left()) * s, t.top() + (v.y() + 0.5 - m_part.top()) * s};
}

QPointF KeyboardView::toVideo(const QPointF& w) const {
    const QRectF t = target();
    const double s = t.width() > 0 ? m_part.width() / t.width() : 1;
    return {(w.x() - t.left()) * s + m_part.left() - 0.5, (w.y() - t.top()) * s + m_part.top() - 0.5};
}

double KeyboardView::zoom() const { return m_part.isEmpty() || m_keyboard.picture.isEmpty() ? 1 : m_keyboard.picture.width() / m_part.width(); }

void KeyboardView::clampView() {
    const QSizeF all = m_keyboard.picture;
    if (all.isEmpty()) return;
    m_part.setWidth(std::min(m_part.width(), all.width()));
    m_part.setHeight(std::min(m_part.height(), all.height()));
    m_part.moveLeft(std::clamp(m_part.left(), 0.0, all.width() - m_part.width()));
    m_part.moveTop(std::clamp(m_part.top(), 0.0, all.height() - m_part.height()));
}

void KeyboardView::showAll() {
    m_fitKeyboard = false;
    const QSize size = m_keyboard.picture.isEmpty() ? m_image.size() : m_keyboard.picture;
    m_part = QRectF(QPointF(0, 0), QSizeF(size));
    update();
}

void KeyboardView::showKeyboard() {
    if (m_keyboard.picture.isEmpty()) return;
    m_fitKeyboard = true;
    const double shape = height() > 0 && width() > 0 ? double(height()) / width() : 0.5;
    const double w = std::min<double>(m_keyboard.picture.width(), (m_keyboard.right - m_keyboard.left) * 1.04), tall = std::max(8.0, (m_keyboard.bottom - m_keyboard.top) * 1.35);
    m_part = QRectF(0, 0, w, std::max(tall, w * shape));
    m_part.moveCenter({(m_keyboard.left + m_keyboard.right) / 2, (m_keyboard.top + m_keyboard.bottom) / 2 - 0.08 * m_part.height()});
    clampView();
    update();
}

void KeyboardView::zoomBy(double factor, const QPointF& around) {
    if (m_keyboard.picture.isEmpty() || m_part.isEmpty()) return;
    m_fitKeyboard = false;
    const QPointF keep = toVideo(around);
    const double smallest = std::max(24.0, 6 * m_keyboard.whiteWidth());
    const double w = std::clamp(m_part.width() / factor, std::min<double>(smallest, m_keyboard.picture.width()), double(m_keyboard.picture.width()));
    const double f = m_part.width() / w;
    // The shown part keeps the widget's shape once it's closer than the whole picture.
    double h = m_part.height() / f;
    if (w < m_keyboard.picture.width() - 0.5 && width() > 0) h = std::min<double>(m_keyboard.picture.height(), w * height() / width());
    else if (w >= m_keyboard.picture.width() - 0.5) h = m_keyboard.picture.height();
    const QRectF before = m_part;
    m_part = QRectF(keep.x() - (keep.x() - before.left()) * w / before.width(), keep.y() - (keep.y() - before.top()) * h / before.height(), w, h);
    clampView();
    update();
}

void KeyboardView::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    if (m_fitKeyboard) showKeyboard();
}

// =================================================================== drawing
QLineF KeyboardView::line(double y) const {
    const double a = std::tan(m_keyboard.angle * 3.14159265358979 / 180), x0 = m_keyboard.left + 0.5 * m_keyboard.whiteWidth();
    return {toWidget({m_keyboard.left, y + (m_keyboard.left - x0) * a}), toWidget({m_keyboard.right, y + (m_keyboard.right - x0) * a})};
}

void KeyboardView::paintEvent(QPaintEvent*) {
    const Palette& t = Theme::p();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QPainterPath frame;
    frame.addRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 10, 10);
    p.setClipPath(frame);
    p.fillRect(rect(), t.dark ? QColor(8, 9, 11) : QColor(28, 30, 34));
    if (m_image.isNull() || m_part.isEmpty()) {
        p.setPen(QColor(210, 214, 222));
        p.setFont(uiFont(13));
        p.drawText(rect().adjusted(20, 0, -20, 0), Qt::AlignCenter | Qt::TextWordWrap, m_message);
        p.setClipping(false);
        p.setPen(QPen(t.border, 1));
        p.drawPath(frame);
        return;
    }
    const QRectF to = target();
    const QSize whole = m_keyboard.picture.isEmpty() ? m_image.size() : m_keyboard.picture;
    const double sx = double(m_image.width()) / whole.width(), sy = double(m_image.height()) / whole.height();
    p.setRenderHint(QPainter::SmoothPixmapTransform, to.width() / m_part.width() < 4);   // (far in, pixels are what's of interest)
    p.drawImage(to, m_image, QRectF(m_part.left() * sx, m_part.top() * sy, m_part.width() * sx, m_part.height() * sy));

    const bool keys = m_showKeys && m_keyboard.isValid();
    if (keys) {
        p.save();
        p.setClipRect(to, Qt::IntersectClip);
        const double s = to.width() / m_part.width(), white = m_keyboard.whiteWidth() * s;
        const double a = m_keyboard.angle;
        const QPointF pivot = toWidget({m_keyboard.left + 0.5 * m_keyboard.whiteWidth(), m_keyboard.whiteY});
        // Outlines: white keys first, black ones over them.
        p.save();
        p.translate(pivot);
        p.rotate(a);
        p.translate(-pivot);
        const auto outline = [&](int midi) {
            const QRectF k = m_keyboard.key(midi);
            return QRectF(toWidget(k.topLeft() - QPointF(0.5, 0.5)), toWidget(k.bottomRight() - QPointF(0.5, 0.5)));
        };
        QHash<int, int> lit = m_notes;
        if (m_editable) for (const Video::Lit& l : m_lit) lit.insert(l.midi, l.hand);
        for (int pass = 0; pass < 2; ++pass)
            for (int midi = m_keyboard.first; midi <= m_keyboard.last; ++midi) {
                if (Video::isBlack(midi) != (pass == 1)) continue;
                const QRectF r = outline(midi);
                const auto it = lit.constFind(midi);
                if (it != lit.constEnd()) {
                    QColor c = handColor(*it);
                    c.setAlpha(m_editable ? 70 : 120);
                    p.fillRect(r, c);
                }
                if (midi == m_selected) p.fillRect(r, QColor(255, 255, 255, 60));
                const bool c = midi % 12 == 0;
                QColor edge = pass == 1 ? QColor(90, 220, 255, 190) : c ? QColor(255, 170, 60, 230) : QColor(255, 90, 160, 150);
                if (!m_editable) edge.setAlpha(edge.alpha() / 2);
                p.setPen(QPen(edge, midi == m_selected ? 2 : 1));
                p.setBrush(Qt::NoBrush);
                p.drawRect(r);
            }
        // Which C is which, above the keys (every octave's, where there's room).
        p.setFont(uiFont(10, QFont::DemiBold));
        const QFontMetrics fm(p.font());
        for (int midi = m_keyboard.first; midi <= m_keyboard.last; ++midi) {
            const bool end = midi == m_keyboard.first || midi == m_keyboard.last;
            if (midi % 12 != 0 && !end && !(lit.contains(midi) && white > 22)) continue;
            if (end && midi % 12 != 0 && white * 2 < fm.horizontalAdvance(QStringLiteral("A0")) + 6) continue;
            const QString name = Audio::noteName(midi);
            const QRectF r = outline(midi);
            QRectF tag(0, 0, fm.horizontalAdvance(name) + 8, fm.height() + 2);
            tag.moveCenter({r.center().x(), r.top() - tag.height() / 2 - 4});
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0, 0, 0, 170));
            p.drawRoundedRect(tag, 4, 4);
            p.setPen(midi % 12 == 0 ? QColor(255, 190, 100) : QColor(235, 238, 244));
            p.drawText(tag, Qt::AlignCenter, name);
        }
        p.restore();
        if (m_editable) {
            // The heights they're looked at, with a grip at the right, and the ends.
            const auto grip = [&](const QPointF& at, const QColor& c, bool hot, bool upright) {
                QRectF g(0, 0, upright ? 8 : 22, upright ? 22 : 8);
                g.moveCenter(at);
                p.setPen(QPen(QColor(0, 0, 0, 170), 1));
                p.setBrush(hot ? c.lighter(125) : c);
                p.drawRoundedRect(g, 4, 4);
            };
            const auto hot = [&](Grip g) { return m_hover.grip == g || m_grip.grip == g; };
            const QColor blue(90, 220, 255), pink(255, 110, 170), bright(240, 242, 246);
            for (const auto& [g, y, c] : {std::tuple{Grip::White, m_keyboard.whiteY, pink}, std::tuple{Grip::Black, m_keyboard.blackY, blue}}) {
                const QLineF l = line(y);
                QColor soft = c;
                soft.setAlpha(hot(g) ? 230 : 90);
                p.setPen(QPen(soft, hot(g) ? 2 : 1, Qt::DashLine));
                p.drawLine(l);
                grip(l.pointAt(0.985), c, hot(g), false);
                grip(l.pointAt(0.015), c, hot(g), false);
            }
            const QLineF topLine = line(m_keyboard.top), bottomLine = line(m_keyboard.bottom);
            grip(topLine.center(), bright, hot(Grip::Top), false);
            grip(bottomLine.center() - QPointF(0, 3), bright, hot(Grip::Bottom), false);
            for (const auto& [g, t01] : {std::pair{Grip::Left, 0.0}, std::pair{Grip::Right, 1.0}}) {
                const QPointF a1 = topLine.pointAt(t01), b1 = bottomLine.pointAt(t01);
                p.setPen(QPen(hot(g) ? QColor(255, 255, 255, 240) : QColor(255, 255, 255, 150), 2));
                p.drawLine(a1, b1);
                grip(QPointF((a1 + b1) / 2) + QPointF(t01 == 0 ? 4 : -4, 0), bright, hot(g), true);
            }
            // The points.
            const double r = std::clamp(white * 0.16, 2.0, 6.0);
            for (int midi = m_keyboard.first; midi <= m_keyboard.last; ++midi) {
                const QPointF at = toWidget(m_keyboard.point(midi));
                const auto it = lit.constFind(midi);
                const bool big = midi == m_selected || (m_hover.grip == Grip::Point && m_hover.midi == midi);
                p.setPen(QPen(QColor(0, 0, 0, 200), 1));
                p.setBrush(it != lit.constEnd() ? handColor(*it) : m_keyboard.moved.contains(midi) ? QColor(255, 210, 90) : QColor(255, 255, 255, 220));
                p.drawEllipse(at, big ? r + 2 : r, big ? r + 2 : r);
            }
        }
        p.restore();
    }
    if (m_picking) {
        const QString text = QStringLiteral("Click a lit key to take its color");
        p.setFont(uiFont(12, QFont::DemiBold));
        QRectF tag(0, 0, QFontMetrics(p.font()).horizontalAdvance(text) + 24, 30);
        tag.moveCenter({width() / 2.0, 26});
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 190));
        p.drawRoundedRect(tag, 8, 8);
        p.setPen(Qt::white);
        p.drawText(tag, Qt::AlignCenter, text);
    }
    p.setClipping(false);
    p.setPen(QPen(hasFocus() && m_editable ? t.borderHover : t.border, 1));
    p.setBrush(Qt::NoBrush);
    p.drawPath(frame);
}

// =================================================================== dragging
int KeyboardView::keyAt(const QPointF& v) const {
    if (!m_keyboard.isValid()) return -1;
    // (As if it weren't turned.)
    const QPointF c(m_keyboard.left + 0.5 * m_keyboard.whiteWidth(), m_keyboard.whiteY);
    const double a = -m_keyboard.angle * 3.14159265358979 / 180;
    const QPointF d = v - c, q(c.x() + d.x() * std::cos(a) - d.y() * std::sin(a) + 0.5, c.y() + d.x() * std::sin(a) + d.y() * std::cos(a) + 0.5);
    for (int pass = 1; pass >= 0; --pass)
        for (int midi = m_keyboard.first; midi <= m_keyboard.last; ++midi) if (Video::isBlack(midi) == (pass == 1) && m_keyboard.key(midi).contains(q)) return midi;
    return -1;
}

KeyboardView::Hit KeyboardView::at(const QPointF& w) const {
    if (m_image.isNull() || m_part.isEmpty()) return {};
    if (!m_editable || !m_showKeys || !m_keyboard.isValid()) return {zoom() > 1.01 ? Grip::Pan : Grip::None, -1};
    // The grips first: they're small.
    const auto near = [&](const QPointF& at, double x, double y) { return std::abs(w.x() - at.x()) <= x && std::abs(w.y() - at.y()) <= y; };
    const QLineF whites = line(m_keyboard.whiteY), blacks = line(m_keyboard.blackY), tops = line(m_keyboard.top), bottoms = line(m_keyboard.bottom);
    if (near(whites.pointAt(0.985), 14, 8) || near(whites.pointAt(0.015), 14, 8)) return {Grip::White, -1};
    if (near(blacks.pointAt(0.985), 14, 8) || near(blacks.pointAt(0.015), 14, 8)) return {Grip::Black, -1};
    if (near((tops.pointAt(0) + bottoms.pointAt(0)) / 2 + QPointF(4, 0), 8, 15)) return {Grip::Left, -1};
    if (near((tops.pointAt(1) + bottoms.pointAt(1)) / 2 - QPointF(4, 0), 8, 15)) return {Grip::Right, -1};
    if (near(tops.center(), 15, 8)) return {Grip::Top, -1};
    if (near(bottoms.center() - QPointF(0, 3), 15, 8)) return {Grip::Bottom, -1};
    int best = -1;
    double nearest = 8;
    for (int midi = m_keyboard.first; midi <= m_keyboard.last; ++midi)
        if (const double d = QLineF(toWidget(m_keyboard.point(midi)), w).length(); d < nearest) { nearest = d; best = midi; }
    if (best >= 0) return {Grip::Point, best};
    // Anywhere along the ends.
    if (w.y() > tops.pointAt(0).y() - 4 && w.y() < bottoms.pointAt(0).y() + 4 && std::abs(w.x() - tops.pointAt(0).x()) < 5) return {Grip::Left, -1};
    if (w.y() > tops.pointAt(1).y() - 4 && w.y() < bottoms.pointAt(1).y() + 4 && std::abs(w.x() - tops.pointAt(1).x()) < 5) return {Grip::Right, -1};
    if (const int key = keyAt(toVideo(w)); key >= 0) return {Grip::Whole, key};
    return {zoom() > 1.01 ? Grip::Pan : Grip::None, -1};
}

static Qt::CursorShape shapeFor(int grip) {
    switch (grip) {
    case 1: case 2: return Qt::SizeHorCursor;
    case 3: case 4: case 5: case 6: return Qt::SizeVerCursor;
    case 7: return Qt::PointingHandCursor;
    case 8: return Qt::SizeAllCursor;
    case 9: return Qt::OpenHandCursor;
    default: return Qt::ArrowCursor;
    }
}

void KeyboardView::mousePressEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton && e->button() != Qt::MiddleButton) return;
    if (m_editable) setFocus(Qt::MouseFocusReason);
    if (m_picking && e->button() == Qt::LeftButton) {
        const QPointF v = toVideo(e->position());
        const int key = keyAt(v);
        if (key >= 0 && !m_image.isNull()) {
            const QRgb c = Video::colorAt(m_image, m_keyboard, v, std::max(1.0, 0.12 * m_keyboard.whiteWidth()));
            setPicking(false);
            emit colorPicked(key, QColor(c));
        }
        return;
    }
    m_grip = e->button() == Qt::MiddleButton ? Hit{Grip::Pan, -1} : at(e->position());
    m_moved = false;
    m_before = m_keyboard;
    m_partBefore = m_part;
    m_from = m_grip.grip == Grip::Pan ? e->position() : toVideo(e->position());
    if (m_grip.grip == Grip::Pan) setCursor(Qt::ClosedHandCursor);
    if (m_editable) {
        if (m_grip.grip == Grip::Point || m_grip.grip == Grip::Whole) select(m_grip.midi);
        else if (m_grip.grip == Grip::Pan || m_grip.grip == Grip::None) select(-1);
    }
    update();
}

void KeyboardView::drag(const QPointF& w) {
    if (m_grip.grip == Grip::Pan) {
        const double s = target().width() / m_partBefore.width();
        m_part = m_partBefore.translated((m_from - w) / s);
        m_fitKeyboard = false;
        clampView();
        update();
        return;
    }
    const QPointF d = toVideo(w) - m_from;
    if (!m_moved && QLineF(toWidget(m_from), w).length() < 3) return;   // (a click, not a drag)
    m_moved = true;
    Keyboard k = m_before;
    const double h = k.picture.height() - 1, least = 2.6 * k.whites();
    const auto y = [h](double v) { return std::clamp(v, 0.0, h); };
    switch (m_grip.grip) {
    case Grip::Left: k.left = std::min(k.left + d.x(), k.right - least); break;
    case Grip::Right: k.right = std::max(k.right + d.x(), k.left + least); break;
    case Grip::White: k.whiteY = y(k.whiteY + d.y()); break;
    case Grip::Black: k.blackY = y(k.blackY + d.y()); break;
    case Grip::Top:
    case Grip::Bottom: {
        // The heights between keep their share.
        const double top = m_grip.grip == Grip::Top ? std::clamp(k.top + d.y(), 0.0, k.bottom - 6) : k.top;
        const double bottom = m_grip.grip == Grip::Bottom ? std::clamp(k.bottom + d.y(), k.top + 6, h + 1) : k.bottom;
        const double f = (bottom - top) / std::max(1.0, k.bottom - k.top), from = k.top;
        for (double* v : {&k.blackBottom, &k.whiteY, &k.blackY}) *v = y(top + (*v - from) * f);
        k.top = top;
        k.bottom = bottom;
        break;
    }
    case Grip::Point: k.moved[m_grip.midi] = m_before.moved.value(m_grip.midi) + d; break;
    case Grip::Whole:
        k.left += d.x();
        k.right += d.x();
        for (double* v : {&k.top, &k.blackBottom, &k.bottom}) *v += d.y();
        k.whiteY = y(k.whiteY + d.y());
        k.blackY = y(k.blackY + d.y());
        break;
    default: return;
    }
    m_keyboard = k;
    look();
    update();
    emit editing();
}

void KeyboardView::mouseMoveEvent(QMouseEvent* e) {
    if (m_grip.grip != Grip::None && (e->buttons() & (Qt::LeftButton | Qt::MiddleButton))) { drag(e->position()); return; }
    const Hit h = at(e->position());
    if (h.grip != m_hover.grip || h.midi != m_hover.midi) { m_hover = h; update(); }
    if (!m_picking) setCursor(shapeFor(int(h.grip)));
}

void KeyboardView::mouseReleaseEvent(QMouseEvent* e) {
    if (m_grip.grip == Grip::None) return;
    const bool changed = m_moved && m_grip.grip != Grip::Pan;
    m_grip = Hit{};
    m_moved = false;
    setCursor(m_picking ? Qt::CrossCursor : shapeFor(int(at(e->position()).grip)));
    update();
    if (changed) emit edited();
}

void KeyboardView::leaveEvent(QEvent*) {
    m_hover = Hit{};
    update();
}

void KeyboardView::wheelEvent(QWheelEvent* e) {
    if (!(e->modifiers() & Qt::ControlModifier)) { e->ignore(); return; }   // (the page scrolls)
    zoomBy(std::pow(1.0015, e->angleDelta().y()), e->position());
    e->accept();
}

void KeyboardView::keyPressEvent(QKeyEvent* e) {
    const double by = e->modifiers() & Qt::ShiftModifier ? 5 : e->modifiers() & Qt::ControlModifier ? 0.25 : 1;
    QPointF d;
    if (e->key() == Qt::Key_Left) d = {-by, 0};
    else if (e->key() == Qt::Key_Right) d = {by, 0};
    else if (e->key() == Qt::Key_Up) d = {0, -by};
    else if (e->key() == Qt::Key_Down) d = {0, by};
    else if (e->key() == Qt::Key_Escape && (m_picking || m_selected >= 0)) { if (m_picking) setPicking(false); else select(-1); return; }
    else if (e->key() == Qt::Key_Delete && m_keyboard.moved.contains(m_selected)) { m_keyboard.moved.remove(m_selected); look(); update(); emit edited(); return; }
    if (d.isNull() || !m_editable || m_image.isNull()) { QWidget::keyPressEvent(e); return; }
    // The key picked out, or the whole keyboard, by a pixel (Shift: five; Ctrl: a quarter).
    if (m_selected >= 0) m_keyboard.moved[m_selected] += d;
    else {
        m_keyboard.left += d.x();
        m_keyboard.right += d.x();
        const double h = m_keyboard.picture.height() - 1;
        for (double* v : {&m_keyboard.top, &m_keyboard.blackBottom, &m_keyboard.bottom}) *v += d.y();
        for (double* v : {&m_keyboard.whiteY, &m_keyboard.blackY}) *v = std::clamp(*v + d.y(), 0.0, h);
    }
    look();
    update();
    emit edited();
}

QString KeyboardView::say(int midi) const {
    const QPointF p = m_keyboard.point(midi);
    QString text = QStringLiteral("%1 · looked at %2, %3").arg(Audio::noteName(midi)).arg(std::lround(p.x())).arg(std::lround(p.y()));
    if (m_keyboard.moved.contains(midi)) text += QStringLiteral(" · moved by you or by Auto Adjustment (Delete puts it back)");
    for (const Video::Lit& l : m_lit) if (l.midi == midi) text += QStringLiteral(" · lit now, %1% clearly").arg(std::lround(l.clear * 100));
    return text;
}

bool KeyboardView::event(QEvent* e) {
    if (e->type() == QEvent::ToolTip && m_editable) {
        auto* h = static_cast<QHelpEvent*>(e);
        const Hit hit = at(h->pos());
        QString text;
        switch (hit.grip) {
        case Grip::Left: text = QStringLiteral("Where the lowest key, %1, starts").arg(Audio::noteName(m_keyboard.first)); break;
        case Grip::Right: text = QStringLiteral("Where the highest key, %1, ends").arg(Audio::noteName(m_keyboard.last)); break;
        case Grip::White: text = QStringLiteral("How high white keys are looked at"); break;
        case Grip::Black: text = QStringLiteral("How high black keys are looked at"); break;
        case Grip::Top: text = QStringLiteral("Where the keys start (notes fall to here)"); break;
        case Grip::Bottom: text = QStringLiteral("Where the white keys end"); break;
        case Grip::Point: text = say(hit.midi) + QStringLiteral("\nDrag to move just this point"); break;
        case Grip::Whole: text = say(hit.midi) + QStringLiteral("\nDrag to move the whole keyboard"); break;
        default: break;
        }
        if (text.isEmpty()) QToolTip::hideText(); else QToolTip::showText(h->globalPos(), text, this);
        return true;
    }
    return QWidget::event(e);
}
