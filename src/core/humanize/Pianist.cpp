#include "Pianist.h"

#include <QHash>
#include <algorithm>
#include <cmath>
#include <numeric>

namespace Humanize {

QVector<int> Pianist::eventOrder(const QVector<Note>& notes) {
    QVector<int> order(notes.size() * 2);
    std::iota(order.begin(), order.end(), 0);
    const auto at = [&](int e) { return e & 1 ? notes[e / 2].start : notes[e / 2].end(); };
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
        const qint64 x = at(a), y = at(b);
        if (x != y) return x < y;
        if ((a & 1) != (b & 1)) return (a & 1) < (b & 1);
        return notes[a / 2].pitch < notes[b / 2].pitch;
    });
    return order;
}

QVector<qint64> Pianist::eventTimes(const QVector<Note>& notes, const QVector<int>& order) {
    QVector<qint64> times;
    times.reserve(order.size() + 2);
    times << 0;
    for (const int e : order) times << std::max(times.last(), e & 1 ? notes[e / 2].start : notes[e / 2].end());
    times << times.last();
    return times;
}

bool Pianist::perform(int number, const QVector<Note>& notes, Performance* out, QString* error, const std::atomic_bool* cancel,
                      const std::function<void(double)>& progress) {
    if (m_number != number || !m_model.loaded()) {
        m_number = 0;
        const QString path = PianistModel::pathFor(number);
        if (path.isEmpty()) { PianistModel::available(error); return false; }
        if (!m_model.load(path, error)) return false;
        m_number = number;
    }
    Performance p;
    p.order = eventOrder(notes);
    const QVector<qint64> times = eventTimes(notes, p.order);
    std::vector<PianistModel::Event> events;
    events.reserve(size_t(times.size()));
    events.push_back({60, 0, 0});
    for (qsizetype i = 0; i < p.order.size(); ++i) {
        const int e = p.order[i];
        events.push_back({float(notes[e / 2].pitch), float(double(times[i + 1] - times[i]) / 1e6), float(e & 1)});
    }
    events.push_back({60, 0, 0});
    std::vector<PianistModel::Answer> answers;
    if (!m_model.perform(events, &answers, cancel, progress)) {
        if (error) *error = cancel && *cancel ? QString() : QStringLiteral("The AI pianist couldn't finish this sheet");
        return false;
    }
    p.velocity.fill(0, notes.size());
    for (qsizetype i = 0; i < p.order.size(); ++i)
        if (p.order[i] & 1) p.velocity[p.order[i] / 2] = std::abs(double(answers[size_t(i + 1)][0]));
    const double scale = m_model.pedalScale();
    p.pedal.reserve(qsizetype(answers.size()) * 2);
    double sum = 0, squares = 0;
    for (size_t i = 0; i + 1 < answers.size(); ++i) {
        Performance::Press two[2];
        for (int k = 0; k < 2; ++k) two[k] = {double(answers[i][size_t(1 + 2 * k)]) / scale, int(i), std::clamp(double(answers[i][size_t(2 + 2 * k)]), 0.0, 1.0)};
        if (two[1].part < two[0].part) std::swap(two[0], two[1]);
        for (const auto& press : two) {
            p.pedal << press;
            sum += press.sure;
            squares += press.sure * press.sure;
        }
    }
    const double n = double(p.pedal.size());
    p.pedalMean = sum / n;
    p.pedalSpread = std::sqrt(std::max(0.0, squares / n - p.pedalMean * p.pedalMean));
    *out = std::move(p);
    return true;
}

double Pianist::lineFor(const Performance& p, const PedalSettings& s) {
    const double more = (s.amount - 100) / 100.0;
    if (s.decide == Decide::WhenSure) return 0.5 - (more > 0 ? 0.45 : 0.5) * more;
    return std::max(0.0, p.pedalMean + p.pedalSpread * (kOwnBias - (more > 0 ? 1.2 : 2.5) * more));
}

QVector<qint64> tidyPedal(QVector<qint64> changes, qint64 shortest) {
    for (qsizetype i = 1; i < changes.size(); ++i) changes[i] = std::max(changes[i], changes[i - 1]);
    if (shortest <= 0) {
        for (qsizetype i = 0; i + 1 < changes.size();) {
            if (changes[i + 1] == changes[i]) changes.remove(i, 2);
            else ++i;
        }
        return changes;
    }
    for (;;) {
        qsizetype least = -1;
        qint64 span = shortest;
        for (qsizetype i = 0; i + 1 < changes.size(); ++i)
            if (const qint64 s = changes[i + 1] - changes[i]; s < span) { span = s; least = i; }
        if (least < 0) return changes;
        QVector<qint64> kept;
        kept.reserve(changes.size());
        for (qsizetype i = 0; i < changes.size(); ++i) {
            if (i + 1 < changes.size() && changes[i + 1] - changes[i] <= span) { ++i; continue; }
            kept << changes[i];
        }
        changes.swap(kept);
    }
}

QVector<qint64> Pianist::pedal(const Performance& p, const PedalSettings& s, const QVector<qint64>& times) {
    const double line = lineFor(p, s), slack = s.steadiness / 100.0 * 0.5 * (s.decide == Decide::WhenSure ? 0.5 : p.pedalSpread);
    QVector<qint64> changes;
    bool down = false;
    for (const Performance::Press& press : p.pedal) {
        const bool want = press.sure > (down ? line - slack : line + slack);
        if (want == down) continue;
        const qint64 from = times.value(press.event), to = times.value(press.event + 1, from);
        changes << from + qint64(std::llround(double(to - from) * press.part));
        down = want;
    }
    if (down) changes << times.last();
    changes = tidyPedal(changes, s.shortestMs * 1000LL);
    if (s.timingMs != 0) {
        const qint64 by = s.timingMs * 1000LL, last = times.last() + std::max<qint64>(0, by);
        for (qint64& at : changes) at = std::clamp<qint64>(at + by, 0, last);
        changes = tidyPedal(changes, 0);
    }
    return changes;
}

QVector<qint64> movedPedal(const QVector<qint64>& changes, const QVector<qint64>& before, const QVector<qint64>& after) {
    if (before.size() != after.size() || before.size() < 2) return changes;
    QVector<qint64> moved;
    moved.reserve(changes.size());
    for (const qint64 at : changes) {
        const auto up = std::upper_bound(before.begin(), before.end(), at);
        if (up == before.begin()) { moved << at; continue; }
        const qsizetype i = up - before.begin() - 1;
        if (i + 1 >= before.size()) { moved << after[i] + (at - before[i]); continue; }
        const double part = double(at - before[i]) / double(std::max<qint64>(1, before[i + 1] - before[i]));
        moved << after[i] + qint64(std::llround(double(std::max<qint64>(0, after[i + 1] - after[i])) * part));
    }
    for (qsizetype i = 1; i < moved.size(); ++i) moved[i] = std::max(moved[i], moved[i - 1]);
    return moved;
}

QVector<int> Pianist::velocities(const Performance& p, const VelocitySettings& s, const QVector<Note>& notes) {
    const qsizetype count = notes.size();
    QVector<double> v = p.velocity;
    if (count == 0 || v.size() != count) return {};
    QVector<int> order(count);
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return notes[a].start < notes[b].start; });
    if (s.evenChords) {
        QHash<QPair<int, int>, QPair<double, int>> chords;
        for (qsizetype i = 0; i < count; ++i) {
            auto& c = chords[{notes[i].event, notes[i].step}];
            c.first += v[i];
            ++c.second;
        }
        for (qsizetype i = 0; i < count; ++i) {
            const auto& c = chords[{notes[i].event, notes[i].step}];
            v[i] = c.first / c.second;
        }
    }
    if (s.smoothing > 0) {
        const double span = 20000.0 + s.smoothing / 100.0 * 980000.0;
        QVector<double> smooth(count);
        qsizetype from = 0;
        for (qsizetype i = 0; i < count; ++i) {
            const qint64 at = notes[order[i]].start;
            while (double(at - notes[order[from]].start) > 3 * span) ++from;
            double sum = 0, weights = 0;
            for (qsizetype j = from; j < count && double(notes[order[j]].start - at) <= 3 * span; ++j) {
                const double d = double(notes[order[j]].start - at) / span, w = std::exp(-0.5 * d * d);
                sum += w * v[order[j]];
                weights += w;
            }
            smooth[order[i]] = v[order[i]] + s.smoothing / 100.0 * (sum / weights - v[order[i]]);
        }
        v.swap(smooth);
    }
    const double mean = std::accumulate(v.cbegin(), v.cend(), 0.0) / double(count);
    QVector<int> out(count);
    for (qsizetype i = 0; i < count; ++i) {
        const double ai = mean + (v[i] - mean) * s.contrast / 100.0 + s.loudness;
        const double mixed = notes[i].velocity + (ai - notes[i].velocity) * s.strength / 100.0;
        out[i] = int(std::lround(std::clamp(mixed, double(std::max(1, s.softest)), double(std::min(127, s.loudest)))));
    }
    return out;
}

}
