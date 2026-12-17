#pragma once
#include "Watch.h"

// Picture and sound together. The picture knows which keys and when they're let go; the sound knows
// exactly when a key is struck, how hard, and how often. Each note goes by whichever is surer of it:
// they're lined up in time first (and the keyboard's octave checked against the sound), and where the
// two don't belong together at all, only the picture counts — and that's said.
namespace Video {

struct Blend {
    bool together = false;          // the sound fits the picture, and was used
    double agreement = 0;           // how much of what was seen was heard too (lined up), 0–1
    double later = 0;               // how much later the sound is than the picture, seconds
    int octaves = 0;                // how many octaves the keys were moved to fit the sound
    QVector<Audio::Note> notes;     // in the sound's time (the video's own, when it isn't used)
    int both = 0, seenOnly = 0, heardOnly = 0;
    int unseen = 0;                 // heard, but its key was seen unlit: left out
    int restruck = 0;               // played again while its key stayed lit: heard, so told apart
};
Blend blend(const Watched& seen, const Strip& strip, const QVector<Audio::Note>& heard, bool advanced);

// The notes the settings keep (shortest note, range), numbered; how many were too short.
QVector<Audio::Note> keep(const QVector<Audio::Note>& notes, const Audio::Settings& s, int* leftShort);
// Found again from them with other settings: notes, beat, confidence, limitations.
Audio::Transcription refine(const Audio::Heard& all, const Audio::Transcription& before, const Audio::Waveform& w, const Audio::Settings& s);

} // namespace Video
