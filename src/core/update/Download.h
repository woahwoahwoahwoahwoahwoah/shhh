#pragma once
#include "core/Http.h"
#include "core/Updates.h"

#include <QString>
#include <functional>

namespace Update {

using Step = std::function<void(qint64 done, qint64 all)>;

bool trustedHost(const QString& host);
QByteArray hashOf(const QString& path, const Http::Cancel* cancel = nullptr);
bool download(const Updates::Asset& asset, const QString& path, const Http::Cancel& cancel, const Step& step, QString* error);
void forgetDownload(const QString& path);
qint64 downloadedSoFar(const Updates::Asset& asset, const QString& path);
extern std::function<Http::Response(const Http::Request&)> fetch;
extern int patienceMs;

}
