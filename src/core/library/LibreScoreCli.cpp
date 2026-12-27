#include "LibreScoreCli.h"
#include "core/Paths.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryDir>

namespace LibreScore {
namespace {
QString run(const QString& node, const QStringList& args, const QString& folder, const Http::Cancel& stop,
            const std::function<void(QString)>& progress, int timeoutMs, QString* last) {
    QProcess process;
    process.setWorkingDirectory(folder);
    process.setProcessChannelMode(QProcess::MergedChannels);
    process.setStandardInputFile(QProcess::nullDevice());
    auto env = QProcessEnvironment::systemEnvironment();
    env.remove("NODE_OPTIONS");
    env.remove("NODE_PATH");
    env.insert("NO_COLOR", "1");
    process.setProcessEnvironment(env);
    if (stop.cancelled()) return QStringLiteral("Cancelled");
    process.start(node, args);
    if (!process.waitForStarted(5000))
        return QStringLiteral("Could not start Node.js. %1").arg(process.errorString());

    QElapsedTimer timer;
    timer.start();
    QByteArray buffer;
    QString problem;
    auto read = [&](bool flush) {
        buffer += process.readAll();
        if (flush) buffer += '\n';
        buffer.replace('\r', '\n');
        int end;
        while ((end = int(buffer.indexOf('\n'))) >= 0) {
            QString line = QString::fromUtf8(buffer.left(end)).trimmed();
            buffer.remove(0, end + 1);
            if (line.isEmpty() || line.size() > 400 || line.startsWith("at ") || line.startsWith("node:")) continue;
            static const QRegularExpression ansi(QStringLiteral("\\x1b\\[[0-9;?]*[A-Za-z]"));
            const QString text = line.remove(ansi).simplified();
            if (text.isEmpty() || text.startsWith("√") || text.startsWith("✔")) continue;
            if (text.startsWith("×") || text.startsWith("✖") || text.startsWith("Error:")) {
                if (problem.isEmpty()) problem = text;
            }
            *last = text;
            progress(text);
        }
        if (buffer.size() > 8192) buffer.clear();
    };
    while (process.state() != QProcess::NotRunning) {
        if (stop.cancelled() || timer.elapsed() >= timeoutMs) {
            process.kill();
            process.waitForFinished(3000);
            return stop.cancelled() ? QStringLiteral("Cancelled") : QStringLiteral("Timed out. Check your connection and try again.");
        }
        process.waitForReadyRead(100);
        read(false);
    }
    read(true);
    if (!problem.isEmpty()) return problem;
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
        return QStringLiteral("Process exited with code %1. %2").arg(process.exitCode()).arg(*last);
    return {};
}
}

bool needsBrowser(const QString& input) { return !input.isEmpty() && !QDir::isAbsolutePath(input); }

QString noPermission() { return QStringLiteral("shhh couldn't read this sheet because it doesn't have permission to open a browser."); }

QString exportMidi(const QString& input, const Http::Cancel& stop, const std::function<void(QString)>& progress,
                   QByteArray* bytes, QString* fileName) {
    const QDir bundle(Paths::shipped(QStringLiteral("librescore/node_modules")));
    const QString node = bundle.filePath("node-win-x64/bin/node.exe");
    const QString cli = bundle.filePath("dl-librescore/dist/cli.js");
    if (!QFileInfo(node).isFile() || !QFileInfo(cli).isFile())
        return QStringLiteral("The bundled LibreScore CLI or runtime is missing. Extract the complete shhh release, including the app folder.");

    QTemporaryDir output;
    if (!output.isValid()) return QStringLiteral("Could not create a folder for the score.");
    QStringList args;
    // The local WebMscore converter needs Node 22 without its browser globals.
    if (QDir::isAbsolutePath(input)) args << "--no-experimental-global-navigator" << "--no-experimental-fetch";
    args << cli << "--input" << input << "--type" << "midi" << "--output" << output.path();
    QString last;
    progress(QStringLiteral("Processing the score…"));
    const QString error = run(node, args, output.path(), stop, progress, 120000, &last);
    if (error.contains("Cannot find module"))
        return QStringLiteral("A bundled LibreScore dependency is missing. Extract the complete shhh release again.");
    if (error.contains("score not found", Qt::CaseInsensitive))
        return QStringLiteral("LibreScore could not find this score. Check the link. The score may be private or unavailable.");
    if (!error.isEmpty()) return QStringLiteral("LibreScore failed. %1").arg(error);

    // Some unavailable scores produce a zero exit code. Only accept one fresh output.
    const auto files = QDir(output.path()).entryInfoList({"*.mid", "*.midi"}, QDir::Files | QDir::NoSymLinks);
    if (files.isEmpty())
        return QStringLiteral("LibreScore returned no MIDI file. The score may be unavailable or require access. %1").arg(last);
    if (files.size() != 1) return QStringLiteral("LibreScore returned more than one MIDI file. Nothing was imported.");
    QFile file(files.first().absoluteFilePath());
    if (!file.open(QIODevice::ReadOnly)) return QStringLiteral("Could not read the LibreScore output. %1").arg(file.errorString());
    if (file.size() <= 0 || file.size() > 16 * 1024 * 1024)
        return QStringLiteral("LibreScore returned an empty file or a MIDI file larger than 16 MB.");
    *bytes = file.read(file.size());
    if (file.error() != QFile::NoError || bytes->size() != file.size()) return QStringLiteral("The LibreScore file is incomplete.");
    *fileName = files.first().fileName();
    return {};
}
}
