#pragma once
#include "Transcription.h"
#include "core/transcribe/Job.h"        // SheetConversion
#include "core/transcribe/Timeline.h"   // Performance (for listening)

#include <QByteArray>

// A recording's notes as MIDI, and from there a shhh sheet through shhh's own MIDI import —
// the same path a PDF's transcription and an imported .mid file take.
namespace Audio {

struct MidiOptions {
    bool followBeat = true;      // a tempo for every beat found, so bars line up with the music
    QString title;
    bool pedals = false;         // the pedals heard too (for other programs: shhh's own sheets can't play them)
};

// A standard MIDI file (format 1: the tempo map, then the piano — a track for each hand when a
// video showed them in colors of their own). Every note keeps its time
// as played, to the millisecond: the tempo map is chosen so the beats found land on whole
// beats, and bars start where the downbeats are. Before the first note there's less than a bar.
QByteArray toMidi(const Transcription& t, const MidiOptions& options, int* ppqOut = nullptr);

// The notes for Transcribe's MIDI player (one beat a second: a beat is a second).
Transcribe::Performance performance(const Transcription& t);

// The recording's notes into a sheet of the library (`replaceSheetId`: that sheet gets them).
Transcribe::SheetConversion toSheet(const Transcription& t, const Record& r, const Settings& s, const QString& replaceSheetId = {});

// What its sheet and MIDI file are called: the recording's name.
QString nameFor(const Record& r);

// Moves notes onto the beat's grid (1/division of a beat), `strength` of the way (0–1), ends
// too unless that would leave nothing. Returns how many moved.
int quantize(Transcription* t, const QList<int>& ids, int division, double strength);

} // namespace Audio
