#include "PianoCheck.h"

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
constexpr double kClearRise = 6;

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

double logit(double p) {
    p = std::clamp(p, 0.01, 0.995);
    return std::log(p / (1 - p));
}
double share(double logit) { return 1 / (1 + std::exp(-logit)); }
}

NoteTraits PianoCheck::measure(const float* mono, qint64 samples, double origin, const Note& note) {
    NoteTraits out;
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
    int clear = 0;
    const double blur = 0.48 * taps * kStep, stiff = stiffnessOf(note.midi), base = pitchOf(note.midi);
    for (int h = 1; h <= kPartials && int(parts.size()) < kUsed; ++h) {
        const double hz = base * h * std::sqrt(1 + stiff * h * h);
        if (hz < 60 || hz > 9000) continue;
        const Strand s = follow(mono, samples, qint64(from * kSampleRate), steps, hz, taps);
        int top = stepOf(start - 0.03);
        for (int t = top; t <= stepOf(std::min(start + 0.12, std::max(last, start + 0.05))); ++t) if (s.level[t] > s.level[top]) top = t;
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
        clear += p.rise > kClearRise;
        parts.push_back(p);
    }
    if (parts.empty()) return out;
    out.rises = double(clear) / double(parts.size());
    std::sort(parts.begin(), parts.end(), [](const Part& a, const Part& b) {
        return a.power * std::clamp(a.rise, 0.5, 20.0) > b.power * std::clamp(b.rise, 0.5, 20.0);
    });
    if (parts.size() > 3) parts.resize(3);
    double total = 0;
    for (const Part& p : parts) {
        total += p.power;
        out.rise += p.power * std::clamp(p.rise, -10.0, 40.0);
        out.onset += p.power * p.onset;
        out.slope += p.power * std::clamp(p.slope, -400.0, 100.0);
        out.rough += p.power * p.spread;
        out.wander += p.power * p.wander;
    }
    if (total > 0) for (double* v : {&out.rise, &out.onset, &out.slope, &out.rough, &out.wander}) *v /= total;
    return out;
}

double PianoCheck::struck(const NoteTraits& t) {
    const double watched = std::clamp((t.heard - 0.1) / 0.25, 0.0, 1.0);
    const double score = 0.69
           - 0.91 * std::clamp(t.rise, 0.0, 20.0) / 20
           + 0.85 * t.rises
           - 4.55 * watched * std::clamp((t.slope + 12) / 12, 0.0, 1.0)
           + 2.19 * watched
           - 1.79 * std::clamp(t.onset - 1.2, 0.0, 2.0) / 2
           - 2.25 * std::clamp(std::log(std::max(t.wander, 1.0) / 5) / 2, 0.0, 1.0)
           - 1.98 * (1 - watched) * std::clamp(1 - t.rise / 10, 0.0, 1.0)
           - 1.56 * watched * std::clamp(std::log(std::max(1.0, t.rough)) / 2, 0.0, 1.0)
           - 2.52 * watched * std::clamp((-t.slope - 60) / 150, 0.0, 1.0);
    return std::clamp(score, -3.0, 3.0);
}

QVector<double> PianoCheck::surroundings(const QVector<Vote>& votes) {
    constexpr double kUsual = 0.6, kUsualWeight = 1.5;
    const int n = int(votes.size());
    QVector<double> out(n);
    int a = 0, b = 0;
    for (int i = 0; i < n; ++i) {
        while (votes[a].start < votes[i].start - kAround) ++a;
        while (b < n && votes[b].start <= votes[i].start + kAround) ++b;
        double sum = kUsual * kUsualWeight, weight = kUsualWeight;
        for (int k = a; k < b; ++k) {
            const double w = std::clamp((share(votes[k].sure) - 0.2) / 0.5, 0.0, 1.0);
            sum += w * votes[k].struck;
            weight += w;
        }
        out[i] = sum / weight;
    }
    return out;
}

bool PianoCheck::foreign(const Vote& v, double around, const Rule& r) {
    const double other = std::clamp((r.edge - around) / r.width, 0.0, 1.0);
    return v.sure - other * (r.cost - 0.5 * v.struck) <= r.least;
}

bool PianoCheck::keep(const Vote& v, double around, const Rule& r) { return v.sure > r.least && !foreign(v, around, r); }

QVector<bool> PianoCheck::keep(const QVector<Vote>& votes, const Rule& rule) {
    const QVector<double> around = surroundings(votes);
    QVector<bool> out(votes.size());
    for (int i = 0; i < votes.size(); ++i) out[i] = keep(votes[i], around[i], rule);
    return out;
}

double PianoCheck::sureCareful(double attack, double onsetHeard, double soundHeard) {
    return 0.85 * std::clamp(logit(attack), -3.0, 4.0) + 0.17 * onsetHeard + 4.96 * soundHeard - 1.70;
}

double PianoCheck::sureAbove(double attack, double onsetHeard, double soundHeard, double struck, int velocity, int below, bool octave) {
    return 0.72 * std::clamp(logit(attack), -3.0, 4.0) + 1.91 * onsetHeard + 4.38 * soundHeard - 0.19 * struck
           + 5.35 * std::clamp(double(velocity) / std::max(1, below), 0.0, 1.5) - 2.14 * velocity / 100.0 - (octave ? 2.36 : 0.0) - 3.95;
}

double PianoCheck::sureQuick(const Quick& q, const NoteTraits& t) {
    return 5.28 * q.attack + 3.46 * q.strength + 1.79 * t.rises - 4.37 * std::clamp(q.overtone, 0.0, 3.0) / 3
           + (q.again ? 3.29 * q.attack - 2.07 : 0.0) + 6.20 * q.grew - 1.42 * std::clamp(t.rise, -10.0, 15.0) / 15 - 5.20;
}

bool PianoCheck::overtoneOf(int midi, int below) {
    switch (midi - below) {
    case 12: case 19: case 24: case 28: case 31: case 34: case 36: return true;
    }
    return false;
}

}
