#pragma once
#include "MusicXml.h"

namespace Transcribe {

bool readMuseScore(const QByteArray& mscx, const QByteArray& style, const ReadOptions& options, Score* out, ScoreFacts* facts, QString* error);

}
