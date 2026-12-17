#pragma once
#include "Notation.h"
#include "Timing.h"

#include <QString>
#include <QVector>

struct PlaybackSession;

// Playback analysis: figures and distributions worked out from a sheet's timing plan (as
// the Autoplayer would play it, humanized or not) and from recorded sessions. Nothing is
// estimated — every number comes from the plan or from what was actually played.
namespace Analysis {

struct Histogram {
    QVector<int> edgesMs;          // bucket i covers [edgesMs[i], edgesMs[i+1])
    QVector<int> counts;
    int maxCount = 0;
    int total = 0;
};
// Values sorted into `buckets` even buckets between the 2nd and 98th percentile (outliers
// land in the end buckets), so one long pause doesn't squash the rest into one bar.
Histogram histogram(const QVector<int>& values, int buckets = 12);

struct Spread {
    int count = 0;
    double mean = 0, median = 0, stdDev = 0, min = 0, max = 0;
    // How even the values are, 0–100: 100 when they're all alike; 100 × (1 − the
    // coefficient of variation), floored at 0.
    double consistency = 0;
};
Spread spread(const QVector<int>& values);

// A stretch where the delays stray far from what's usual around them.
struct UnusualSection {
    int first = 0, last = 0;       // note indices
    qint64 atMs = 0;               // when it starts
    QString why;                   // "long pauses (up to 1.8 s)", "rushed: 4 notes 60 ms apart"
};

struct SheetReport {
    int notes = 0, singles = 0, chords = 0, runs = 0, keys = 0;
    qint64 durationMs = 0, originalDurationMs = 0;
    Spread gaps;                   // delays between notes, as played
    Spread lengths;                // how long notes last (key hold, chord spread and run included)
    double notesPerSecond = 0;
    double humanizedShiftMs = 0;   // average difference between each delay as played and as written
    Histogram gapHistogram;
    QVector<int> gapSeries;        // each note's delay, in order (the timing line)
    QVector<int> pitchClassCounts; // C … B: how often each note name sounds
    QVector<int> octaveCounts;     // octave 2 … 7
    QVector<QPair<QString, int>> topKeys;   // the notation keys used most, with counts
    QVector<double> density;       // notes per second, through the sheet in 20 even slices of time
    QVector<UnusualSection> unusual;
    QVector<Timing::Pattern> patterns;      // repeated phrases, most notes covered first
    int patternNotes = 0;          // notes that belong to a repeated phrase
};
SheetReport analyzeSheet(const Notation::Sheet& sheet, const Timing::Plan& plan);

// How sessions were actually played: the time between notes as they happened.
struct PlayingReport {
    int sessions = 0;              // sessions with timing recorded
    Spread intervals;
    Histogram histogram;
    QVector<int> recent;           // the latest session's intervals, in order
};
// Sessions of one sheet (empty: every sheet) in one mode ("Manual", "Automatic" or empty: both).
PlayingReport analyzePlaying(const QVector<PlaybackSession>& sessions, const QString& sheetId = {}, const QString& mode = {});

QString formatMs(double ms);       // "85 ms", "1.4 s"

} // namespace Analysis
