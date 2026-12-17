#pragma once
#include "Score.h"

#include <QByteArray>
#include <QPair>
#include <QVector>

// The score as performed: measures in playing order (repeats and voltas taken), every note at
// its exact moment, the tempo map, time and key signatures and the pedal — then MIDI made from it.
namespace Transcribe {

struct PerformedNote {
    int noteId = 0;
    Frac start, duration;      // quarters from the start of the performance
    int midi = 60, velocity = 80, staff = 1;
    Hand hand = Hand::Unknown;
};

struct Performance {
    QVector<int> order;                       // measures as played
    QVector<Frac> orderStart;                 // when each of them starts
    QVector<PerformedNote> notes;             // by start, then pitch
    QVector<QPair<Frac, double>> tempos;      // quarters per minute from that moment
    struct Sig { Frac at; int beats = 4, beatType = 4; };
    struct Key { Frac at; int fifths = 0; };
    struct Pedal { Frac at; bool down = true; };
    QVector<Sig> times;
    QVector<Key> keys;
    QVector<Pedal> pedals;
    Frac end;
    double seconds(const Frac& t) const;      // through the tempo map
    double totalSeconds() const { return seconds(end); }
    Frac at(double seconds) const;            // the moment `seconds` into it (for a playhead)
    int occurrenceAt(const Frac& t) const;    // index into order of the measure playing at t
};

QVector<int> playingOrder(const Score& score, bool repeats);
Performance perform(const Score& score, bool repeats = true);

struct MidiOptions {
    bool trackPerHand = true;  // right hand, left hand (else one piano track)
    bool pedal = true;         // sustain pedal marks as controller 64
    QString title;
};
// A standard MIDI file (format 1). Timing is exact: the resolution is chosen so every note
// lands on a whole tick (≥ 480 per quarter). Overlapping notes of one pitch are ended before the
// next begins, duplicates are left out. `ppqOut`: the resolution used.
QByteArray toMidi(const Score& score, const Performance& performance, const MidiOptions& options, int* ppqOut = nullptr);

} // namespace Transcribe
