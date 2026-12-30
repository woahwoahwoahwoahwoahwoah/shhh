#pragma once
#include "Notation.h"
#include "Timing.h"

#include <QByteArray>
#include <QJsonObject>
#include <QSet>
#include <QStringList>
#include <QVector>

namespace Midi {

struct Note {
    qint64 tick = 0;
    qint64 endTick = 0;
    int pitch = 60;
    int velocity = 64;
    int channel = 0;
    int track = 0;
};

struct Pedal {
    qint64 tick = 0;
    bool down = true;
    int channel = 0;
    int track = 0;
};

struct Track {
    int index = 0;
    QString name;
    int notes = 0;
    QSet<int> channels;
    int minPitch = 127, maxPitch = 0;
    int program = -1;
    bool percussionOnly() const { return !channels.isEmpty() && channels == QSet<int>{9}; }
};

struct Meter {
    qint64 tick = 0;
    int beats = 4, beatType = 4;
};

struct File {
    int format = 1;
    int division = 480;
    bool smpte = false;
    QVector<Track> tracks;
    QVector<Note> notes;
    QVector<Pedal> pedals;
    QVector<QPair<qint64, int>> tempos;
    int timeSigNumerator = 4, timeSigDenominator = 4;
    QVector<Meter> meters;
    qint64 lastTick = 0;
    QStringList warnings;
    QString credit, author;
    qint64 tickToUs(qint64 tick) const;
    double seconds() const { return tickToUs(lastTick) / 1e6; }
};

bool parse(const QByteArray& data, File* out, QString* error);
bool parseFile(const QString& path, File* out, QString* error);

struct Brackets {
    bool chords = true;
    bool runs = false;
    int runGapMs = kRunGap;
    static constexpr int kRunGap = 60, kRunGapMin = 10, kRunGapMax = 250;
    static constexpr int kRunMoments = 16;
    bool operator==(const Brackets&) const = default;
    static Brackets load(const QString& prefix);
    void save(const QString& prefix) const;
};

struct Options {
    QSet<int> tracks;
    bool skipPercussion = true;
    int chordToleranceMs = 10;
    bool foldOutOfRange = true;
    int keys = 61;
    static QList<int> keyChoices() { return {49, 61, 76, 88}; }
    static QPair<int, int> keyRange(int keys);
    static QString keyRangeText(int keys);
    int transpose = 0;
    bool lineBreakPerBar = true;
    QVector<qint64> barTicks;
    Brackets brackets;
};

struct Conversion {
    QString text;
    QJsonObject timing;
    int notes = 0, events = 0, chords = 0, runs = 0, folded = 0, dropped = 0, pedals = 0;
    double seconds = 0;
    QStringList warnings;
};
Conversion convert(const File& file, const Options& options, const QString& sourceName);

QByteArray write(const Notation::Sheet& sheet, const Timing::Plan& plan, const QString& name, int holdMs,
                 const QVector<QVector<int>>& velocities = {});

}
