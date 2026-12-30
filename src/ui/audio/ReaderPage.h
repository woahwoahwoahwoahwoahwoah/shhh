#pragma once
#include "core/audio/AudioStore.h"
#include "core/audio/NoteCheck.h"
#include "core/audio/Transcription.h"
#include "core/transcribe/Job.h"
#include "core/transcribe/Preview.h"
#include "core/youtube/Fetch.h"
#include "ui/pages/Page.h"

#include <QJsonObject>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <atomic>
#include <functional>
#include <memory>

class QAbstractButton;
class QMimeData;
class QLabel;
class QStackedWidget;
class QUndoStack;
class QVBoxLayout;
class AudioRoll;
class Button;
class Card;
class Dropdown;
class IconButton;
class NumberField;
class Panel;
class SegmentedControl;
class SheetEditor;
class Slider;
class Tag;
class Toggle;
class YouTubeRow;
namespace Audio { class Playback; class Reading; }
namespace TranscribeUi { class CheckPanel; class DropZone; class ProgressLine; class StageRow; }

class ReaderPage : public Page {
    Q_OBJECT
public:
    ~ReaderPage() override;
    void activated() override;

    enum class View { Start, Progress, Review, Setup };
    View view() const { return m_view; }

signals:
    void readingChanged();

public:
    virtual bool startFile(const QString& path, QString* error = nullptr) = 0;
    virtual void chooseFile() = 0;
    bool startLink(const QString& text, QString* error = nullptr);
    void askForLink();
    bool getAgain(QString* error = nullptr);
    Audio::Reading* reading() const { return m_job; }
    YouTube::Fetch* fetching() const { return m_fetch; }
    Transcribe::Steps* working() const;
    QString workingOn() const;
    YouTubeRow* linkRow() const { return m_linkRow; }
    Audio::Store& store() const { return m_kind.store; }
    bool openRecord(const QString& id, QString* error = nullptr);
    void closeReview();
    bool tryAgain(QString* error = nullptr);
    void leaveProgress();
    void stopWorking();
    bool againMayHelp() const;
    QString newerTool() const;
    void getNewerTool();
    bool renewing() const { return m_renewing; }
    QString whyFailed() const;
    int doubtful() const;
    void convertFrom(QWidget* host, QWidget* anchor, const std::function<void()>& check, const std::function<void(const QString& sheet)>& made = {}, bool loads = false);
    void exportFrom(QWidget* host);
    bool takesFile(const QMimeData* m) const { return !fileIn(m).isEmpty(); }
    QString droppedFile(const QMimeData* m) const { return fileIn(m); }
    QString droppedLink(const QMimeData* m) const { return linkIn(m); }
    QString recordId() const { return m_recordId; }
    const Audio::Record& record() const { return m_record; }
    const Audio::Transcription& transcription() const { return m_t; }
    Audio::Settings& settings() { return m_settings; }
    AudioRoll* roll() const { return m_roll; }
    Audio::Playback* playback() const { return m_playback; }

    bool edit(const QString& what, const std::function<bool(Audio::Transcription*)>& change);
    bool canUndo() const;
    bool canRedo() const;
    void undo();
    void redo();
    void select(const QList<int>& ids);
    void selectNextToCheck();
    bool reanalyze(QString* error = nullptr);
    bool checkNotes(QString* error = nullptr);
    bool checking() const { return m_checkCancel != nullptr; }
    void cancelCheck();
    QVector<Audio::Finding> findings() const;
    void showFinding(int id);
    bool applyFindings(const QList<int>& ids);
    TranscribeUi::CheckPanel* checkPanel() const { return m_check; }
    bool exportMidiTo(const QString& path, QString* error = nullptr);
    Transcribe::SheetConversion makeSheet(bool replaceExisting, bool leaveOutDoubtful);
    bool locateSource(const QString& path, QString* error = nullptr);
    void saveNow();
    QString sheetText() const;
    bool sheetIsCurrent() const;

    enum class Hear { Recording, Both, Notes };
    void setHear(Hear h);
    Hear hear() const { return m_hear; }
    void play();
    void pause();
    bool playing() const;
    void seek(double seconds);
    void playAround(int noteId);
    double position() const;
    double length() const;

protected:
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dragLeaveEvent(QDragLeaveEvent* e) override;
    void dropEvent(QDropEvent* e) override;

    struct Kind {
        QString id, title, subtitle;
        QString prefix;
        QString group;
        QString icon;
        QString thing;
        bool videos;
        Audio::Store& store;
    };
    explicit ReaderPage(const Kind& kind);
    void build();
    virtual QWidget* buildStart() = 0;
    virtual QWidget* buildSetup() { return nullptr; }
    virtual QWidget* buildAside() { return nullptr; }
    virtual void addFinding(QVBoxLayout* v) = 0;
    virtual void refreshReady() {}
    virtual bool retry(QString* error);
    virtual View comeBackTo() const { return m_recordId.isEmpty() ? View::Start : View::Review; }
    virtual bool finishedEmpty() { return false; }
    virtual bool canFindAgain() const;
    virtual Audio::Transcription findAgain() const = 0;
    virtual void loaded() {}
    virtual void closing() {}
    virtual void moved(double seconds) { Q_UNUSED(seconds); }
    virtual bool takes(const QMimeData* m) const;
    virtual void drop(const QMimeData* m);
    QString fileIn(const QMimeData* m) const;
    QString linkIn(const QMimeData* m) const;
    virtual bool canStart(QString* why) const { Q_UNUSED(why); return true; }
    virtual void beforeFetch() {}
    void forgetFetch();
    bool startFetch(const YouTube::Link& link, const QString& forRecord, QString* error);
    bool sourceIsThere(const Audio::Record& r) const;
    void follow(Audio::Reading* job);
    void showWork(const Transcribe::Steps* work, const QString& about);
    QWidget* unsureRow();
    QString busy() const;
    QWidget* buildHistory();
    QWidget* buildSettings();
    QString named(const char* widget) const { return m_kind.prefix + QLatin1String(widget); }
    QString settingKey(const char* name) const { return m_kind.group + QLatin1Char('/') + QLatin1String(name); }
    QString say(QString text) const;
    virtual QString foundText(const Audio::Note& n) const;

    QWidget* buildProgress();
    QWidget* buildReview();
    QWidget* buildWorkspace();
    QWidget* buildInspector();
    void showView(View v);
    void rebuildHistory();
    void onJobChanged();
    void onJobFinished(bool ok);
    void onFetchFinished(bool ok);
    void showFailure(const QString& headline, const QString& why);
    void renew();
    void load(const Audio::Record& r, const Audio::Transcription& t, const Audio::Activations& a, const Audio::Waveform& w);
    void changed(bool save = true);
    void setFromHistory(const Audio::Transcription& t);
    void refreshHeader();
    void refreshInspector();
    void refreshTools();
    void refreshConverted();
    void refreshTime();
    void schedulePreview();
    void updateSheetPreview();
    void editSelected(const QString& kind, int amount);
    void showContextMenu(const QPoint& global);
    void convert();
    QString where(double seconds) const;
    void refreshFindings();
    void forgetCheck();

    const Kind m_kind;
    Audio::Settings m_settings;
    QPointer<Audio::Reading> m_job;
    QPointer<YouTube::Fetch> m_fetch;
    QString m_fetchFor;
    bool m_renewing = false, m_renewFailed = false;
    QString m_recordId;
    Audio::Record m_record;
    Audio::Transcription m_t;
    Audio::Activations m_act;
    Audio::Waveform m_wave;
    QUndoStack* m_undo = nullptr;
    QTimer m_save;
    bool m_dirty = false;
    Transcribe::Preview m_preview;
    Audio::Playback* m_playback = nullptr;
    Hear m_hear = Hear::Recording;
    double m_until = -1;
    bool m_sourceMissing = false;
    std::shared_ptr<std::atomic_bool> m_checkCancel;
    QVector<Audio::Finding> m_findings;
    QSet<int> m_skipped;
    QTimer m_clock;
    QTimer m_previewTimer;

    QVector<QWidget*> m_views;
    View m_view = View::Start;
    bool m_building = false;
    TranscribeUi::DropZone* m_dropZone = nullptr;
    YouTubeRow* m_linkRow = nullptr;
    QWidget* m_head = nullptr;
    QVBoxLayout* m_headSlot = nullptr;
    QVBoxLayout* m_setupSlot = nullptr;
    QVBoxLayout* m_headAt = nullptr;
    QWidget* m_settingsBox = nullptr;
    QVBoxLayout* m_startSlot = nullptr;
    QVBoxLayout* m_reviewSlot = nullptr;
    ::Panel* m_historyPanel = nullptr;
    Button* m_historyClear = nullptr;
    QVBoxLayout* m_historyList = nullptr;
    QLabel* m_progressTitle = nullptr;
    QLabel* m_progressSub = nullptr;
    QLabel* m_progressElapsed = nullptr;
    QLabel* m_progressPercent = nullptr;
    QLabel* m_progressError = nullptr;
    TranscribeUi::ProgressLine* m_progressBar = nullptr;
    QVBoxLayout* m_stageBox = nullptr;
    QStringList m_stageTitles;
    QVector<TranscribeUi::StageRow*> m_stageRows;
    Button* m_cancel = nullptr;
    Button* m_retry = nullptr;
    Button* m_renew = nullptr;
    Button* m_report = nullptr;
    Button* m_back = nullptr;
    QLabel* m_title = nullptr;
    QLabel* m_meta = nullptr;
    Tag* m_tagNotes = nullptr;
    Tag* m_tagSure = nullptr;
    Tag* m_tagCheck = nullptr;
    Tag* m_tagDoubt = nullptr;
    QAbstractButton* m_deleteDoubtful = nullptr;
    void deleteDoubtful();
    Tag* m_tagBeat = nullptr;
    Button* m_reanalyze = nullptr;
    Button* m_convert = nullptr;
    Card* m_converted = nullptr;
    QLabel* m_convertedText = nullptr;
    Card* m_limitsCard = nullptr;
    QLabel* m_limitsText = nullptr;
    IconButton* m_playButton = nullptr;
    IconButton* m_toStart = nullptr;
    QLabel* m_time = nullptr;
    SegmentedControl* m_hearControl = nullptr;
    Slider* m_volume = nullptr;
    Toggle* m_loop = nullptr;
    Button* m_playSection = nullptr;
    Button* m_locate = nullptr;
    QLabel* m_sourceNote = nullptr;
    AudioRoll* m_roll = nullptr;
    SegmentedControl* m_tool = nullptr;
    Dropdown* m_grid = nullptr;
    Toggle* m_heard = nullptr;
    QLabel* m_heardLabel = nullptr;
    IconButton* m_chordButton = nullptr;
    IconButton* m_mergeButton = nullptr;
    IconButton* m_splitButton = nullptr;
    IconButton* m_snapButton = nullptr;
    IconButton* m_deleteButton = nullptr;
    IconButton* m_undoButton = nullptr;
    IconButton* m_redoButton = nullptr;
    QStackedWidget* m_inspector = nullptr;
    QLabel* m_toCheck = nullptr;
    QLabel* m_overview = nullptr;
    QLabel* m_noteTitle = nullptr;
    Tag* m_noteTag = nullptr;
    QLabel* m_noteWhere = nullptr;
    QLabel* m_noteHeard = nullptr;
    QLabel* m_noteDoubts = nullptr;
    NumberField* m_noteVelocity = nullptr;
    Button* m_noteOk = nullptr;
    QLabel* m_manyTitle = nullptr;
    QLabel* m_manyWhere = nullptr;
    Button* m_manyOk = nullptr;
    Button* m_manyMerge = nullptr;
    TranscribeUi::CheckPanel* m_check = nullptr;
    SheetEditor* m_sheetView = nullptr;
    QJsonObject m_sheetTiming;
    QLabel* m_sheetInfo = nullptr;
};
