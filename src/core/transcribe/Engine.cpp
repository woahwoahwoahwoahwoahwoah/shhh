#include "Engine.h"
#include "core/Paths.h"

#include <QCollator>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QThread>
#include <QVersionNumber>
#include <algorithm>

#ifdef Q_OS_WIN
#include <windows.h>
#include <tlhelp32.h>
#endif

namespace Transcribe {

Engine::Engine(QObject* parent) : QObject(parent) {}

Engine::~Engine() {
    if (m_process && m_process->state() != QProcess::NotRunning) {
        m_cancelled = true;
        endJob(true);
        m_process->kill();
        m_process->waitForFinished(3000);
    }
    endJob(false);
}

// Ends every process in the job (when `wait`, until they're gone: their files are free then),
// and lets the job go.
void Engine::endJob(bool wait) {
#ifdef Q_OS_WIN
    if (!m_job) return;
    if (wait) {
        TerminateJobObject(m_job, 1);
        QElapsedTimer t;
        t.start();
        JOBOBJECT_BASIC_ACCOUNTING_INFORMATION info{};
        while (t.elapsed() < 5000 && QueryInformationJobObject(m_job, JobObjectBasicAccountingInformation, &info, sizeof info, nullptr)
               && info.ActiveProcesses > 0)
            QThread::msleep(20);
    }
    CloseHandle(m_job);   // kill-on-close: anything still in it ends now
    m_job = nullptr;
#else
    Q_UNUSED(wait);
#endif
}

QStringList Engine::steps() {
    return {"LOAD", "BINARY", "SCALE", "GRID", "HEADERS", "STEM_SEEDS", "BEAMS", "LEDGERS", "HEADS", "STEMS",
            "REDUCTION", "CUE_BEAMS", "TEXTS", "MEASURES", "CHORDS", "CURVES", "SYMBOLS", "LINKS", "RHYTHMS", "PAGE"};
}

QString Engine::locate(QString* why) {
    auto exists = [](const QString& p) { return !p.isEmpty() && QFileInfo(p).isFile() ? QFileInfo(p).absoluteFilePath() : QString(); };
    // 1. Chosen in Settings.
    const QString chosen = exists(Paths::settings().value("transcribe/enginePath").toString());
    if (!chosen.isEmpty()) return chosen;
    // 2. Shipped beside shhh.exe.
    const QString app = QCoreApplication::applicationDirPath();
    if (const QString p = exists(app + QStringLiteral("/audiveris/Audiveris.exe")); !p.isEmpty()) return p;
    // 3. A development checkout: third_party/audiveris-<version>/Audiveris (the newest).
    QDir dir(app);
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
    // 4. Installed on its own.
    for (const QString& base : {qEnvironmentVariable("ProgramFiles"), qEnvironmentVariable("LOCALAPPDATA") + QStringLiteral("/Programs")})
        if (const QString p = exists(base + QStringLiteral("/Audiveris/Audiveris.exe")); !p.isEmpty()) return p;
    if (why) *why = QStringLiteral("The music recognizer (Audiveris) wasn't found. It ships in the \"audiveris\" folder beside shhh.exe — "
                                   "keep that folder with shhh, or choose where Audiveris.exe is in Transcribe's settings.");
    return {};
}

QString Engine::tessdataFor(const QString& executable) {
    const QDir exeDir = QFileInfo(executable).absoluteDir();
    for (const QString& candidate : {exeDir.filePath(QStringLiteral("tessdata")), exeDir.filePath(QStringLiteral("../tessdata"))})
        if (QFileInfo(candidate + QStringLiteral("/eng.traineddata")).isFile()) return QDir(candidate).absolutePath();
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
    QStringList args{QStringLiteral("-batch"), QStringLiteral("-export"), QStringLiteral("-output"), QDir::toNativeSeparators(outputFolder),
                     // Never online: no check for new versions.
                     QStringLiteral("-constant"), QStringLiteral("org.audiveris.omr.sheet.Versions.releaseCheckFrequency=Never"),
                     // Plain MusicXML (.xml), the resolution PDF pages are read at.
                     QStringLiteral("-constant"), QStringLiteral("org.audiveris.omr.sheet.BookManager.useCompression=false"),
                     QStringLiteral("-constant"), QStringLiteral("org.audiveris.omr.image.ImageLoading.pdfResolution=%1").arg(std::clamp(o.pdfDpi, 150, 600))};
    const QString tessdata = tessdataFor(exe);
    if (tessdata.isEmpty()) args << QStringLiteral("-constant") << QStringLiteral("org.audiveris.omr.text.tesseract.TesseractOCR.useOCR=false");
    if (!o.sheets.isEmpty()) {
        args << QStringLiteral("-sheets");
        for (int s : o.sheets) args << QString::number(s);
    }
    args << QStringLiteral("--") << QDir::toNativeSeparators(input);
    // Its settings, logs and caches stay in shhh's data folder; its OCR data is the one shipped with it.
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const QString home = QDir(Paths::dataDir()).filePath(QStringLiteral("transcribe/engine"));
    QDir().mkpath(home);
    env.insert(QStringLiteral("APPDATA"), QDir::toNativeSeparators(home));
    if (!tessdata.isEmpty()) env.insert(QStringLiteral("TESSDATA_PREFIX"), QDir::toNativeSeparators(tessdata));
    if (m_process) m_process->deleteLater();
    endJob(false);
    m_process = new QProcess(this);
#ifdef Q_OS_WIN
    // Started suspended, put in a job that ends with its last handle, then let go: whatever it
    // starts belongs to the job too.
    m_job = CreateJobObjectW(nullptr, nullptr);
    if (m_job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(m_job, JobObjectExtendedLimitInformation, &limits, sizeof limits);
        m_process->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* a) { a->flags |= CREATE_SUSPENDED; });
    }
#endif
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
#ifdef Q_OS_WIN
    if (m_job && m_process->processId() > 0) {
        const DWORD pid = DWORD(m_process->processId());
        if (HANDLE h = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, pid)) {
            if (!AssignProcessToJobObject(m_job, h)) endJob(false);   // runs on, as a plain process
            CloseHandle(h);
        }
        // Its one thread, suspended at the start.
        const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (snap != INVALID_HANDLE_VALUE) {
            THREADENTRY32 te{};
            te.dwSize = sizeof te;
            for (BOOL more = Thread32First(snap, &te); more; more = Thread32Next(snap, &te)) {
                if (te.th32OwnerProcessID != pid) continue;
                if (HANDLE th = OpenThread(THREAD_SUSPEND_RESUME, FALSE, te.th32ThreadID)) { ResumeThread(th); CloseHandle(th); }
            }
            CloseHandle(snap);
        }
    }
#endif
    return true;
}

void Engine::cancel() {
    if (!running()) return;
    m_cancelled = true;
    endJob(true);         // both processes, and their files let go, before it reports back
    m_process->kill();    // (already ended with the job; without one, the launcher at least)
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
        // A page it leaves out, said in plain words.
        if (level == QLatin1String("WARN") && m_pageProblem.isEmpty()) {
            if (message.startsWith(QLatin1String("Too large image")))
                m_pageProblem = QStringLiteral("a page is too large to read at this detail — choose Standard detail");
            else if (message.contains(QLatin1String("interline"), Qt::CaseInsensitive) || message.contains(QLatin1String("No staves"), Qt::CaseInsensitive))
                m_pageProblem = QStringLiteral("no staff lines it could measure: the print may be too small, faint or blurred");
        }
        const int step = int(stepNames.indexOf(message));
        if (step < 0) continue;
        const QRegularExpressionMatch sm = sheetNo.match(context);
        const int sheet = sm.hasMatch() ? sm.captured(1).toInt() : (m_sheets.isEmpty() ? 1 : m_sheets.first());
        // Its place among the pages read.
        const int at = m_sheets.isEmpty() ? sheet : int(m_sheets.indexOf(sheet)) + 1;
        m_page = std::clamp(at, 1, m_pages);
        emit progress(m_page, m_pages, step, message);
    }
}

void Engine::onFinished(int exitCode, QProcess::ExitStatus status) {
    onOutput();
    endJob(m_cancelled || status == QProcess::CrashExit);
    EngineResult r;
    r.cancelled = m_cancelled;
    const QDir out(m_output);
    QStringList xml = out.entryList({QStringLiteral("*.xml"), QStringLiteral("*.mxl")}, QDir::Files);
    QCollator collator;
    collator.setNumericMode(true);
    std::sort(xml.begin(), xml.end(), [&](const QString& a, const QString& b) {
        // "piece.xml" before "piece.mvt2.xml" before "piece.mvt10.xml".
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

} // namespace Transcribe
