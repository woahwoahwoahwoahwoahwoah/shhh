#pragma once
#include "Score.h"

#include <QSet>

// Advanced Auto-Check for a page of music: a second look at a transcription, by other evidence than
// the recognizer's own reading of it. validate() says where something doesn't add up; this works out
// what would make it right, from what the engine's reading leaves unused:
//
//   missing    note heads it saw on the page but couldn't fit into the rhythm: their pitch from where
//              they sit on the staff, their moment from what's printed right above and below them
//   rhythm     a measure too long or short for its time signature: the one dot or triplet that makes
//              it add up, when the notes then line up with the other staff as they do on the page
//   order      a measure whose columns of heads, taken as they're printed, fill it exactly, where the
//              engine read them in another order or left a whole column out — often because it took the
//              sharps or naturals before a chord for a note of their own
//   timing     notes printed in one column but written at different moments (a chord split in two)
//   pitch      ♯ and ♭ that don't follow the key and the measure; a note that differs from the same
//              passage elsewhere in the piece where its head was hard to read
//   extra      two heads a step apart in one column: they can't both be there
//   right      unsure notes that the same passage elsewhere confirms
//
// Nothing is changed by looking: every finding is a suggestion with its reason and what would be
// done, applied only when you say so.
namespace Transcribe {

struct Finding {
    enum class Kind { Missing, Rhythm, Timing, Pitch, Extra, Right };
    static constexpr double kLikely = 0.7;
    int id = 0;
    Kind kind = Kind::Missing;
    double sure = 0;                 // 0–1
    bool likely() const { return sure >= kLikely; }
    int measure = 0, staff = 1;      // where
    Frac offset;
    int page = -1;                   // where it's printed, when that's known
    QRectF box;
    QString title, why, fix;         // what's wrong, how that was found, what applying it does
    bool wholeMeasure = false;       // about where its notes are, whatever their pitch
    struct Change {
        enum class Do { Add, Remove, Pitch, Move, Checked, Length };   // Move: start and duration; Length: the measure's own
        Do what = Do::Checked;
        int id = 0;                  // the note (none for Add and Length)
        int midi = 60, measure = 0, staff = 1;
        Frac offset, duration;
        int wasMidi = 0;             // as it was when checked
        Frac wasOffset, wasDuration;
    };
    QVector<Change> changes;
    QVector<int> notes() const;      // the ids of the notes it's about
};

// `read`: the same pages as the engine read them, with the heads it left out and where everything is
// printed (a transcription kept before those were doesn't have them itself); may be null.
QVector<Finding> checkScore(const Score& score, const Score* read = nullptr);

// Whether what a finding is about is still as it was when it was made.
bool stillApplies(const Score& s, const Finding& f);
// Makes its change (the notes count as checked by you). False, and nothing changed, when it no longer applies.
bool applyFinding(Score* s, const Finding& f);

} // namespace Transcribe
