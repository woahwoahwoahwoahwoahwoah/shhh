#include "Keyboard.h"
#include "core/audio/Transcription.h"   // noteName

#include <QJsonArray>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace Video {

bool isBlack(int midi) {
    const int k = ((midi % 12) + 12) % 12;
    return k == 1 || k == 3 || k == 6 || k == 8 || k == 10;
}

int whitesBetween(int from, int to) {
    int n = 0;
    for (int m = from; m < to; ++m) n += !isBlack(m);
    for (int m = to; m < from; ++m) n -= !isBlack(m);
    return n;
}

int whiteAt(int midi, int steps) {
    while (steps > 0) { do ++midi; while (isBlack(midi)); --steps; }
    while (steps < 0) { do --midi; while (isBlack(midi)); ++steps; }
    return midi;
}

bool Keyboard::isValid() const { return problem().isEmpty(); }

QString Keyboard::problem() const {
    if (picture.isEmpty()) return QStringLiteral("There's no picture yet");
    if (isBlack(first) || isBlack(last) || first < 0 || last > 127) return QStringLiteral("The keyboard must start and end on a white key");
    if (last - first < 11) return QStringLiteral("The keyboard needs at least an octave of keys");
    if (!(right - left > 2.5 * whites())) return QStringLiteral("The keys are too narrow to tell apart: the points must span the keyboard");
    if (whiteY < 0 || whiteY >= picture.height() || blackY < 0 || blackY >= picture.height()) return QStringLiteral("The points are outside the picture");
    if (to > 0 && to <= from + 0.5) return QStringLiteral("The part of the video to read is too short");
    return {};
}

double Keyboard::whiteWidth() const { return whites() > 0 ? (right - left) / whites() : 0; }

QPointF Keyboard::point(int midi) const {
    const double w = whiteWidth();
    double along, down;
    if (isBlack(midi)) {
        const int k = midi % 12;
        const double fraction = k == 8 ? 0.5 : (k == 1 || k == 6) ? blackRatio : 1 - blackRatio;
        along = (whitesBetween(first, midi) - 1 + fraction) * w;
        down = blackY - whiteY;
    } else {
        along = whitesBetween(first, midi) * w;
        down = 0;
    }
    const double a = angle * std::numbers::pi / 180, c = std::cos(a), s = std::sin(a);
    return QPointF(left + 0.5 * w + along * c - down * s, whiteY + along * s + down * c) + moved.value(midi);
}

QRectF Keyboard::key(int midi) const {
    const double w = whiteWidth();
    if (!isBlack(midi)) return {left + whitesBetween(first, midi) * w, top, w, bottom - top};
    Keyboard flat = *this;
    flat.angle = 0;
    flat.moved.clear();
    const double width = 0.58 * w;
    return {flat.point(midi).x() - width / 2, top, width, blackBottom - top};
}

int Keyboard::hands() const {
    int n = 0;
    for (const Light& l : lights) if (l.on) n = std::max(n, l.hand + 1);
    return n;
}

QString Keyboard::rangeText() const { return QStringLiteral("%1 keys, %2–%3").arg(keys()).arg(Audio::noteName(first), Audio::noteName(last)); }

Keyboard Keyboard::scaledTo(const QSize& size) const {
    Keyboard k = *this;
    if (picture.isEmpty() || size.isEmpty() || size == picture) { k.picture = size.isEmpty() ? picture : size; return k; }
    const double sx = double(size.width()) / picture.width(), sy = double(size.height()) / picture.height();
    k.picture = size;
    for (double* v : {&k.left, &k.right}) *v *= sx;
    for (double* v : {&k.top, &k.blackBottom, &k.bottom, &k.whiteY, &k.blackY}) *v *= sy;
    for (QPointF& p : k.moved) p = QPointF(p.x() * sx, p.y() * sy);
    return k;
}

shhh::Settings Keyboard::engine() const {
    shhh::Settings s;
    s.width = s.refWidth = picture.width();
    s.height = s.refHeight = picture.height();
    s.base = first - first % 12;                 // the engine's keyboards start on a C
    s.count = last - s.base + 1;
    s.spacing = whiteWidth();
    s.blackRatio = blackRatio;
    s.blackY = blackY - whiteY;
    s.angle = angle;
    const double before = whitesBetween(s.base, first) * s.spacing, a = angle * std::numbers::pi / 180;
    s.x = left + 0.5 * s.spacing - before * std::cos(a);
    s.y = whiteY - before * std::sin(a);
    s.layout();
    for (int i = 0; i < s.count; ++i) {
        const int midi = s.base + i;
        if (midi < first) { s.keys[size_t(i)] = {-1e6, -1e6}; continue; }
        // (The engine rounds its steps to whole pixels; these are exact.)
        const QPointF p = point(midi);
        s.keys[size_t(i)] = {p.x() - s.x, p.y() - s.y};
    }
    return s;
}

QJsonObject Keyboard::toJson() const {
    QJsonArray m, l;
    QList<int> keysMoved = moved.keys();
    std::sort(keysMoved.begin(), keysMoved.end());
    for (int k : keysMoved) m << QJsonArray{k, moved[k].x(), moved[k].y()};
    for (const Light& x : lights) l << QJsonObject{{"color", QColor(x.color).name()}, {"black", x.black}, {"hand", x.hand}, {"on", x.on}};
    return {{"width", picture.width()}, {"height", picture.height()}, {"first", first}, {"last", last}, {"left", left}, {"right", right}, {"top", top},
            {"blackBottom", blackBottom}, {"bottom", bottom}, {"whiteY", whiteY}, {"blackY", blackY}, {"blackRatio", blackRatio}, {"angle", angle}, {"moved", m},
            {"lights", l}, {"lightsByYou", lightsByYou}, {"from", from}, {"to", to}};
}

Keyboard Keyboard::fromJson(const QJsonObject& o) {
    Keyboard k;
    k.picture = QSize(o.value("width").toInt(), o.value("height").toInt());
    k.first = o.value("first").toInt(21);
    k.last = o.value("last").toInt(108);
    const auto num = [&o](const char* name, double d = 0) { return o.value(QLatin1String(name)).toDouble(d); };
    k.left = num("left");
    k.right = num("right");
    k.top = num("top");
    k.blackBottom = num("blackBottom");
    k.bottom = num("bottom");
    k.whiteY = num("whiteY");
    k.blackY = num("blackY");
    k.blackRatio = std::clamp(num("blackRatio", 0.4), 0.0, 1.0);
    k.angle = std::clamp(num("angle"), -45.0, 45.0);
    k.from = std::max(0.0, num("from"));
    k.to = std::max(0.0, num("to"));
    for (const QJsonValue& v : o.value("moved").toArray()) {
        const QJsonArray a = v.toArray();
        if (a.size() == 3) k.moved.insert(a[0].toInt(), QPointF(a[1].toDouble(), a[2].toDouble()));
    }
    for (const QJsonValue& v : o.value("lights").toArray()) {
        const QJsonObject l = v.toObject();
        k.lights << Light{QColor(l.value("color").toString()).rgb(), l.value("black").toBool(), std::clamp(l.value("hand").toInt(), 0, 15), l.value("on").toBool(true)};
    }
    k.lightsByYou = o.value("lightsByYou").toBool();
    return k;
}

Keyboard Keyboard::guess(const QSize& picture) {
    Keyboard k;
    k.picture = picture;
    k.left = 0;
    k.right = picture.width();
    const double tall = std::min(picture.height() * 0.3, k.whiteWidth() * 6.2);   // (as a piano's keys are)
    k.top = picture.height() - tall;
    k.blackBottom = k.top + tall * 0.64;
    k.bottom = picture.height();
    k.whiteY = k.top + tall * 0.8;
    k.blackY = k.top + tall * 0.42;
    return k;
}

QString handName(int hand, int hands) {
    if (hand < 0) return QStringLiteral("Not seen");
    if (hands <= 1) return QStringLiteral("All notes");
    if (hand < 2) return hand == 0 ? QStringLiteral("Left hand") : QStringLiteral("Right hand");
    return QStringLiteral("Part %1").arg(hand + 1);
}

} // namespace Video
