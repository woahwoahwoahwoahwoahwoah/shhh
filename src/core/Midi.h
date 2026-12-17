#pragma once
#include "Notation.h"
#include "Timing.h"

#include <QByteArray>
#include <QJsonObject>
#include <QSet>
#include <QStringList>
#include <QVector>

// Standard MIDI Files (.mid / .midi): reading, converting into shhh notation, and writing.
//
// Times are kept in ticks while parsing and converted to microseconds through the file's
// full tempo map, so nothing is rounded to milliseconds until a sheet is played.
namespace Midi {

struct Note {
    qint64 tick = 0;          // onset
    qint64 endTick = 0;
    int pitch = 60;           // MIDI note number (60 = middle C)
    int velocity = 64;
    int channel = 0;          // 0–15 (9 is percussion)
    int track = 0;
};

struct Track {
    int index = 0;
    QString name;
    int notes = 0;
    QSet<int> channels;
    int minPitch = 127, maxPitch = 0;
    bool percussionOnly() const { return !channels.isEmpty() && channels == QSet<int>{9}; }
};

struct File {
    int format = 1;
    int division = 480;       // ticks per quarter note (or per second for SMPTE files)
    bool smpte = false;
    QVector<Track> tracks;
    QVector<Note> notes;      // sorted by onset
    QVector<QPair<qint64, int>> tempos;   // tick → microseconds per quarter note
    int timeSigNumerator = 4, timeSigDenominator = 4;
    qint64 lastTick = 0;
    QStringList warnings;     // unsupported or unusual content, in plain words
    qint64 tickToUs(qint64 tick) const;
    double seconds() const { return tickToUs(lastTick) / 1e6; }
};

bool parse(const QByteArray& data, File* out, QString* error);
bool parseFile(const QString& path, File* out, QString* error);

// The brackets an import puts around notes — the same choice for a MIDI file, a PDF and a recording,
// each importer keeping its own. Off: those notes are written one after another, in the order they
// start, and each still plays at its own time.
struct Brackets {
    bool chords = true;             // keys starting together: one [chord]
    bool runs = false;              // rolled chords and quick ornaments: one {group}, its keys at their own times
    int runGapMs = kRunGap;         // the keys of a {group} start at most this far apart
    static constexpr int kRunGap = 60, kRunGapMin = 10, kRunGapMax = 250;
    static constexpr int kRunMoments = 16;      // longer passages are music, not one gesture: they stay separate notes
    bool operator==(const Brackets&) const = default;
    static Brackets load(const QString& prefix);          // from "<prefix>/bracketChords", …
    void save(const QString& prefix) const;
};

struct Options {
    QSet<int> tracks;               // which tracks to use (empty = every track with notes)
    bool skipPercussion = true;     // channel 10 has drums, not pitches
    // Notes starting this close together become one [chord]. Small, so fast passages stay
    // separate notes (32nd notes at 270 bpm are 14 ms apart); each key keeps its own exact
    // offset within the chord, and a pitch already in it always starts a new note.
    int chordToleranceMs = 10;
    bool foldOutOfRange = true;     // move notes outside C2–C7 by octaves (otherwise drop them)
    int transpose = 0;              // semitones
    bool lineBreakPerBar = true;    // a new line for every bar
    Brackets brackets;
};

struct Conversion {
    QString text;                   // shhh notation
    QJsonObject timing;             // stored with the sheet: onsets, key offsets, durations, velocities (µs, exact)
    int notes = 0, events = 0, chords = 0, runs = 0, folded = 0, dropped = 0;
    double seconds = 0;
    QStringList warnings;
};
Conversion convert(const File& file, const Options& options, const QString& sourceName);

// Writes a sheet as a single-track MIDI file, timed as Automatic playback would play it.
QByteArray write(const Notation::Sheet& sheet, const Timing::Plan& plan, const QString& name, int holdMs);

} // namespace Midi
