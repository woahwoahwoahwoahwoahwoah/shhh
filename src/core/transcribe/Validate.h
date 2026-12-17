#pragma once
#include "Score.h"

// Checking a transcription: how sure each note is, and what looks wrong.
//
// A note's confidence comes from the engine's own grade for its head and from the music
// around it: a measure longer or shorter than its time signature (a misread duration or a
// missed note), a pitch outside the piano or unusual for its staff (a misread clef or octave),
// an alteration that doesn't follow the key signature and the measure's accidentals, notes too
// short to be real, a tie with nothing on one side. Duplicates (the same note read twice) are
// removed. Notes corrected by hand count as checked.
namespace Transcribe {

struct ValidateOptions {
    // Review sensitivity: the engine's contextual grade below which a note is medium (highAt) or
    // low (lowBelow). Audiveris keeps heads from 0.5 up; on clean engraved pages they grade 0.63
    // and above (most over 0.85), so the default flags only what the engine itself hesitated on.
    double highAt = 0.62;
    double lowBelow = 0.55;
    static ValidateOptions strict() { return {0.72, 0.6}; }
    static ValidateOptions relaxed() { return {0.56, 0.5}; }
};

struct ValidationSummary {
    int high = 0, medium = 0, low = 0;
    int duplicatesRemoved = 0;
    int measuresShort = 0, measuresLong = 0;
};

ValidationSummary validate(Score* score, const ValidateOptions& options = {});

} // namespace Transcribe
