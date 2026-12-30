#include "Program.h"
#include "core/ProcessGroup.h"

#include <QDir>
#include <QElapsedTimer>
#include <QProcess>

namespace YouTube {

namespace {
constexpr int kLines = 400;
constexpr qsizetype kMost = 64 * 1024 * 1024;

QProcessEnvironment surroundings(const QString& folder) {
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    for (const QString& name : env.keys())
        for (const char* start : {"PYTHON", "NODE_", "DENO_", "BUN_", "YTDLP", "_PYI", "FFREPORT"})
            if (name.startsWith(QLatin1String(start), Qt::CaseInsensitive)) env.remove(name);
    const QString root = env.value(QStringLiteral("SystemRoot"), QStringLiteral("C:\\Windows")), own = QDir::toNativeSeparators(folder);
    env.insert(QStringLiteral("PATH"), root + QStringLiteral("\\System32;") + root);
    env.insert(QStringLiteral("TEMP"), own);
    env.insert(QStringLiteral("TMP"), own);
    env.insert(QStringLiteral("YTDLP_NO_PLUGINS"), QStringLiteral("1"));
    env.insert(QStringLiteral("NO_COLOR"), QStringLiteral("1"));
    env.insert(QStringLiteral("AV_LOG_FORCE_NOCOLOR"), QStringLiteral("1"));
    return env;
}

void takeLines(QByteArray& from, bool all, const std::function<void(const QString&)>& give) {
    from.replace('\r', '\n');
    if (all && !from.isEmpty()) from += '\n';
    qsizetype start = 0;
    for (qsizetype end = from.indexOf('\n'); end >= 0; end = from.indexOf('\n', start)) {
        const QString line = QString::fromUtf8(from.constData() + start, end - start).trimmed();
        start = end + 1;
        if (!line.isEmpty()) give(line);
    }
    from.remove(0, start);
}
}

Ended run(const Program& p, const std::atomic_bool& stop) {
    Ended e;
    if (stop) { e.kind = Ended::Cancelled; return e; }
    QProcess process;
    ProcessGroup group;
    process.setWorkingDirectory(p.folder);
    process.setProcessEnvironment(surroundings(p.folder));
    process.setStandardInputFile(QProcess::nullDevice());
    group.prepare(&process, true);
    process.start(p.path, p.arguments);
    group.adopt(&process);
    if (!process.waitForStarted(20000)) {
        e.kind = Ended::NotStarted;
        e.problem = process.errorString();
        return e;
    }
    QByteArray out, err;
    const auto take = [&](bool all) {
        const QByteArray more = process.readAllStandardOutput(), said = process.readAllStandardError();
        if (p.heard) {
            out += more;
            takeLines(out, all, p.heard);
        } else if (e.output.size() < kMost) e.output += more;
        err += said;
        takeLines(err, all, [&](const QString& line) {
            e.said << line.left(2000);
            if (e.said.size() > kLines) e.said.removeFirst();
        });
        return !more.isEmpty() || !said.isEmpty();
    };
    const auto end = [&](Ended::Kind kind) {
        group.end();
        process.kill();
        process.waitForFinished(5000);
        take(true);
        e.kind = kind;
        return e;
    };
    QElapsedTimer silence;
    silence.start();
    while (process.state() != QProcess::NotRunning) {
        if (stop) return end(Ended::Cancelled);
        process.waitForReadyRead(80);
        if (take(false)) silence.restart();
        else if (silence.elapsed() > p.silenceMs) return end(Ended::Silent);
    }
    take(true);
    e.code = process.exitCode();
    if (process.exitStatus() == QProcess::CrashExit) e.kind = Ended::Crashed;
    return e;
}

}
