#pragma once
#include "core/transcribe/Job.h"
#include "core/transcribe/Preview.h"
#include "core/transcribe/Score.h"
#include "core/transcribe/ScoreCheck.h"
#include "core/transcribe/Store.h"
#include "ui/pages/Page.h"

#include <QPointer>
#include <QSet>
#include <QTimer>
#include <functional>

class QAbstractButton;
class QLabel;
class QStackedWidget;
class QUndoStack;
class QVBoxLayout;
class Button;
class Card;
class Dropdown;
class IconButton;
class NumberField;
class Panel;
class SegmentedControl;
class Tag;
class Toggle;
class PdfPageView;
class ScoreRoll;
namespace TranscribeUi { class CheckPanel; }

// Transcribe › PDF Transcriber: printed piano music (a PDF) read into MIDI and a
// shhh sheet, on this computer.
//
//   Start     drop a PDF or choose one; the settings for reading it (Recognition, Musical
//             interpretation, Output); the transcriptions made before (open, MIDI, sheet, delete).
//   Progress  the nine stages as they happen, with Cancel; after a failure, what went wrong and
//             Try again (from the stage that failed: finished work is kept).
//   Review    the original page beside what was read: notes boxed on the page and laid out on
//             a timeline, colored by how sure the reading is. Select a note in either and
//             correct it (pitch, octave, sign, length, timing, staff and hand; add or remove
//             notes; tempo), with undo. Listen, export MIDI or the transcription data, and
//             convert it into a shhh sheet for the Autoplayer, the Sheet Editor and the Visual Viewer.
class TranscribePage : public Page {
    Q_OBJECT
public:
    TranscribePage();
    ~TranscribePage() override;
    void activated() override;

    enum class View { Start, Progress, Review };
    View view() const;

    // Starts reading a PDF (as dropping it here does). False (and `error`) when it can't start.
    bool startPdf(const QString& path, QString* error = nullptr);
    Transcribe::Job* job() const { return m_job; }
    // Reviewing a transcription from the history.
    bool openRecord(const QString& id, QString* error = nullptr);
    void closeReview();
    QString recordId() const { return m_recordId; }
    const Transcribe::Score& score() const { return m_score; }
    const Transcribe::Settings& settings() const { return m_settings; }

    // Review.
    int selectedNote() const { return m_selected; }
    void selectNote(int noteId);
    // A correction: `change` edits the score; undoable, checked again and saved.
    bool edit(const QString& what, const std::function<bool(Transcribe::Score*)>& change);
    bool canUndo() const;
    bool canRedo() const;
    void undo();
    void redo();
    void selectNextToCheck();                // the next note the reading is unsure of
    bool reread(QString* error = nullptr);   // with the interpretation settings as they are now
    // Advanced Auto-Check: the notes compared with where things are printed on the page and with the
    // rest of the piece, in the background; what it finds are suggestions, each applied, shown or
    // skipped by you.
    bool checkNotes(QString* error = nullptr);
    bool checking() const { return m_checkRun != 0; }
    QVector<Transcribe::Finding> findings() const;   // those that still apply and weren't skipped
    void showFinding(int id);
    bool applyFindings(const QList<int>& ids);       // one step to undo
    TranscribeUi::CheckPanel* checkPanel() const { return m_check; }
    bool exportMidiTo(const QString& path, QString* error = nullptr);
    bool exportDataTo(const QString& path, QString* error = nullptr);
    bool importDataFrom(const QString& path, QString* error = nullptr);
    Transcribe::SheetConversion convertNow(bool replaceExisting);
    bool locatePdf(const QString& path, QString* error = nullptr);   // the PDF moved: here it is
    void saveNow();                          // corrections are saved shortly after each; this at once
    bool listening() const { return m_preview.playing(); }
    void listen(bool on);
    PdfPageView* pdfView() const { return m_pdf; }
    ScoreRoll* roll() const { return m_roll; }

protected:
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dragLeaveEvent(QDragLeaveEvent* e) override;
    void dropEvent(QDropEvent* e) override;

private:
    QWidget* buildStart();
    QWidget* buildProgress();
    QWidget* buildReview();
    QWidget* buildSettings();
    void rebuildHistory();
    void refreshEngine();
    void choosePdf();
    void showView(View v);

    // Progress.
    void onJobChanged();
    void onJobFinished(bool ok);

    // Review.
    void loadScore(const Transcribe::Record& record, const Transcribe::Score& score);
    void scoreChanged(bool save = true);     // after an edit, undo or redo
    void refreshReview();
    void refreshInspector();
    void refreshIssues();
    void refreshTempos();
    void refreshMarks();
    void refreshConverted();
    void refreshFindings();
    void forgetCheck();
    void openPdfFor(const Transcribe::Record& record);
    void setScoreFromHistory(const Transcribe::Score& s);   // for undo/redo
    double writtenAt(double seconds) const;

    Transcribe::Settings m_settings;
    QPointer<Transcribe::Job> m_job;
    QString m_recordId;
    Transcribe::Record m_record;
    Transcribe::Score m_score;
    int m_selected = 0;
    int m_checkRun = 0, m_checkRuns = 0;     // the check running now (0: none); counted so an old one's answer is dropped
    QVector<Transcribe::Finding> m_findings;
    QSet<int> m_skipped;                     // findings you skipped
    int m_spotPage = -1;                     // where a suggestion is shown on the page
    QRectF m_spot;
    TranscribeUi::CheckPanel* m_check = nullptr;
    QUndoStack* m_undo = nullptr;
    QTimer m_save;
    bool m_dirty = false;
    Transcribe::Preview m_preview;
    Transcribe::Performance m_performance;
    QTimer m_clock;                          // the elapsed time while reading

    QVector<QWidget*> m_views;               // Start, Progress, Review: only the current one is shown
    View m_view = View::Start;
    // Start.
    QWidget* m_dropZone = nullptr;
    Card* m_engineCard = nullptr;
    QLabel* m_engineText = nullptr;
    QLabel* m_engineLine = nullptr;
    ::Panel* m_historyPanel = nullptr;       // "::": QFrame (a base) has a Panel of its own
    QVBoxLayout* m_historyList = nullptr;
    // Progress.
    QLabel* m_progressTitle = nullptr;
    QLabel* m_progressSub = nullptr;
    QLabel* m_progressElapsed = nullptr;
    QWidget* m_progressBar = nullptr;
    QLabel* m_progressPercent = nullptr;
    QVector<QWidget*> m_stageRows;
    QLabel* m_progressError = nullptr;
    Button* m_cancel = nullptr;
    Button* m_retry = nullptr;
    Button* m_back = nullptr;
    // Review.
    QLabel* m_title = nullptr;
    QLabel* m_meta = nullptr;
    Tag* m_tagNotes = nullptr;
    Tag* m_tagSure = nullptr;
    Tag* m_tagCheck = nullptr;
    Tag* m_tagDoubt = nullptr;
    QAbstractButton* m_deleteDoubtful = nullptr;   // removes every doubtful note not checked by you
    void deleteDoubtful();
    Button* m_listen = nullptr;
    Button* m_reread = nullptr;
    Button* m_convert = nullptr;
    Card* m_converted = nullptr;
    QLabel* m_convertedText = nullptr;
    PdfPageView* m_pdf = nullptr;
    Button* m_locate = nullptr;
    QLabel* m_pdfNote = nullptr;
    ScoreRoll* m_roll = nullptr;
    Toggle* m_addMode = nullptr;
    Dropdown* m_grid = nullptr;
    IconButton* m_undoButton = nullptr;
    IconButton* m_redoButton = nullptr;
    // Inspector.
    QStackedWidget* m_inspector = nullptr;
    QLabel* m_noteTitle = nullptr;
    Tag* m_noteTag = nullptr;
    QLabel* m_noteWhere = nullptr;
    QLabel* m_noteDoubts = nullptr;
    SegmentedControl* m_noteSign = nullptr;
    Dropdown* m_noteLength = nullptr;
    SegmentedControl* m_noteStaff = nullptr;
    SegmentedControl* m_noteHand = nullptr;
    Button* m_noteOk = nullptr;
    QLabel* m_toCheck = nullptr;
    // Issues and tempo.
    QVBoxLayout* m_issues = nullptr;
    QVBoxLayout* m_tempos = nullptr;
    bool m_building = false;
};
