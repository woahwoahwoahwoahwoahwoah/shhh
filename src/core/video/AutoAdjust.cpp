#include "AutoAdjust.h"
#include "core/audio/Transcription.h"   // noteName

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <numeric>

namespace Video {

// ================================================================== pictures
void addSample(Samples* s, const Picture& p) {
    if (p.isNull()) return;
    if (s->isEmpty()) {
        s->picture = QSize(p.width, p.height);
        s->scale = std::max(1, (p.width + 1279) / 1280);
        s->width = p.width / s->scale;
        s->height = p.height / s->scale;
    }
    if (s->picture != QSize(p.width, p.height) || s->width < 8 || s->height < 8) return;
    const int k = s->scale, area = k * k;
    std::vector<std::uint8_t> out(size_t(s->width) * size_t(s->height) * 3);
    std::uint8_t* q = out.data();
    for (int y = 0; y < s->height; ++y)
        for (int x = 0; x < s->width; ++x) {
            int r = 0, g = 0, b = 0;
            for (int j = 0; j < k; ++j) {
                const std::uint8_t* a = p.row(y * k + j) + size_t(x) * size_t(k) * 4;
                for (int i = 0; i < k; ++i, a += 4) { r += a[0]; g += a[1]; b += a[2]; }
            }
            *q++ = std::uint8_t(r / area);
            *q++ = std::uint8_t(g / area);
            *q++ = std::uint8_t(b / area);
        }
    s->rgb.push_back(std::move(out));
    s->times.push_back(p.time);
}

bool takeSamples(File& video, double from, double to, Samples* out, const std::atomic_bool* cancel, QString* error, const std::function<void(double)>& progress) {
    error->clear();
    *out = Samples{};
    const double end = to > 0 && video.seconds() > 0 ? std::min(to, video.seconds()) : to > 0 ? to : video.seconds();
    Picture p;
    if (!(end > from)) {   // the file doesn't say how long it is: from its start on
        double next = from;
        while (int(out->rgb.size()) < kSamples && video.next(&p, 0, -1, error)) {
            if (*cancel) return false;
            if (p.time < next) continue;
            addSample(out, p);
            next = p.time + 2.5;
            if (progress) progress(double(out->rgb.size()) / kSamples);
        }
    } else {
        // Not the very beginning and end, where titles are.
        QString why;
        for (int i = 0; i < kSamples; ++i) {
            if (*cancel) return false;
            if (video.at(from + (end - from) * (0.06 + 0.88 * (i + 0.5) / kSamples), &p, &why)) addSample(out, p);
            if (progress) progress((i + 1.0) / kSamples);
        }
        if (out->isEmpty()) *error = why;
    }
    if (*cancel) return false;
    if (out->isEmpty()) {
        if (error->isEmpty()) *error = QStringLiteral("No picture could be read from the video");
        return false;
    }
    return true;
}

// ==================================================================== colors
namespace {
struct Rgb { double r = 0, g = 0, b = 0; };
double luma(QRgb c) { return 0.299 * qRed(c) + 0.587 * qGreen(c) + 0.114 * qBlue(c); }

QRgb medianColor(QVector<QRgb> colors) {
    if (colors.isEmpty()) return 0;
    std::array<int, 3> m{};
    QVector<int> v(colors.size());
    for (int c = 0; c < 3; ++c) {
        for (int i = 0; i < colors.size(); ++i) v[i] = c == 0 ? qRed(colors[i]) : c == 1 ? qGreen(colors[i]) : qBlue(colors[i]);
        std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
        m[size_t(c)] = v[v.size() / 2];
    }
    return qRgb(m[0], m[1], m[2]);
}

// One color, or two when it comes in a lighter and a darker shade (a key that glows as it's struck).
QVector<QRgb> shades(QVector<QRgb> colors) {
    if (colors.isEmpty()) return {};
    std::sort(colors.begin(), colors.end(), [](QRgb a, QRgb b) { return luma(a) < luma(b); });
    const int n = int(colors.size());
    if (n >= 12 && luma(colors[n * 85 / 100]) - luma(colors[n * 15 / 100]) > 60) return {medianColor(colors.mid(0, n / 2)), medianColor(colors.mid(n / 2))};
    return {medianColor(colors)};
}
} // namespace

QVector<Light> learnLights(const QVector<Look>& lit, int least) {
    if (lit.isEmpty()) return {};
    struct Group { QVector<QRgb> white, black; double pitch = 0; int n = 0; };
    QVector<Group> groups;
    QVector<int> colored;
    std::array<double, 72> hist{};
    QVector<int> bin(lit.size(), -1);
    for (int i = 0; i < lit.size(); ++i) {
        const QRgb c = lit[i].color;
        const int r = qRed(c), g = qGreen(c), b = qBlue(c), hi = std::max({r, g, b}), d = hi - std::min({r, g, b});
        if (d < 28) continue;                        // gray: a shadow, a spark, or keys lit in white
        double h = hi == r ? double(g - b) / d : hi == g ? 2 + double(b - r) / d : 4 + double(r - g) / d;
        if (h < 0) h += 6;
        bin[i] = std::clamp(int(h * 12), 0, 71);
        ++hist[size_t(bin[i])];
        colored << i;
    }
    const auto put = [&lit](Group& g, int i) {
        (isBlack(lit[i].midi) ? g.black : g.white) << lit[i].color;
        g.pitch += lit[i].midi;
        ++g.n;
    };
    if (colored.size() < least || colored.size() < lit.size() / 4) {
        if (lit.size() < least) return {};
        Group g;
        for (int i = 0; i < lit.size(); ++i) put(g, i);
        groups << g;
    } else {
        std::array<double, 72> smooth{};
        for (int i = 0; i < 72; ++i) {
            const auto at = [&](int o) { return hist[size_t((i + o + 72) % 72)]; };
            smooth[size_t(i)] = (3 * at(0) + 2 * (at(-1) + at(1)) + at(-2) + at(2)) / 9;
        }
        std::array<bool, 72> taken{};
        for (int round = 0; round < 10; ++round) {
            int top = -1;
            for (int i = 0; i < 72; ++i) if (!taken[size_t(i)] && (top < 0 || smooth[size_t(i)] > smooth[size_t(top)])) top = i;
            if (top < 0 || smooth[size_t(top)] <= 0) break;
            const double peak = smooth[size_t(top)];
            std::array<bool, 72> mine{};
            mine[size_t(top)] = true;
            for (int step : {1, -1}) {
                double low = peak;
                for (int o = 1; o <= 6; ++o) {
                    const size_t i = size_t((top + step * o + 144) % 72);
                    if (taken[i] || smooth[i] < 0.08 * peak || smooth[i] > 1.6 * low) break;   // (rising again: the next color's)
                    low = std::min(low, smooth[i]);
                    mine[i] = true;
                }
            }
            Group g;
            for (int i : colored) if (mine[size_t(bin[i])]) put(g, i);
            for (size_t i = 0; i < 72; ++i) taken[i] = taken[i] || mine[i];
            if (g.n >= std::max<qsizetype>(least, colored.size() * 3 / 100)) groups << g;
        }
        if (groups.isEmpty()) return {};
    }
    std::sort(groups.begin(), groups.end(), [](const Group& a, const Group& b) { return a.pitch / a.n < b.pitch / b.n; });
    const bool rainbow = groups.size() > 6;          // a color for every pitch: they don't tell hands apart
    QVector<Light> out;
    for (int h = 0; h < groups.size(); ++h) {
        const Group& g = groups[h];
        const int hand = rainbow ? 0 : h;
        QVector<QRgb> white = shades(g.white), black = shades(g.black);
        // Not seen on the other kind of key: what it most likely looks like there.
        if (white.isEmpty()) for (QRgb c : black) white << qRgb(qRed(c) + (255 - qRed(c)) * 3 / 10, qGreen(c) + (255 - qGreen(c)) * 3 / 10, qBlue(c) + (255 - qBlue(c)) * 3 / 10);
        if (black.isEmpty()) for (QRgb c : white) black << qRgb(qRed(c) * 62 / 100, qGreen(c) * 62 / 100, qBlue(c) * 62 / 100);
        for (QRgb c : white) out << Light{c, false, hand, true};
        for (QRgb c : black) out << Light{c, true, hand, true};
    }
    return out;
}

// ================================================================== keyboard
namespace {
// The video at rest: every pixel's median over the samples, so falling notes and lit keys aren't in it.
struct Plane {
    int w = 0, h = 0;
    std::vector<std::uint8_t> rgb;
    std::vector<float> light;
    double tilt = 0;                                  // rows follow it: y grows by this per pixel across
    const std::uint8_t* at(int x, int y) const { return rgb.data() + (size_t(y) * size_t(w) + size_t(x)) * 3; }
    float lum(double x, double y) const {
        const int xi = std::clamp(int(std::lround(x)), 0, w - 1), yi = int(std::lround(y + (x - w / 2.0) * tilt));
        return yi < 0 || yi >= h ? 0.f : light[size_t(yi) * size_t(w) + size_t(xi)];
    }
};

Plane atRest(const Samples& s) {
    Plane p;
    p.w = s.width;
    p.h = s.height;
    const size_t size = size_t(p.w) * size_t(p.h) * 3, n = s.rgb.size();
    p.rgb.resize(size);
    std::vector<std::uint8_t> v(n);
    for (size_t i = 0; i < size; ++i) {
        for (size_t j = 0; j < n; ++j) v[j] = s.rgb[j][i];
        std::nth_element(v.begin(), v.begin() + long(n / 2), v.end());
        p.rgb[i] = v[n / 2];
    }
    p.light.resize(size / 3);
    for (size_t i = 0; i < p.light.size(); ++i) p.light[i] = 0.299f * p.rgb[i * 3] + 0.587f * p.rgb[i * 3 + 1] + 0.114f * p.rgb[i * 3 + 2];
    return p;
}

// Black keys come in twos and threes: the steps between their centers go short, long, short, short,
// long, from C sharp on. Nothing else in a picture does that over octaves.
constexpr bool kLong[5] = {false, true, false, false, true};
constexpr int kSemitone[5] = {1, 3, 6, 8, 10};

struct Row {
    int y = 0;
    int phase = 0;                                    // which of the five the first of `centers` is
    QVector<double> centers, widths;
    double step = 0, bright = 0, dark = 0;            // the short step; how light white and black are in it
    int n() const { return int(centers.size()); }
};

Row readRow(const Plane& p, int y) {
    Row row;
    row.y = y;
    const int w = p.w;
    std::vector<float> v(static_cast<size_t>(w));
    std::array<int, 256> hist{};
    for (int x = 0; x < w; ++x) { v[size_t(x)] = p.lum(x, y); ++hist[size_t(std::clamp(int(v[size_t(x)]), 0, 255))]; }
    const auto level = [&](double share) { int sum = 0; for (int i = 0; i < 256; ++i) if ((sum += hist[size_t(i)]) >= share * w) return i; return 255; };
    row.dark = level(0.08);
    row.bright = level(0.94);
    if (row.bright - row.dark < 55) return row;
    const float mid = float((row.dark + row.bright) / 2);
    struct Run { double a, b; double width() const { return b - a; } double center() const { return (a + b) / 2; } };
    QVector<Run> runs;
    double start = -0.5;
    bool dark = v[0] < mid;
    for (int x = 1; x <= w; ++x) {
        const bool now = x < w && v[size_t(x)] < mid;
        if (now == dark && x < w) continue;
        const double edge = x == w ? w - 0.5 : x - 1 + double(v[size_t(x - 1)] - mid) / double(v[size_t(x - 1)] - v[size_t(x)]);
        if (dark) runs << Run{start, edge};
        else start = edge;
        dark = now;
    }
    if (runs.size() < 7) return row;
    // Black keys are all as wide: the width most of the runs share.
    double width = 0;
    int most = 0;
    for (const Run& r : runs) {
        if (r.width() < 2) continue;
        int n = 0;
        for (const Run& o : runs) n += o.width() > 0.65 * r.width() && o.width() < 1.5 * r.width();
        if (n > most || (n == most && r.width() > width)) { most = n; width = r.width(); }
    }
    if (most < 7) return row;
    QVector<Run> keys;
    for (const Run& r : runs) if (r.width() > 0.6 * width && r.width() < 1.6 * width) keys << r;
    if (keys.size() < 7) return row;
    QVector<double> steps;
    for (int i = 1; i < keys.size(); ++i) steps << keys[i].center() - keys[i - 1].center();
    QVector<double> sorted = steps;
    std::sort(sorted.begin(), sorted.end());
    // Three of five steps are short ones: so is the middle one (and those like it average it out).
    double step = sorted[sorted.size() / 2];
    double sum = 0;
    int near = 0;
    for (double s : steps) if (std::abs(s - step) < 0.2 * step) { sum += s; ++near; }
    step = sum / near;
    if (width / step < 0.25 || width / step > 0.9) return row;
    int best = 0, from = 0, phase = 0;
    for (int ph = 0; ph < 5; ++ph) {
        int length = 0;
        for (int i = 0; i < steps.size(); ++i) {
            const double q = steps[i] / step;
            const bool shortOne = q > 0.72 && q < 1.35, longOne = q >= 1.35 && q < 2.4;
            const bool fits = kLong[(ph + i) % 5] ? longOne : shortOne;
            length = fits ? length + 1 : 0;
            if (length > best) { best = length; from = i - length + 1; phase = (ph + from) % 5; }
        }
    }
    if (best < 6) return row;                         // (seven keys: more than an octave of them)
    row.phase = phase;
    row.step = step;
    for (int i = from; i <= from + best; ++i) { row.centers << keys[i].center(); row.widths << keys[i].width(); }
    return row;
}

struct Band { int first = 0, last = 0; double weight = 0; QVector<Row> rows; };

Band bestBand(const Plane& p) {
    Band best, now;
    int missed = 0;
    const auto close = [&] { if (now.rows.size() >= 3 && now.weight >= best.weight) best = now; now = Band{}; missed = 0; };   // (of two alike, the lower one)
    for (int y = 0; y < p.h; ++y) {
        const Row r = readRow(p, y);
        const bool same = r.n() && !now.rows.isEmpty() && std::abs(r.step - now.rows.last().step) < 0.1 * r.step;
        if (r.n() && (now.rows.isEmpty() || same)) {
            if (now.rows.isEmpty()) now.first = y;
            now.last = y;
            now.weight += r.n();
            now.rows << r;
            missed = 0;
        } else if (!now.rows.isEmpty() && (r.n() || ++missed > 3)) {
            close();
            if (r.n()) { now.first = now.last = y; now.weight = r.n(); now.rows << r; }
        }
    }
    close();
    return best;
}

// Least squares of up to three unknowns.
bool solve(double a[3][4], double* out) {
    for (int i = 0; i < 3; ++i) {
        int pivot = i;
        for (int j = i + 1; j < 3; ++j) if (std::abs(a[j][i]) > std::abs(a[pivot][i])) pivot = j;
        if (std::abs(a[pivot][i]) < 1e-9) return false;
        for (int k = 0; k < 4; ++k) std::swap(a[i][k], a[pivot][k]);
        for (int j = 0; j < 3; ++j) {
            if (j == i) continue;
            const double f = a[j][i] / a[i][i];
            for (int k = i; k < 4; ++k) a[j][k] -= f * a[i][k];
        }
    }
    for (int i = 0; i < 3; ++i) out[i] = a[i][3] / a[i][i];
    return true;
}

double median(QVector<double> v) {
    if (v.isEmpty()) return 0;
    std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
    return v[v.size() / 2];
}

// Where in a range of rows the keys' centers differ least from each other (no letter, glow or shadow
// on them), near where `wanted` of the way down it is.
double calmRow(const Plane& p, const QVector<double>& centers, double from, double to, double wanted) {
    if (to - from < 2) return (from + to) / 2;
    double best = 1e9, at = (from + to) / 2;
    for (double y = from; y <= to; y += 1) {
        double worst = 0;
        for (int o = -1; o <= 1; ++o) {
            double sum = 0, square = 0;
            for (double x : centers) { const double l = p.lum(x, y + o); sum += l; square += l * l; }
            const double n = double(centers.size());
            worst = std::max(worst, std::sqrt(std::max(0.0, square / n - sum * sum / n / n)));
        }
        const double cost = worst + 14 * std::abs((y - from) / (to - from) - wanted);
        if (cost < best) { best = cost; at = y; }
    }
    return at;
}
} // namespace

Adjustment findKeyboard(const Samples& s) {
    Adjustment out;
    out.keyboard = Keyboard::guess(s.picture);
    if (s.isEmpty()) return out;
    Plane p = atRest(s);
    out.rest = QImage(p.rgb.data(), p.w, p.h, p.w * 3, QImage::Format_RGB888).copy();
    Band band = bestBand(p);
    // Not level? A little turned, then.
    if (band.weight < 40 || band.rows.size() < 6) {
        Band better = band;
        double tilt = 0;
        for (double degrees : {0.5, -0.5, 1.0, -1.0, 1.5, -1.5, 2.0, -2.0, 3.0, -3.0, 4.0, -4.0, 5.0, -5.0}) {
            p.tilt = std::tan(degrees * std::numbers::pi / 180);
            const Band b = bestBand(p);
            if (b.weight > 1.5 * better.weight) { better = b; tilt = p.tilt; }
        }
        band = better;
        p.tilt = tilt;
    }
    if (band.rows.size() < 3) {
        out.doubts << QStringLiteral("No piano keyboard was found in the picture. Put the points on the keys yourself: drag the keyboard's ends and heights onto it.");
        return out;
    }
    out.found = true;

    // The black keys: each one's middle, over all the rows it's in.
    const Row& longest = *std::max_element(band.rows.begin(), band.rows.end(), [](const Row& a, const Row& b) { return a.n() < b.n(); });
    const int n = longest.n();
    QVector<double> centers, widths;
    for (int j = 0; j < n; ++j) {
        QVector<double> c, w;
        for (const Row& r : band.rows)
            for (int i = 0; i < r.n(); ++i) if (std::abs(r.centers[i] - longest.centers[j]) < 0.3 * longest.step) { c << r.centers[i]; w << r.widths[i]; }
        centers << median(c);
        widths << median(w);
    }
    // Its rows: where most of them are (the ends of the keys can be rounded, or glow).
    int top = band.last, blackEnd = band.first;
    for (const Row& r : band.rows) if (r.n() >= 0.6 * n) { top = std::min(top, r.y); blackEnd = std::max(blackEnd, r.y); }
    const double bright = median([&] { QVector<double> v; for (const Row& r : band.rows) v << r.bright; return v; }());
    const double dark = median([&] { QVector<double> v; for (const Row& r : band.rows) v << r.dark; return v; }());
    const double mid = (bright + dark) / 2;

    // The keys between them: where the first C is, how wide a white key, how far black ones sit to the side.
    static constexpr double kAlong[5] = {0, 2, 3, 4.5, 6}, kSide[5] = {1, -1, 1, 0, -1};
    double m[3][4]{};
    for (int j = 0; j < n; ++j) {
        const int i = longest.phase + j;
        const double f[3] = {1, 7.0 * (i / 5) + kAlong[i % 5], kSide[i % 5]};
        for (int a = 0; a < 3; ++a) {
            for (int b = 0; b < 3; ++b) m[a][b] += f[a] * f[b];
            m[a][3] += f[a] * centers[j];
        }
    }
    double fit[3]{};
    if (!solve(m, fit) || fit[1] < 2.2) { out.found = false; out.doubts << QStringLiteral("Something like a keyboard was seen, but its keys are too small to tell apart"); return out; }
    double c0 = fit[0], white = fit[1], ratio = fit[2] / fit[1];
    const auto blackAt = [&](int i) { return c0 + white * (7.0 * (i / 5) + kAlong[i % 5]) + white * ratio * kSide[i % 5]; };
    double square = 0, worst = 0;
    for (int j = 0; j < n; ++j) { const double d = std::abs(centers[j] - blackAt(longest.phase + j)); square += d * d; worst = std::max(worst, d); }
    const double off = std::sqrt(square / n) / white;

    // The white keys below them, down to where they end.
    QVector<double> inner;
    const int lastBlack = longest.phase + n - 1;
    static constexpr int kWhiteLeft[5] = {0, 1, 3, 4, 5};                    // the white key just left of each black one
    int iL = 7 * (longest.phase / 5) + kWhiteLeft[longest.phase % 5], iR = 7 * (lastBlack / 5) + kWhiteLeft[lastBlack % 5] + 1;
    for (int i = iL; i <= iR; ++i) inner << c0 + white * i;
    int bottom = blackEnd, misses = 0;
    for (int y = blackEnd + 2; y < p.h; ++y) {
        int ok = 0;
        for (double x : inner) ok += p.lum(x, y) > dark + 0.7 * (bright - dark);
        if (ok >= 0.75 * inner.size()) { bottom = y; misses = 0; }
        else if (y > blackEnd + 4 && ++misses > 4) break;
    }
    const double whiteTall = bottom - blackEnd;
    const bool noWhites = whiteTall < 4;

    // The lines between white keys, where they can be seen, say best where each one is.
    if (!noWhites) {
        QVector<double> column(p.w);
        const int a = blackEnd + std::max(2, int(0.15 * whiteTall)), b = blackEnd + std::max(3, int(0.75 * whiteTall));
        for (int x = 0; x < p.w; ++x) { double sum = 0; for (int y = a; y <= b; ++y) sum += p.lum(x, y); column[x] = sum / (b - a + 1); }
        double sx = 0, sy = 0, sxx = 0, sxy = 0;
        int seen = 0;
        for (int i = iL; i < iR; ++i) {
            const double want = c0 + white * (i + 0.5);
            double deepest = 0, at = 0;
            const int reach = std::max(1, int(std::lround(0.28 * white)));
            for (int x = int(std::lround(want)) - reach; x <= int(std::lround(want)) + reach; ++x) {
                const int o = std::max(2, int(std::lround(0.22 * white)));
                if (x - o < 0 || x + o >= p.w) continue;
                const double d = (column[x - o] + column[x + o]) / 2 - column[x];
                if (d > deepest) { deepest = d; at = x; }
            }
            if (deepest < 4) continue;
            // (Between pixels: where the dip's middle is.)
            const int x = int(at);
            if (x > 0 && x + 1 < p.w) {
                const double l = column[x - 1], c = column[x], r = column[x + 1], bend = l - 2 * c + r;
                if (bend > 1e-6) at = x + std::clamp(0.5 * (l - r) / bend, -0.5, 0.5);
            }
            sx += i + 0.5;
            sy += at;
            sxx += (i + 0.5) * (i + 0.5);
            sxy += (i + 0.5) * at;
            ++seen;
        }
        if (seen >= 6 && seen >= 0.6 * (iR - iL)) {
            const double w2 = (seen * sxy - sx * sy) / (seen * sxx - sx * sx), c2 = (sy - w2 * sx) / seen;
            if (std::abs(w2 - white) < 0.03 * white && std::abs((c2 + w2 * (iL + iR) / 2) - (c0 + white * (iL + iR) / 2)) < 0.3 * white) {
                white = w2;
                c0 = c2;
                // Where the black ones sit between them, then.
                double side = 0, k = 0;
                for (int j = 0; j < n; ++j) {
                    const int i = longest.phase + j;
                    if (kSide[i % 5] == 0) continue;
                    side += kSide[i % 5] * (centers[j] - c0 - white * (7.0 * (i / 5) + kAlong[i % 5]));
                    ++k;
                }
                if (k > 0) ratio = side / k / white;
            }
        }
    }
    ratio = std::clamp(ratio, 0.05, 0.75);

    // Outward, as long as there are keys: white where a white one would be, dark where a black one would.
    const double blackRow = top + 0.5 * (blackEnd - top), whiteRow = noWhites ? blackEnd - 2 : blackEnd + 0.45 * whiteTall;
    const auto isWhiteThere = [&](int i) {
        const double x = c0 + white * i;
        if (x < -0.5 + 0.3 * white || x > p.w - 0.5 - 0.3 * white) return false;
        double sum = 0;
        for (int o = -2; o <= 2; ++o) sum += p.lum(x + o * 0.1 * white, whiteRow);
        return sum / 5 > dark + 0.65 * (bright - dark);
    };
    const auto isBlackThere = [&](int i) {           // the i-th black one from C sharp of octave 0
        const double x = blackAt(i);
        return x < 0 || x > p.w - 1 || p.lum(x, blackRow) < mid;
    };
    const auto blackBetween = [](int i) -> int {     // the black one between white i and i + 1 (−1000: E–F and B–C have none)
        const int o = int(std::floor(i / 7.0)), k = i - 7 * o;
        static constexpr int which[7] = {0, 1, -1, 2, 3, 4, -1};
        return which[k] < 0 ? -1000 : 5 * o + which[k];
    };
    // (blackAt counts from octave 0: for what's before it, octave by octave the other way.)
    const auto blackOk = [&](int i) {
        const int b = blackBetween(i);
        if (b == -1000) return true;
        if (b >= 0) return isBlackThere(b);
        const int o = int(std::floor(b / 5.0)), k = b - 5 * o;
        const double x = c0 + white * (7.0 * o + kAlong[k]) + white * ratio * kSide[k];
        return x < 0 || x > p.w - 1 || p.lum(x, blackRow) < mid;
    };
    while (iL > -60 && isWhiteThere(iL - 1) && blackOk(iL - 1)) --iL;
    while (iR < 120 && isWhiteThere(iR + 1) && blackOk(iR)) ++iR;
    const bool cutLeft = c0 + white * (iL - 0.5) < 0.35 * white, cutRight = c0 + white * (iR + 0.5) > p.w - 1 - 0.35 * white;

    // Which notes they are. The picture says which is C; how many there are says which C, most of the time.
    const int whites = iR - iL + 1, firstStep = ((iL % 7) + 7) % 7, lastStep = ((iR % 7) + 7) % 7;
    static constexpr int kWhiteSemitone[7] = {0, 2, 4, 5, 7, 9, 11};
    int first = -1;
    double sure = 0.95;
    struct Piano { int whites, step, midi; };
    for (const Piano& k : {Piano{52, 5, 21}, Piano{45, 2, 28}, Piano{43, 2, 28}, Piano{36, 0, 36}, Piano{29, 0, 36}, Piano{75, 0, 0}})
        if (whites == k.whites && firstStep == k.step) { first = k.midi; sure = k.whites == 29 ? 0.8 : 0.95; }
    if (first < 0 && firstStep == 5 && whites >= 36 && whites < 52) { first = 21; sure = 0.85; }               // a piano cut off on the right
    if (first < 0 && lastStep == 0 && whites >= 36 && whites < 52) { first = whiteAt(108, -(whites - 1)); sure = 0.85; }   // on the left
    if (first < 0) {
        // The octave that puts the middle of it nearest to the middle of most music.
        double near = 1e9;
        for (int o = 0; o < 10; ++o) {
            const int f = 12 * o + kWhiteSemitone[firstStep], l = whiteAt(f, whites - 1);
            if (f < 12 || l > 120) continue;
            const double d = std::abs((f + l) / 2.0 - 62) + (f < 21 || l > 108 ? 12 : 0);
            if (d < near) { near = d; first = f; }
        }
        if (first < 0) first = 12 + kWhiteSemitone[firstStep];
        sure = 0.5;
    }

    // Into the video's own pixels.
    const double k = s.scale, shift = (k - 1) / 2;
    const auto big = [&](double v) { return v * k + shift; };
    const double middle = p.w / 2.0;
    const auto level = [&](double y, double x) { return y + (x - middle) * p.tilt; };   // a tilted row's height at x
    Keyboard& key = out.keyboard;
    key = Keyboard{};
    key.picture = s.picture;
    key.first = first;
    key.last = whiteAt(first, whites - 1);
    key.left = big(c0 + white * (iL - 0.5));
    key.right = big(c0 + white * (iR + 0.5));
    key.blackRatio = ratio;
    const double x0 = c0 + white * iL;
    key.angle = std::atan(p.tilt) * 180 / std::numbers::pi;
    key.top = big(level(top, x0));
    key.blackBottom = big(level(blackEnd, x0));
    key.bottom = big(level(noWhites ? blackEnd : bottom, x0));
    QVector<double> whiteCenters, blackCenters;
    for (int i = iL; i <= iR; ++i) whiteCenters << c0 + white * i;
    for (int j = 0; j < n; ++j) blackCenters << centers[j];
    const double blackTall = blackEnd - top;
    const double wy = noWhites ? blackEnd - 0.1 * blackTall : calmRow(p, whiteCenters, blackEnd + std::max(2.0, 0.14 * whiteTall), bottom - std::max(1.0, 0.1 * whiteTall), 0.35);
    const double by = calmRow(p, blackCenters, top + 0.4 * blackTall, blackEnd - std::max(1.0, 0.14 * blackTall), 0.55);
    key.whiteY = big(level(wy, x0));
    key.blackY = big(level(by, x0));
    // Keys that sit elsewhere than an even keyboard has them.
    for (int j = 0; j < n; ++j) {
        const int i = longest.phase + j, midi = first + 12 * (i / 5) + kSemitone[i % 5] - (12 * int(std::floor(iL / 7.0)) + kWhiteSemitone[firstStep]);
        const double d = centers[j] - (c0 + white * (7.0 * (i / 5) + kAlong[i % 5]) + white * ratio * kSide[i % 5]);
        if (std::abs(d) > 0.1 * white && key.contains(midi)) key.moved.insert(midi, QPointF(d * k, 0));
    }

    // ---- The colors: every key in every sample that isn't as it is at rest.
    QVector<Look> lit;
    int hidden = 0;
    const int rx = std::max(0, int(std::lround(0.14 * white))), ry = std::max(1, int(std::lround(0.1 * white)));
    const auto patch = [&](const std::vector<std::uint8_t>& rgb, const QPointF& at, int wide) {
        const int cx = int(std::lround((at.x() - shift) / k)), cy = int(std::lround((at.y() - shift) / k));
        int r = 0, g = 0, b = 0, count = 0;
        for (int y = std::max(0, cy - ry); y <= std::min(p.h - 1, cy + ry); ++y)
            for (int x = std::max(0, cx - wide); x <= std::min(p.w - 1, cx + wide); ++x) {
                const std::uint8_t* q = rgb.data() + (size_t(y) * size_t(p.w) + size_t(x)) * 3;
                r += q[0]; g += q[1]; b += q[2]; ++count;
            }
        return count ? qRgb(r / count, g / count, b / count) : qRgb(0, 0, 0);
    };
    QVector<QRgb> rest;
    QVector<int> midis;
    for (int midi = key.first; midi <= key.last; ++midi) { midis << midi; rest << patch(p.rgb, key.point(midi), isBlack(midi) ? std::max(0, rx - 1) : rx); }
    for (const auto& rgb : s.rgb) {
        QVector<Look> now;
        for (int i = 0; i < midis.size(); ++i) {
            const QRgb c = patch(rgb, key.point(midis[i]), isBlack(midis[i]) ? std::max(0, rx - 1) : rx);
            if (apart(c, rest[i]) > 45) now << Look{midis[i], c, rest[i]};
        }
        if (now.size() > 0.35 * midis.size()) ++hidden;       // a title, a fade: not the keyboard
        else lit << now;
    }
    key.lights = learnLights(lit, 2);

    // ---- How sure all that is.
    double c = 1;
    out.facts << QStringLiteral("%1 (%2 white keys, %3 pixels wide)").arg(key.rangeText()).arg(whites).arg(key.whiteWidth(), 0, 'f', 1);
    // (All 88 keys in the picture: there are none beyond.)
    if ((cutLeft || cutRight) && key.last - key.first < 87) out.facts << QStringLiteral("The keyboard goes on past the picture's %1").arg(cutLeft && cutRight ? QStringLiteral("edges") : cutLeft ? QStringLiteral("left edge") : QStringLiteral("right edge"));
    if (std::abs(key.angle) > 0.2) out.facts << QStringLiteral("It's turned by %1°").arg(key.angle, 0, 'f', 1);
    const int hands = key.hands();
    if (hands > 0) out.facts << (hands == 1 ? QStringLiteral("Keys light up in one color") : QStringLiteral("Keys light up in %1 colors").arg(hands));
    if (n < 10) { c *= 0.75; out.doubts << QStringLiteral("Only %1 black keys could be told apart. Check that the points sit on the right keys.").arg(n); }
    int inPlace = 0, expected = 0;
    for (int i = iL; i < iR; ++i) if (blackBetween(i) != -1000) { ++expected; inPlace += blackOk(i); }
    if (expected && inPlace < 0.9 * expected) { c *= 0.7; out.doubts << QStringLiteral("Some keys don't look like the others. Check the points on them."); }
    if (off > 0.09 || worst > 0.3 * white) { c *= 0.75; out.doubts << QStringLiteral("The keys aren't evenly spaced (a camera's view?). Check the points at both ends, and drag those that miss their key."); }
    if (white * k < 6.5) { c *= 0.8; out.doubts << QStringLiteral("The keys are only %1 pixels wide: a larger version of the video would be read better.").arg(white * k, 0, 'f', 1); }
    if (noWhites) { c *= 0.7; out.doubts << QStringLiteral("The lower part of the white keys isn't in the picture, so they're looked at between the black ones. Check the points on the white keys."); }
    if (sure < 0.75) {
        c *= 0.7;
        out.doubts << QStringLiteral("Which octave this is can't be seen: the lowest key was taken to be %1. If that's wrong, change First key.").arg(Audio::noteName(first));
    }
    if (hidden > int(s.rgb.size()) / 3) { c *= 0.75; out.doubts << QStringLiteral("The keyboard isn't in the picture for part of the video. Nothing is read while it's gone."); }
    if (key.lights.isEmpty()) { c *= 0.6; out.doubts << QStringLiteral("No key was seen lighting up in the pictures looked at. Go to a moment where keys are lit and check that the points sit on them."); }
    out.confidence = c * sure;
    return out;
}

} // namespace Video
