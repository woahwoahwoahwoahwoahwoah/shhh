#include "Install.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QTemporaryFile>
#include <QThread>
#include <algorithm>
#include <string>

#ifdef Q_OS_WIN
#include <windows.h>
#include <tlhelp32.h>
#endif

namespace Update {

namespace {
constexpr int kStubbornMs = 6000, kStartMs = 10 * 60 * 1000;

std::wstring native(const QString& path) { return QDir::toNativeSeparators(path).toStdWString(); }

bool move(const QString& from, const QString& to, QString* error) {
    QDir().mkpath(QFileInfo(to).absolutePath());
#ifdef Q_OS_WIN
    QElapsedTimer clock;
    clock.start();
    for (;;) {
        if (MoveFileExW(native(from).c_str(), native(to).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
        const DWORD code = GetLastError();
        const bool held = code == ERROR_SHARING_VIOLATION || code == ERROR_ACCESS_DENIED || code == ERROR_LOCK_VIOLATION;
        if (held && clock.elapsed() < kStubbornMs) { Sleep(100); continue; }
        if (error)
            *error = held ? QStringLiteral("%1 is in use by another program").arg(QFileInfo(from).fileName())
                          : QStringLiteral("%1 couldn't be replaced (Windows error %2)").arg(QFileInfo(from).fileName()).arg(code);
        return false;
    }
#else
    const bool ok = QFile::rename(from, to);
    if (!ok && error) *error = QStringLiteral("%1 couldn't be replaced").arg(QFileInfo(from).fileName());
    return ok;
#endif
}

QStringList inOrder(const Plan& plan) {
    QStringList all = plan.gone + plan.put;
    const auto late = [](const QString& p) { return p == QLatin1String(kProgram) ? 2 : p == QLatin1String(kList) ? 1 : 0; };
    std::stable_sort(all.begin(), all.end(), [&](const QString& a, const QString& b) { return late(a) < late(b); });
    return all;
}

void trim(const QString& install, const QString& path) {
    for (QString dir = path.section(QLatin1Char('/'), 0, -2); !dir.isEmpty(); dir = dir.section(QLatin1Char('/'), 0, -2))
        if (!QDir(install).rmdir(dir)) return;
}

QString signalName(quint32 supervisor) { return QStringLiteral("Local\\shhh-up-%1").arg(supervisor); }
}

bool canUpdate(const QString& install, QString* why) {
    const Contents mine = Contents::of(install);
    if (!mine.valid() || mine.release != QStringLiteral(SHHH_VERSION)) {
        *why = QStringLiteral("This copy of shhh doesn't come from a release zip, so it can't update itself");
        return false;
    }
    QTemporaryFile probe(QDir(install).filePath(QStringLiteral("shhh-XXXXXX.tmp")));
    if (!probe.open()) {
        *why = QStringLiteral("Windows doesn't let shhh write to its own folder. Move the folder somewhere of yours, such as Documents, and try again");
        return false;
    }
    return true;
}

bool swapIn(const QString& install, Plan* plan, QString* error) {
    const Contents fresh = Contents::of(staged(install));
    for (const QString& p : std::as_const(plan->put)) {
        const auto e = std::find_if(fresh.files.begin(), fresh.files.end(), [&](const Entry& x) { return x.path == p; });
        const bool sound = p == QLatin1String(kList) ? fresh.valid() && fresh.release == plan->to
                                                     : e != fresh.files.end() && QFileInfo(staged(install, p)).size() == e->size && hashOf(staged(install, p)) == e->sha256;
        if (!sound) {
            *error = QStringLiteral("The unpacked update is damaged (%1)").arg(p);
            return false;
        }
    }
    QDir(kept(install)).removeRecursively();
    plan->stage = Plan::Stage::Swapping;
    if (!plan->write(install)) {
        *error = QStringLiteral("shhh can't write to its own folder");
        return false;
    }
    const QDir here(install);
    for (const QString& p : inOrder(*plan)) {
        const QString now = here.filePath(p);
        bool ok = !QFileInfo::exists(now) || move(now, kept(install, p), error);
        if (ok && plan->put.contains(p)) ok = move(staged(install, p), now, error);
        if (ok) continue;
        swapBack(install, *plan);
        return false;
    }
    for (const QString& p : std::as_const(plan->gone)) trim(install, p);
    plan->stage = Plan::Stage::Trying;
    plan->write(install);
    return true;
}

bool swapBack(const QString& install, const Plan& plan) {
    const QDir here(install);
    QStringList all = inOrder(plan);
    std::reverse(all.begin(), all.end());
    bool whole = true;
    for (const QString& p : std::as_const(all)) {
        const QString now = here.filePath(p), old = kept(install, p), fresh = staged(install, p);
        const bool placed = plan.put.contains(p) && !QFileInfo::exists(fresh) && QFileInfo::exists(now);
        if (placed) whole &= move(now, fresh, nullptr);
        if (QFileInfo::exists(old)) whole &= move(old, now, nullptr);
    }
    return whole;
}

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

Outcome tryStart(const QString& program, const QStringList& arguments, int ms, quint32* exitCode) {
#ifdef Q_OS_WIN
    HANDLE up = CreateEventW(nullptr, TRUE, FALSE, reinterpret_cast<LPCWSTR>(signalName(GetCurrentProcessId()).utf16()));
    QString line = QLatin1Char('"') + QDir::toNativeSeparators(program) + QLatin1Char('"');
    for (const QString& a : arguments) line += QStringLiteral(" \"%1\"").arg(a);
    std::wstring command = line.toStdWString();
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    const DWORD quiet = SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    const BOOL started = CreateProcessW(native(program).c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, native(QFileInfo(program).absolutePath()).c_str(), &si, &pi);
    SetErrorMode(quiet);
    if (!started) {
        *exitCode = GetLastError();
        if (up) CloseHandle(up);
        return Outcome::Ended;
    }
    AllowSetForegroundWindow(pi.dwProcessId);
    const HANDLE both[] = {up, pi.hProcess};
    const DWORD got = up ? WaitForMultipleObjects(2, both, FALSE, DWORD(ms)) : WAIT_TIMEOUT;
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    *exitCode = code;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (up) CloseHandle(up);
    return got == WAIT_OBJECT_0 ? Outcome::Up : got == WAIT_OBJECT_0 + 1 ? Outcome::Ended : Outcome::Unclear;
#else
    Q_UNUSED(program);
    Q_UNUSED(arguments);
    Q_UNUSED(ms);
    *exitCode = 0;
    return Outcome::Ended;
#endif
}

bool othersRunning(const QString& install) {
#ifdef Q_OS_WIN
    const QString root = QDir(install).absolutePath() + QLatin1Char('/');
    HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (all == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W e{};
    e.dwSize = sizeof e;
    bool found = false;
    for (BOOL more = Process32FirstW(all, &e); more && !found; more = Process32NextW(all, &e)) {
        if (e.th32ProcessID == GetCurrentProcessId()) continue;
        HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, e.th32ProcessID);
        if (!p) continue;
        wchar_t path[1024];
        DWORD size = 1024;
        if (QueryFullProcessImageNameW(p, 0, path, &size))
            found = QDir::fromNativeSeparators(QString::fromWCharArray(path, int(size))).startsWith(root, Qt::CaseInsensitive);
        CloseHandle(p);
    }
    CloseHandle(all);
    return found;
#else
    Q_UNUSED(install);
    return false;
#endif
}

Next installPending(const QString& install, const std::function<void(const QString&)>& showing, const std::function<void(bool)>& instance) {
    Plan plan = Plan::read(install);
    const auto failed = [&](const QString& why) {
        plan.stage = Plan::Stage::Failed;
        plan.problem = why;
        plan.write(install);
        return Next::CarryOn;
    };
    if (plan.stage == Plan::Stage::Swapping || (plan.stage == Plan::Stage::Trying && plan.to != QStringLiteral(SHHH_VERSION))) {
        const bool mine = plan.put.contains(QLatin1String(kProgram)) && !QFileInfo::exists(staged(install, QLatin1String(kProgram)));
        const bool whole = swapBack(install, plan);
        failed(whole ? QStringLiteral("it was interrupted") : QStringLiteral("it was interrupted, and some files couldn't be put back"));
        if (!mine) return Next::CarryOn;
        instance(true);
        quint32 code = 0;
        tryStart(QDir(install).filePath(QLatin1String(kProgram)), {QStringLiteral("--after"), QString::number(QCoreApplication::applicationPid())}, 0, &code);
        return Next::Quit;
    }
    if (plan.stage != Plan::Stage::Ready) return Next::CarryOn;
    if (Updates::compareVersions(plan.to, QStringLiteral(SHHH_VERSION)) <= 0) {
        clear(install);
        return Next::CarryOn;
    }
    if (othersRunning(install)) return Next::CarryOn;
    showing(plan.to);
    QString why;
    if (!swapIn(install, &plan, &why)) return failed(why);
    instance(true);
    quint32 code = 0;
    const Outcome came = tryStart(QDir(install).filePath(QLatin1String(kProgram)),
                                  {QStringLiteral("--updated-by"), QString::number(QCoreApplication::applicationPid())}, kStartMs, &code);
    if (came != Outcome::Ended) return Next::Quit;
    const bool whole = swapBack(install, plan);
    instance(false);
    return failed(QStringLiteral("it didn't start on this PC (error %1)%2").arg(QString::number(code, 16), whole ? QString() : QStringLiteral(", and some files couldn't be put back")));
}

Arrived arrive(const QString& install, quint32 supervisor) {
    Plan plan = Plan::read(install);
    Arrived a;
    a.from = plan.from;
    a.to = plan.to;
    a.problem = plan.problem;
    if (plan.stage == Plan::Stage::Trying && plan.to == QStringLiteral(SHHH_VERSION)) {
        a.kind = Arrived::Updated;
        plan.stage = Plan::Stage::Done;
        plan.write(install);
    } else if (plan.stage == Plan::Stage::Failed) {
        a.kind = Arrived::Failed;
    }
    if (supervisor) sayUp(supervisor);
    if (a.kind != Arrived::Nothing || plan.stage == Plan::Stage::Done) {
        auto* sweep = QThread::create([install, supervisor] {
            if (supervisor) waitForExit(supervisor, 60000);
            clear(install);
        });
        QObject::connect(sweep, &QThread::finished, sweep, &QObject::deleteLater);
        sweep->start(QThread::LowestPriority);
    }
    return a;
}

}
