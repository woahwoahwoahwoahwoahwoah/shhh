#include "ProcessGroup.h"

#include <QElapsedTimer>
#include <QProcess>
#include <QThread>
#include <memory>
#include <vector>

#ifdef Q_OS_WIN
#include <windows.h>

namespace {
struct Membership {
    explicit Membership(HANDLE group) : job(group) {
        SIZE_T size = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
        room.resize(size);
        const auto list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(room.data());
        if (!InitializeProcThreadAttributeList(list, 1, 0, &size)) return;
        start.lpAttributeList = list;
        given = UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST, &job, sizeof job, nullptr, nullptr);
    }
    ~Membership() {
        if (start.lpAttributeList) DeleteProcThreadAttributeList(start.lpAttributeList);
    }
    Membership(const Membership&) = delete;
    Membership& operator=(const Membership&) = delete;

    void join(QProcess::CreateProcessArguments* a) {
        start.StartupInfo = *a->startupInfo;
        start.StartupInfo.cb = sizeof start;
        a->startupInfo = &start.StartupInfo;
        a->flags |= EXTENDED_STARTUPINFO_PRESENT;
    }

    HANDLE job;
    std::vector<char> room;
    STARTUPINFOEXW start{};
    bool given = false;
};
}
#endif

void ProcessGroup::prepare(QProcess* process, bool gently) {
    close();
#ifdef Q_OS_WIN
    const DWORD rank = gently ? BELOW_NORMAL_PRIORITY_CLASS : 0;
    std::shared_ptr<Membership> member;
    m_job = CreateJobObjectW(nullptr, nullptr);
    if (m_job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(m_job, JobObjectExtendedLimitInformation, &limits, sizeof limits);
        member = std::make_shared<Membership>(m_job);
        if (!member->given) {
            member.reset();
            close();
        }
    }
    process->setCreateProcessArgumentsModifier([rank, member](QProcess::CreateProcessArguments* a) {
        a->flags |= rank;
        if (member) member->join(a);
    });
#else
    Q_UNUSED(process);
    Q_UNUSED(gently);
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
