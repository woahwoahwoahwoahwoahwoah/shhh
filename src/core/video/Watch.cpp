#include "Watch.h"
#include "VideoFile.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>

namespace Video {

using Audio::Note;

QRgb Strip::key(int picture, int midi) const {
    const std::uint8_t* p = keys.data() + (size_t(picture) * size_t(count()) + size_t(midi - first)) * 3;
    return qRgb(p[0], p[1], p[2]);
}

QRgb Strip::above(int picture, int row, int midi) const {
    const std::uint8_t* p = falling.data() + ((size_t(picture) * size_t(heights.size()) + size_t(row)) * size_t(count()) + size_t(midi - first)) * 3;
    return qRgb(p[0], p[1], p[2]);
}

double Strip::pictureSeconds() const {
    if (times.size() < 3) return 1.0 / 30;
    QVector<double> d;
    d.reserve(qsizetype(times.size()));
    for (size_t i = 1; i < times.size(); ++i) d << times[i] - times[i - 1];
    std::nth_element(d.begin(), d.begin() + d.size() / 2, d.end());
    return std::clamp(d[d.size() / 2], 1.0 / 240, 0.5);
}

int Strip::at(double seconds) const {
    const auto it = std::upper_bound(times.begin(), times.end(), seconds + 1e-6);
    return std::clamp(int(it - times.begin()) - 1, 0, std::max(0, pictures() - 1));
}

bool watch(File& video, const Keyboard& k, Strip* out, const std::atomic_bool* cancel, QString* error, const std::function<void(double)>& progress) {
    error->clear();
    *out = Strip{};
    out->first = k.first;
    out->last = k.last;
    const int w = video.width(), h = video.height(), keys = out->count();
    // What's looked at: a small patch in the middle of each key…
    struct Patch { int x0, x1, y0, y1; bool in; };
    const double white = k.whiteWidth();
    out->cutLow = k.left < 0.6 * white;
    out->cutHigh = k.right > w - 0.6 * white;
    const shhh::Settings engine = k.engine();
    const auto patchAt = [&](double x, double y, int rx, int ry) {
        const int cx = int(std::lround(x)), cy = int(std::lround(y));
        return Patch{std::max(0, cx - rx), std::min(w - 1, cx + rx), std::max(0, cy - ry), std::min(h - 1, cy + ry), cx >= 0 && cx < w && cy >= 0 && cy < h};
    };
    QVector<Patch> looks;
    for (int midi = k.first; midi <= k.last; ++midi) {
        const shhh::Point p = engine.point(midi - engine.base);
        looks << patchAt(p.x, p.y, int(std::lround((isBlack(midi) ? 0.1 : 0.15) * white)), std::max(1, int(std::lround(0.1 * white))));
    }
    // …and thin ones above it, where notes fall or rise: if there's room for them.
    QVector<Patch> falling;
    if (k.top > 0.12 * h)
        for (double part : {0.14, 0.28, 0.45}) {
            out->heights << k.top * (1 - part);
            for (int midi = k.first; midi <= k.last; ++midi) falling << patchAt(k.point(midi).x(), k.top * (1 - part), int(std::lround(0.1 * white)), 0);
        }
    // …and a little piece of every falling note, from edge to edge, to see where one ends and the next
    // begins: a thin line across it, which may be shorter than it moves from one picture to the next.
    const int tall = out->heights.isEmpty() ? 0 : std::clamp(int(std::lround(0.03 * k.top)), 6, 32);
    const int lowest = out->heights.isEmpty() ? 0 : std::clamp(int(std::lround(out->heights[0])), tall, h - 1), highest = lowest - tall + 1;
    out->breakAt = lowest;
    struct Across { int x[3]; bool in; };
    QVector<Across> across;
    if (tall > 0)
        for (int midi = k.first; midi <= k.last; ++midi) {
            const double x = k.point(midi).x(), side = (isBlack(midi) ? 0.2 : 0.36) * white;
            const Across a{{int(std::lround(x - side)), int(std::lround(x)), int(std::lround(x + side))}, x - side >= 1 && x + side < w - 1};
            across << a;
        }
    const auto lookAcross = [&](const Picture& p, const Across& at, std::vector<std::uint8_t>& to) {
        int best = -1, most = 0;
        if (at.in) {
            std::array<std::array<QRgb, 32>, 3> c;
            std::array<QRgb, 3> usual;
            std::array<std::uint8_t, 32> v;
            for (int i = 0; i < 3; ++i) {
                for (int y = 0; y < tall; ++y) {
                    const std::uint8_t* q = p.row(lowest - y) + size_t(at.x[i]) * 4;
                    c[size_t(i)][size_t(y)] = qRgb(q[0], q[1], q[2]);
                }
                int m[3];
                for (int ch = 0; ch < 3; ++ch) {
                    for (int y = 0; y < tall; ++y) { const QRgb x = c[size_t(i)][size_t(y)]; v[size_t(y)] = std::uint8_t(ch == 0 ? qRed(x) : ch == 1 ? qGreen(x) : qBlue(x)); }
                    std::nth_element(v.begin(), v.begin() + tall / 2, v.begin() + tall);
                    m[ch] = v[size_t(tall / 2)];
                }
                usual[size_t(i)] = qRgb(m[0], m[1], m[2]);
            }
            // (Letters written on a note don't reach both its edges.)
            for (int y = 0; y < tall; ++y) {
                const int all = std::min({apart(c[0][size_t(y)], usual[0]), apart(c[1][size_t(y)], usual[1]), apart(c[2][size_t(y)], usual[2])});
                if (all > most) { most = all; best = y; }
            }
            if (best >= 0) {
                const QRgb x = c[1][size_t(best)];
                for (int b : {most, best, qRed(x), qGreen(x), qBlue(x)}) to.push_back(std::uint8_t(b));
                return;
            }
        }
        to.insert(to.end(), 5, 0);
    };
    // Only those rows are turned into colors.
    QVector<QPair<int, int>> bands;
    for (const QVector<Patch>& list : {looks, falling})
        for (const Patch& p : list) if (p.in) bands << qMakePair(p.y0, p.y1 + 1);
    if (tall > 0) bands << qMakePair(highest, lowest + 1);
    std::sort(bands.begin(), bands.end());
    QVector<QPair<int, int>> rows;
    for (const auto& b : bands) {
        if (!rows.isEmpty() && b.first <= rows.last().second + 2) rows.last().second = std::max(rows.last().second, b.second);
        else rows << b;
    }
    const auto look = [](const Picture& p, const Patch& at, std::vector<std::uint8_t>& to) {
        int r = 0, g = 0, b = 0, n = 0;
        if (at.in)
            for (int y = at.y0; y <= at.y1; ++y) {
                const std::uint8_t* q = p.row(y) + size_t(at.x0) * 4;
                for (int x = at.x0; x <= at.x1; ++x, q += 4) { r += q[0]; g += q[1]; b += q[2]; ++n; }
            }
        n = std::max(1, n);
        to.push_back(std::uint8_t(r / n));
        to.push_back(std::uint8_t(g / n));
        to.push_back(std::uint8_t(b / n));
    };
    const double expected = (k.to > 0 ? k.to : video.seconds()) - k.from;
    if (expected > 0) {
        const size_t pictures = size_t(std::min(400000.0, expected * std::clamp(video.fps(), 1.0, 240.0) + 64));
        out->times.reserve(pictures);
        out->keys.reserve(pictures * size_t(keys) * 3);
        out->falling.reserve(pictures * size_t(falling.size()) * 3);
        out->breaks.reserve(pictures * size_t(across.size()) * 5);
    }
    Picture p;
    QString why;
    bool more = video.nextRows(&p, rows, &why);
    if (more && k.from > 0.05) more = video.seek(k.from) && video.nextRows(&p, rows, &why);
    while (more && p.time < k.from - 1e-4) { if (*cancel) return false; more = video.nextRows(&p, rows, &why); }
    for (; more; more = video.nextRows(&p, rows, &why)) {
        if (*cancel) return false;
        if (k.to > 0 && p.time > k.to) break;
        if (p.width != w || p.height != h) { *error = QStringLiteral("The video's picture changes its size at %1 s: it can't be read past there").arg(p.time, 0, 'f', 1); return false; }
        if (!out->times.empty() && p.time <= out->times.back()) continue;
        out->times.push_back(p.time);
        for (const Patch& a : looks) look(p, a, out->keys);
        for (const Patch& a : falling) look(p, a, out->falling);
        for (const Across& a : across) lookAcross(p, a, out->breaks);
        if (progress && out->times.size() % 16 == 0) progress(p.time - k.from);
    }
    if (!why.isEmpty()) { *error = why; return false; }
    if (*cancel) return false;
    if (out->times.size() < 10) { *error = QStringLiteral("There are hardly any pictures in this part of the video"); return false; }
    // A file that ends early is a broken one: never passed off as the whole.
    if (expected > 5 && k.to <= 0 && out->times.back() - k.from < expected - std::max(3.0, 0.04 * expected)) {
        *error = QStringLiteral("The video stops being readable at %1 s of %2 s: the file may be damaged or cut off").arg(out->times.back(), 0, 'f', 0).arg(video.seconds(), 0, 'f', 0);
        return false;
    }
    return true;
}

double Watched::litAround(const Strip& s, int midi, double from, double to) const {
    if (midi < s.first || midi > s.last || s.times.empty()) return -1;
    if (to < s.times.front() || from > s.times.back() + s.pictureSeconds()) return -1;
    double most = -1;
    for (int f = s.at(from); f < s.pictures() && (s.times[size_t(f)] <= to || most < 0); ++f) {
        if (there[size_t(f)]) most = std::max<double>(most, lit[size_t(f) * size_t(s.count()) + size_t(midi - s.first)]);
        if (s.times[size_t(f)] > to) break;
    }
    return most;
}

namespace {
QRgb mix(const std::array<double, 3>& c) { return qRgb(int(std::lround(c[0])), int(std::lround(c[1])), int(std::lround(c[2]))); }

// One color a key has most of the time, over all the pictures.
QRgb usual(const Strip& s, int midi, std::vector<std::uint8_t>& v) {
    int m[3];
    const size_t n = s.times.size(), keys = size_t(s.count()), at = size_t(midi - s.first);
    v.resize(n);
    for (int c = 0; c < 3; ++c) {
        for (size_t f = 0; f < n; ++f) v[f] = s.keys[(f * keys + at) * 3 + size_t(c)];
        std::nth_element(v.begin(), v.begin() + long(n / 2), v.end());
        m[c] = v[n / 2];
    }
    return qRgb(m[0], m[1], m[2]);
}

QRgb middle(QVector<QRgb> colors) {
    int m[3]{};
    QVector<int> v(colors.size());
    for (int c = 0; c < 3 && !colors.isEmpty(); ++c) {
        for (int i = 0; i < colors.size(); ++i) v[i] = c == 0 ? qRed(colors[i]) : c == 1 ? qGreen(colors[i]) : qBlue(colors[i]);
        std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
        m[c] = v[v.size() / 2];
    }
    return qRgb(m[0], m[1], m[2]);
}

using Bits = std::array<quint64, 2>;
void mark(Bits& b, int i) { b[size_t(i / 64)] |= quint64(1) << (i % 64); }
int both(const Bits& a, const Bits& b) { return std::popcount(a[0] & b[0]) + std::popcount(a[1] & b[1]); }
int size(const Bits& a) { return std::popcount(a[0]) + std::popcount(a[1]); }

// How well what's in `b` follows what's in `a` a number of pictures later, 0–1.
double follows(const std::vector<Bits>& a, const std::vector<Bits>& b, int later) {
    const int n = int(a.size());
    double shared = 0, inA = 0, inB = 0;
    for (int f = std::max(0, -later); f < n - std::max(0, later); ++f) {
        shared += both(a[size_t(f)], b[size_t(f + later)]);
        inA += size(a[size_t(f)]);
        inB += size(b[size_t(f + later)]);
    }
    return inA > 0 && inB > 0 ? shared / std::sqrt(inA * inB) : 0;
}
} // namespace

QRgb colorAt(const QImage& picture, const Keyboard& k, const QPointF& at, double radius) {
    if (picture.isNull() || k.picture.isEmpty()) return qRgb(0, 0, 0);
    const double sx = double(picture.width()) / k.picture.width(), sy = double(picture.height()) / k.picture.height();
    const double x = (at.x() + 0.5) * sx - 0.5, y = (at.y() + 0.5) * sy - 0.5, rx = std::max(0.0, radius * sx - 0.3), ry = std::max(0.0, radius * sy - 0.3);
    int r = 0, g = 0, b = 0, n = 0;
    for (int j = std::max(0, int(std::lround(y - ry))); j <= std::min(picture.height() - 1, int(std::lround(y + ry))); ++j)
        for (int i = std::max(0, int(std::lround(x - rx))); i <= std::min(picture.width() - 1, int(std::lround(x + rx))); ++i) {
            const QRgb c = picture.pixel(i, j);
            r += qRed(c); g += qGreen(c); b += qBlue(c); ++n;
        }
    return n ? qRgb(r / n, g / n, b / n) : qRgb(0, 0, 0);
}

QVector<Lit> litIn(const QImage& picture, const QImage& rest, const Keyboard& k) {
    QVector<Lit> out;
    if (picture.isNull() || !k.isValid()) return out;
    const double radius = std::max(1.0, 0.12 * k.whiteWidth());
    QVector<QRgb> now, whites, blacks;
    for (int midi = k.first; midi <= k.last; ++midi) {
        now << colorAt(picture, k, k.point(midi), radius);
        (isBlack(midi) ? blacks : whites) << (rest.isNull() ? now.last() : colorAt(rest, k, k.point(midi), radius));
    }
    const QRgb typical[2] = {middle(whites), middle(blacks)};
    int w = 0, b = 0;
    for (int i = 0; i < now.size(); ++i) {
        const int midi = k.first + i;
        const bool black = isBlack(midi);
        QRgb calm = black ? blacks[b++] : whites[w++];
        if (rest.isNull() || apart(calm, typical[black]) > 60) calm = typical[black];
        const int moved = apart(now[i], calm);
        if (moved <= 45) continue;
        Lit best{midi, 0, 0};
        if (k.lights.isEmpty()) best.clear = std::min(1.0, moved / 160.0);     // (no color known yet: anything that changed)
        for (const Light& l : k.lights) {
            if (l.black != black || !l.on) continue;
            if (const double q = 1 - apart(now[i], l.color) / double(std::max(1, apart(l.color, calm))); q > best.clear) { best.clear = q; best.hand = l.hand; }
        }
        if (best.clear >= 0.45) out << best;
    }
    if (out.size() > 0.6 * now.size()) out.clear();                            // not the keyboard
    return out;
}

Watched readNotes(const Strip& s, const Keyboard& k, int sensitivity) {
    Watched out;
    const int keys = s.count(), n = s.pictures();
    if (keys < 1 || n < 2) return out;
    const size_t K = size_t(keys), N = size_t(n);

    // ---- Each key at rest: how it looks most of the time. One that's lit most of the time (or hidden)
    // doesn't look like the others of its kind then: what it has in common with them at other times.
    std::vector<std::uint8_t> buffer;
    QVector<QRgb> rest(keys), whites, blacks;
    for (int i = 0; i < keys; ++i) {
        rest[i] = usual(s, s.first + i, buffer);
        (isBlack(s.first + i) ? blacks : whites) << rest[i];
    }
    const QRgb typical[2] = {middle(whites), middle(blacks)};
    for (int i = 0; i < keys; ++i) {
        const QRgb t = typical[isBlack(s.first + i)];
        if (apart(rest[i], t) <= 60) continue;
        std::array<double, 3> sum{};
        int like = 0;
        for (int f = 0; f < n; ++f) {
            const QRgb c = s.key(f, s.first + i);
            if (apart(c, t) > 45) continue;
            sum[0] += qRed(c); sum[1] += qGreen(c); sum[2] += qBlue(c);
            ++like;
        }
        if (like > std::max(3, n / 40)) { for (double& v : sum) v /= like; rest[i] = mix(sum); }
        else rest[i] = t;
    }

    // ---- The colors: yours, or learned from every key that changed.
    out.there.assign(N, 1);
    std::vector<int> changed(N, 0);
    QVector<Look> looks;
    qint64 all = 0;
    for (int f = 0; f < n; ++f)
        for (int i = 0; i < keys; ++i) changed[size_t(f)] += apart(s.key(f, s.first + i), rest[i]) > 45;
    for (int f = 0; f < n; ++f) if (changed[size_t(f)] <= keys / 2) all += changed[size_t(f)];
    const qint64 every = std::max<qint64>(1, all / 60000);
    qint64 counted = 0;
    if (!k.lightsByYou || k.lights.isEmpty()) {
        for (int f = 0; f < n; ++f) {
            if (!changed[size_t(f)] || changed[size_t(f)] > keys / 2) continue;
            for (int i = 0; i < keys; ++i) {
                const QRgb c = s.key(f, s.first + i);
                if (apart(c, rest[i]) > 45 && counted++ % every == 0) looks << Look{s.first + i, c, rest[i]};
            }
        }
        out.lights = learnLights(looks, std::max(3, int(looks.size() / 200)));
    }
    if (out.lights.isEmpty()) out.lights = k.lights;
    if (out.lights.isEmpty()) { out.lit.assign(N * K, 0.f); return out; }

    // ---- The engine: which keys are in one of those colors, picture by picture. It looks at one pixel
    // a key — here that pixel is a key's whole patch, and white and black keys have colors of their own.
    constexpr int kOff = 99;                          // a color you switched off
    const double room = std::clamp(0.55 + (sensitivity - 50) * 0.005, 0.3, 0.8);
    shhh::Settings look[2];
    for (int kind = 0; kind < 2; ++kind) {
        shhh::Settings& e = look[kind];
        e.base = s.first;
        e.count = keys;
        e.x = e.y = 0;
        e.perColor = true;
        e.overlap = true;                             // another color on the same key: another note
        e.minDuration = 0;
        e.ignoreShort = false;
        e.keys.clear();
        for (int i = 0; i < keys; ++i) e.keys.push_back({double(i), 0.0});
        e.colors.clear();
        for (const Light& l : out.lights) {
            if (l.black != (kind == 1)) continue;
            shhh::ColorRule rule;
            rule.color = {std::max(1, qRed(l.color)), qGreen(l.color), qBlue(l.color)};   // (all black means "unused" to it)
            rule.channel = l.on ? l.hand : kOff;
            rule.tolerance = std::clamp(room * apart(l.color, typical[kind]), 12.0, 250.0);
            e.colors.push_back(rule);
        }
        if (e.colors.empty()) { shhh::ColorRule none; none.color = {0, 0, 0}; e.colors.push_back(none); }
    }
    std::vector<std::vector<int>> channels(N);
    out.lit.assign(N * K, 0.f);
    const double restAway = 0.5;
    std::vector<std::uint8_t> away(N * K, 0);         // clearly not at rest, whatever the color
    const double picture = s.pictureSeconds();
    for (int f = 0; f < n; ++f) {
        const shhh::FrameView view{s.keys.data() + size_t(f) * K * 3, keys, 1, std::ptrdiff_t(K * 3), 3};
        std::vector<int> white = shhh::detect(look[0], view), black = shhh::detect(look[1], view);
        int strange = 0, lit[2]{};
        for (int i = 0; i < keys; ++i) {
            const bool b = isBlack(s.first + i);
            if (b) white[size_t(i)] = black[size_t(i)];
            if (white[size_t(i)] == kOff) white[size_t(i)] = -1;
            const QRgb c = s.key(f, s.first + i);
            double clear = 0, span = 255;
            for (const Light& l : out.lights) {
                if (l.black != b || !l.on) continue;
                const double whole = std::max(1, apart(l.color, rest[i]));
                if (const double q = 1 - apart(c, l.color) / whole; q > clear) clear = q;
                span = std::min(span, whole);
            }
            out.lit[size_t(f) * K + size_t(i)] = float(std::clamp(clear, 0.0, 1.0));
            const int moved = apart(c, rest[i]);
            away[size_t(f) * K + size_t(i)] = moved > restAway * span;
            lit[b] += white[size_t(i)] >= 0;
            strange += moved > 45 && white[size_t(i)] < 0;
        }
        // A title, a fade, another scene: no keyboard to read here.
        if (strange > 0.3 * keys || lit[0] > std::max(8.0, 0.5 * double(whites.size())) || lit[1] > std::max(6.0, 0.5 * double(blacks.size()))) {
            out.there[size_t(f)] = 0;
            out.hiddenSeconds += picture;
            std::fill(white.begin(), white.end(), -1);
        }
        channels[size_t(f)] = std::move(white);
    }

    // ---- What isn't music in it: a color that flickers to another for a moment, a light that dims for
    // one picture, a flash before the color settles.
    const double litFrom = 1 - room;
    for (int i = 0; i < keys; ++i) {
        const auto ch = [&](int f) -> int& { return channels[size_t(f)][size_t(i)]; };
        for (int f = 1; f + 1 < n; ++f)
            if (ch(f) < 0 && ch(f - 1) >= 0 && ch(f + 1) >= 0 && out.lit[size_t(f) * K + size_t(i)] > 0.65 * litFrom) ch(f) = ch(f - 1);
        for (int a = 0; a < n;) {
            if (ch(a) < 0) { ++a; continue; }
            int end = a;
            while (end < n && ch(end) >= 0) ++end;
            // Runs of one color within it; short ones join their longer neighbor.
            QVector<QPair<int, int>> runs;
            for (int f = a; f < end;) { int g = f; while (g < end && ch(g) == ch(f)) ++g; runs << qMakePair(f, g); f = g; }
            for (int r = 0; r < runs.size(); ++r) {
                if (runs.size() < 2 || runs[r].second - runs[r].first > 2) continue;
                const int to = r + 1 < runs.size() && (r == 0 || runs[r + 1].second - runs[r + 1].first >= runs[r - 1].second - runs[r - 1].first) ? r + 1 : r - 1;
                const int color = ch(runs[to].first);
                for (int f = runs[r].first; f < runs[r].second; ++f) ch(f) = color;
            }
            // The flash it starts with.
            for (int back = 1; back <= 3 && a - back > 0; ++back) {
                if (ch(a - back) >= 0 || !out.there[size_t(a - back)] || !away[size_t(a - back) * K + size_t(i)]) break;
                if (a - back - 1 >= 0 && ch(a - back - 1) >= 0) break;   // (the last note fading, rather)
                ch(a - back) = ch(a - back + 1);
            }
            a = end;
        }
    }
    shhh::Settings follow = look[0];
    shhh::Tracker tracker(follow, 1.0);               // (a picture a second: its times are picture numbers)
    for (int f = 0; f < n; ++f) tracker.step(channels[size_t(f)], f);
    std::vector<shhh::Note> found = tracker.finish(n);

    // ---- The notes that fall to the keyboard (or rise from it): how fast, and where one ends and the
    // next begins while the key stays lit.
    if (s.heights.size() == 3 && keys <= 128 && n > 60) {
        std::vector<Bits> seen[3], litBits(N, Bits{});
        std::vector<QRgb> back(K * 3);
        std::vector<std::uint8_t> v(N);
        for (int r = 0; r < 3; ++r) {
            seen[r].assign(N, Bits{});
            for (size_t i = 0; i < K; ++i) {
                int m[3];
                for (int c = 0; c < 3; ++c) {
                    for (size_t f = 0; f < N; ++f) v[f] = s.falling[((f * 3 + size_t(r)) * K + i) * 3 + size_t(c)];
                    std::nth_element(v.begin(), v.begin() + long(N / 2), v.end());
                    m[c] = v[N / 2];
                }
                back[size_t(r) * K + i] = qRgb(m[0], m[1], m[2]);
                for (int f = 0; f < n; ++f) if (apart(s.above(f, r, s.first + int(i)), back[size_t(r) * K + i]) > 45) mark(seen[r][size_t(f)], int(i));
            }
        }
        for (int f = 0; f < n; ++f) for (int i = 0; i < keys; ++i) if (channels[size_t(f)][size_t(i)] >= 0) mark(litBits[size_t(f)], i);
        // From the highest row to the lowest, a number of pictures later (or earlier, when they rise).
        const int most = std::min(n / 3, int(std::lround(4.0 / picture)));
        int lag = 0;
        double best = 0;
        for (int l = -most; l <= most; ++l) {
            if (l == 0) continue;
            if (const double q = follows(seen[2], seen[0], l); q > best) { best = q; lag = l; }
        }
        if (best > 0.55 && lag != 0) {
            const double distance = s.heights[0] - s.heights[2], perPicture = distance / lag;      // pixels down a picture
            const int expected = int(std::lround((k.top - s.heights[0]) / perPicture));
            int toKey = 0;
            double agree = 0;
            const int slack = std::max(3, int(std::lround(0.12 / picture)));
            for (int l = expected - slack; l <= expected + slack; ++l) if (const double q = follows(seen[0], litBits, l); q > agree) { agree = q; toKey = l; }
            if (agree > 0.4) {
                out.bars = true;
                out.barSpeed = perPicture / picture;
                // Within a note, a line of the background from edge to edge is the gap to the next one.
                const double toKeyFromBreak = toKey + (s.heights[0] - s.breakAt) / perPicture;
                QVector<QVector<double>> lines(qsizetype(found.size()));   // when each such line reaches the key, in pictures
                QVector<double> offsets[2], written[2];    // how far into its note each is, in pixels, and how far a name on it reaches: on white and black keys
                int looked[2]{};
                for (size_t x = 0; x < found.size() && !s.breaks.empty(); ++x) {
                    const shhh::Note& note = found[x];
                    const int i = note.key, from = int(note.start), to = int(note.start + note.duration);
                    const int shift = int(std::lround(toKeyFromBreak)), a = from - shift, b = to - shift;
                    if (to - from < 5 || a < 1 || b >= n) continue;
                    const QRgb ground = back[size_t(i)];
                    QVector<QRgb> colors;
                    for (int f = a; f < b; ++f) colors << s.above(f, 0, s.first + i);
                    const QRgb bar = middle(colors);
                    const double whole = apart(bar, ground);
                    if (whole < 45) continue;
                    const double br = qRed(bar) - qRed(ground), bg = qGreen(bar) - qGreen(ground), bb = qBlue(bar) - qBlue(ground);
                    // Something written on it: neither its own color nor the background, nor between them.
                    double name = 0;
                    ++looked[isBlack(s.first + i)];
                    for (int f = std::max(0, from - toKey); f < std::min(n, to - toKey); ++f) {
                        const double offset = (f + toKey - note.start) * std::abs(perPicture);
                        if (offset > 2 * k.whiteWidth()) break;
                        const QRgb c = s.above(f, 0, s.first + i);
                        const double t = std::clamp(((qRed(c) - qRed(ground)) * br + (qGreen(c) - qGreen(ground)) * bg + (qBlue(c) - qBlue(ground)) * bb) / (br * br + bg * bg + bb * bb), -0.1, 1.1);
                        const double off = std::max({std::abs(qRed(c) - qRed(ground) - t * br), std::abs(qGreen(c) - qGreen(ground) - t * bg), std::abs(qBlue(c) - qBlue(ground) - t * bb)});
                        if (off > 22) name = offset;
                    }
                    if (name > 0) written[isBlack(s.first + i)] << name;
                    QVector<double> at;
                    for (int f = std::max(0, a - 2); f < std::min(n, b + 2); ++f) {
                        const std::uint8_t* q = s.breaks.data() + (size_t(f) * K + size_t(i)) * 5;
                        if (q[0] < std::max(25.0, 0.3 * whole)) continue;
                        // (Toward the background, not just another color.)
                        const double t = ((q[2] - qRed(ground)) * br + (q[3] - qGreen(ground)) * bg + (q[4] - qBlue(ground)) * bb) / (br * br + bg * bg + bb * bb);
                        if (t > 0.7 || t < -0.35) continue;
                        // (Its own end, a picture or two early, isn't one.)
                        if (const double when = f + toKeyFromBreak + q[1] / perPicture; when > from + 1.6 && when < to - 3.1) at << when;
                    }
                    std::sort(at.begin(), at.end());
                    for (int p = 0; p < at.size();) {
                        int q = p;
                        double sum = 0;
                        while (q < at.size() && at[q] - at[p] < 2.5) sum += at[q++];
                        lines[qsizetype(x)] << sum / (q - p);
                        offsets[isBlack(s.first + i)] << (sum / (q - p) - from) * std::abs(perPicture);
                        p = q;
                    }
                }
                // Names written on the notes: always as far from where a note starts. Gaps come anywhere.
                double names[2]{};
                for (int kind = 0; kind < 2; ++kind) {
                    const int notes = looked[kind];
                    if (written[kind].size() >= std::max(3.0, 0.3 * notes)) {
                        std::sort(written[kind].begin(), written[kind].end());
                        names[kind] = written[kind][written[kind].size() * 9 / 10] + 0.3 * k.whiteWidth() + std::abs(perPicture);
                    }
                    for (double o : offsets[kind]) {
                        if (o > 1.8 * k.whiteWidth()) continue;
                        const auto same = std::count_if(offsets[kind].cbegin(), offsets[kind].cend(), [&](double y) { return std::abs(y - o) <= std::max(2.0, 0.6 * std::abs(perPicture)); });
                        if (same >= std::max(3.0, 0.15 * notes)) names[kind] = std::max(names[kind], o + std::max(2.0, 0.6 * std::abs(perPicture)));
                    }
                }
                // (Written on some notes, on all: smaller on those of black keys.)
                const double name = std::max(names[0], names[1]);
                std::vector<shhh::Note> more;
                for (size_t x = 0; x < found.size(); ++x) {
                    shhh::Note& note = found[x];
                    QVector<QPair<int, int>> gaps;
                    for (double at : lines[qsizetype(x)])
                        if ((at - note.start) * std::abs(perPicture) > name) gaps << qMakePair(int(std::lround(at)), int(std::lround(at)));
                        else out.perhaps << qMakePair(s.first + note.key, s.times[size_t(std::clamp(int(std::lround(at)), 0, n - 1))]);
                    if (gaps.isEmpty()) continue;
                    shhh::Note rest = note;
                    const int end = int(note.start + note.duration);
                    for (const auto& [from, to] : gaps) {
                        if (from - int(rest.start) < 2 || end - to < 2) continue;
                        shhh::Note head = rest;
                        head.duration = from - rest.start;
                        more.push_back(head);
                        rest.start = to;
                        rest.duration = end - to;
                        ++out.splitByBars;
                    }
                    note = rest;
                }
                found.insert(found.end(), more.begin(), more.end());
            }
        }
    }

    // ---- In seconds, as shhh's own notes.
    const auto when = [&](int f) { return f < n ? s.times[size_t(f)] : s.times.back() + picture; };
    for (const shhh::Note& x : found) {
        const int a = int(std::lround(x.start)), b = std::min(n, a + std::max(1, int(std::lround(x.duration))));
        Note note;
        note.midi = s.first + x.key;
        note.start = when(a);
        note.end = std::max(when(b), note.start + 0.5 * picture);
        note.hand = x.channel;
        QVector<float> clear;
        for (int f = a; f < b; ++f) clear << out.lit[size_t(f) * K + size_t(x.key)];
        std::nth_element(clear.begin(), clear.begin() + clear.size() * 6 / 10, clear.end());
        note.seen = std::clamp<double>(clear[clear.size() * 6 / 10] * (b - a == 1 ? 0.85 : 1.0), 0.01, 1.0);
        note.strength = note.seen;
        out.notes << note;
    }
    std::sort(out.notes.begin(), out.notes.end(), [](const Note& a, const Note& b) { return a.start != b.start ? a.start < b.start : a.midi < b.midi; });
    for (int i = 0; i < out.notes.size(); ++i) out.notes[i].id = i + 1;
    return out;
}

} // namespace Video
