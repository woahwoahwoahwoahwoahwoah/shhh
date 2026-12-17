#pragma once
#include "Score.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

// MusicXML (partwise, .xml or compressed .mxl) into Transcribe's score: the format optical
// music recognition engines export, and every notation program reads and writes.
//
// What's read: parts and staves, measures (pickups, repeats, voltas, page and system breaks),
// clefs, key and time signatures and their changes, notes in every voice (backup / forward),
// chords, rests, ties (joined into one sounding note), dots and tuplets (exact durations),
// accidentals, grace and cue notes, tempo (sound, metronome marks, tempo words), dynamics,
// pedal, hairpins, articulations and words. Which staff is which hand is decided here too.
namespace Transcribe {

struct ReadOptions {
    // Two staves of one part (or two one-staff parts) are one piano: upper right hand, lower left.
    bool grandStaff = true;
    // Hands by staff (the default), or by pitch: at or above the split point is the right hand.
    bool handsBySplit = false;
    int splitMidi = 60;
    bool topNoteOnly = false;            // chords: keep only the top note (a melody)
    // Accidentals last until the end of the measure (standard notation); off: only on their note.
    bool accidentalsLastMeasure = true;
    bool useScoreTempo = true;           // tempo marks and words from the page
    double defaultBpm = 100;             // when the score gives none
    bool useTimeSignatures = true;       // off: every measure is checked as 4/4
    bool keepGrace = false;              // grace notes: left out (they take no time in a measure)
};

bool readMusicXml(const QByteArray& xml, const ReadOptions& options, Score* out, QString* error);
// A .xml / .musicxml file, or a compressed .mxl (its root file is read).
bool readMusicXmlFile(const QString& path, const ReadOptions& options, Score* out, QString* error);
// Several files (an engine's movements, in order) as one score, one after another.
bool readMusicXmlFiles(const QStringList& paths, const ReadOptions& options, Score* out, QString* error);

// The alteration the key signature gives a step: +1, -1 or 0.
int keyAlter(QChar step, int fifths);
// Works out sounding alterations again from the key signature and the printed accidentals of
// one staff in one measure (an accidental lasting to the end of the measure, or only on its note).
// Notes continued by a tie from an earlier measure keep theirs.
void resolveAccidentals(Score* score, int measure, int staff, bool lastMeasure);
// Tempo words ("Allegro", "Andante"…) as quarter notes per minute; 0 when not a tempo word.
double tempoFromWords(const QString& words);

} // namespace Transcribe
