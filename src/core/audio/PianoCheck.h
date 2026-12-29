#pragma once
#include "Transcription.h"

#include <QVector>

namespace Audio {

struct NoteTraits {
    double rise = 0;
    double rises = 0;
    double onset = 0;
    double slope = 0;
    double rough = 0;
    double wander = 0;
    double heard = 0;
};

namespace PianoCheck {

constexpr double kLook = 0.6;
constexpr double kAround = 4.0;

NoteTraits measure(const float* mono, qint64 samples, double origin, const Note& note);
double struck(const NoteTraits& traits);

struct Vote {
    double start = 0;
    double struck = 0;
    double sure = 0;
};

struct Rule {
    double edge = -0.6;
    double width = 0.4;
    double cost = 6.0;
    double least = 0.4;
};
constexpr Rule kCareful{-0.6, 0.4, 6.0, 0.4};
constexpr Rule kQuick{-0.6, 0.4, 8.0, 0.0};
constexpr double kPlausible = -0.4;

QVector<double> surroundings(const QVector<Vote>& votes);
bool foreign(const Vote& vote, double around, const Rule& rule);
bool keep(const Vote& vote, double around, const Rule& rule);
QVector<bool> keep(const QVector<Vote>& votes, const Rule& rule);

double sureCareful(double attack, double onsetHeard, double soundHeard);
double sureAbove(double attack, double onsetHeard, double soundHeard, double struck, int velocity, int below, bool octave);

struct Quick {
    double attack = 0;
    double strength = 0;
    double overtone = 0;
    bool again = false;
    double grew = 0;
};
double sureQuick(const Quick& heard, const NoteTraits& traits);
bool overtoneOf(int midi, int below);

}

}
