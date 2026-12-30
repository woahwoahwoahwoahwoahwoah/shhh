#include "ProcessGroup.h"

#include <QElapsedTimer>
#include <QProcess>
#include <QThread>

#ifdef Q_OS_WIN
#include <windows.h>
#include <tlhelp32.h>
#endif

void ProcessGroup::prepare(QProcess* process, bool gently) {
    close();
#ifdef Q_OS_WIN
    const DWORD rank = gently ? BELOW_NORMAL_PRIORITY_CLASS : 0;
    m_job = CreateJobObjectW(nullptr, nullptr);
    if (!m_job) {
        process->setCreateProcessArgumentsModifier([rank](QProcess::CreateProcessArguments* a) { a->flags |= rank; });
        return;
    }
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(m_job, JobObjectExtendedLimitInformation, &limits, sizeof limits);
    process->setCreateProcessArgumentsModifier([rank](QProcess::CreateProcessArguments* a) { a->flags |= CREATE_SUSPENDED | rank; });
#else
    Q_UNUSED(process);
    Q_UNUSED(gently);
#endif
}

void ProcessGroup::adopt(QProcess* process) {
#ifdef Q_OS_WIN
    if (!m_job || process->processId() <= 0) return;
    const DWORD pid = DWORD(process->processId());
    if (HANDLE h = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, pid)) {
        if (!AssignProcessToJobObject(m_job, h)) close();
        CloseHandle(h);
    }
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return;
    THREADENTRY32 te{};
    te.dwSize = sizeof te;
    for (BOOL more = Thread32First(snap, &te); more; more = Thread32Next(snap, &te)) {
        if (te.th32OwnerProcessID != pid) continue;
        if (HANDLE th = OpenThread(THREAD_SUSPEND_RESUME, FALSE, te.th32ThreadID)) { ResumeThread(th); CloseHandle(th); }
    }
    CloseHandle(snap);
#else
    Q_UNUSED(process);
#endif
}

void ProcessGroup::end() {
#ifdef Q_OS_WIN
    if (!m_job) return;
    TerminateJobObject(m_job, 1);
    QElapsedTimer t;
    t.start();
    JOBOBJECT_BASIC_ACCOUNTING_INFORMATION info{};
    while (t.elapsed() < 5000 && QueryInformationJobObject(m_job, JobObjectBasicAccountingInformation, &info, sizeof info, nullptr) && info.ActiveProcesses > 0)
        QThread::msleep(20);
    close();
#endif
}

void ProcessGroup::close() {
#ifdef Q_OS_WIN
    if (m_job) CloseHandle(m_job);
    m_job = nullptr;
#endif
}
