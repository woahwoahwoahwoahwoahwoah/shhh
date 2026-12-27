#pragma once
#include "Score.h"

#include <QByteArray>
#include <QPair>
#include <QVector>

namespace Transcribe {

struct PerformedNote {
    int noteId = 0;
    Frac start, duration;
    int midi = 60, velocity = 80, staff = 1;
    Hand hand = Hand::Unknown;
};

struct Performance {
    QVector<int> order;
    QVector<Frac> orderStart;
    QVector<PerformedNote> notes;
    QVector<QPair<Frac, double>> tempos;
    struct Sig { Frac at; int beats = 4, beatType = 4; };
    struct Key { Frac at; int fifths = 0; };
    struct Pedal { Frac at; bool down = true; };
    QVector<Sig> times;
    QVector<Key> keys;
    QVector<Pedal> pedals;
    Frac end;
    double seconds(const Frac& t) const;
    double totalSeconds() const { return seconds(end); }
    Frac at(double seconds) const;
    int occurrenceAt(const Frac& t) const;
};

QVector<int> playingOrder(const Score& score, bool repeats);
Performance perform(const Score& score, bool repeats = true);

double writtenQuarters(const Score& score, const Performance& played, double seconds);

struct MidiOptions {
    bool trackPerHand = true;
    bool pedal = true;
    QString title;
};
QByteArray toMidi(const Score& score, const Performance& performance, const MidiOptions& options, int* ppqOut = nullptr);

}
