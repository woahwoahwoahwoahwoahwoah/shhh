#pragma once
#include "DelayProfiles.h"

#include <QJsonObject>
#include <QStringList>
#include <QVector>

// Structural note edits: removing and inserting notes in a saved sheet.
//
// The sheet's notation is edited in place (only the notes involved and the spaces around
// them change), and everything that refers to notes follows: per-note and group settings
// (re-keyed by note identifier, since identifiers count occurrences), bookmarks, saved
// loops, labels, the last position, and an imported MIDI file's timing (entries removed or
// added, so the timing stays valid for the new notation). Indices are of notes as played —
// after transposition — like everywhere else in shhh.
namespace NoteEdit {

struct Result {
    bool ok = false;
    QString error;
    QString oldText, text;
    int shift = 0;               // transposition the indices refer to
    QVector<int> map;            // old note index → new index, -1 = removed
    int firstNew = -1, added = 0;
    QVector<int> parsedMap;      // the same for notes of the untransposed notation
    QVector<int> parsedNew;      // inserted notes, untransposed indices
    bool reorder = false;        // notes only changed places (move)
    bool shifted = false;        // keys only moved up or down (their order is the same)
    int joinedFrom = -1, joinedTo = -1;   // notes of the untransposed notation that became one (combine)
};

Result remove(const QString& text, int shift, const QVector<int>& indices);
// Inserts notation after note `after` (-1 = before the first note).
Result insert(const QString& text, int shift, int after, const QString& notation);
// Moves notes up or down by semitones (every key of a chord or run).
Result transposeNotes(const QString& text, int shift, const QVector<int>& indices, int semitones);
// The whole sheet up or down by semitones (Transpose and Octave in the editors): every note moves,
// the brackets, runs, spacing and lines stay as they are, and every note keeps its settings.
// Notes pushed off the keyboard move by octaves into range with keepInRange (`folded`; a chord
// key landing on one the chord has is played once), else the edit is refused, saying which note.
Result shiftSheet(const QString& text, int shift, int semitones, bool keepInRange, int* folded = nullptr, int* merged = nullptr);
// Replaces one note's notation (e.g. a → [as]); its settings stay with it.
Result replace(const QString& text, int shift, int index, const QString& notation);

// Grouping. Indices are notes as played; the notation written uses the sheet's own keys.
enum class Group { Chord, Run };   // [ ] keys together · { } one after another
// Notes next to each other become one chord or one run; the first note's settings stay with it.
// A chord takes every key once, in the order they appear; a run keeps each note (a chord
// inside it stays a chord). What was between them (spaces, dashes, bar lines) goes.
Result combine(const QString& text, int shift, const QVector<int>& indices, Group kind);
// A chord or run becomes its notes again, side by side (a chord step of a run stays a chord).
Result split(const QString& text, int shift, int index);
// A chord becomes a run of its keys, or a run a chord of all its keys.
Result convert(const QString& text, int shift, int index, Group kind);
// Notes first..last (with whatever is between them) move to just before note `before`
// (total = to the end). Every note keeps its settings, labels and timing.
Result move(const QString& text, int shift, int first, int last, int before);
// The notation combine() would write, for showing before doing it ("" when it can't).
QString combined(const QString& text, int shift, const QVector<int>& indices, Group kind);

QJsonObject remapTiming(const QJsonObject& timing, const Result& r);
DelayProfile remapProfile(const DelayProfile& p, const QStringList& oldIds, const QStringList& newIds, const QVector<int>& map);
SheetState remapState(const SheetState& s, const QStringList& newIds, const QVector<int>& map);
int mapForward(const QVector<int>& map, int index, int newTotal);   // the note `index` became, or the next that survived

QStringList idsFor(const QString& text, int shift);   // note identifiers, as played

} // namespace NoteEdit
