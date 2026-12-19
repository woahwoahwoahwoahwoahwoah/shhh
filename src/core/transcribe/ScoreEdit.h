#pragma once
#include "Score.h"

namespace Transcribe {

bool setPitch(Score* score, int noteId, int midi);
bool moveOctave(Score* score, int noteId, int octaves);
bool setAlteration(Score* score, int noteId, int alter);
bool setDuration(Score* score, int noteId, const Frac& quarters);
bool setStart(Score* score, int noteId, int measure, const Frac& offset);
bool setStaff(Score* score, int noteId, int staff);
bool setHand(Score* score, int noteId, Hand hand);
bool removeNote(Score* score, int noteId);
int addNote(Score* score, int measure, const Frac& offset, int midi, const Frac& duration, int staff);
bool setTempo(Score* score, int measure, double bpm);
bool removeTempo(Score* score, int index);

}
