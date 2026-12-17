#pragma once
#include <QElapsedTimer>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>

// The optical music recognition engine: Audiveris (open source, AGPL-3.0), shipped with shhh
// in an "audiveris" folder beside shhh.exe and run as a program of its own. It reads printed
// music from PDFs and images and writes MusicXML (the music) and a book (.omr: where every
// symbol is, and how sure it is).
//
// It runs entirely on this computer: its check for updates is switched off, its settings and
// logs stay in shhh's data folder, and text is read with the OCR data shipped beside it.
// Its launcher starts a second process (Java); both run in one Windows job, so cancelling or
// closing shhh ends them together and nothing is left running.
namespace Transcribe {

struct EngineOptions {
    int pdfDpi = 300;              // the resolution it reads PDF pages at (400: small print)
    QList<int> sheets;             // pages to read (1-based); empty: every page
    int pages = 1;                 // how many pages the input has (for progress, when sheets is empty)
};

struct EngineResult {
    bool ok = false;
    bool cancelled = false;
    QString error;                 // in plain words
    QStringList musicXml;          // in movement order
    QString book;                  // the .omr
    QString log;                   // the engine's own log file
    QString version;
};

class Engine : public QObject {
    Q_OBJECT
public:
    explicit Engine(QObject* parent = nullptr);
    ~Engine() override;

    // Where the engine is: Settings' choice, then beside shhh.exe, then a development checkout's
    // third_party folder, then a regular Audiveris installation. Empty (and `why`) when it isn't found.
    static QString locate(QString* why = nullptr);
    static QString tessdataFor(const QString& executable);   // its OCR data folder ("" when missing)
    static bool available() { return !locate().isEmpty(); }

    bool start(const QString& input, const QString& outputFolder, const EngineOptions& options, QString* error);
    void cancel();
    bool running() const;
    qint64 elapsedMs() const { return m_clock.isValid() ? m_clock.elapsed() : 0; }

    static QStringList steps();    // the engine's steps per page, in order

signals:
    // `page` 1-based among the pages read; `step` 0-based index into steps().
    void progress(int page, int pages, int step, const QString& stepName);
    void finished(const Transcribe::EngineResult& result);

private:
    void onOutput();
    void onFinished(int exitCode, QProcess::ExitStatus status);
    QProcess* m_process = nullptr;
    QString m_output, m_input;
    QString m_buffer, m_lastError, m_pageProblem;
    int m_pages = 1, m_page = 1;
    QList<int> m_sheets;
    bool m_cancelled = false;
    QElapsedTimer m_clock;
    // Windows: the engine's launcher and the Java process it starts run in one job, ended
    // together (on cancel, and if shhh itself goes away).
    void* m_job = nullptr;
    void endJob(bool wait);
};

} // namespace Transcribe
