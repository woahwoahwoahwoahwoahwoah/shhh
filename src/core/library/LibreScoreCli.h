#pragma once
#include "core/Http.h"

namespace LibreScore {

bool needsBrowser(const QString& input);
QString noPermission();

// Run on the score worker. Only the CLI reads the URL or converts a local score.
QString exportMidi(const QString& input, const Http::Cancel& stop, const std::function<void(QString)>& progress,
                   QByteArray* bytes, QString* fileName);

}
