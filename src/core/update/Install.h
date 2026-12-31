#pragma once
#include "Package.h"

#include <functional>

namespace Update {

bool canUpdate(const QString& install, QString* why);
bool swapIn(const QString& install, Plan* plan, QString* error);
bool swapBack(const QString& install, const Plan& plan);
void clear(const QString& install);

bool waitForExit(quint32 pid, int ms);
void sayUp(quint32 supervisor);
enum class Outcome { Up, Ended, Unclear };
Outcome tryStart(const QString& program, const QStringList& arguments, int ms, quint32* exitCode);
bool othersRunning(const QString& install);

enum class Next { CarryOn, Quit };
Next installPending(const QString& install, const std::function<void(const QString& version)>& showing, const std::function<void(bool give)>& instance);

struct Arrived {
    enum Kind { Nothing, Updated, Failed } kind = Nothing;
    QString from, to, problem;
};
Arrived arrive(const QString& install, quint32 supervisor);

}
