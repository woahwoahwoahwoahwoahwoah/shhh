#pragma once
#include "Package.h"

namespace Update {

struct Arrived {
    enum Kind { Nothing, Updated, Failed } kind = Nothing;
    QString from, to, problem;
};

void clear(const QString& install);
bool waitForExit(quint32 pid, int ms);
QString signalName(quint32 supervisor);
void sayUp(quint32 supervisor);
void sweep(const QString& install, quint32 supervisor);
Arrived settle(const QString& install, quint32 supervisor);

}
