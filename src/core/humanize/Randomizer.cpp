#include "Randomizer.h"

#include <QHash>
#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

namespace Humanize {

namespace {
constexpr int kWidth = 256;

class Arc4 {
public:
    explicit Arc4(const QByteArray& seed) {
        std::array<int, kWidth> key{};
        int length = 0, smear = 0;
        for (qsizetype j = 0; j < seed.size(); ++j) {
            const int at = int(j & 255);
            smear ^= key[size_t(at)] * 19;
            key[size_t(at)] = (smear + quint8(seed[j])) & 255;
            length = std::max(length, at + 1);
        }
        length = std::max(1, length);
        std::iota(m_s.begin(), m_s.end(), 0);
        for (int i = 0, j = 0; i < kWidth; ++i) {
            const int t = m_s[size_t(i)];
            j = (j + key[size_t(i % length)] + t) & 255;
            m_s[size_t(i)] = m_s[size_t(j)];
            m_s[size_t(j)] = t;
        }
        next(kWidth);
    }
    double next(int count) {
        double r = 0;
        while (count--) {
            m_i = (m_i + 1) & 255;
            const int t = m_s[size_t(m_i)];
            m_j = (m_j + t) & 255;
            m_s[size_t(m_i)] = m_s[size_t(m_j)];
            m_s[size_t(m_j)] = t;
            r = r * kWidth + m_s[size_t((m_s[size_t(m_i)] + t) & 255)];
        }
        return r;
    }
private:
    std::array<int, kWidth> m_s{};
    int m_i = 0, m_j = 0;
};

double power(const RandomSettings& s) { return s.power / 10.0; }

double spread(const char* what, qsizetype index, int seed, double by) {
    return seededRandom(QByteArray(what) + '-' + QByteArray::number(index) + '-' + QByteArray::number(seed), by);
}
}

double seededRandom(const QByteArray& seed) {
    constexpr double chunk = 281474976710656.0, significance = 4503599627370496.0, overflow = 9007199254740992.0;
    Arc4 arc(seed);
    double n = arc.next(6), d = chunk;
    quint32 x = 0;
    while (n < significance) {
        n = (n + x) * kWidth;
        d *= kWidth;
        x = quint32(arc.next(1));
    }
    while (n >= overflow) {
        n /= 2;
        d /= 2;
        x >>= 1;
    }
    return (n + x) / d;
}

double seededRandom(const QByteArray& seed, double by) {
    const double value = -1 + 2 * seededRandom(seed);
    return std::copysign(std::pow(std::abs(value), by), value);
}

DriftCurve::DriftCurve(const RandomSettings& s, qint64 length) : m_length(double(std::max<qint64>(1, length))) {
    if (!s.drift.on || s.drift.amountMs == 0) return;
    const double step = std::clamp(s.drift.stepMs * 1000.0, 1000.0, std::max(1000.0, m_length));
    const qsizetype count = qsizetype(std::min(1000000.0, std::floor(m_length / step))) + 1;
    m_values.reserve(count);
    for (qsizetype i = 0; i < count; ++i) m_values << s.drift.amountMs * 1000.0 * spread("drift", i, s.drift.seed, power(s));
}

double DriftCurve::at(qint64 us) const {
    const qsizetype n = m_values.size() - 1;
    if (n < 0) return 0;
    if (n == 0) return m_values.first();
    double t = double(us) / m_length;
    qsizetype i;
    if (t <= 0) { t = 0; i = 0; }
    else if (t >= 1) { t = 1; i = n - 1; }
    else i = qsizetype(std::floor(t * double(n)));
    const double v1 = m_values[i], v2 = m_values[i + 1];
    const double v0 = i > 0 ? m_values[i - 1] : 2 * v1 - v2, v3 = i < n - 1 ? m_values[i + 2] : 2 * v2 - v1;
    const double a = (t - double(i) / double(n)) * double(n), b = a * a, c = b * a;
    return ((1 - 3 * a + 3 * b - c) * v0 + (4 - 6 * b + 3 * c) * v1 + (1 + 3 * a + 3 * b - 3 * c) * v2 + c * v3) / 6;
}

void randomize(QVector<Note>* notes, const RandomSettings& s, qint64 length) {
    if (!s.any() || notes->isEmpty()) return;
    QVector<Note>& all = *notes;
    const double by = power(s);
    if (s.drift.on || s.starts.on) {
        const DriftCurve drift(s, length);
        for (qsizetype i = 0; i < all.size(); ++i) {
            Note& n = all[i];
            double at = double(n.start);
            if (s.starts.on) at += spread("start", i, s.starts.seed, by) * s.starts.amountMs * 1000.0 + s.starts.shiftMs * 1000.0;
            at += drift.at(n.start);
            n.start = std::clamp<qint64>(std::llround(at), 0, length);
        }
        std::stable_sort(all.begin(), all.end(), [](const Note& a, const Note& b) { return a.start < b.start; });
    }
    if (!s.durations.on && !s.legato && s.gapMs < 0) return;
    QVector<qint64> next(all.size(), -1);
    QHash<int, qint64> soon;
    QHash<int, qint64> after;
    for (qsizetype i = all.size() - 1; i >= 0;) {
        qsizetype from = i;
        while (from > 0 && all[from - 1].start == all[i].start) --from;
        for (qsizetype k = from; k <= i; ++k) next[k] = soon.value(s.samePitch ? all[k].pitch : 0, -1);
        for (qsizetype k = from; k <= i; ++k) after[s.samePitch ? all[k].pitch : 0] = all[k].start;
        for (auto it = after.cbegin(); it != after.cend(); ++it) soon[it.key()] = it.value();
        after.clear();
        i = from - 1;
    }
    for (qsizetype i = 0; i < all.size(); ++i) {
        Note& n = all[i];
        const qint64 to = next[i] >= 0 ? next[i] : length;
        if (s.durations.on) {
            if (s.legato) n.length = to - n.start;
            const double l = (double(n.length) + spread("duration", i, s.durations.seed, by) * s.durations.amountMs * 1000.0 + s.durations.shiftMs * 1000.0) * s.durations.scale / 100.0;
            n.length = std::llround(l);
        }
        if (s.gapMs < 0) continue;
        if (n.end() + s.gapMs * 1000LL >= to) n.length = to - n.start - s.gapMs * 1000LL;
        n.length = std::clamp<qint64>(n.length, 0, std::max<qint64>(0, length - n.start));
    }
}

}
