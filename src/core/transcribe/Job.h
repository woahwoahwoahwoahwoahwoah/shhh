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

// One transcription, from a PDF to a checked score and its MIDI — the stages in order:
//
//   1 Importing the PDF          open it, count and measure its pages
//   2 Preparing the pages        draw each page, analyse it, clean up scans
//   3 Finding the staves         staves and systems per page; pages with none are left out
//   4 Recognizing the notation   the recognition engine reads the music (MusicXML + book)
//   5 Reconstructing the timing  voices, chords, ties, tuplets, repeats, tempo → exact times
//   6 Building the score         hands, where each note is printed, how sure it is
//   7 Generating MIDI            the performance as a standard MIDI file
//   8 Validating                 measures against their time signatures, the MIDI read back
//   9 Converting to a shhh sheet (afterwards, on request: convertToSheet)
//
// Page work runs on a thread of its own and the engine as a program of its own, so shhh stays
// responsive; Cancel stops either at once. Work finished before a failure is kept: try again and
// the stages already done aren't repeated.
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
    bool retry(QString* error);      // after a failure: from the first stage not done
    void cancel();
    bool running() const { return m_running; }
    bool succeeded() const { return m_ok; }

    StageState state(Stage s) const { return m_states[int(s)]; }
    QString detail(Stage s) const { return m_details[int(s)]; }
    Stage current() const { return m_current; }
    double progress() const;         // 0–1 over stages 1–8
    QString error() const { return m_error; }
    qint64 elapsedMs() const;

    const Record& record() const { return m_record; }
    const Score& score() const { return m_score; }
    QByteArray midi() const { return m_midi; }
    const QVector<PageAnalysis>& analyses() const { return m_analyses; }   // per page read, in order

signals:
    void changed();
    void finished(bool ok);

private:
    void set(Stage s, StageState st, const QString& detail = {});
    void fail(Stage s, const QString& why);
    void runPages();                 // stages 1–3 (on the worker thread)
    void recognize();                // stage 4
    void interpret();                // stages 5–8
    void cleanUp(bool keepEngineOutput);
    // The time signature misread: the pages again, without it (see interpret()).
    bool startMeterRetry(const OmrBook& book);
    void runEngine(const QString& input, const QString& output, const EngineOptions& o, const QString& what,
                   std::function<void(const EngineResult&)> done);

    Settings m_settings;
    Record m_record;
    Score m_score;
    QByteArray m_midi;
    QString m_work;                  // this transcription's folder
    QString m_preparedPdf;           // when pages were cleaned up
    int m_dpi = 300;                 // the resolution pages are read at (Auto picks it per document)
    QString m_textProblem;           // why printed tempo marks couldn't be read (empty: they could)
    QVector<int> m_read;             // PDF pages read (0-based), in order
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
    // A second reading without the time signature, when the first misread it.
    bool m_meterRetried = false;     // tried (once a transcription)
    bool m_onRetry = false;          // m_engine is the second reading, not yet compared
    bool m_retryPdf = false;         // the second reading's sheets are the pages read, in order
    Score m_firstScore;
    EngineResult m_firstEngine;
    QList<int> m_firstSheetPages;
    int m_firstPlaced = 0;
    int m_beatTypeHint = 4;
    QString m_meterOutcome;          // what came of it, for the timing stage
    QElapsedTimer m_clock;
    qint64 m_elapsed = 0;
};

struct SheetConversion {
    bool ok = false;
    bool replaced = false;           // the sheet made before was updated (not a new one)
    QString sheetId, name, error;
    int notes = 0, folded = 0, dropped = 0;
};
// Stage 9: the score's MIDI through shhh's own MIDI import — the same conversion, timing and
// key mapping as importing a .mid file — into a sheet of the library. Updates the record.
// `replaceExisting`: the sheet made from it before (if it's still there) gets the new notes,
// a version of it saved first; otherwise a new sheet.
SheetConversion convertToSheet(const Score& score, const QString& recordId, const Settings& settings, bool replaceExisting = false);
// The last step of every transcription (a PDF's or a recording's): a MIDI file through shhh's
// own MIDI import into the library. `replaceSheetId`: that sheet (if it's still there) gets the
// new notes, a version of it saved first; otherwise a new sheet named after `name`.
// `sourceName` is the file the timing says it came from.
SheetConversion sheetFromMidi(const QByteArray& midi, const QString& sourceName, const QString& name, bool foldOutOfRange,
                              int transpose, const QString& replaceSheetId = {}, const Midi::Brackets& brackets = {});
// The score from what the engine read: the music, where it's printed (the book; boxes turned
// back onto straightened pages), checked. `placed`: notes placed on the page.
bool buildScore(const QStringList& musicXml, const QString& bookPath, const Record& record, const Settings& settings,
                Score* out, int* placed, QString* error);
// Reading a finished transcription again with other interpretation settings (hands, chords,
// tempo…), from what the engine read (kept with it) — without recognizing the pages again.
bool canReinterpret(const QString& recordId);
bool reinterpret(const QString& recordId, const Settings& settings, Score* out, QString* error);
// The same from a record and its folder, without the history: on any thread.
bool readAgain(const Record& record, const QString& folder, const Settings& settings, Score* out, QString* error);
// The MIDI for a score as it is now (after corrections): kept with the transcription.
QByteArray midiFor(const Score& score, const Settings& settings);
// A name for its sheet: the title read on the page, else the PDF's name.
QString nameFor(const Score& score, const Record& record, const Settings& settings);

// Reading the meter right when the recognizer didn't.
// The time signature read doesn't fit what most measures hold (the recognizer then fits each
// measure to it, leaving out what doesn't fit): true, with what was read ("7/8").
bool meterMisread(const Score& s, const OmrBook& book, QString* read);
// The meter most measures hold: their most common length as beats of `beatTypeHint` when it
// divides evenly (else of 8, 4 or 2). False when no length is common enough to say.
bool inferMeter(const Score& s, int beatTypeHint, int* beats, int* beatType);
void applyMeter(Score* s, int beats, int beatType);
// Measures made of nothing — a sliver beside a time signature printed mid-line, far narrower than
// the page's measures — taken out (their time isn't the music's). Returns how many.
int dropPhantomMeasures(Score* s);
// Measures (with notes, not a pickup) exactly as long as their meter says.
int fittingMeasures(const Score& s);

} // namespace Transcribe
