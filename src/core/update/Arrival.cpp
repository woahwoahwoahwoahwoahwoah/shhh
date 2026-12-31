#include "Arrival.h"

#include <QDir>
#include <QFile>
#include <QThread>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace Update {

void clear(const QString& install) {
    QDir folder(QDir(install).filePath(QLatin1String(kFolder)));
    for (int i = 0; i < 20 && folder.exists() && !folder.removeRecursively(); ++i) QThread::msleep(250);
}

bool waitForExit(quint32 pid, int ms) {
#ifdef Q_OS_WIN
    HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (!h) return true;
    const bool gone = WaitForSingleObject(h, DWORD(ms)) == WAIT_OBJECT_0;
    CloseHandle(h);
    return gone;
#else
    Q_UNUSED(pid);
    Q_UNUSED(ms);
    return true;
#endif
}

QString signalName(quint32 supervisor) { return QStringLiteral("Local\\shhh-up-%1").arg(supervisor); }

void sayUp(quint32 supervisor) {
#ifdef Q_OS_WIN
    if (HANDLE e = OpenEventW(EVENT_MODIFY_STATE, FALSE, reinterpret_cast<LPCWSTR>(signalName(supervisor).utf16()))) {
        SetEvent(e);
        CloseHandle(e);
    }
#else
    Q_UNUSED(supervisor);
#endif
}

void sweep(const QString& install, quint32 supervisor) {
    auto* thread = QThread::create([install, supervisor] {
        if (supervisor) waitForExit(supervisor, 60000);
        clear(install);
    });
    QObject::connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start(QThread::LowestPriority);
}

Arrived settle(const QString& install, quint32 supervisor) {
    const Plan plan = Plan::read(install);
    Arrived a{Arrived::Nothing, plan.from, plan.to, plan.problem};
    const bool placed = plan.stage == Plan::Stage::Swapping || plan.stage == Plan::Stage::Trying;
    if (placed && plan.to == QStringLiteral(SHHH_VERSION)) a.kind = Arrived::Updated;
    if (supervisor) sayUp(supervisor);
    if (QDir(folderOf(install)).exists()) {
        QFile::remove(planFile(install));
        sweep(install, supervisor);
    }
    return a;
}

}
