#pragma once
#include "Engine.h"
#include "PagePrep.h"
#include "Score.h"
#include "Store.h"

#include <QObject>
#include <QPointer>
#include <QThread>
#include <atomic>
#include <functional>

namespace Transcribe {

struct OmrBook;

enum class Stage { Import, Prepare, Staves, Recognize, Timing, Build, Midi, Validate, Convert };
constexpr int kStages = 9;
enum class StageState { Pending, Running, Done, Failed, Skipped };
QString stageTitle(Stage s);

class Job : public QObject {
    Q_OBJECT
public:
    explicit Job(QObject* parent = nullptr);
    ~Job() override;

    bool start(const QString& pdfPath, const Settings& settings, QString* error);
    bool retry(QString* error);
    void cancel();
    bool running() const { return m_running; }
    bool succeeded() const { return m_ok; }

    StageState state(Stage s) const { return m_states[int(s)]; }
    QString detail(Stage s) const { return m_details[int(s)]; }
    Stage current() const { return m_current; }
    double progress() const;
    QString error() const { return m_error; }
    qint64 elapsedMs() const;

    const Record& record() const { return m_record; }
    const Score& score() const { return m_score; }
    QByteArray midi() const { return m_midi; }
    const QVector<PageAnalysis>& analyses() const { return m_analyses; }

signals:
    void changed();
    void finished(bool ok);

private:
    void set(Stage s, StageState st, const QString& detail = {});
    void fail(Stage s, const QString& why);
    void runPages();
    void recognize();
    void interpret();
    void cleanUp(bool keepEngineOutput);
    bool startMeterRetry(const OmrBook& book);
    void runEngine(const QString& input, const QString& output, const EngineOptions& o, const QString& what,
                   std::function<void(const EngineResult&)> done);

    Settings m_settings;
    Record m_record;
    Score m_score;
    QByteArray m_midi;
    QString m_work;
    QString m_preparedPdf;
    int m_dpi = 300;
    QString m_textProblem;
    QVector<int> m_read;
    QVector<PageAnalysis> m_analyses;
    EngineResult m_engine;
    double m_pageFraction = 0, m_engineFraction = 0;
    StageState m_states[kStages];
    QString m_details[kStages];
    Stage m_current = Stage::Import;
    QString m_error;
    bool m_running = false, m_ok = false;
    std::atomic_bool m_cancel{false};
    QThread* m_thread = nullptr;
    Engine* m_engineRun = nullptr;
    bool m_meterRetried = false;
    bool m_onRetry = false;
    bool m_retryPdf = false;
    Score m_firstScore;
    EngineResult m_firstEngine;
    QList<int> m_firstSheetPages;
    int m_firstPlaced = 0;
    int m_beatTypeHint = 4;
    QString m_meterOutcome;
    QElapsedTimer m_clock;
    qint64 m_elapsed = 0;
};

struct SheetConversion {
    bool ok = false;
    bool replaced = false;
    QString sheetId, name, error;
    int notes = 0, folded = 0, dropped = 0;
};
SheetConversion convertToSheet(const Score& score, const QString& recordId, const Settings& settings, bool replaceExisting = false);
SheetConversion sheetFromMidi(const QByteArray& midi, const QString& sourceName, const QString& name, bool foldOutOfRange,
                              int transpose, const QString& replaceSheetId = {}, const Midi::Brackets& brackets = {}, int keys = 61, int togetherMs = 10);
bool buildScore(const QStringList& musicXml, const QString& bookPath, const Record& record, const Settings& settings,
                Score* out, int* placed, QString* error);
bool canReinterpret(const QString& recordId);
bool reinterpret(const QString& recordId, const Settings& settings, Score* out, QString* error);
bool readAgain(const Record& record, const QString& folder, const Settings& settings, Score* out, QString* error);
QByteArray midiFor(const Score& score, const Settings& settings);
QString nameFor(const Score& score, const Record& record, const Settings& settings);

bool meterMisread(const Score& s, const OmrBook& book, QString* read);
bool inferMeter(const Score& s, int beatTypeHint, int* beats, int* beatType);
void applyMeter(Score* s, int beats, int beatType);
int dropPhantomMeasures(Score* s);
int fittingMeasures(const Score& s);

}
