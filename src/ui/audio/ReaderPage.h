#pragma once
#include "core/audio/AudioStore.h"
#include "core/audio/NoteCheck.h"
#include "core/audio/Transcription.h"
#include "core/transcribe/Job.h"       // SheetConversion
#include "core/transcribe/Preview.h"
#include "ui/pages/Page.h"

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
namespace Audio { class Playback; class Reading; }
namespace TranscribeUi { class CheckPanel; class DropZone; class ProgressLine; class StageRow; }

// What Transcribe › Audio Reader and Transcribe › Synthesia Video Reader share: everything from the
// moment something is being read.
//
//   Start     each reader's own, with the settings (how notes are found, Beat, Output) and what
//             was read before.
//   Progress  the steps as they happen, with Cancel; after a failure, what went wrong.
//   Review    a workspace: the waveform and the notes found on one timeline, with what was heard (or
//             seen) behind them; play the recording, the notes or both, from anywhere or a section
//             over and over; select and correct notes (pitch, timing, length, chords, merging,
//             splitting, the grid), with undo; unsure notes marked and explained; what made it hard
//             said plainly; the sheet as it would be made; export MIDI or make the shhh sheet.
//   Setup     a reader's own step before reading, if it has one.
class ReaderPage : public Page {
    Q_OBJECT
public:
    ~ReaderPage() override;
    void activated() override;

    enum class View { Start, Progress, Review, Setup };
    View view() const { return m_view; }

    // Takes in a recording (as dropping it here does). False (and `error`) when it can't.
    virtual bool startFile(const QString& path, QString* error = nullptr) = 0;
    virtual void chooseFile() = 0;                  // the file picker, then startFile
    Audio::Reading* reading() const { return m_job; }
    Audio::Store& store() const { return m_kind.store; }
    bool openRecord(const QString& id, QString* error = nullptr);
    void closeReview();
    QString recordId() const { return m_recordId; }
    const Audio::Record& record() const { return m_record; }
    const Audio::Transcription& transcription() const { return m_t; }
    Audio::Settings& settings() { return m_settings; }
    AudioRoll* roll() const { return m_roll; }
    Audio::Playback* playback() const { return m_playback; }

    // Review: a correction (undoable, checked again and saved).
    bool edit(const QString& what, const std::function<bool(Audio::Transcription*)>& change);
    bool canUndo() const;
    bool canRedo() const;
    void undo();
    void redo();
    void select(const QList<int>& ids);
    void selectNextToCheck();
    bool reanalyze(QString* error = nullptr);       // notes found again with the settings as they are now
    // Advanced Auto-Check: the recording measured again and compared with the notes, in the background;
    // what it finds are suggestions (findings), each applied, shown or skipped by you.
    bool checkNotes(QString* error = nullptr);
    bool checking() const { return m_checkCancel != nullptr; }
    void cancelCheck();
    QVector<Audio::Finding> findings() const;       // those that still apply and weren't skipped
    void showFinding(int id);
    bool applyFindings(const QList<int>& ids);      // one step to undo
    TranscribeUi::CheckPanel* checkPanel() const { return m_check; }
    bool exportMidiTo(const QString& path, QString* error = nullptr);
    // The shhh sheet. `leaveOutDoubtful`: doubtful notes you haven't checked aren't in it.
    Transcribe::SheetConversion makeSheet(bool replaceExisting, bool leaveOutDoubtful);
    bool locateSource(const QString& path, QString* error = nullptr);
    void saveNow();
    QString sheetText() const;                      // the sheet as it would be made now

    // Listening: the recording, the notes found, or both together.
    enum class Hear { Recording, Both, Notes };
    void setHear(Hear h);
    Hear hear() const { return m_hear; }
    void play();
    void pause();
    bool playing() const;
    void seek(double seconds);
    void playAround(int noteId);                    // the recording around a note, once
    double position() const;

protected:
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dragLeaveEvent(QDragLeaveEvent* e) override;
    void dropEvent(QDropEvent* e) override;

    // What tells one reader from the other, apart from how they read.
    struct Kind {
        QString id, title, subtitle;                // the page's
        QString prefix;                             // of its widgets' names: "audio" → "audioPlay"
        QString group;                              // its settings: "audioReader"
        QString icon;
        QString thing;                              // what it reads: "recording", "video"
        bool videos;                                // only files with a picture
        Audio::Store& store;
    };
    explicit ReaderPage(const Kind& kind);
    void build();                                   // the end of a reader's constructor
    // ---- Each reader's own
    virtual QWidget* buildStart() = 0;              // with buildHistory(), and slots for the settings
    virtual QWidget* buildSetup() { return nullptr; }
    virtual QWidget* buildAside() { return nullptr; }   // above the workspace, in review
    virtual void addFinding(QVBoxLayout* v) = 0;    // the settings of how notes are found
    virtual void refreshReady() {}                  // can it read?
    virtual bool retry(QString* error);             // after a failure
    virtual View comeBackTo() const { return m_recordId.isEmpty() ? View::Start : View::Review; }   // after a reading that was cancelled, or failed
    virtual bool finishedEmpty() { return false; }  // a reading that came to nothing, and was dealt with
    virtual bool canFindAgain() const;
    virtual Audio::Transcription findAgain() const = 0;   // the notes found anew with the settings as they are
    virtual void loaded() {}                        // a reading is open now
    virtual void closing() {}
    virtual void moved(double seconds) { Q_UNUSED(seconds); }   // the playhead
    virtual bool takes(const QMimeData* m) const;   // dropped here
    virtual void drop(const QMimeData* m);
    QString fileIn(const QMimeData* m) const;
    // ---- What they build on
    void follow(Audio::Reading* job);               // a reading that has started: shows it until it ends
    QWidget* unsureRow();                           // a setting every reader has: which notes are marked
    QString busy() const;                           // why another can't start now (empty: it can)
    QWidget* buildHistory();
    QWidget* buildSettings();
    QString named(const char* widget) const { return m_kind.prefix + QLatin1String(widget); }
    QString settingKey(const char* name) const { return m_kind.group + QLatin1Char('/') + QLatin1String(name); }
    QString say(QString text) const;                // "recording" in it, in this reader's word
    virtual QString foundText(const Audio::Note& n) const;   // how surely a note was heard or seen

    QWidget* buildProgress();
    QWidget* buildReview();
    QWidget* buildWorkspace();
    QWidget* buildInspector();
    void showView(View v);
    void rebuildHistory();
    void onJobChanged();
    void onJobFinished(bool ok);
    void load(const Audio::Record& r, const Audio::Transcription& t, const Audio::Activations& a, const Audio::Waveform& w);
    void changed(bool save = true);                 // after an edit, undo or redo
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
    QString where(double seconds) const;            // "Bar 12, beat 3 · 0:41.2"
    void refreshFindings();
    void forgetCheck();

    const Kind m_kind;
    Audio::Settings m_settings;
    QPointer<Audio::Reading> m_job;
    QString m_recordId;
    Audio::Record m_record;
    Audio::Transcription m_t;
    Audio::Activations m_act;
    Audio::Waveform m_wave;
    QUndoStack* m_undo = nullptr;
    QTimer m_save;
    bool m_dirty = false;
    Transcribe::Preview m_preview;                  // the notes, through Windows' MIDI synthesizer
    Audio::Playback* m_playback = nullptr;          // the recording
    Hear m_hear = Hear::Recording;
    double m_until = -1;                            // the notes stop here (a section, once)
    bool m_sourceMissing = false;
    std::shared_ptr<std::atomic_bool> m_checkCancel;   // of the check running now
    QVector<Audio::Finding> m_findings;
    QSet<int> m_skipped;                            // findings you skipped
    QTimer m_clock;                                 // the time while reading
    QTimer m_previewTimer;                          // the sheet preview, a moment after edits

    QVector<QWidget*> m_views;
    View m_view = View::Start;
    bool m_building = false;
    // Start.
    TranscribeUi::DropZone* m_dropZone = nullptr;
    QWidget* m_head = nullptr;                      // above the settings: who listens (beside the review too)
    QVBoxLayout* m_headSlot = nullptr;
    QVBoxLayout* m_setupSlot = nullptr;             // (beside Setup, if there is one)
    QVBoxLayout* m_headAt = nullptr;                // where it is now
    QWidget* m_settingsBox = nullptr;               // one set of settings: on the start, or beside the review
    QVBoxLayout* m_startSlot = nullptr;
    QVBoxLayout* m_reviewSlot = nullptr;
    ::Panel* m_historyPanel = nullptr;
    QVBoxLayout* m_historyList = nullptr;
    // Progress.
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
    Tag* m_tagBeat = nullptr;
    Button* m_reanalyze = nullptr;
    Button* m_convert = nullptr;
    Card* m_converted = nullptr;
    QLabel* m_convertedText = nullptr;
    Card* m_limitsCard = nullptr;
    QLabel* m_limitsText = nullptr;
    // The workspace.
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
    // The inspector.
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
    // The sheet as it would be made.
    SheetEditor* m_sheetView = nullptr;
    QLabel* m_sheetInfo = nullptr;
};
