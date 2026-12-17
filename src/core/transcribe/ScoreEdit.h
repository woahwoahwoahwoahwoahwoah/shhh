#pragma once
#include "Score.h"

// Corrections made in review, on the score itself (the source of truth: the MIDI and the shhh
// sheet are made from it afterwards). Each one changes nothing and returns false when the note
// isn't there or the change can't be made; otherwise it marks the note as checked by you
// ("edited"; a note you added stays "added") and keeps the notes in time order. Run validate()
// afterwards so confidence and the measure checks follow the change.
namespace Transcribe {

// A new sounding pitch (MIDI, 21–108), spelled for the measure's key; the sign printed before
// it is set when the key wouldn't give that alteration.
bool setPitch(Score* score, int noteId, int midi);
bool moveOctave(Score* score, int noteId, int octaves);
// ♭♭ ♭ ♮ ♯ ♯♯ (-2…2) on the note's own letter, printed before it. As in print, the sign holds
// for the same letter and octave later in the measure on that staff, unless another sign says
// otherwise (those notes follow, and count as checked too).
bool setAlteration(Score* score, int noteId, int alter);
// How long it sounds, in quarters (more than 0, at most 16 quarters).
bool setDuration(Score* score, int noteId, const Frac& quarters);
// When it starts: a measure and a point inside it (0 up to the measure's length).
bool setStart(Score* score, int noteId, int measure, const Frac& offset);
// Staff 1 (upper) or 2 (lower); its hand follows: upper right, lower left.
bool setStaff(Score* score, int noteId, int staff);
bool setHand(Score* score, int noteId, Hand hand);
bool removeNote(Score* score, int noteId);
// A note you add: returns its id (0 when it can't be added there).
int addNote(Score* score, int measure, const Frac& offset, int midi, const Frac& duration, int staff);
// The tempo from the start of `measure` on (quarters per minute, 20–400): changes the tempo
// there, or adds one.
bool setTempo(Score* score, int measure, double bpm);
// A tempo change taken away (not the first: it's where the piece starts — change it instead).
bool removeTempo(Score* score, int index);

} // namespace Transcribe
