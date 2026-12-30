#pragma once
#include "NaturalInput.h"
#include "Notation.h"
#include "PlaybackHistory.h"
#include "Preferences.h"
#include "Timing.h"

#include <QElapsedTimer>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <atomic>
#include <memory>
#include <optional>
#include <tuple>

class Autoplayer : public QObject {
    Q_OBJECT
public:
    enum class State { Stopped, Active, Paused, Finished };
    Q_ENUM(State)
    using Mode = Preferences::PlaybackMode;

    static Autoplayer& instance();

    State state() const { return m_state; }
    bool needsKeyListener() const { return !(m_state == State::Stopped || m_state == State::Finished) || notesHeld() > 0; }
    bool active() const { return m_state == State::Active; }
    bool paused() const { return m_state == State::Paused; }
    bool inSession() const { return m_state == State::Active || m_state == State::Paused; }
    Mode mode() const { return m_mode; }
    bool automatic() const { return m_mode == Mode::Automatic; }
    bool natural() const { return m_mode == Mode::Natural; }
    bool fullKeyboard() const;
    bool instantPress() const { return m_mode == Mode::Manual && Preferences::instance().instantPress(); }
    void setMode(Mode m);
    int countdown() const { return m_countdown; }
    bool armed() const { return m_armed; }
    bool holdPlaying() const { return m_holdPlayKey != 0; }
    int notesHeld() const;
    int speedPercent() const { return m_planSpeed; }
    double writtenBpm() const;
    int bpm() const;
    void setBpm(int bpm);

    QString sheetId() const { return m_sheetId; }
    QString sheetName() const { return m_sheetName; }
    QString text() const { return m_text; }
    QString displayText() const { return m_display; }
    bool hasDraft() const { return m_draft; }
    bool loadSheet(const QString& id, QString* error = nullptr);
    void unload();
    void setDraft(const QString& name, const QString& text);
    void loadDraft(const QString& name, const QString& text, const QJsonObject& timing);
    QJsonObject draftTiming() const { return m_draft ? m_draftTiming : QJsonObject(); }
    bool keepDraftAs(const QString& id);
    void keepTiming(const QJsonObject& timing);
    void hold(const QString& why, bool startsAfter = false);
    QString heldFor() const { return m_heldFor; }
    bool startsAfterHold() const { return m_startsAfter; }
    bool waiting() const { return m_waiting.has_value(); }
    void reloadIfCurrent(const QString& id);
    const Notation::Sheet& sheet() const { return m_sheet; }
    int droppedNotes() const { return m_dropped; }
    int foldedNotes() const { return m_folded; }

    const Timing::Plan& plan() const { return m_plan; }
    qint64 estimateMs(const QString& sheetId) const;
    static QString formatEstimate(qint64 ms);
    quint64 seed() const { return m_seed; }
    void newVariation();
    void holdPlan() { ++m_planHold; }
    void releasePlan();
    QStringList noteIds() const;
    bool hasSourceTiming() const { return m_source.valid; }
    int lastPosition() const;

    bool canStart(QString* error = nullptr) const;
    bool start(QString* error = nullptr);
    bool startNow(QString* error = nullptr);
    void stop();
    bool scheduleStart(int seconds, QString* error = nullptr);
    void cancelSchedule();
    bool scheduled() const { return m_scheduleLeft > 0; }
    bool schedulingAllowed() const;
    int scheduledIn() const { return m_scheduleLeft; }

    QStringList queue() const;
    void enqueue(const QString& sheetId);
    void removeFromQueue(int index);
    void moveInQueue(int from, int to);
    void clearQueue();
    bool playNextInQueue(QString* error = nullptr);
    bool playPreviousInQueue(QString* error = nullptr);
    QStringList queuePlayed() const { return m_queuePlayed; }
    bool queueAdvances() const;
    void setQueueAdvances(bool on);
    void pause();
    bool resume(QString* error = nullptr);
    void restart();
    void advance();
    void stepBack();
    void previousNote();
    bool seek(int index);
    void repeatCurrent();
    int position() const { return m_position; }
    int lastPlayed() const { return m_lastPlayed; }
    int total() const { return int(m_sheet.events.size()); }
    int eventAt(int textPos) const;
    qint64 elapsedMs() const;

    bool loopEnabled() const { return m_loopOn && hasLoop(); }
    bool hasLoop() const { return m_loopFirst >= 0 && m_loopLast >= m_loopFirst && m_loopLast < total(); }
    int loopFirst() const { return m_loopFirst; }
    int loopLast() const { return m_loopLast; }
    int loopCount() const { return m_loopCount; }
    int loopsDone() const { return m_loopsDone; }
    void setLoop(int first, int last);
    void setLoopStart(int index);
    void setLoopEnd(int index);
    void setLoopEnabled(bool on);
    void setLoopCount(int count);
    void clearLoop();

    bool targetFocused() const;
    bool midiFree() const;
    void startFromKey(quint32 vk);
    static constexpr int kStartKeyGapMs = 250;
    bool heldBack(quint32 vk) const { return m_heldBack.contains(vk) || m_replayed.contains(vk); }
    std::atomic<bool> allowSelfTarget{false};
    struct TimingStats { int notes = 0; double worstMs = 0, averageMs = 0; };
    TimingStats timingStats() const;
    bool interrupted() const { return m_interrupted; }
    int resumeGraceMs = 400;
    std::function<bool()> testTargetFocused;
    std::function<bool()> typingHere;
    std::function<bool()> stepAside;

    enum class NoteStatus : quint8 { Pending, Correct, Wrong, Assisted, Skipped };
    NoteStatus noteStatus(int index) const;
    int naturalStep() const { return m_step; }
    QString naturalHave() const { return m_have; }
    struct NaturalStats { int correct = 0, wrong = 0, assisted = 0, skipped = 0, mistakes = 0; };
    const NaturalStats& naturalStats() const { return m_stats; }
    struct Heard {
        enum Kind { None, Played, Ignored, Correct, Partial, Wrong, Assisted, Ahead, Skipped };
        Kind kind = None;
        QString pressed;
        QString expected;
        QString assisted;
        bool caseForced = false;
        int index = -1;
        int count = 0;
    };
    const Heard& lastHeard() const { return m_heard; }
    bool skip(QString* error = nullptr);
    bool anyKeysActive() const;
    static bool anyKeyListened(quint32 vk);

signals:
    void stateChanged(Autoplayer::State state);
    void progressChanged(int position, int total);
    void sheetChanged();
    void loopChanged();
    void notice(const QString& message);
    void sessionFinished(const PlaybackSession& session);
    void modeChanged(Preferences::PlaybackMode mode);
    void planChanged();
    void countdownChanged(int seconds);
    void noteStarted(int index);
    void noteCompleted(int index);
    void sheetCompleted();
    void queueChanged();
    void scheduleChanged(int secondsLeft);
    void armedChanged(bool armed);
    void holdPlayChanged(bool playing);
    void heard(const Autoplayer::Heard& heard);
    void statusChanged(int index);

private:
    Autoplayer();
    ~Autoplayer() override;

    struct Engine;
    struct Played;
    std::unique_ptr<Engine> m_engine;
    enum class Run { None, Automatic, HoldPlay, RepeatNext, RepeatSame };
    Run m_run = Run::None;
    qint64 m_dueUs = 0;
    qint64 m_runUntilUs = 0;
    bool m_launched = false;
    int m_edits = 0;
    struct Edit {
        explicit Edit(Autoplayer* a) : ap(a) { if (ap->m_edits++ == 0) ap->halt(); }
        ~Edit() { if (--ap->m_edits == 0) ap->launch(); }
        Q_DISABLE_COPY_MOVE(Edit)
        Autoplayer* ap;
    };
    void halt();
    void launch();
    void makeTakes();
    void tie(quint32 vk, quint64 generation);
    void publish();
    void updateStartHook();
    void drain();
    void played(const Played& note);
    void signalNote(int index, int extraDelayMs, int lengthMs);
    QHash<quint32, int> m_playedAtOnce;
    using TakeKey = std::tuple<int, bool, bool, bool, bool, QJsonObject>;
    QSet<int> m_muted;
    TakeKey takeKey() const;
    TakeKey m_takeKey{};
    void syncMidi();

    void setState(State s);
    void rebuild();
    void rebuildPlan();
    Timing::Plan makePlan() const;
    void usePlan(const Timing::Plan& plan);
    void onPressed(quint32 vk, bool repeat, quint32 mods, qint64 at);
    void onReleased(quint32 vk);
    void keyPressed(quint32 vk, bool repeat, quint32 mods, qint64 at);
    void keyReleased(quint32 vk);
    void perform(int index, int extraDelayMs, quint32 holdVk = 0);
    void playNext(quint32 holdVk);
    void releaseNote(quint32 vk);
    void setArmed(bool on);
    bool running() const;
    bool begin(QString* error, bool countdown, int leadMs);
    void startHold(quint32 vk, bool sameNote, qint64 at);
    void advanceFromQueue();
    void rememberQueued();
    QStringList m_queuePlayed;
    void cancelPending();
    void afterPlayed();
    void finishSheet();
    void beginRecord();
    void endRecord();
    void accumulate();
    void rememberPosition();
    void beginAutomatic(bool countdown, int leadMs);
    void scheduleFrom(int index, int delayMs);
    void stopRepeat();
    bool listensToKeys() const;
    bool notePress(quint32 vk, quint32 mods, qint64 at);
    void interrupt(const QString& why);
    void armGroupTimer();
    void attempt(const QVector<NaturalInput::Press>& keys);
    void anyKeyAttempt(const QVector<NaturalInput::Press>& keys);
    void naturalAttempt(const QVector<NaturalInput::Press>& keys);
    QString expectedKeys(int ahead = 0) const;
    int expectedCount() const;
    void finishStep(NoteStatus status);
    void resetStatuses(int from, int to);
    void clearAttempt();
    void setHeard(const Heard& h);

    State m_state = State::Stopped;
    Mode m_mode = Mode::Automatic;
    QString m_sheetId, m_sheetName, m_text, m_display;
    bool m_draft = false;
    QJsonObject m_draftTiming;
    QString m_heldFor;
    bool m_startsAfter = false;
    struct Waiting { bool countdown; int leadMs; };
    std::optional<Waiting> m_waiting;
    Notation::Sheet m_sheet;
    Timing::SourceTiming m_source;
    QVector<int> m_sourceIndex;
    Timing::Plan m_plan;
    mutable double m_writtenBpm = -1;
    quint64 m_seed = 1;
    int m_shift = 0;
    int m_dropped = 0, m_folded = 0;
    bool m_keepInRange = true;
    int m_position = 0;
    int m_lastPlayed = -1;
    quint64 m_session = 0;
    qint64 m_tailUs = 0;
    bool m_finishing = false;
    QSet<quint32> m_held;
    bool m_armed = false;
    int m_loopFirst = -1, m_loopLast = -1, m_loopCount = 0, m_loopsDone = 0;
    bool m_loopOn = false;

    QTimer m_countdownTimer;
    bool m_interrupted = false;
    QTimer m_resumeWatch;
    QElapsedTimer m_backSince;
    QElapsedTimer m_startKeyAt;
    qint64 m_remainingMs = -1;
    int m_countdown = 0;
    quint32 m_holdPlayKey = 0;
    void startHoldPlay(quint32 vk);
    void stopHoldPlay();
    quint32 m_holdKey = 0;
    QTimer m_scheduleTimer;
    int m_scheduleLeft = 0;
    int m_planSpeed = 100;
    int m_planHold = 0;
    bool m_planPending = false;
    bool m_original = false;
    bool m_keyLengths = true;
    NaturalPlaying m_natural;

    bool m_recording = false;
    PlaybackSession m_record;
    QElapsedTimer m_activeClock;
    qint64 m_activeMs = 0;
    qint64 m_lastNoteUs = -1;
    void noteInterval(qint64 atUs);

    NaturalInput::KeyGrouper m_grouper;
    QTimer m_groupTimer;
    QVector<NoteStatus> m_status;
    int m_step = 0;
    QString m_have;
    bool m_stepWrong = false;
    NoteStatus m_eventStatus = NoteStatus::Pending;
    NaturalStats m_stats;
    Heard m_heard;
    struct HeldBack { QChar key; qint64 downAt = 0; int heldMs = -1; bool judged = false; bool ignorable = false; };
    QHash<quint32, HeldBack> m_heldBack;
    QHash<quint32, quint64> m_replayed;
    QHash<quint32, QVector<quint64>> m_assistTied;
    bool m_attemptAssisted = false;
    bool assistHolds(QChar key) const;
    bool holdsBack(QChar key) const;
    void keepBack(quint32 vk);
    QString fixCase(const QVector<NaturalInput::Press>& keys, const QString& expected, const QString& among);
    void ignoredAttempt(const QVector<NaturalInput::Press>& keys, const QString& expected);
    void playInPlaceOf(const QString& keys, quint32 vk);
    void playWith(const QString& keys, const QVector<NaturalInput::Press>& attempt);
    void settleHeldBack(const QVector<NaturalInput::Press>& keys, bool assisted);
    void dropHeldBack();
    void sendOn(quint32 vk);
};
