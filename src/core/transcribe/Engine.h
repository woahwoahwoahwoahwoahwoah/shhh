#pragma once
#include "core/ProcessGroup.h"

#include <QElapsedTimer>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>

namespace Transcribe {

struct EngineOptions {
    int pdfDpi = 300;
    QList<int> sheets;
    int pages = 1;
};

struct EngineResult {
    bool ok = false;
    bool cancelled = false;
    QString error;
    QStringList musicXml;
    QString book;
    QString log;
    QString version;
};

class Engine : public QObject {
    Q_OBJECT
public:
    explicit Engine(QObject* parent = nullptr);
    ~Engine() override;

    static QString locate(QString* why = nullptr);
    static QString tessdataFor(const QString& executable);
    static bool available() { return !locate().isEmpty(); }

    bool start(const QString& input, const QString& outputFolder, const EngineOptions& options, QString* error);
    void cancel();
    bool running() const;
    qint64 elapsedMs() const { return m_clock.isValid() ? m_clock.elapsed() : 0; }

    static QStringList steps();
    static constexpr int kStepLimitSeconds = 3600;
    static QStringList arguments(const QString& input, const QString& outputFolder, const EngineOptions& options, bool readText);
    static QString problemIn(const QString& logMessage);

signals:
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
    ProcessGroup m_group;
};

}
