#include "PianoPainter.h"
#include "ViewerStyle.h"
#include "core/Notation.h"
#include "ui/SheetEditor.h"
#include "ui/Theme.h"

#include <QFontMetricsF>
#include <QLinearGradient>
#include <QPaintDevice>
#include <QPainter>
#include <QRadialGradient>
#include <algorithm>
#include <cmath>

PianoLayout PianoLayout::make(int lo, int hi, double left, double width) {
    PianoLayout l;
    const int lowest = Notation::kPianoLowest - Notation::kMidiOffset, highest = Notation::kPianoHighest - Notation::kMidiOffset;
    lo = std::clamp(lo, lowest, highest);
    hi = std::clamp(hi, lo, highest);
    if (Notation::isSharp(lo) && lo > lowest) --lo;
    if (Notation::isSharp(hi) && hi < highest) ++hi;
    l.lo = lo;
    l.hi = hi;
    l.left = left;
    l.width = width;
    int whites = 0;
    for (int p = lo; p <= hi; ++p) whites += !Notation::isSharp(p);
    l.whiteW = width / std::max(1, whites);
    l.blackW = l.whiteW * 0.58;
    l.m_x.resize(hi - lo + 1);
    double x = left;
    for (int p = lo; p <= hi; ++p) {
        if (Notation::isSharp(p)) {
            l.m_x[p - lo] = x - l.blackW / 2;
        } else {
            l.m_x[p - lo] = x;
            x += l.whiteW;
        }
    }
    return l;
}

double PianoLayout::x(int pitch) const { return contains(pitch) ? m_x[pitch - lo] : left; }
double PianoLayout::w(int pitch) const { return Notation::isSharp(pitch) ? blackW : whiteW; }

namespace PianoKeys {
Faces faces(int keyColors, const QColor& ownWhite, const QColor& ownBlack) {
    const Palette& t = Theme::p();
    Faces c;
    if (keyColors == PianoLook::Dark)
        c = {QColor(0x16, 0x16, 0x18), QColor(0x06, 0x06, 0x07), QColor(0x36, 0x36, 0x3B), QColor(0x03, 0x03, 0x04)};
    else if (keyColors == PianoLook::Classic)
        c = {QColor(0xF6, 0xF3, 0xEA), QColor(0x19, 0x19, 0x1C), QColor(0x8F, 0x8B, 0x82), QColor(0x0E, 0x0E, 0x10)};
    else if (t.dark) c = {mix(t.text, t.panel, 0.10), mix(t.bg, Qt::black, 0.35), mix(t.borderStrong, t.text3, 0.4), mix(t.bg, Qt::black, 0.5)};
    else c = {mix(Qt::white, t.sheet, 0.4), mix(t.text, t.sheet, 0.10), t.borderHover, mix(t.text, t.sheet, 0.35)};
    if (ownWhite.isValid()) c.white = ownWhite;
    if (ownBlack.isValid()) c.black = ownBlack;
    return c;
}

QColor visibleOn(const QColor& light, const QColor& key) {
    constexpr double kMinContrast = 1.9;
    if (Theme::contrast(light, key) >= kMinContrast) return light;
    const bool lightKey = key.lightnessF() >= 0.5;
    QColor c = light.toHsl();
    for (int i = 0; i < 14 && Theme::contrast(c, key) < kMinContrast; ++i) {
        float h, sat, l, a;
        c.getHslF(&h, &sat, &l, &a);
        if (h < 0) h = 0;
        c.setHslF(h, sat, std::clamp(l + (lightKey ? -0.06f : 0.06f), 0.0f, 1.0f), a);
    }
    return c.toRgb();
}

QColor inkOn(const QColor& bg) {
    static const QColor dark(0x0E, 0x12, 0x10);
    return Theme::contrast(bg, dark) >= Theme::contrast(bg, Qt::white) ? dark : QColor(Qt::white);
}

QString keyName(int pitch) { return Notation::midiName(pitch + Notation::kMidiOffset); }
}

namespace {
using PianoKeys::Faces;
using PianoKeys::inkOn;

bool isDark(const QColor& c) { return c.lightnessF() < 0.5; }

const Palette& likeThis(bool dark) {
    const Palette& now = Theme::p();
    if (now.dark == dark) return now;
    const Palette* other = Theme::instance().find(dark ? QStringLiteral("midnight") : QStringLiteral("white"));
    return other ? *other : now;
}

Faces facesOf(const PianoLook& look) {
    Faces c = PianoKeys::faces(look.keyColors, look.whiteKeys, look.blackKeys);
    if (look.keyStyle == PianoLook::Neon) {
        c.bed = QColor(0x04, 0x04, 0x05);
        c.white = mix(c.bed, look.whiteKeys.isValid() ? look.whiteKeys : QColor(Qt::white), 0.07);
        c.black = mix(c.bed, look.blackKeys.isValid() ? look.blackKeys : QColor(Qt::black), 0.4);
    }
    return c;
}

double glowStrength(const PianoLook& look) { return look.glow ? 0.78 * std::pow(look.glowIntensity / 100.0, 0.85) : 0.0; }
double glowSpread(const PianoLook& look, const PianoLayout& L) { return (6.0 + 16.0 * look.glowIntensity / 100.0) * std::clamp(L.whiteW / 27.0, 0.45, 1.5); }

void smoothFade(QLinearGradient& g, const QColor& c, double alpha) {
    for (const double at : {0.0, 0.12, 0.25, 0.4, 0.55, 0.7, 0.85, 1.0}) {
        const double rest = 1.0 - at;
        g.setColorAt(at, withAlpha(c, std::clamp(alpha * rest * rest * (0.45 + 0.55 * rest), 0.0, 1.0)));
    }
}

QFont gray(QFont f) {
    f.setStyleStrategy(QFont::StyleStrategy(QFont::PreferAntialias | QFont::NoSubpixelAntialias));
    return f;
}

struct KeyPaint {
    const PianoLayout& L;
    QRectF area;
    const PianoLook& look;
    Faces c;
    double top = 0, h = 0, bh = 0, radius = 0, depth = 1;
    KeyPaint(const PianoLayout& layout, const QRectF& a, const PianoLook& l) : L(layout), area(a), look(l), c(facesOf(l)) {
        top = area.top() + 3;
        h = area.bottom() - top;
        bh = h * 0.62;
        radius = std::clamp(L.whiteW * 0.14, 1.5, 5.0) * Theme::p().radius * look.keyRoundness / 100.0;
        depth = look.pressDepth / 100.0;
    }
    bool dark() const { return isDark(c.white); }
    QColor face(bool black, double lv, const QColor& lit) const {
        const QColor base = black ? c.black : c.white;
        if (lv <= 0 || !lit.isValid()) return base;
        if (look.keyStyle == PianoLook::Neon) return mix(base, lit, 0.32 * lv);
        return mix(base, lit, lv);
    }
    QRectF whiteRect(int pitch, double lv) const {
        const double sink = 1.2 * lv * depth;
        return {L.x(pitch) + 0.6, top + sink, L.whiteW - 1.2, h - sink - 0.5};
    }
    QRectF blackRect(int pitch, double lv) const { return {L.x(pitch), top, L.blackW, bh - 1.5 * lv * depth}; }

    void bed(QPainter& p) const {
        p.fillRect(area, c.bed);
        if (look.keyStyle == PianoLook::Minimal) p.fillRect(area, withAlpha(inkOn(c.bed), 0.02));
    }
    void lip(QPainter& p) const {
        if (look.keyStyle == PianoLook::Flat || look.keyStyle == PianoLook::Minimal) return;
        const bool deep = isDark(c.bed) && Theme::p().dark;
        QLinearGradient shade(QPointF(0, area.top()), QPointF(0, area.top() + 9));
        shade.setColorAt(0, withAlpha(Qt::black, deep ? 0.45 : 0.22));
        shade.setColorAt(1, withAlpha(Qt::black, 0.0));
        p.fillRect(QRectF(area.left(), area.top(), area.width(), 9), shade);
    }
    static QBrush shaded(const QRectF& k, const QColor& f, double lv) {
        QLinearGradient g(k.topLeft(), k.bottomLeft());
        g.setColorAt(0.0, f);
        g.setColorAt(0.45, f);
        g.setColorAt(1.0, mix(f, Qt::black, 0.30 * lv));
        return g;
    }
    QColor neonEdge(const QColor& lit, double lv) const {
        if (lit.isValid() && lv > 0) return lit;
        return look.lightColor.isValid() ? look.lightColor : Theme::p().pianoKeys;
    }

    void white(QPainter& p, int pitch, double lv, const QColor& lit) const {
        const QRectF k = whiteRect(pitch, lv);
        const bool on = lv > 0 && lit.isValid();
        const QColor f = face(false, lv, lit);
        QPainterPath body;
        body.addRoundedRect(k.adjusted(0, -radius, 0, 0), radius, radius);
        p.save();
        p.setClipRect(k.adjusted(-0.5, 0, 0.5, 0.5));
        switch (look.keyStyle) {
        case PianoLook::Realistic: {
            QLinearGradient g(k.topLeft(), k.bottomLeft());
            g.setColorAt(0.0, mix(f, Qt::black, 0.07 + 0.10 * lv));
            g.setColorAt(0.14, f);
            g.setColorAt(0.88, on ? f : mix(f, Qt::black, 0.04));
            g.setColorAt(1.0, mix(f, Qt::black, 0.16 - 0.08 * lv));
            p.fillPath(body, g);
            p.setPen(QPen(on ? mix(withAlpha(c.line, 0.85), mix(lit, Qt::black, 0.45), lv) : withAlpha(c.line, 0.85), 1));
            break;
        }
        case PianoLook::Flat:
            p.fillPath(body, on && dark() ? shaded(k, f, lv) : QBrush(f));
            p.setPen(QPen(on ? mix(withAlpha(c.line, 0.75), mix(lit, Qt::black, 0.35), lv) : withAlpha(c.line, 0.75), 1));
            break;
        case PianoLook::Glass: {
            QLinearGradient g(k.topLeft(), k.bottomLeft());
            g.setColorAt(0.0, withAlpha(f, 0.86));
            g.setColorAt(0.5, f);
            g.setColorAt(1.0, mix(f, Qt::black, 0.14));
            p.fillPath(body, g);
            QLinearGradient shine(k.topLeft(), QPointF(k.left(), k.top() + k.height() * 0.4));
            shine.setColorAt(0, withAlpha(Qt::white, dark() ? 0.16 : 0.38));
            shine.setColorAt(1, withAlpha(Qt::white, 0.0));
            p.fillRect(QRectF(k.left() + 1.5, k.top(), k.width() - 3, k.height() * 0.4), shine);
            p.setPen(QPen(on ? withAlpha(lit, 0.5 + 0.4 * lv) : withAlpha(c.line, 0.7), 1));
            break;
        }
        case PianoLook::Neon:
            p.fillPath(body, f);
            p.setPen(QPen(withAlpha(neonEdge(lit, lv), on ? std::min(1.0, 0.55 + 0.45 * lv) : 0.32), on ? 1.6 : 1.0));
            break;
        default:
            if (on) p.fillPath(body, withAlpha(lit, lv));
            p.setPen(QPen(withAlpha(inkOn(c.bed), 0.24), 1));
            break;
        }
        p.setBrush(Qt::NoBrush);
        p.drawPath(body);
        p.restore();
    }

    void black(QPainter& p, int pitch, double lv, const QColor& lit) const {
        const bool deep = Theme::p().dark || dark();
        const QRectF k = blackRect(pitch, lv);
        const double r = radius * 0.8;
        const bool on = lv > 0 && lit.isValid();
        const QColor f = face(true, lv, lit);
        QPainterPath body;
        body.addRoundedRect(k.adjusted(0, -r, 0, 0), r, r);
        p.save();
        p.setClipRect(QRectF(k.left() - 2, top, k.width() + 6, bh + 4));
        switch (look.keyStyle) {
        case PianoLook::Realistic: {
            p.fillPath(body.translated(1.4, 1.8 - lv), withAlpha(Qt::black, (deep ? 0.55 : 0.32) * (1.0 - 0.5 * lv)));
            QLinearGradient g(k.topLeft(), k.bottomLeft());
            const double bevel = std::clamp(1.0 - (0.14 - 0.08 * lv), 0.8, 0.97);
            g.setColorAt(0.0, mix(f, Qt::white, 0.10 * (1 - lv)));
            g.setColorAt(0.25, f);
            g.setColorAt(bevel - 0.01, mix(f, Qt::black, 0.15 * (1 - 0.8 * lv)));
            g.setColorAt(bevel, mix(f, Qt::white, 0.20 + 0.15 * lv));
            g.setColorAt(1.0, mix(f, Qt::white, 0.10));
            p.fillPath(body, g);
            p.setPen(QPen(withAlpha(Qt::white, 0.08), 1));
            p.drawLine(QPointF(k.left() + 1, k.top() + 1), QPointF(k.left() + 1, k.bottom() - 3));
            break;
        }
        case PianoLook::Flat:
            p.fillPath(body, on && dark() ? shaded(k, f, lv) : QBrush(f));
            if (dark()) {
                p.setPen(QPen(on ? mix(withAlpha(c.line, 0.95), mix(lit, Qt::black, 0.35), lv) : withAlpha(c.line, 0.95), 1));
                p.setBrush(Qt::NoBrush);
                QPainterPath edge;
                edge.addRoundedRect(k.adjusted(0.5, -r, -0.5, -0.5), r, r);
                p.drawPath(edge);
            }
            break;
        case PianoLook::Glass: {
            p.fillPath(body.translated(1.0, 1.4), withAlpha(Qt::black, deep ? 0.4 : 0.22));
            QLinearGradient g(k.topLeft(), k.bottomLeft());
            g.setColorAt(0.0, mix(f, Qt::white, 0.06));
            g.setColorAt(0.5, f);
            g.setColorAt(1.0, mix(f, Qt::black, 0.2));
            p.fillPath(body, g);
            QLinearGradient shine(k.topLeft(), QPointF(k.left(), k.top() + k.height() * 0.35));
            shine.setColorAt(0, withAlpha(Qt::white, 0.24));
            shine.setColorAt(1, withAlpha(Qt::white, 0.0));
            p.fillRect(QRectF(k.left() + 1, k.top(), k.width() - 2, k.height() * 0.35), shine);
            break;
        }
        case PianoLook::Neon:
            p.fillPath(body, f);
            p.setPen(QPen(withAlpha(neonEdge(lit, lv), on ? std::min(1.0, 0.6 + 0.4 * lv) : 0.38), on ? 1.6 : 1.0));
            p.setBrush(Qt::NoBrush);
            p.drawPath(body);
            break;
        default:
            p.fillPath(body, mix(mix(c.bed, inkOn(c.bed), 0.24), on ? lit : c.bed, on ? lv : 0.0));
            break;
        }
        p.restore();
    }

    void label(QPainter& p, int pitch, double lv, const QColor& lit, bool sounding) const {
        const bool isBlack = Notation::isSharp(pitch);
        const bool named = sounding ? look.soundingLabels : look.otherLabels;
        const bool octave = look.octaveLabels && !isBlack && pitch % 12 == 0;
        const bool wantKey = named && look.keyLabelNames != PianoLook::NoteName && !Notation::keyAt(pitch).isNull();
        const bool wantNote = (named && look.keyLabelNames != PianoLook::KeyToPress && !isBlack) || octave;
        if (!wantKey && !wantNote) return;
        const double kw = L.w(pitch);
        QColor bg = face(isBlack, lv, lit);
        if (look.keyStyle == PianoLook::Minimal && !(lv > 0 && lit.isValid())) bg = isBlack ? mix(c.bed, inkOn(c.bed), 0.25) : c.bed;
        const QColor ink = inkOn(bg);
        const double namePx = std::clamp(L.whiteW * 0.30, 6.0, 11.0);
        double y = (isBlack ? top + bh - 1.5 * lv * depth : area.bottom()) - (isBlack ? std::min(5.0, 0.1 * bh) : std::max(4.0, h * 0.055));
        if (wantNote && kw >= 10) {
            const QFont f = gray(uiFont(int(std::lround(namePx)), QFont::Medium));
            const QString name = PianoKeys::keyName(pitch);
            const QFontMetricsF fm(f);
            if (fm.horizontalAdvance(name) <= kw - 1) {
                p.setFont(f);
                p.setPen(withAlpha(ink, sounding ? 0.8 : dark() ? 0.42 : 0.5));
                p.drawText(QRectF(L.x(pitch), y - namePx - 1, kw, namePx + 2), Qt::AlignHCenter | Qt::AlignBottom, name);
                y -= namePx + (sounding ? 4 : 3);
            }
        }
        if (wantKey && kw >= 7) {
            QFont f = gray(sheetFont(int(std::lround(isBlack ? std::clamp(kw * 0.6, 6.0, 13.0) : std::clamp(L.whiteW * 0.44, 7.0, 16.0)))));
            f.setWeight(sounding ? QFont::DemiBold : QFont::Normal);
            const QFontMetricsF fm(f);
            const QString key(Notation::keyAt(pitch));
            if (fm.horizontalAdvance(key) <= kw - 1) {
                p.setFont(f);
                p.setPen(withAlpha(ink, sounding ? 0.95 : 0.6));
                p.drawText(QRectF(L.x(pitch), y - fm.height(), kw, fm.height()), Qt::AlignCenter, key);
            }
        }
    }
};
}

QColor PianoPainter::laneColor(const PianoLook& look) {
    if (look.background.isValid()) return look.background;
    if (look.style == PianoLook::Night) return QColor(0x05, 0x05, 0x06);
    const ViewerStyle& viewer = ViewerStyle::current();
    if (viewer.background.isValid()) return viewer.background;
    const Palette& t = Theme::p();
    if (!t.dark) return t.sheet;
    return look.style == PianoLook::Letters ? mix(t.sheet, t.text, 0.016) : mix(t.sheet, Qt::black, 0.35);
}

QColor PianoPainter::laneInk(const PianoLook& look) { return likeThis(isDark(laneColor(look))).text; }

QColor PianoPainter::noteColor(const PianoLook& look, int pitch, SyntaxRole role) {
    int mode = look.noteColors;
    QColor one = look.noteColor;
    if (mode == PianoLook::ViewerColors) {
        const ViewerStyle& viewer = ViewerStyle::current();
        mode = viewer.coloring == ViewerStyle::ByPitch ? PianoLook::ByPitch : viewer.coloring == ViewerStyle::Single ? PianoLook::OneColor : PianoLook::BySyntax;
        one = viewer.noteColor;
    }
    const bool dark = isDark(laneColor(look));
    if (mode == PianoLook::ByPitch) return QColor::fromHsvF((((pitch % 12) + 12) % 12) / 12.0, dark ? 0.45 : 0.6, dark ? 0.95 : 0.75);
    if (mode == PianoLook::OneColor) return one.isValid() ? one : laneInk(look);
    const SyntaxColors& syntax = SyntaxColors::instance();
    if (dark != Theme::p().dark && !syntax.isCustom(role)) return SyntaxColors::defaultFor(role, likeThis(dark));
    return syntax.color(role);
}

QColor PianoPainter::keyLight(const PianoLook& look, int pitch, const QColor& note) {
    if (look.lightColors != PianoLook::OwnLight) return note;
    const Faces c = facesOf(look);
    return PianoKeys::visibleOn(look.lightColor.isValid() ? look.lightColor : Theme::p().pianoKeys, Notation::isSharp(pitch) ? c.black : c.white);
}

QRectF PianoPainter::noteColumn(const PianoLook& look, const PianoLayout& L, int pitch, double top, double bottom) {
    const double whole = L.w(pitch);
    const double w = std::max(2.0, (whole - 2 * std::min(1.5, whole * 0.08)) * look.noteWidth / 100.0);
    return {L.center(pitch) - w / 2, top, w, bottom - top};
}

double PianoPainter::keyHeight(const PianoLook& look, const PianoLayout& L, double room) {
    const double usual = std::min(L.whiteW * 3.7, room * 0.27);
    return std::round(std::clamp(usual * look.keySize / 100.0, 24.0, std::max(24.0, std::floor(room * 0.45))));
}

double PianoPainter::beamTailMs(const PianoLook& look) {
    return !look.beams || look.beamFade == PianoLook::NoFade ? 0.0 : look.beamFade == PianoLook::QuickFade ? 140.0 : 420.0;
}

double PianoPainter::reach(const PianoLook& look, const PianoLayout& L, double lane) {
    double px = kHeldPx;
    if (look.beams) px = std::max(px, lane * look.beamHeight / 100.0 + 22);
    if (look.sparks) px = std::max(px, 40.0 + 82.0 * look.sparkIntensity / 100.0);
    if (look.bloom) px = std::max({px, 40.0, L.whiteW * 1.9});
    return std::min(lane, px + 6);
}

void PianoPainter::invalidate() {
    m_white = m_black = QPixmap();
    m_halos.clear();
    m_beams.clear();
    m_dots.clear();
    m_letters.clear();
}

const PianoPainter::Halo& PianoPainter::haloFor(double width, double radius, const QColor& color, double spread, double strength, double wide, double faint) {
    QByteArray key;
    const qint32 parts[] = {qint32(color.rgba()), qint32(std::lround(width * 16)), qint32(std::lround(radius * 16)), qint32(std::lround(spread * 16)),
                            qint32(std::lround(strength * 1000)), qint32(std::lround(wide * 16)), qint32(std::lround(faint * 1000))};
    key.append(reinterpret_cast<const char*>(parts), sizeof parts);
    if (const auto it = m_halos.constFind(key); it != m_halos.constEnd()) return *it;
    if (m_halos.size() > 600) m_halos.clear();
    const double most = std::max(spread, faint > 0 ? wide : 0.0);
    const int cap = int(std::ceil((most + radius) * m_dpr));
    Halo h;
    h.spread = cap / m_dpr - radius;
    const int w = int(std::ceil((width + 2 * h.spread) * m_dpr)), tall = 2 * cap + 1;
    QImage img(w, tall, QImage::Format_ARGB32_Premultiplied);
    const double r = color.red(), g = color.green(), b = color.blue();
    const double half = width / 2 - radius;
    for (int y = 0; y < tall; ++y) {
        auto* line = reinterpret_cast<QRgb*>(img.scanLine(y));
        const int row = y <= cap ? y : tall - 1 - y;
        const double down = row >= cap ? 0.0 : std::max(0.0, cap / m_dpr - (row + 0.5) / m_dpr);
        for (int x = 0; x < w; ++x) {
            const double side = std::abs((x + 0.5) / m_dpr - h.spread - width / 2) - half;
            const double d = std::hypot(std::max(side, 0.0), down) - radius;
            double a = d <= 0 ? strength : d >= spread ? 0.0 : strength * (1 - d / spread) * (1 - d / spread);
            if (faint > 0 && d < wide) a += faint * (d <= 0 ? 1.0 : (1 - d / wide) * (1 - d / wide));
            a = std::clamp(a, 0.0, 1.0);
            line[x] = qRgba(int(r * a + 0.5), int(g * a + 0.5), int(b * a + 0.5), int(255 * a + 0.5));
        }
    }
    h.map = QPixmap::fromImage(std::move(img));
    h.map.setDevicePixelRatio(m_dpr);
    return *m_halos.insert(key, h);
}

const QPixmap& PianoPainter::dotFor(const QColor& color) {
    if (const auto it = m_dots.constFind(color.rgb()); it != m_dots.constEnd()) return *it;
    constexpr int kSize = 24;
    QImage img(kSize, kSize, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < kSize; ++y) {
        auto* line = reinterpret_cast<QRgb*>(img.scanLine(y));
        for (int x = 0; x < kSize; ++x) {
            const double rest = std::max(0.0, 1 - std::hypot(x + 0.5 - kSize / 2.0, y + 0.5 - kSize / 2.0) / (kSize / 2.0 - 0.5));
            const double a = rest * rest;
            line[x] = qRgba(int(color.red() * a + 0.5), int(color.green() * a + 0.5), int(color.blue() * a + 0.5), int(255 * a + 0.5));
        }
    }
    return *m_dots.insert(color.rgb(), QPixmap::fromImage(std::move(img)));
}

const QPixmap& PianoPainter::beamFor(double width, double up, const QColor& color, double strength) {
    QByteArray key;
    const qint32 parts[] = {qint32(color.rgba()), qint32(std::lround(width * 16)), qint32(std::lround(up)), qint32(std::lround(strength * 1000))};
    key.append(reinterpret_cast<const char*>(parts), sizeof parts);
    if (const auto it = m_beams.constFind(key); it != m_beams.constEnd()) return *it;
    if (m_beams.size() > 80) m_beams.clear();
    const double soft = std::clamp(width * 0.3, 4.0, 12.0), half = width / 2 - 1;
    const int w = std::max(1, int(std::ceil((width + 2 * soft) * m_dpr))), h = std::max(1, int(std::ceil(up * m_dpr)));
    QVector<double> across(w);
    for (int x = 0; x < w; ++x) {
        const double off = std::abs((x + 0.5 - w / 2.0) / m_dpr) - half;
        const double rest = std::clamp(1 - off / soft, 0.0, 1.0);
        across[x] = off <= 0 ? 1.0 : 0.62 * rest * rest;
    }
    QImage img(w, h, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < h; ++y) {
        const double rest = (y + 0.5) / h, fade = strength * std::pow(rest, 1.7);
        auto* line = reinterpret_cast<QRgb*>(img.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const double a = std::clamp(fade * across[x], 0.0, 1.0);
            line[x] = qRgba(int(color.red() * a + 0.5), int(color.green() * a + 0.5), int(color.blue() * a + 0.5), int(255 * a + 0.5));
        }
    }
    QPixmap map = QPixmap::fromImage(std::move(img));
    map.setDevicePixelRatio(m_dpr);
    return *m_beams.insert(key, map);
}

void PianoPainter::halo(QPainter& p, const QRectF& body, double radius, const QColor& color, double spread, double strength, double wide, double faint) {
    if (strength <= 0.004 && faint <= 0.004) return;
    radius = std::floor(std::min({radius, body.width() / 2, body.height() / 2}) * 2) / 2;
    const Halo& h = haloFor(body.width(), radius, color, spread, strength, wide, faint);
    const int c = (h.map.height() - 1) / 2;
    const double w = h.map.width(), cap = c / m_dpr, wideAll = w / m_dpr;
    auto snap = [this](double v) { return std::round(v * m_dpr) / m_dpr; };
    const double x = snap(body.left() - h.spread), top = snap(body.top() - h.spread);
    const double middle = top + cap, end = std::max(middle, snap(body.bottom() + h.spread) - cap);
    p.drawPixmap(QRectF(x, top, wideAll, cap), h.map, QRectF(0, 0, w, c));
    if (end > middle) p.drawPixmap(QRectF(x, middle, wideAll, end - middle), h.map, QRectF(0, c, w, 1));
    p.drawPixmap(QRectF(x, end, wideAll, cap), h.map, QRectF(0, c + 1, w, c));
}

const PianoPainter::Letter& PianoPainter::letter(const QString& text, int px, int weight, bool mono) {
    const QString key = QStringLiteral("%1|%2|%3|%4").arg(px).arg(weight).arg(int(mono)).arg(text);
    if (const auto it = m_letters.constFind(key); it != m_letters.constEnd()) return *it;
    if (m_letters.size() > 800) m_letters.clear();
    static constexpr QFont::Weight kWeights[] = {QFont::Normal, QFont::Medium, QFont::DemiBold, QFont::Bold};
    QFont f = mono ? sheetFont(px) : uiFont(px);
    f.setWeight(kWeights[std::clamp(weight, 0, 3)]);
    f.setHintingPreference(QFont::PreferNoHinting);
    Letter l;
    l.path.setFillRule(Qt::WindingFill);
    l.path.addText(0, 0, f, text);
    const QRectF ink = l.path.boundingRect();
    l.path.translate(-ink.center());
    l.width = ink.width();
    return *m_letters.insert(key, l);
}

void PianoPainter::paintLetter(QPainter& p, const PianoLook& look, const Note& n, const QRectF& column, double hit, const QColor& ink) {
    const bool named = look.noteLabelNames == PianoLook::NoteName;
    const QString text = named ? PianoKeys::keyName(n.pitch) : QString(n.key);
    if (text.isEmpty() || (!named && n.key.isNull())) return;
    const double tall = column.height();
    double px = std::min((column.width() - 2) / 0.55, std::min(30.0, 6.5 + column.width() * 0.4)) * look.noteLabelSize / 100.0;
    px = std::min(px, (column.width() - 1.5) / (0.58 * text.size()));
    px = std::min(px, (tall - 1.5) / 0.74);
    const int size = int(std::lround(px));
    if (size < 6) return;
    const Letter& l = letter(text, size, look.noteLabelWeight, look.noteLabelFont == PianoLook::SheetFont);
    const double half = size * 0.37;
    const double shownTop = std::max(column.top(), 0.0), shownBottom = std::min(column.bottom(), hit);
    double y;
    if (look.noteLabelPlace == PianoLook::InMiddle) y = (shownTop + shownBottom) / 2;
    else {
        const double pad = std::max(0.0, std::min(column.width() * 0.5, tall / 2) - half);
        y = std::max(shownBottom - pad - half, std::min(column.top() + pad + half, column.top() + tall / 2));
    }
    const QString mark = named || !n.octave ? QString() : QStringLiteral("%1%2").arg(n.octave > 0 ? QChar(0x2B) : QChar(0x2212)).arg(std::abs(n.octave));
    double x = column.center().x();
    if (!mark.isEmpty()) {
        const Letter& m = letter(mark, std::max(6, int(size * 0.6)), look.noteLabelWeight, false);
        const double both = l.width + 1.5 + m.width;
        if (both <= column.width() - 2) {
            x -= (m.width + 1.5) / 2;
            p.save();
            p.translate(x + l.width / 2 + 1.5 + m.width / 2, y - size * 0.24);
            p.fillPath(m.path, ink);
            p.restore();
        }
    }
    p.save();
    p.translate(x, y);
    p.fillPath(l.path, ink);
    p.restore();
}

void PianoPainter::paintNotes(QPainter& p, const PianoLook& look, const Scene& s, const QRectF& drawn) {
    const double hit = s.lane.bottom();
    const QColor lane = laneColor(look);
    const double strength = glowStrength(look), spread = glowSpread(look, s.layout);
    const double wide = look.bloom ? spread * 2.4 : 0.0, faint = strength * (look.bloom == PianoLook::StrongBloom ? 0.42 : look.bloom ? 0.2 : 0.0);
    const bool crossing = look.noteWidth > 62;
    QHash<QRgb, QColor> inks;
    for (const bool blacks : {false, true}) {
        for (const Note& n : s.notes) {
            if (Notation::isSharp(n.pitch) != blacks || !s.layout.contains(n.pitch)) continue;
            if (n.held > 0) {
                const QRectF r = noteColumn(look, s.layout, n.pitch, hit - kHeldPx, hit);
                QLinearGradient light(r.bottomLeft(), r.topLeft());
                light.setColorAt(0, withAlpha(n.color, 0.55 * n.held));
                light.setColorAt(1, withAlpha(n.color, 0.0));
                p.fillRect(r, light);
                continue;
            }
            const double least = -60.0;
            QRectF r = noteColumn(look, s.layout, n.pitch, std::max(n.top, least), std::min(n.bottom, hit + 60));
            const double fits = look.noteLabels ? std::clamp(r.width() * 0.42, 8.0, 13.0) : 0.0;
            if (r.height() < fits) r.setTop(r.bottom() - fits);
            else if (r.height() > 9) r.setTop(r.top() + std::min(2.0, r.height() * 0.08));
            if (r.bottom() < drawn.top() - wide - spread || r.top() > drawn.bottom()) continue;
            const double radius = std::min(r.width(), r.height()) / 2 * look.noteCorners / 100.0 * std::min(1.4, Theme::p().radius);
            const double alpha = n.alpha * s.shown;
            if (alpha < 0.999) p.setOpacity(std::max(0.0, alpha));
            halo(p, r, radius, n.color, spread, strength, wide, faint);
            p.setPen(Qt::NoPen);
            if (blacks && crossing) {
                p.setBrush(withAlpha(lane, 0.9));
                p.drawRoundedRect(r.adjusted(-1.2, -1.2, 1.2, 1.2), radius + 1.2, radius + 1.2);
            }
            p.setBrush(n.color);
            p.drawRoundedRect(r, radius, radius);
            if (look.noteLabels) {
                QColor ink = look.noteLabelColor;
                if (!ink.isValid()) {
                    auto it = inks.constFind(n.color.rgb());
                    if (it == inks.constEnd()) it = inks.insert(n.color.rgb(), mix(inkOn(n.color), n.color, 0.06));
                    ink = *it;
                }
                paintLetter(p, look, n, r, hit, ink);
            }
            if (alpha < 0.999) p.setOpacity(1.0);
        }
    }
}

void PianoPainter::paintSparks(QPainter& p, const PianoLook& look, const Scene& s) {
    if (!look.sparks || s.bursts.isEmpty()) return;
    static constexpr int kCounts[] = {6, 12, 22};
    const int count = kCounts[std::clamp(look.sparkCount, 0, 2)];
    const double power = look.sparkIntensity / 100.0;
    const double rise = 24 + 80 * power, light = 0.5 + 0.5 * std::pow(power, 0.6);
    const double hit = s.lane.bottom(), size = std::clamp(s.layout.whiteW / 26.0, 0.6, 1.35);
    p.save();
    p.setClipRect(QRectF(s.lane.left(), s.lane.top(), s.lane.width(), s.lane.height() + 3));
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.setPen(Qt::NoPen);
    for (const Burst& b : s.bursts) {
        if (!s.layout.contains(b.pitch)) continue;
        quint32 seed = b.seed * 2654435761u + 97u;
        auto next = [&seed] { seed = seed * 1664525u + 1013904223u; return double(seed >> 8) / double(1 << 24); };
        const double x0 = s.layout.x(b.pitch), w = s.layout.w(b.pitch);
        const QColor hot = mix(b.color, Qt::white, 0.5);
        const QPixmap dot = dotFor(b.color);
        for (int i = 0; i < count; ++i) {
            const double life = 420 + 460 * next(), born = 70 * next();
            const double from = x0 + w * (0.18 + 0.64 * next()), drift = (next() - 0.5) * w * 1.3;
            const double up = rise * (0.35 + 0.65 * next()), r = (0.95 + 1.05 * next()) * size;
            const double t = (b.age - born) / life;
            if (t <= 0 || t >= 1) continue;
            const double slow = 1 - (1 - t) * (1 - t) * (1 - t);
            const QPointF at(from + drift * slow, hit - 1 - up * slow + 9 * t * t);
            const double a = light * std::pow(1 - t, 1.3) * std::min(1.0, t * 14);
            const double around = r * 4;
            p.setOpacity(a * 0.55);
            p.drawPixmap(QRectF(at.x() - around, at.y() - around, 2 * around, 2 * around), dot, QRectF(0, 0, dot.width(), dot.height()));
            p.setOpacity(1.0);
            p.setBrush(withAlpha(hot, a));
            p.drawEllipse(at, r * (1 - 0.35 * t), r * (1 - 0.35 * t));
        }
    }
    p.restore();
}

void PianoPainter::paintKeys(QPainter& p, const PianoLook& look, const Scene& s) {
    const QRectF& area = s.keys;
    if (s.layout.width < 8 || area.height() < 8) return;
    const KeyPaint k(s.layout, area, look);
    const PianoLayout& L = s.layout;
    p.save();
    const double whole = p.opacity() * look.keyOpacity / 100.0;
    p.setOpacity(whole);
    p.setRenderHint(QPainter::Antialiasing);
    p.setClipRect(area.adjusted(-1, 0, 1, 1));
    const QSize size = area.size().toSize();
    if (m_white.isNull() || m_keysSize != size || m_keysLo != L.lo || m_keysHi != L.hi || m_keysLook != look) {
        m_keysSize = size;
        m_keysLo = L.lo;
        m_keysHi = L.hi;
        m_keysLook = look;
        for (QPixmap* map : {&m_white, &m_black}) {
            *map = QPixmap((QSizeF(size) * m_dpr).toSize());
            map->setDevicePixelRatio(m_dpr);
            map->fill(Qt::transparent);
            QPainter one(map);
            one.setRenderHint(QPainter::Antialiasing);
            one.translate(-area.topLeft());
            const bool blacks = map == &m_black;
            if (!blacks) k.bed(one);
            for (int pitch = L.lo; pitch <= L.hi; ++pitch) {
                if (Notation::isSharp(pitch) != blacks) continue;
                if (blacks) k.black(one, pitch, 0, {});
                else k.white(one, pitch, 0, {});
            }
            if (!blacks) k.lip(one);
            for (int pitch = L.lo; pitch <= L.hi; ++pitch) if (Notation::isSharp(pitch) == blacks) k.label(one, pitch, 0, {}, false);
        }
    }
    auto lit = [&](int pitch) -> const Key* {
        const auto it = s.lit.constFind(pitch);
        return it != s.lit.constEnd() && (it->level > 0 || it->down) ? &*it : nullptr;
    };
    auto labels = [&](int pitch, double lv, const Key& key) {
        if (key.down) { k.label(p, pitch, lv, key.color, true); return; }
        p.setOpacity(whole * (1 - key.level));
        k.label(p, pitch, lv, key.color, false);
        p.setOpacity(whole * key.level);
        k.label(p, pitch, lv, key.color, true);
        p.setOpacity(whole);
    };
    p.drawPixmap(area.topLeft(), m_white);
    QPainterPath litWhites;
    for (int pitch = L.lo; pitch <= L.hi; ++pitch) {
        const Key* key = Notation::isSharp(pitch) ? nullptr : lit(pitch);
        if (!key) continue;
        const double lv = look.keyLight ? key->level : 0.0;
        p.fillRect(QRectF(L.x(pitch), k.top, L.whiteW, k.h + 1), k.c.bed);
        k.white(p, pitch, lv, key->color);
        labels(pitch, lv, *key);
        litWhites.addRect(QRectF(L.x(pitch), area.top(), L.whiteW, 10));
    }
    if (!litWhites.isEmpty()) {
        p.save();
        p.setClipPath(litWhites, Qt::IntersectClip);
        k.lip(p);
        p.restore();
    }
    p.drawPixmap(area.topLeft(), m_black);
    for (int pitch = L.lo; pitch <= L.hi; ++pitch) {
        const Key* key = Notation::isSharp(pitch) ? lit(pitch) : nullptr;
        if (!key) continue;
        const double lv = look.keyLight ? key->level : 0.0;
        k.black(p, pitch, lv, key->color);
        labels(pitch, lv, *key);
    }
    p.restore();
}

void PianoPainter::paintStrip(QPainter& p, const PianoLook& look, const Scene& s) {
    const QRectF& strip = s.strip;
    const PianoLayout& L = s.layout;
    if (strip.height() < 6 || L.width < 8) return;
    const QColor bed = mix(facesOf(look).bed, Qt::black, 0.25), ink = inkOn(bed);
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setClipRect(strip);
    p.fillRect(strip, bed);
    const QFont small = gray(uiFont(9, QFont::Medium));
    p.setFont(small);
    const QFontMetricsF fm(small);
    for (int pitch = L.lo; pitch <= L.hi; ++pitch) {
        if (((pitch % 12) + 12) % 12 != 0) continue;
        const double x = L.x(pitch);
        p.fillRect(QRectF(x, strip.top() + 3, 1, strip.height() - 6), withAlpha(ink, 0.12));
        const QString name = PianoKeys::keyName(pitch);
        if (L.whiteW * 2 >= fm.horizontalAdvance(name) + 4) {
            p.setPen(withAlpha(ink, 0.28));
            p.drawText(QRectF(x + 3, strip.top(), L.whiteW * 2, strip.height()), Qt::AlignLeft | Qt::AlignVCenter, name);
        }
    }
    QVector<int> lit;
    for (auto it = s.lit.cbegin(); it != s.lit.cend(); ++it) if (it->down && L.contains(it.key())) lit << it.key();
    std::sort(lit.begin(), lit.end());
    const QFont bold = gray(uiFont(10, QFont::DemiBold));
    const QFontMetricsF bm(bold);
    p.setFont(bold);
    double lastRight = -1e9;
    for (const int pitch : std::as_const(lit)) {
        const Key& key = *s.lit.constFind(pitch);
        const QString name = PianoKeys::keyName(pitch);
        const double w = bm.horizontalAdvance(name) + 8;
        const QRectF pill(L.center(pitch) - w / 2, strip.top() + 2, w, strip.height() - 4);
        if (pill.left() < lastRight + 2) continue;
        lastRight = pill.right();
        const QColor fill = mix(bed, key.color, 0.35 + 0.6 * key.level);
        p.setPen(Qt::NoPen);
        p.setBrush(fill);
        p.drawRoundedRect(pill, pill.height() / 2, pill.height() / 2);
        p.setPen(inkOn(fill));
        p.drawText(pill, Qt::AlignCenter, name);
    }
    p.restore();
}

void PianoPainter::paint(QPainter& p, const PianoLook& look, const Scene& s, const QRectF& dirty) {
    const double dpr = p.device() ? p.device()->devicePixelRatioF() : 1.0;
    if (dpr != m_dpr) {
        m_dpr = dpr;
        invalidate();
    }
    p.setRenderHint(QPainter::Antialiasing);
    const PianoLayout& L = s.layout;
    const QColor lane = laneColor(look), ink = laneInk(look);
    if (s.lane.height() <= 4) p.fillRect(s.lane, facesOf(look).bed);
    const QRectF drawn = s.lane.height() > 4 ? s.lane.intersected(dirty) : QRectF();
    if (!drawn.isEmpty()) {
        const double hit = s.lane.bottom(), tall = s.lane.height();
        p.fillRect(drawn, lane);
        for (int pitch = L.lo + 1; pitch <= L.hi; ++pitch)
            if (((pitch % 12) + 12) % 12 == 0) p.fillRect(QRectF(std::round(L.x(pitch)), drawn.top(), 1, drawn.height()), withAlpha(ink, 0.055));
        p.save();
        p.setClipRect(drawn);
        if (look.beams) {
            const double up = std::round(tall * look.beamHeight / 100.0);
            for (auto it = s.lit.cbegin(); it != s.lit.cend(); ++it) {
                if (it->beam <= 0 || !L.contains(it.key())) continue;
                const QPixmap& light = beamFor(L.w(it.key()), up, it->color, look.beamIntensity / 100.0);
                p.setOpacity(it->beam);
                p.drawPixmap(QPointF(std::round((L.center(it.key()) - light.width() / m_dpr / 2) * m_dpr) / m_dpr, hit - up), light);
                p.setOpacity(1.0);
            }
        }
        paintNotes(p, look, s, drawn);
        if (s.fadePx > 1 && drawn.top() < s.lane.top() + s.fadePx) {
            QLinearGradient cover(QPointF(0, s.lane.top()), QPointF(0, s.lane.top() + s.fadePx));
            for (const double at : {0.0, 0.2, 0.4, 0.6, 0.8, 1.0}) cover.setColorAt(at, withAlpha(lane, 1 - at * at * (3 - 2 * at)));
            p.fillRect(QRectF(s.lane.left(), s.lane.top(), s.lane.width(), s.fadePx), cover);
        }
        const double bloom = look.bloom == PianoLook::StrongBloom ? 1.0 : look.bloom ? 0.5 : 0.0;
        if (bloom > 0) {
            for (auto it = s.lit.cbegin(); it != s.lit.cend(); ++it) {
                if (it->level <= 0 || !L.contains(it.key())) continue;
                const double rx = std::max(18.0, L.whiteW * 2.1), ry = std::min(tall, std::max(18.0, L.whiteW * 1.9));
                const double a = bloom * it->level * (0.5 + 0.35 * std::exp(-it->age / 140.0));
                p.save();
                p.translate(L.center(it.key()), hit);
                p.scale(1, ry / rx);
                QRadialGradient g(QPointF(0, 0), rx);
                for (const double at : {0.0, 0.25, 0.5, 0.75, 1.0}) g.setColorAt(at, withAlpha(it->color, a * (1 - at) * (1 - at)));
                p.fillRect(QRectF(-rx, -rx, 2 * rx, rx), g);
                p.restore();
            }
        }
        if (look.line) {
            const QColor c = look.lineColor.isValid() ? look.lineColor : isDark(lane) ? QColor(Qt::white) : QColor(Qt::black);
            const double a = look.lineBrightness / 100.0, th = look.lineThickness;
            if (bloom > 0) {
                const double up = 13 + 4 * th;
                QLinearGradient g(QPointF(0, hit), QPointF(0, hit - up));
                smoothFade(g, c, 0.42 * bloom * a);
                p.fillRect(QRectF(s.lane.left(), hit - up, s.lane.width(), up), g);
            }
            p.fillRect(QRectF(s.lane.left(), hit - th, s.lane.width(), th), withAlpha(c, a));
        }
        if (look.beams && look.keyLight) {
            for (auto it = s.lit.cbegin(); it != s.lit.cend(); ++it) {
                if (it->level <= 0 || !L.contains(it.key())) continue;
                const QRectF bar(L.x(it.key()) + 1, hit - 3, L.w(it.key()) - 2, 3);
                p.setOpacity(it->level);
                if (look.glow) halo(p, bar, 1.5, it->color, 14, 0.30 + 0.30 * std::exp(std::floor(-it->age / 20.0) * 20 / 130.0), 0, 0);
                p.setPen(Qt::NoPen);
                p.setBrush(it->color);
                p.drawRoundedRect(bar, 1.5, 1.5);
                p.setOpacity(1.0);
            }
        }
        p.restore();
    }
    paintKeys(p, look, s);
    paintSparks(p, look, s);
    if (!s.strip.isEmpty()) paintStrip(p, look, s);
}

PianoPainter::Scene PianoPainter::sample(const PianoLook& look, const QSizeF& size) {
    Scene s;
    const bool letters = look.noteLabels;
    s.layout = PianoLayout::make(24, letters ? 33 : 36, 0, size.width());
    const double keys = std::round(size.height() * 0.3);
    s.keys = QRectF(0, size.height() - keys, size.width(), keys);
    s.lane = QRectF(0, 0, size.width(), size.height() - keys);
    s.fadePx = look.fadeIn ? size.height() * 0.16 : 0;
    struct Bar { int pitch; double from, to; bool chord; };
    static constexpr Bar kBars[] = {{24, -0.12, 0.30, true}, {28, -0.06, 0.34, true}, {31, 0.40, 0.72, false}, {26, 0.50, 0.86, false},
                                    {30, 0.10, 0.36, false}, {33, 0.70, 1.02, true}, {29, 0.80, 1.06, true}, {35, 0.22, 0.60, true}, {34, 0.76, 1.0, false}};
    const double tall = s.lane.height();
    for (const Bar& b : kBars) {
        if (!s.layout.contains(b.pitch)) continue;
        Note n;
        n.pitch = b.pitch;
        n.bottom = tall * (1 - b.from);
        n.top = tall * (1 - b.to);
        n.color = noteColor(look, b.pitch, b.chord ? SyntaxRole::ChordNote : SyntaxRole::Note);
        n.key = Notation::keyAt(b.pitch);
        s.notes << n;
        if (b.from < 0) {
            s.lit.insert(b.pitch, Key{1, 1, 400, true, keyLight(look, b.pitch, n.color)});
            if (look.sparks) s.bursts << Burst{b.pitch, 230, quint32(b.pitch * 7 + 3), n.color};
        }
    }
    return s;
}
