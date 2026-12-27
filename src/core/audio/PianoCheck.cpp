#include "PianoCheck.h"
#include "Decoder.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

namespace Audio {

namespace {
constexpr int kBlock = 32;
constexpr double kStep = double(kBlock) / kSampleRate;
constexpr double kBefore = 0.16;
constexpr int kPartials = 8;
constexpr int kUsed = 6;
constexpr double kCents = 1731.234;
constexpr double kLost = 50;

double decibels(double v) { return 20 * std::log10(v + 1e-7); }

double pitchOf(int midi) { return 440.0 * std::pow(2.0, (midi - 69) / 12.0); }

double stiffnessOf(int midi) { return 0.00007 * std::pow(2.0, std::abs(midi - 45) / 9.0) + 0.00005; }

const std::vector<float>& hann(int size) {
    static const auto make = [](int n) {
        std::vector<float> w(n);
        double sum = 0;
        for (int i = 0; i < n; ++i) sum += w[i] = float(0.5 - 0.5 * std::cos(2 * M_PI * (i + 0.5) / n));
        for (float& v : w) v = float(v / sum);
        return w;
    };
    static const std::vector<float> narrow = make(64), wide = make(32);
    return size == 64 ? narrow : wide;
}

struct Strand {
    std::vector<std::complex<float>> y;
    std::vector<float> level;
};

Strand follow(const float* x, qint64 samples, qint64 from, int steps, double hz, int taps) {
    Strand s;
    const int blocks = steps + taps;
    std::vector<std::complex<float>> base(blocks);
    float across[kBlock], up[kBlock];
    const double turn = -2 * M_PI * hz / kSampleRate;
    for (int i = 0; i < kBlock; ++i) {
        across[i] = float(std::cos(turn * i));
        up[i] = float(std::sin(turn * i));
    }
    std::complex<double> z = 1.0;
    const std::complex<double> step = std::polar(1.0, turn * kBlock);
    qint64 at = from - qint64(taps) * kBlock / 2;
    for (int b = 0; b < blocks; ++b, at += kBlock) {
        float re[4] = {}, im[4] = {};
        if (at >= 0 && at + kBlock <= samples) {
            const float* v = x + at;
            for (int i = 0; i < kBlock; i += 4)
                for (int k = 0; k < 4; ++k) {
                    re[k] += v[i + k] * across[i + k];
                    im[k] += v[i + k] * up[i + k];
                }
        }
        const std::complex<double> sum(double(re[0]) + re[1] + re[2] + re[3], double(im[0]) + im[1] + im[2] + im[3]);
        base[b] = std::complex<float>(sum * z / double(kBlock));
        z *= step;
        if (b % 64 == 63) z /= std::abs(z);
    }
    const std::vector<float>& w = hann(taps);
    s.y.resize(steps);
    s.level.resize(steps);
    for (int t = 0; t < steps; ++t) {
        std::complex<float> sum = 0;
        for (int i = 0; i < taps; ++i) sum += w[i] * base[t + i];
        s.y[t] = sum * 2.0f;
        s.level[t] = std::abs(s.y[t]);
    }
    return s;
}

struct Line { double slope = 0, spread = 0; };

Line fit(const std::vector<float>& level, int a, int b) {
    double sx = 0, sy = 0, sxx = 0, sxy = 0;
    const int n = b - a + 1;
    for (int t = a; t <= b; ++t) {
        const double x = t * kStep, y = decibels(level[t]);
        sx += x; sy += y; sxx += x * x; sxy += x * y;
    }
    const double den = n * sxx - sx * sx;
    Line l;
    if (n < 3 || den <= 0) return l;
    l.slope = (n * sxy - sx * sy) / den;
    const double start = (sy - l.slope * sx) / n;
    double off = 0;
    for (int t = a; t <= b; ++t) {
        const double d = decibels(level[t]) - (start + l.slope * t * kStep);
        off += d * d;
    }
    l.spread = std::sqrt(off / n);
    return l;
}
}

NoteTraits PianoCheck::measure(const float* mono, qint64 samples, double origin, const Note& note) {
    NoteTraits out;
    out.attack = note.attack;
    const int taps = note.midi < 52 ? 64 : 32;
    const double start = note.start - origin, end = note.end - origin, have = double(samples) / kSampleRate;
    const double last = std::min({end, start + kLook, have - taps * kStep / 2});
    const double from = start - kBefore;
    const int steps = int((std::max(last, start + 0.12) - from) / kStep) + 1;
    if (steps < 24 || start < 0) return out;
    out.heard = std::max(0.0, last - start);
    const auto stepOf = [&](double t) { return std::clamp(int((t - from) / kStep), 0, steps - 1); };

    struct Part { double power, rise, onset, slope, spread, wander; };
    std::vector<Part> parts;
    const double blur = 0.48 * taps * kStep, stiff = stiffnessOf(note.midi), base = pitchOf(note.midi);
    for (int h = 1; h <= kPartials && int(parts.size()) < kUsed; ++h) {
        const double hz = base * h * std::sqrt(1 + stiff * h * h);
        if (hz < 60 || hz > 9000) continue;
        const Strand s = follow(mono, samples, qint64(from * kSampleRate), steps, hz, taps);
        int top = stepOf(start - 0.03);
        for (int t = top; t <= stepOf(std::min(start + 0.12, last)); ++t) if (s.level[t] > s.level[top]) top = t;
        double before = 0;
        const int b0 = stepOf(start - 0.13), b1 = stepOf(start - 0.05);
        for (int t = b0; t <= b1; ++t) before += s.level[t];
        before /= b1 - b0 + 1;
        Part p{};
        p.power = s.level[top];
        p.rise = decibels(p.power) - decibels(before);
        const double low = before + 0.1 * (p.power - before), high = before + 0.9 * (p.power - before);
        int late = top;
        while (late > 0 && s.level[late] > high) --late;
        int early = late;
        while (early > 0 && s.level[early] > low) --early;
        p.onset = (late - early) * kStep / blur;
        const int a = std::min(steps - 1, top + 12), b = stepOf(std::max(last - 0.03, start + 0.10));
        if (b - a >= 24) {
            const Line l = fit(s.level, a, b);
            p.slope = l.slope;
            p.spread = l.spread;
        }
        const int gap = 8;
        double weight = 0, sum = 0, squares = 0;
        for (int t = std::max(gap, std::min(steps - 1, top + 4)); t <= b; ++t) {
            const double turn = std::arg(std::complex<double>(s.y[t]) * std::conj(std::complex<double>(s.y[t - gap])));
            const double cents = kCents * turn / (2 * M_PI * gap * kStep) / hz;
            const double w = double(s.level[t]) * s.level[t];
            weight += w;
            sum += w * cents;
            squares += w * cents * cents;
        }
        p.wander = weight > 0 ? std::sqrt(std::max(0.0, squares / weight - sum * sum / weight / weight)) : kLost;
        parts.push_back(p);
    }
    if (parts.empty()) return out;
    std::sort(parts.begin(), parts.end(), [](const Part& a, const Part& b) {
        return a.power * std::clamp(a.rise, 0.5, 20.0) > b.power * std::clamp(b.rise, 0.5, 20.0);
    });
    if (parts.size() > 3) parts.resize(3);
    double total = 0;
    for (const Part& p : parts) {
        total += p.power;
        out.onset += p.power * p.onset;
        out.slope += p.power * std::clamp(p.slope, -400.0, 100.0);
        out.rough += p.power * p.spread;
        out.wander += p.power * p.wander;
    }
    if (total > 0) for (double* v : {&out.onset, &out.slope, &out.rough, &out.wander}) *v /= total;
    return out;
}

double PianoCheck::score(const NoteTraits& t) {
    const double slope = std::clamp(t.slope, -300.0, 60.0), rough = std::clamp(t.rough, 0.0, 10.0);
    const double level = std::clamp(slope + 14, 0.0, 18.0) / 18, watched = std::clamp((t.heard - 0.2) / 0.3, 0.0, 1.0);
    return -3.24
           + 2.36 * std::clamp(t.attack, 0.4, 1.0)
           - 1.38 * std::clamp(t.onset - 1.2, 0.0, 2.0)
           - 1.56 * std::clamp(-slope - 60, 0.0, 150.0) / 100
           - (1.14 + 1.27 * watched) * level
           - 1.51 * std::log(std::max(1.0, rough))
           - 0.32 * std::clamp(0.6 - rough, 0.0, 0.6) / 0.6
           - 1.41 * std::clamp(1.0 - t.wander, 0.0, 1.0)
           + 0.40 * std::log(std::clamp(t.wander, 9.0, 60.0) / 9.0)
           + 3.27 * std::clamp(t.heard, 0.08, 0.35) / 0.35;
}

QVector<bool> PianoCheck::keep(const QVector<Vote>& votes, double open) {
    constexpr double kAround = 4.0, kDoubt = -0.5, kDoubtWeight = 0.8, kShut = -0.4;
    const int n = int(votes.size());
    QVector<bool> out(n, false);
    QVector<double> level(n), foreign(n);
    int a = 0, b = 0;
    for (int i = 0; i < n; ++i) {
        while (votes[a].start < votes[i].start - kAround) ++a;
        while (b < n && votes[b].start <= votes[i].start + kAround) ++b;
        double sum = kDoubt * kDoubtWeight, weight = kDoubtWeight;
        int other = 0;
        for (int k = a; k < b; ++k) {
            const Vote& v = votes[k];
            const double seen = std::clamp((v.heard - 0.08) / 0.32, 0.05, 1.0), w = seen * seen * (v.midi < 50 ? 0.4 : 1.0);
            sum += w * std::clamp(v.score, -2.0, 2.0);
            weight += w;
            other += v.score < -1.5;
        }
        level[i] = sum / weight;
        foreign[i] = double(other) / (b - a);
    }
    for (int i = 0; i < n;) {
        if (level[i] < kShut) { ++i; continue; }
        int j = i;
        double best = level[i];
        while (j < n && level[j] >= kShut) best = std::max(best, level[j++]);
        for (int k = i; k < j && best >= open; ++k) out[k] = votes[k].score > -3.2 + 1.7 * std::clamp((foreign[k] - 0.12) / 0.15, 0.0, 1.0);
        i = j;
    }
    return out;
}

}
