#pragma once
#include "Notation.h"
#include "Timing.h"

#include <QString>
#include <QVector>

struct PlaybackSession;

namespace Analysis {

struct Histogram {
    QVector<int> edgesMs;
    QVector<int> counts;
    int maxCount = 0;
    int total = 0;
};
Histogram histogram(const QVector<int>& values, int buckets = 12);

struct Spread {
    int count = 0;
    double mean = 0, median = 0, stdDev = 0, min = 0, max = 0;
    double consistency = 0;
};
Spread spread(const QVector<int>& values);

struct UnusualSection {
    int first = 0, last = 0;
    qint64 atMs = 0;
    QString why;
};

struct SheetReport {
    int notes = 0, singles = 0, chords = 0, runs = 0, keys = 0;
    qint64 durationMs = 0, originalDurationMs = 0;
    Spread gaps;
    Spread lengths;
    double notesPerSecond = 0;
    double humanizedShiftMs = 0;
    Histogram gapHistogram;
    QVector<int> gapSeries;
    QVector<int> pitchClassCounts;
    QVector<int> octaveCounts;
    QVector<QPair<QString, int>> topKeys;
    QVector<double> density;
    QVector<UnusualSection> unusual;
    QVector<Timing::Pattern> patterns;
    int patternNotes = 0;
};
SheetReport analyzeSheet(const Notation::Sheet& sheet, const Timing::Plan& plan);

struct PlayingReport {
    int sessions = 0;
    Spread intervals;
    Histogram histogram;
    QVector<int> recent;
};
PlayingReport analyzePlaying(const QVector<PlaybackSession>& sessions, const QString& sheetId = {}, const QString& mode = {});

QString formatMs(double ms);

}
