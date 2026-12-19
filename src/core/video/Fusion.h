#pragma once
#include "Watch.h"

namespace Video {

struct Blend {
    bool together = false;
    double agreement = 0;
    double later = 0;
    int octaves = 0;
    QVector<Audio::Note> notes;
    int both = 0, seenOnly = 0, heardOnly = 0;
    int unseen = 0;
    int restruck = 0;
};
Blend blend(const Watched& seen, const Strip& strip, const QVector<Audio::Note>& heard, bool advanced);

QVector<Audio::Note> keep(const QVector<Audio::Note>& notes, const Audio::Settings& s, int* leftShort);
Audio::Transcription refine(const Audio::Heard& all, const Audio::Transcription& before, const Audio::Waveform& w, const Audio::Settings& s);

}
