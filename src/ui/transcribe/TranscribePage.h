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

class TranscribePage : public Page {
    Q_OBJECT
public:
    TranscribePage();
    ~TranscribePage() override;
    void activated() override;

    enum class View { Start, Progress, Review };
    View view() const;

    bool startPdf(const QString& path, QString* error = nullptr);
    Transcribe::Job* job() const { return m_job; }
    bool openRecord(const QString& id, QString* error = nullptr);
    void closeReview();
    QString recordId() const { return m_recordId; }
    const Transcribe::Score& score() const { return m_score; }
    const Transcribe::Settings& settings() const { return m_settings; }

    int selectedNote() const { return m_selected; }
    void selectNote(int noteId);
    bool edit(const QString& what, const std::function<bool(Transcribe::Score*)>& change);
    bool canUndo() const;
    bool canRedo() const;
    void undo();
    void redo();
    void selectNextToCheck();
    bool reread(QString* error = nullptr);
    bool checkNotes(QString* error = nullptr);
    bool checking() const { return m_checkRun != 0; }
    QVector<Transcribe::Finding> findings() const;
    void showFinding(int id);
    bool applyFindings(const QList<int>& ids);
    TranscribeUi::CheckPanel* checkPanel() const { return m_check; }
    bool exportMidiTo(const QString& path, QString* error = nullptr);
    bool exportDataTo(const QString& path, QString* error = nullptr);
    bool importDataFrom(const QString& path, QString* error = nullptr);
    Transcribe::SheetConversion convertNow(bool replaceExisting);
    bool locatePdf(const QString& path, QString* error = nullptr);
    void saveNow();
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

    void onJobChanged();
    void onJobFinished(bool ok);

    void loadScore(const Transcribe::Record& record, const Transcribe::Score& score);
    void scoreChanged(bool save = true);
    void refreshReview();
    void refreshInspector();
    void refreshIssues();
    void refreshTempos();
    void refreshMarks();
    void refreshConverted();
    void refreshFindings();
    void forgetCheck();
    void openPdfFor(const Transcribe::Record& record);
    void setScoreFromHistory(const Transcribe::Score& s);
    double writtenAt(double seconds) const;

    Transcribe::Settings m_settings;
    QPointer<Transcribe::Job> m_job;
    QString m_recordId;
    Transcribe::Record m_record;
    Transcribe::Score m_score;
    int m_selected = 0;
    int m_checkRun = 0, m_checkRuns = 0;
    QVector<Transcribe::Finding> m_findings;
    QSet<int> m_skipped;
    int m_spotPage = -1;
    QRectF m_spot;
    TranscribeUi::CheckPanel* m_check = nullptr;
    QUndoStack* m_undo = nullptr;
    QTimer m_save;
    bool m_dirty = false;
    Transcribe::Preview m_preview;
    Transcribe::Performance m_performance;
    QTimer m_clock;

    QVector<QWidget*> m_views;
    View m_view = View::Start;
    QWidget* m_dropZone = nullptr;
    Card* m_engineCard = nullptr;
    QLabel* m_engineText = nullptr;
    QLabel* m_engineLine = nullptr;
    ::Panel* m_historyPanel = nullptr;
    Button* m_historyClear = nullptr;
    QVBoxLayout* m_historyList = nullptr;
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
    QLabel* m_title = nullptr;
    QLabel* m_meta = nullptr;
    Tag* m_tagNotes = nullptr;
    Tag* m_tagSure = nullptr;
    Tag* m_tagCheck = nullptr;
    Tag* m_tagDoubt = nullptr;
    QAbstractButton* m_deleteDoubtful = nullptr;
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
    QVBoxLayout* m_issues = nullptr;
    QVBoxLayout* m_tempos = nullptr;
    bool m_building = false;
};
