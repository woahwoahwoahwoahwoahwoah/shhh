#include "Engine.h"
#include "core/Paths.h"

#include <QCollator>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QVersionNumber>
#include <algorithm>

namespace Transcribe {

Engine::Engine(QObject* parent) : QObject(parent) {}

Engine::~Engine() {
    if (m_process && m_process->state() != QProcess::NotRunning) {
        m_cancelled = true;
        m_group.end();
        m_process->kill();
        m_process->waitForFinished(3000);
    }
}

QStringList Engine::steps() {
    return {"LOAD", "BINARY", "SCALE", "GRID", "HEADERS", "STEM_SEEDS", "BEAMS", "LEDGERS", "HEADS", "STEMS",
            "REDUCTION", "CUE_BEAMS", "TEXTS", "MEASURES", "CHORDS", "CURVES", "SYMBOLS", "LINKS", "RHYTHMS", "PAGE"};
}

QString Engine::locate(QString* why) {
    auto exists = [](const QString& p) { return !p.isEmpty() && QFileInfo(p).isFile() ? QFileInfo(p).absoluteFilePath() : QString(); };
    const QString chosen = exists(Paths::settings().value("transcribe/enginePath").toString());
    if (!chosen.isEmpty()) return chosen;
    if (const QString p = exists(Paths::shipped(QStringLiteral("audiveris/Audiveris.exe"))); !p.isEmpty()) return p;
    QDir dir(QCoreApplication::applicationDirPath());
    for (int up = 0; up < 5; ++up) {
        QDir third(dir.filePath(QStringLiteral("third_party")));
        if (third.exists()) {
            QStringList found = third.entryList({QStringLiteral("audiveris-*")}, QDir::Dirs, QDir::Name);
            std::sort(found.begin(), found.end(), [](const QString& a, const QString& b) {
                return QVersionNumber::fromString(a.mid(10)) > QVersionNumber::fromString(b.mid(10));
            });
            for (const QString& f : found)
                if (const QString p = exists(third.filePath(f + QStringLiteral("/Audiveris/Audiveris.exe"))); !p.isEmpty()) return p;
        }
        if (!dir.cdUp()) break;
    }
    for (const QString& base : {qEnvironmentVariable("ProgramFiles"), qEnvironmentVariable("LOCALAPPDATA") + QStringLiteral("/Programs")})
        if (const QString p = exists(base + QStringLiteral("/Audiveris/Audiveris.exe")); !p.isEmpty()) return p;
    if (why) *why = QStringLiteral("The music recognizer (Audiveris) wasn't found. It ships in the \"app\\audiveris\" folder beside shhh.exe: "
                                   "keep that folder with shhh, or choose where Audiveris.exe is in Transcribe's settings.");
    return {};
}

QString Engine::tessdataFor(const QString& executable) {
    const QDir exeDir = QFileInfo(executable).absoluteDir();
    for (const QString& candidate : {exeDir.filePath(QStringLiteral("tessdata")), exeDir.filePath(QStringLiteral("../tessdata"))})
        if (QFileInfo(candidate + QStringLiteral("/eng.traineddata")).isFile()) return QDir(candidate).absolutePath();
    return {};
}

QStringList Engine::arguments(const QString& input, const QString& outputFolder, const EngineOptions& o, bool readText) {
    QStringList args{QStringLiteral("-batch"), QStringLiteral("-export"), QStringLiteral("-output"), QDir::toNativeSeparators(outputFolder),
                     QStringLiteral("-constant"), QStringLiteral("org.audiveris.omr.sheet.Versions.releaseCheckFrequency=Never"),
                     QStringLiteral("-constant"), QStringLiteral("org.audiveris.omr.sheet.BookManager.useCompression=false"),
                     QStringLiteral("-constant"), QStringLiteral("org.audiveris.omr.Main.sheetStepTimeOut=%1").arg(kStepLimitSeconds),
                     QStringLiteral("-constant"), QStringLiteral("org.audiveris.omr.image.ImageLoading.pdfResolution=%1").arg(std::clamp(o.pdfDpi, 150, 600))};
    if (!readText) args << QStringLiteral("-constant") << QStringLiteral("org.audiveris.omr.text.tesseract.TesseractOCR.useOCR=false");
    if (!o.sheets.isEmpty()) {
        args << QStringLiteral("-sheets");
        for (int s : o.sheets) args << QString::number(s);
    }
    return args << QStringLiteral("--") << QDir::toNativeSeparators(input);
}

QString Engine::problemIn(const QString& message) {
    static const QRegularExpression timeout(QStringLiteral("^Timeout (\\d+) seconds for step (\\w+)"));
    if (const QRegularExpressionMatch t = timeout.match(message); t.hasMatch())
        return QStringLiteral("this PC ran out of time on one step (%1, over %2 minutes): close other programs, or choose Standard detail, and try again")
            .arg(t.captured(2)).arg(std::max(1, t.captured(1).toInt() / 60));
    if (message.contains(QLatin1String("OutOfMemory")) || message.contains(QLatin1String("Java heap space")))
        return QStringLiteral("this PC ran out of memory: close other programs, or choose Standard detail, and try again");
    if (message.startsWith(QLatin1String("Too large image"))) return QStringLiteral("a page is too large to read at this detail: choose Standard detail");
    if (message.contains(QLatin1String("interline"), Qt::CaseInsensitive) || message.contains(QLatin1String("No staves"), Qt::CaseInsensitive))
        return QStringLiteral("no staff lines it could measure: the print may be too small, faint or blurred");
    return {};
}

bool Engine::start(const QString& input, const QString& outputFolder, const EngineOptions& o, QString* error) {
    if (running()) { if (error) *error = QStringLiteral("The recognizer is already reading"); return false; }
    QString why;
    const QString exe = locate(&why);
    if (exe.isEmpty()) { if (error) *error = why; return false; }
    QDir().mkpath(outputFolder);
    m_output = outputFolder;
    m_input = input;
    m_buffer.clear();
    m_lastError.clear();
    m_pageProblem.clear();
    m_cancelled = false;
    m_pages = o.sheets.isEmpty() ? std::max(1, o.pages) : int(o.sheets.size());
    m_sheets = o.sheets;
    m_page = 1;
    const QString tessdata = tessdataFor(exe);
    const QStringList args = arguments(input, outputFolder, o, !tessdata.isEmpty());
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const QString home = QDir(Paths::dataDir()).filePath(QStringLiteral("transcribe/engine"));
    QDir().mkpath(home);
    env.insert(QStringLiteral("APPDATA"), QDir::toNativeSeparators(home));
    if (!tessdata.isEmpty()) env.insert(QStringLiteral("TESSDATA_PREFIX"), QDir::toNativeSeparators(tessdata));
    if (m_process) m_process->deleteLater();
    m_process = new QProcess(this);
    m_group.prepare(m_process);
    m_process->setProcessEnvironment(env);
    m_process->setWorkingDirectory(outputFolder);
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_process, &QProcess::readyReadStandardOutput, this, &Engine::onOutput);
    connect(m_process, &QProcess::finished, this, &Engine::onFinished);
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            EngineResult r;
            r.error = QStringLiteral("The music recognizer couldn't start: %1").arg(m_process->errorString());
            emit finished(r);
        }
    });
    m_clock.start();
    m_process->start(exe, args);
    m_group.adopt(m_process);
    return true;
}

void Engine::cancel() {
    if (!running()) return;
    m_cancelled = true;
    m_group.end();
    m_process->kill();
}

bool Engine::running() const { return m_process && m_process->state() != QProcess::NotRunning; }

void Engine::onOutput() {
    m_buffer += QString::fromLocal8Bit(m_process->readAllStandardOutput());
    static const QRegularExpression line(QStringLiteral("^(\\w+)\\s+\\[([^\\]]*)\\]\\s+\\S+\\s+\\d+\\s+\\|\\s?(.*)$"));
    static const QRegularExpression sheetNo(QStringLiteral("#(\\d+)$"));
    const QStringList stepNames = steps();
    int nl;
    while ((nl = int(m_buffer.indexOf(QLatin1Char('\n')))) >= 0) {
        const QString l = m_buffer.left(nl).trimmed();
        m_buffer.remove(0, nl + 1);
        const QRegularExpressionMatch m = line.match(l);
        if (!m.hasMatch()) continue;
        const QString level = m.captured(1), context = m.captured(2), message = m.captured(3).trimmed();
        if (level == QLatin1String("ERROR")) m_lastError = message;
        if ((level == QLatin1String("WARN") || level == QLatin1String("ERROR")) && m_pageProblem.isEmpty()) m_pageProblem = problemIn(message);
        const int step = int(stepNames.indexOf(message));
        if (step < 0) continue;
        const QRegularExpressionMatch sm = sheetNo.match(context);
        const int sheet = sm.hasMatch() ? sm.captured(1).toInt() : (m_sheets.isEmpty() ? 1 : m_sheets.first());
        const int at = m_sheets.isEmpty() ? sheet : int(m_sheets.indexOf(sheet)) + 1;
        m_page = std::clamp(at, 1, m_pages);
        emit progress(m_page, m_pages, step, message);
    }
}

void Engine::onFinished(int exitCode, QProcess::ExitStatus status) {
    onOutput();
    if (m_cancelled || status == QProcess::CrashExit) m_group.end();
    else m_group.close();
    EngineResult r;
    r.cancelled = m_cancelled;
    const QDir out(m_output);
    QStringList xml = out.entryList({QStringLiteral("*.xml"), QStringLiteral("*.mxl")}, QDir::Files);
    QCollator collator;
    collator.setNumericMode(true);
    std::sort(xml.begin(), xml.end(), [&](const QString& a, const QString& b) {
        const bool ma = a.contains(QLatin1String(".mvt")), mb = b.contains(QLatin1String(".mvt"));
        if (ma != mb) return !ma;
        return collator.compare(a, b) < 0;
    });
    for (const QString& f : xml) r.musicXml << out.filePath(f);
    const QStringList books = out.entryList({QStringLiteral("*.omr")}, QDir::Files);
    if (!books.isEmpty()) r.book = out.filePath(books.first());
    const QStringList logs = out.entryList({QStringLiteral("*.log")}, QDir::Files, QDir::Time);
    if (!logs.isEmpty()) r.log = out.filePath(logs.first());
    if (m_cancelled) r.error = QStringLiteral("Cancelled");
    else if (r.musicXml.isEmpty()) {
        r.error = status == QProcess::CrashExit ? QStringLiteral("The music recognizer stopped unexpectedly")
                : QStringLiteral("No music could be read from these pages");
        if (!m_pageProblem.isEmpty()) r.error += QStringLiteral(": ") + m_pageProblem;
        else if (!m_lastError.isEmpty()) r.error += QStringLiteral(" (%1)").arg(m_lastError.left(200));
        else if (exitCode != 0) r.error += QStringLiteral(" (exit code %1)").arg(exitCode);
    }
    r.ok = !m_cancelled && !r.musicXml.isEmpty();
    emit finished(r);
}

}
