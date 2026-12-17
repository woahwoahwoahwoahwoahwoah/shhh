#pragma once
#include "DelayProfiles.h"
#include "Humanizer.h"
#include "Notation.h"
#include "Preferences.h"

#include <QJsonObject>
#include <QStringList>
#include <QVector>

// Timing: how a sheet is actually performed, kept apart from the sheet itself.
//
// The sheet's notation (and an imported MIDI file's timing stored next to it) is never
// changed by humanizing. Timing::resolve turns it, plus the Humanizer profiles and any
// per-note settings, into a Plan the Autoplayer follows note by note and the viewers show.
//
// Precedence, lowest to highest — each step works on the result of the one before:
//   Automatic, delay before a note
//     1. original: the MIDI file's timing, or for text sheets the base delay (or the
//        sequence pattern by position) plus the sheet's own pauses: dashes, bar lines,
//        line breaks
//     2. tempo
//     3. group timing: extra before chords / runs
//     4. conditional rules, in their listed order
//     5. the note's group settings (inherited), then the note's own (offset or fixed)
//     6. random variation (none if the note is set to exact)
//     7. the minimum and maximum (the note's own limits when it has them)
//     8. playback speed (the session's, never stored with the sheet)
//   A timing curve (Automatic Humanizer) scales gaps through the sheet with the tempo;
//   intensity scales every random variation; sections may use Humanizer profiles of
//   their own; "original" leaves the Humanizer out entirely.
//   Manual, inside one press
//     press delay, chord spread and run spacing: the Manual Humanizer's patterns →
//     rules → group → note → variation → limits → playback speed.
//   Key hold (both modes): the playback profile's, or the note's (or its group's) own;
//   Manual uses a Manual key hold when one is set, else the note's own length.
// Every step that changed something is recorded, so a note's final timing can be
// explained in the viewer ("300 base · ×0.8 tempo · +40 rule · = 280 ms").
namespace Timing {

// Timing that came with the sheet (an imported MIDI file), stored in the sheet's file.
struct SourceTiming {
    bool valid = false;
    QString source;                 // "midi"
    QVector<qint64> onsetUs;        // per event of the original notation
    QVector<qint64> durationUs;
    QVector<int> velocity;
    QVector<QVector<qint64>> keyOffsetUs;   // per event: each key's start after the event's, in the order they're written; empty = together
    QVector<qint64> heldUs;                 // per event: how long its keys are held, for a {group} (0 = its whole length)
    QVector<QVector<qint64>> keyHeldUs;     // per event: each key's own length, in the order they're written; empty = all the same
    bool keyLengths = false;                // the timing says how long each key lasts (older sheets have one length for a chord)
};
// The version of stored timing from which a chord's keys each have their own length.
constexpr int kKeyLengths = 3;
QString textHash(const QString& text);
// Usable only while the notation is still the one the timing was made for.
SourceTiming sourceFor(const QJsonObject& timing, const QString& text, int eventCount);

// Stable note identifiers: the note's text without spaces plus its occurrence, "[tu]#3".
QStringList noteIds(const QString& text, const Notation::Sheet& sheet);

struct Perf {                       // what one press does, in one mode
    int pressMs = 0;                // manual: delay after the trigger
    QVector<int> stepOffsetMs;      // when each step of a run starts, from the note's start
    QVector<QVector<int>> keyOffsetMs;   // per step, per key: added chord spread
    int holdMs = 30;                // how long the keys stay down (the longest, when they differ)
    QVector<QVector<int>> keyHoldMs;     // per step, per key: how long each stays down, when they differ (empty: all holdMs)
    int strikes = 0;                // times the keys are struck (0 = the playback profile's)
    bool ownLength = false;         // the length comes from a Humanizer or note setting, not the key hold
    // Natural playing: 1 = missed (nothing plays), 2 = a wrong key (wrongFrom plays as wrongTo).
    int miss = 0;
    QChar wrongFrom, wrongTo;
    QStringList why;
    int lengthMs() const;           // last key's offset
    int holdOf(int step, int key) const;   // how long this key stays down
    int endMs() const;              // when its last key comes up
};

struct NotePlan {
    int index = 0;
    QString id;
    QString display;
    qint64 originalStartMs = 0;     // where the note sits before humanizing
    qint64 startMs = 0;             // automatic: when it plays, from the first note
    int baseGapMs = 0;              // automatic: delay before it, before humanizing
    int gapMs = 0;                  // automatic: delay before it, as played
    QStringList gapWhy;
    int durationMs = 0;
    // Per step, per key: each key's own length in the MIDI file, when a chord's or a group's keys
    // have one (empty: the note's). Nothing for a note whose length you set: that's all its keys'.
    QVector<QVector<int>> keyDurationMs;
    int velocity = -1;              // from MIDI, when known
    bool hasOverride = false;       // its own or its group's settings apply
    bool customHold = false;        // automatic: the note (or its group) sets its own key hold
    Perf manual, automatic;
};

struct Plan {
    QVector<NotePlan> notes;
    bool original = false;          // played without the Humanizer
    qint64 totalMs = 0;             // automatic, as played
    qint64 originalTotalMs = 0;     // automatic, before humanizing
    bool sourceTiming = false;
    quint64 seed = 0;
};

struct Input {
    QString text;                          // the notation (untransposed)
    const Notation::Sheet* sheet = nullptr; // the events as played (transposed)
    SourceTiming source;
    QVector<int> sourceIndex;              // per played event: index in the source timing, or -1
    ManualProfile manual;
    AutoProfile automatic;
    DelayProfile manualDelays, autoDelays;
    quint64 seed = 0;
    int holdMs = 30;
    int speedPercent = 100;                // playback speed: 200 plays twice as fast
    // Sections with Humanizer profiles of their own (indices of notes as played).
    struct Section { int first = 0, last = -1; bool hasManual = false, hasAuto = false; ManualProfile manual; AutoProfile automatic; };
    QVector<Section> sections;
    bool original = false;                 // play the original timing: no Humanizer at all
    NaturalPlaying natural;                // a real player's slips (off unless enabled)
    bool keyLengths = true;                // each key of a chord or a group for its own length, when the file's is known
};
using Section = Input::Section;
Plan resolve(const Input& in);
// How demanding the passage around each note is, 0 (easy) to 1 (hard): note density, keys
// pressed at once and uneven timing nearby (humanization: harder passages miss more).
QVector<double> difficulty(const Plan& plan, const QVector<Notation::Event>& events);

// Repeated phrases: runs of 3–8 notes that occur more than once (longest first, never
// overlapping). Used to give every occurrence the same timing.
struct Pattern { QStringList notes; QVector<int> starts; };
QVector<Pattern> findPatterns(const QStringList& notes, int minLength = 3, int maxLength = 8);
// For each note, the note whose random values it shares (itself, or its first occurrence's twin).
QVector<int> patternSources(const QVector<Pattern>& patterns, int count);

} // namespace Timing
