#pragma once
#include "Arrival.h"

#include <functional>

namespace Update {

QString staged(const QString& install, const QString& path = {});
QString kept(const QString& install, const QString& path = {});
bool unpack(const QString& zip, const QString& version, const QString& install, const Http::Cancel& cancel, const Step& step, Plan* plan, QString* error);
bool canUpdate(const QString& install, QString* why);
bool swapIn(const QString& install, Plan* plan, QString* error);
bool swapBack(const QString& install, const Plan& plan);

enum class Outcome { Up, Ended, Unclear };
Outcome tryStart(const QString& program, const QStringList& arguments, int ms, quint32* exitCode);
bool othersRunning(const QString& install);

enum class Next { CarryOn, Quit };
Next installPending(const QString& install, const std::function<void(const QString& version)>& showing, const std::function<void(bool give)>& instance);

Arrived arrive(const QString& install, quint32 supervisor);

extern const Installer kInstaller;

}
