#pragma once
#include "MusicXml.h"
#include "core/Midi.h"

#include <QSet>

namespace Transcribe {

struct MidiScore {
    Score score;
    ScoreFacts facts;
    QSet<int> tracks;
    QVector<qint64> barTicks;
};

MidiScore scoreFromMidi(const Midi::File& file, const QList<int>& parts);

}
