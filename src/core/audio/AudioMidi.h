#pragma once
#include "Transcription.h"
#include "core/transcribe/Job.h"
#include "core/transcribe/Timeline.h"

#include <QByteArray>

namespace Midi { struct Conversion; }

namespace Audio {

struct MidiOptions {
    bool followBeat = true;
    QString title;
    bool pedals = false;
};

QByteArray toMidi(const Transcription& t, const MidiOptions& options, int* ppqOut = nullptr);

Transcribe::Performance performance(const Transcription& t);

Transcribe::SheetConversion toSheet(const Transcription& t, const Record& r, const Settings& s, const QString& replaceSheetId = {});

Midi::Conversion written(const Transcription& t, const Record& r, const Settings& s);

QString nameFor(const Record& r);

int quantize(Transcription* t, const QList<int>& ids, int division, double strength);

}
