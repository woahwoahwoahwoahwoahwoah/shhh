#pragma once
#include "MusicXml.h"

namespace Transcribe {

QString scoreFileFilter();
bool isScoreFile(const QString& path);
QString titleFromFile(const QString& path);

bool readScoreFile(const QString& path, const ReadOptions& options, Score* out, ScoreFacts* facts, QString* error);
bool readScoreData(const QByteArray& data, const ReadOptions& options, Score* out, ScoreFacts* facts, QString* error);

}
