#pragma once
#include "Transcription.h"

#include <QVector>

namespace Audio {

struct NoteTraits {
    double attack = 0;
    double onset = 0;
    double slope = 0;
    double rough = 0;
    double wander = 0;
    double heard = 0;
};

namespace PianoCheck {

constexpr double kLook = 0.55;

struct Vote {
    double start = 0;
    int midi = 60;
    double score = 0;
    double heard = 0;
};

NoteTraits measure(const float* mono, qint64 samples, double origin, const Note& note);
double score(const NoteTraits& traits);
constexpr double kOpen = -0.05;
constexpr double kOpenLive = 0.06;
QVector<bool> keep(const QVector<Vote>& votes, double open = kOpen);

}

}
