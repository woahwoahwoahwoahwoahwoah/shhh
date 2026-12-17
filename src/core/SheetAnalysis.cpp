#include "SheetAnalysis.h"
#include "PlaybackHistory.h"

#include <QHash>
#include <algorithm>
#include <cmath>

namespace Analysis {

QString formatMs(double ms) {
    if (std::abs(ms) < 1000) return QStringLiteral("%1 ms").arg(qRound(ms));
    return QStringLiteral("%1 s").arg(ms / 1000.0, 0, 'f', ms < 10000 ? 2 : 1);
}

Spread spread(const QVector<int>& values) {
    Spread s;
    s.count = int(values.size());
    if (values.isEmpty()) return s;
    QVector<int> sorted = values;
    std::sort(sorted.begin(), sorted.end());
    double sum = 0;
    for (int v : sorted) sum += v;
    s.mean = sum / sorted.size();
    s.min = sorted.first();
    s.max = sorted.last();
    const int n = int(sorted.size());
    s.median = n % 2 ? sorted[n / 2] : (sorted[n / 2 - 1] + sorted[n / 2]) / 2.0;
    double var = 0;
    for (int v : sorted) var += (v - s.mean) * (v - s.mean);
    s.stdDev = std::sqrt(var / n);
    s.consistency = s.mean > 0 ? std::clamp(100.0 * (1.0 - s.stdDev / s.mean), 0.0, 100.0) : (s.stdDev == 0 ? 100.0 : 0.0);
    return s;
}

Histogram histogram(const QVector<int>& values, int buckets) {
    Histogram h;
    buckets = std::max(1, buckets);
    if (values.isEmpty()) return h;
    QVector<int> sorted = values;
    std::sort(sorted.begin(), sorted.end());
    const int n = int(sorted.size());
    int lo = sorted[std::clamp(int(n * 0.02), 0, n - 1)];
    int hi = sorted[std::clamp(int(std::ceil(n * 0.98)) - 1, 0, n - 1)];
    if (hi <= lo) hi = lo + std::max(1, buckets);
    const double width = double(hi - lo) / buckets;
    for (int i = 0; i <= buckets; ++i) h.edgesMs << int(std::lround(lo + width * i));
    h.counts.fill(0, buckets);
    for (int v : values) {
        const int b = std::clamp(int((v - lo) / width), 0, buckets - 1);
        ++h.counts[b];
    }
    for (int c : h.counts) h.maxCount = std::max(h.maxCount, c);
    h.total = n;
    return h;
}

SheetReport analyzeSheet(const Notation::Sheet& sheet, const Timing::Plan& plan) {
    SheetReport r;
    const int n = int(std::min(sheet.events.size(), plan.notes.size()));
    r.notes = n;
    if (n == 0) return r;
    r.pitchClassCounts.fill(0, 12);
    r.octaveCounts.fill(0, 6);
    QHash<QChar, int> keyUse;
    QVector<int> lengths;
    QStringList displays;
    double shift = 0;
    for (int i = 0; i < n; ++i) {
        const Notation::Event& e = sheet.events[i];
        const Timing::NotePlan& p = plan.notes[i];
        displays << p.display;
        const bool chord = !e.run && !e.steps.isEmpty() && e.steps.first().keys.size() > 1;
        r.runs += e.run;
        r.chords += chord;
        r.singles += !e.run && !chord;
        for (const auto& st : e.steps)
            for (QChar c : st.keys) {
                ++r.keys;
                ++keyUse[c];
                const int pitch = Notation::pitchOf(c);
                if (pitch < 0) continue;
                ++r.pitchClassCounts[pitch % 12];
                ++r.octaveCounts[std::clamp(pitch / 12, 0, 5)];
            }
        lengths << p.durationMs;
        if (i > 0) {
            r.gapSeries << p.gapMs;
            shift += std::abs(p.gapMs - p.baseGapMs);
        }
    }
    r.durationMs = plan.totalMs;
    r.originalDurationMs = plan.originalTotalMs;
    r.gaps = spread(r.gapSeries);
    r.lengths = spread(lengths);
    r.humanizedShiftMs = n > 1 ? shift / (n - 1) : 0;
    r.notesPerSecond = r.durationMs > 0 ? n * 1000.0 / r.durationMs : 0;
    r.gapHistogram = histogram(r.gapSeries, 12);
    // Most used keys.
    for (auto it = keyUse.begin(); it != keyUse.end(); ++it) r.topKeys.push_back({QString(it.key()), it.value()});
    std::sort(r.topKeys.begin(), r.topKeys.end(), [](const auto& a, const auto& b) { return a.second != b.second ? a.second > b.second : a.first < b.first; });
    if (r.topKeys.size() > 10) r.topKeys.resize(10);
    // Density: notes starting in each twentieth of the sheet's time.
    constexpr int kSlices = 20;
    r.density.fill(0.0, kSlices);
    const double sliceMs = std::max<double>(1.0, double(r.durationMs) / kSlices);
    for (int i = 0; i < n; ++i) r.density[std::clamp(int(plan.notes[i].startMs / sliceMs), 0, kSlices - 1)] += 1;
    for (double& d : r.density) d = d * 1000.0 / sliceMs;
    // Unusual stretches: delays far from the median of the notes around them (a window of
    // 9), pauses at least three times as long, rushes under a third. Neighbours join up.
    if (r.gapSeries.size() >= 6) {
        const int g = int(r.gapSeries.size());
        QVector<int> flag(g, 0);   // 1 long, -1 short
        for (int i = 0; i < g; ++i) {
            QVector<int> window;
            for (int k = std::max(0, i - 4); k <= std::min(g - 1, i + 4); ++k) if (k != i) window << r.gapSeries[k];
            std::sort(window.begin(), window.end());
            const double local = window.isEmpty() ? r.gaps.median : window[window.size() / 2];
            if (local <= 0) continue;
            const int v = r.gapSeries[i];
            if (v >= local * 3 && v - local >= 250) flag[i] = 1;
            else if (v * 3 <= local && local - v >= 80) flag[i] = -1;
        }
        for (int i = 0; i < g;) {
            if (!flag[i]) { ++i; continue; }
            const int kind = flag[i];
            int j = i;
            int extreme = r.gapSeries[i];
            while (j + 1 < g && flag[j + 1] == kind) {
                ++j;
                extreme = kind > 0 ? std::max(extreme, r.gapSeries[j]) : std::min(extreme, r.gapSeries[j]);
            }
            UnusualSection u;
            u.first = i + 1;   // gapSeries[i] is the delay before note i + 1
            u.last = j + 1;
            u.atMs = plan.notes[u.first].startMs;
            const int count = j - i + 1;
            u.why = kind > 0 ? (count == 1 ? QStringLiteral("a long pause (%1)").arg(formatMs(extreme))
                                           : QStringLiteral("%1 long pauses (up to %2)").arg(count).arg(formatMs(extreme)))
                             : (count == 1 ? QStringLiteral("a rushed note (%1 after the one before)").arg(formatMs(extreme))
                                           : QStringLiteral("rushed: %1 notes as little as %2 apart").arg(count).arg(formatMs(extreme)));
            r.unusual << u;
            i = j + 1;
        }
    }
    // Repeated phrases.
    r.patterns = Timing::findPatterns(displays);
    for (const auto& p : r.patterns) r.patternNotes += int(p.notes.size() * p.starts.size());
    if (r.patterns.size() > 6) r.patterns.resize(6);
    return r;
}

PlayingReport analyzePlaying(const QVector<PlaybackSession>& sessions, const QString& sheetId, const QString& mode) {
    PlayingReport r;
    QVector<int> all;
    bool latest = true;
    for (const PlaybackSession& s : sessions) {   // newest first
        if (s.intervalsMs.isEmpty()) continue;
        if (!sheetId.isEmpty() && s.sheetId != sheetId) continue;
        if (!mode.isEmpty() && s.mode != mode) continue;
        ++r.sessions;
        all += s.intervalsMs;
        if (latest) { r.recent = s.intervalsMs; latest = false; }
        if (all.size() > 20000) break;
    }
    r.intervals = spread(all);
    r.histogram = histogram(all, 12);
    return r;
}

} // namespace Analysis
