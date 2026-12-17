#pragma once
#include "Transcription.h"

// From what the note model heard to notes, a beat and an honest account of what's unsure.
// Everything here works on the model's output alone, so it runs again in a moment when a
// setting changes — the recording isn't listened to again.
namespace Audio {

struct Found {
    QVector<Note> notes;         // by start, then pitch; ids from 1
    int leftShort = 0;           // sounds shorter than the shortest note
    int leftAttackless = 0;      // sounds without an attack (when they aren't kept)
    int heldAsOne = 0;           // faint new starts on a key still sounding, kept as one held note
};

// Notes: a start heard on a key, followed while the key keeps sounding (the method of Basic
// Pitch's own note maker, with starts also taken from where a key's sound jumps up). Sounds
// with no start at all become notes only when `attackless` is on — never silently. A faint new
// start on a key that's still sounding, with no dip in its sound before it, is the same note
// held on — one note, which keeps where it may have been played again (and says so).
Found findNotes(const Activations& a, const Settings& s);

// How sure each note is, and why not, in plain words: a faint start or sound, a likely
// overtone of a louder note, a very short sound, a note that may be the one before it held on,
// no attack at all. Notes you checked, changed or added stay as they are.
void assess(Transcription* t, const Settings& s);

// The beat: the tempo from how regularly notes start (or the one you set), each beat placed
// where starts fall (dynamic programming over the start strength), the bar length (3 or 4)
// and where bars start, from where the low notes fall.
Beats findBeats(const Activations& a, const QVector<Note>& notes, const Settings& s, double duration);

// What made this recording hard to read, said plainly (empty when nothing did).
QStringList limitations(const Transcription& t, const Waveform& w, const Settings& s);

// All of it: notes, beat, confidence and limitations — a reading of the model's output.
Transcription analyze(const Activations& a, const Waveform& w, const Settings& s);

// The same from the Shhh Audio Engine's notes: those the settings keep (Detection: how sure it must
// have been; above the middle, notes only the Legacy engine heard are added, marked doubtful), each
// compared with what the Legacy engine heard there (`second`; empty when it didn't listen).
Found choose(const Heard& heard, const Activations& second, const Settings& s, int* leftUnsure = nullptr);
Transcription refine(const Heard& heard, const Activations& second, const Waveform& w, const Settings& s, double duration);

// Notes as a note model would have heard them: for what works on that (the beat, the shading
// behind the notes) when no model listened.
Activations synthesize(const QVector<Note>& notes, double duration);

// How clearly a note model heard a key start around a time, 0–1.
double startHeard(const Activations& a, int midi, double at, double within = 0.06);

} // namespace Audio
