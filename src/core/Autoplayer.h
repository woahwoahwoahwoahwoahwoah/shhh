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
#include <tuple>

// The playback engine. Two behaviours share one sheet, one position and one timing plan:
//
//   Manual (default)  each press of a trigger key (- or =) plays the next note, shaped by
//                     the Manual Humanizer (press delay, chord spread, run spacing). Repeat
//                     ([) strikes the current note again; Previous (]) goes back to the note
//                     before it and plays it. Holding keys repeats only if the Key Repeater
//                     (Settings, off by default) says so.
//   Automatic         shhh plays the whole sheet itself on a scheduler, timed by the
//                     Automatic Humanizer. No key presses are simulated to advance it; a
//                     trigger key stops it. Pause (\), Restart (') and Previous work.
//   Natural           you play the sheet yourself on your own keyboard (your keys reach the
//                     game as they are) and shhh follows: each attempt is compared with the
//                     note you're on (NaturalInput), the note marked right, wrong, assisted or
//                     skipped, and the position moves as you play. shhh never plays the sheet;
//                     Note Assist (off by default) plays only the part of a note you nearly got.
//                     The trigger key skips a note; Pause, Restart and Previous work.
//
// Manual can also listen to any keys (Settings › Playback): keys pressed together are one
// press of the trigger — the same recognizer groups them.
//
// Playback speed scales the plan live; the queue plays sheets one after another; a start
// can be scheduled (a delay with a countdown) in both modes.
//
// The position is the index of the next note to play. It is the one place the playback
// position lives: the timeline, every viewer, the floating viewer, the tray and the
// sidebar read it, and seek() is the one way to move it.
//
// Two threads: the notes themselves are played on the playback thread (PlaybackThread), from a
// programme made of the plan — when each note is due, its keys, how long they're held, where a
// loop goes back. That thread plays on from it by itself, hears the trigger key and plays its
// note there and then, so nothing the windows do can delay a note. It tells this object, on the
// main thread, of each note it played; the position, the history and the signals follow from
// that. Anything that changes what plays (a jump, a pause, a new speed) does it inside an Edit:
// the programme is taken back, changed, and handed over again, its timing unbroken.
class Autoplayer : public QObject {
    Q_OBJECT
public:
    enum class State { Stopped, Active, Paused, Finished };
    Q_ENUM(State)
    using Mode = Preferences::PlaybackMode;

    static Autoplayer& instance();

    State state() const { return m_state; }
    // Playback needs the keyboard listener now: a session, or a note still held by a key.
    bool needsKeyListener() const { return !(m_state == State::Stopped || m_state == State::Finished) || notesHeld() > 0; }
    bool active() const { return m_state == State::Active; }
    bool paused() const { return m_state == State::Paused; }
    bool inSession() const { return m_state == State::Active || m_state == State::Paused; }
    Mode mode() const { return m_mode; }
    bool automatic() const { return m_mode == Mode::Automatic; }
    bool natural() const { return m_mode == Mode::Natural; }
    void setMode(Mode m);                 // ends a running session first
    int countdown() const { return m_countdown; }   // automatic: seconds before the first note, 0 when playing
    // Automatic, with "the pause key starts playback": started and waiting for that key.
    bool armed() const { return m_armed; }
    // Manual, Hold to play: the notes are playing on while the pause key is held.
    bool holdPlaying() const { return m_holdPlayKey != 0; }
    int notesHeld() const;                // keys held down by trigger keys that are still down
    int speedPercent() const { return m_planSpeed; }
    // Tempo: beats per minute of the sheet as written (one beat = its most common gap between
    // notes, before the Humanizer and speed), and as it plays at the current speed. 0 = no tempo
    // (fewer than two notes). Setting a tempo sets the speed: the sheet itself never changes.
    double writtenBpm() const;
    int bpm() const;
    void setBpm(int bpm);

    // Sheet
    QString sheetId() const { return m_sheetId; }
    QString sheetName() const { return m_sheetName; }
    QString text() const { return m_text; }
    QString displayText() const { return m_display; }
    bool hasDraft() const { return m_draft; }
    bool loadSheet(const QString& id, QString* error = nullptr);
    void unload();
    void setDraft(const QString& name, const QString& text);
    void reloadIfCurrent(const QString& id);
    const Notation::Sheet& sheet() const { return m_sheet; }
    int droppedNotes() const { return m_dropped; }
    int foldedNotes() const { return m_folded; }   // keys moved by octaves into range

    // Timing: how every note will be performed in both modes (see Timing.h).
    const Timing::Plan& plan() const { return m_plan; }
    // How long a sheet takes to play through, as planned now (speed, Note Configuration and the
    // sheet's own settings included): the loaded sheet's plan, or one made the same way for
    // another sheet. -1 when it can't be played. formatEstimate: "45 s", "2:34", "1:02:10".
    qint64 estimateMs(const QString& sheetId) const;
    static QString formatEstimate(qint64 ms);
    quint64 seed() const { return m_seed; }
    void newVariation();                  // new random variation for both Humanizers
    // Many changes as one (an edit writes the sheet, its settings and its note settings): the
    // plan is made once, when the outermost hold is released, instead of after each change.
    void holdPlan() { ++m_planHold; }
    void releasePlan();
    QStringList noteIds() const;
    bool hasSourceTiming() const { return m_source.valid; }
    int lastPosition() const;             // where the last session of this sheet stopped (0 if none)

    // Session
    bool canStart(QString* error = nullptr) const;
    bool start(QString* error = nullptr);       // waits the start delay first when one is set
    bool startNow(QString* error = nullptr);    // at once, skipping any start delay
    void stop();
    // Scheduled start: playback begins by itself after `seconds` (both modes).
    bool scheduleStart(int seconds, QString* error = nullptr);
    void cancelSchedule();
    bool scheduled() const { return m_scheduleLeft > 0; }
    bool schedulingAllowed() const;      // Manual always; Automatic when scheduling is on for it
    int scheduledIn() const { return m_scheduleLeft; }   // seconds left, 0 when nothing is scheduled

    // Queue: sheets that play one after another, each when the one before finishes.
    QStringList queue() const;
    void enqueue(const QString& sheetId);
    void removeFromQueue(int index);
    void moveInQueue(int from, int to);
    void clearQueue();                                 // the sheets waiting and those it played
    bool playNextInQueue(QString* error = nullptr);   // load the next sheet and start it
    // Back to the sheet the queue played before this one (this one goes back to the front of
    // the queue), and start it.
    bool playPreviousInQueue(QString* error = nullptr);
    QStringList queuePlayed() const { return m_queuePlayed; }   // sheets the queue moved on from, oldest first
    // Moving on by itself when a sheet finishes: off, the queue waits (Next still moves it);
    // turned back on after a sheet finished, it moves on at once.
    bool queueAdvances() const;
    void setQueueAdvances(bool on);
    void pause();
    bool resume(QString* error = nullptr);
    void restart();                       // back to the first note (or the loop start)
    void advance();                       // manual: play the next note (what the trigger does)
    void stepBack();                      // back one note without playing it
    void previousNote();                  // the Previous key: back to the note before and play it
    bool seek(int index);                 // jump without playing; works in both modes and every state
    void repeatCurrent();                 // manual: strike the last played note again
    int position() const { return m_position; }
    int lastPlayed() const { return m_lastPlayed; }
    int total() const { return int(m_sheet.events.size()); }
    int eventAt(int textPos) const;
    qint64 elapsedMs() const;

    // Section loop: notes first..last repeat while enabled; count 0 = endlessly.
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
    // Automatic playback into the target window while it isn't in front (Settings › Target).
    bool playsInBackground() const;
    // A key you pressed that Note Assist is holding back from the game (or sent on for you).
    bool heldBack(quint32 vk) const { return m_heldBack.contains(vk) || m_replayed.contains(vk); }
    std::atomic<bool> allowSelfTarget{false}; // tests only
    // How far from its due moment each note timed by shhh was really sent, since playback started.
    struct TimingStats { int notes = 0; double worstMs = 0, averageMs = 0; };
    TimingStats timingStats() const;
    // Auto Resume: Automatic paused by itself because the target window lost focus (or, playing
    // in the background, closed) — not by you — and waiting for it to come back. Pausing while
    // it waits keeps it paused (as a pause of your own).
    bool interrupted() const { return m_interrupted; }
    int resumeGraceMs = 400;      // how long the target must be back in front before playing on
    std::function<quintptr()> testBackgroundWindow;   // tests only: the target's window to play into
    // Text is being typed into shhh itself (an editor has the keyboard): its keys are just typing.
    std::function<bool()> typingHere;

    // ---- Natural (and playing with any keys)
    // How each note went. Pending until it's played; the note you're on shows Wrong after a
    // wrong attempt (until you play it, or the sheet moves on past it).
    enum class NoteStatus : quint8 { Pending, Correct, Wrong, Assisted, Skipped };
    NoteStatus noteStatus(int index) const;
    int naturalStep() const { return m_step; }       // the step of a {run} you're on
    QString naturalHave() const { return m_have; }   // keys of the chord you're on already played
    struct NaturalStats { int correct = 0, wrong = 0, assisted = 0, skipped = 0, mistakes = 0; };
    const NaturalStats& naturalStats() const { return m_stats; }
    // What shhh heard you play last.
    struct Heard {
        enum Kind { None, Played, Ignored, Correct, Partial, Wrong, Assisted, Ahead, Skipped };
        Kind kind = None;
        QString pressed;     // the keys you pressed together (note keys in Natural, key names otherwise)
        QString expected;    // the keys of the note it was for
        QString assisted;    // what Note Assist played (or, caseForced, the sheet's case played)
        bool caseForced = false;   // Force Correct Case played the sheet's case in place of yours
        int index = -1;      // that note
        int count = 0;       // how many keys were pressed together
    };
    const Heard& lastHeard() const { return m_heard; }
    // Natural: passes over the note you're on (when skipping is allowed). The trigger key does it too.
    bool skip(QString* error = nullptr);
    bool anyKeysActive() const;                      // Manual, listening to any keys
    static bool anyKeyListened(quint32 vk);          // the setting listens to this key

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
    void holdPlayChanged(bool playing);              // Manual, Hold to play: started or stopped playing on
    void heard(const Autoplayer::Heard& heard);      // keys you pressed were recognized
    void statusChanged(int index);                   // a note's Natural status changed (-1: all)

private:
    Autoplayer();
    ~Autoplayer() override;

    // ---- the playback thread's side (Autoplayer.cpp)
    struct Engine;
    struct Played;
    std::unique_ptr<Engine> m_engine;
    // What plays by itself: the sheet (Automatic), the notes while the pause key is held (Manual,
    // Hold to play), or a held key repeating (Key Repeater).
    enum class Run { None, Automatic, HoldPlay, RepeatNext, RepeatSame };
    Run m_run = Run::None;
    qint64 m_dueUs = 0;              // when its next note is due, on PlaybackThread::nowUs()
    qint64 m_runUntilUs = 0;         // Key Repeater: until when (0: while the key is held)
    bool m_launched = false;         // the playback thread has a programme to play from
    int m_edits = 0;
    // Takes the programme back from the playback thread for as long as it lives, with every note
    // played until then accounted for, and hands over what is to play from here on when it ends.
    struct Edit {
        explicit Edit(Autoplayer* a) : ap(a) { if (ap->m_edits++ == 0) ap->halt(); }
        ~Edit() { if (--ap->m_edits == 0) ap->launch(); }
        Q_DISABLE_COPY_MOVE(Edit)
        Autoplayer* ap;
    };
    void halt();
    void launch();
    void makeTakes();
    void tie(quint32 vk, quint64 generation);   // keys held for a key of yours: they come up with it
    void publish();                  // what the keyboard hook decides by
    void drain();                    // the notes (and held-back keys) reported since
    void played(const Played& note);
    void signalNote(int index, int extraDelayMs, int lengthMs);
    QHash<quint32, int> m_playedAtOnce;   // presses whose note the playback thread already played
    std::tuple<int, bool, bool> m_takeKey{};

    void setState(State s);
    void rebuild();
    void rebuildPlan();
    Timing::Plan makePlan() const;
    void usePlan(const Timing::Plan& plan);
    void onPressed(quint32 vk, bool repeat, quint32 mods, qint64 at);
    void onReleased(quint32 vk);
    void keyPressed(quint32 vk, bool repeat, quint32 mods, qint64 at);
    void keyReleased(quint32 vk);
    // Plays a note now, as it goes in Manual. holdVk: the trigger key whose press plays it, when
    // holding it holds the note.
    void perform(int index, int extraDelayMs, quint32 holdVk = 0);
    void playNext(quint32 holdVk);
    void releaseNote(quint32 vk);
    void setArmed(bool on);
    bool running() const;                 // automatic and playing: not counting down, not armed
    bool begin(QString* error, bool countdown, int leadMs);
    void startHold(quint32 vk, bool sameNote, qint64 at);
    void advanceFromQueue();
    void rememberQueued();          // the sheet loaded now, before the queue moves on from it
    QStringList m_queuePlayed;      // (Previous goes back through these)
    void cancelPending();
    void afterPlayed();                   // loops and the end of the sheet
    void finishSheet();                   // the last note has sounded: Finished
    void beginRecord();
    void endRecord();
    void accumulate();
    void rememberPosition();
    // automatic
    void beginAutomatic(bool countdown, int leadMs);
    void scheduleFrom(int index, int delayMs);
    void stopRepeat();
    // natural input
    bool listensToKeys() const;                      // Natural, or Manual with any keys
    bool notePress(quint32 vk, quint32 mods, qint64 at);   // true: it's part of an attempt
    bool targetReachable() const;   // the target is in front (or, in the background, open)
    void interrupt(const QString& why);
    bool m_bgAnnounced = false;
    void armGroupTimer();
    void attempt(const QVector<NaturalInput::Press>& keys);
    void anyKeyAttempt(const QVector<NaturalInput::Press>& keys);
    void naturalAttempt(const QVector<NaturalInput::Press>& keys);
    QString expectedKeys(int ahead = 0) const;       // Natural: the keys of the step you're on (or one ahead)
    int expectedCount() const;                       // any keys: how many keys the next note has
    void finishStep(NoteStatus status);              // Natural: the step you're on is done
    void resetStatuses(int from, int to);            // notes from..to (inclusive) back to Pending
    void clearAttempt();                             // forget the attempt in progress
    void setHeard(const Heard& h);

    State m_state = State::Stopped;
    Mode m_mode = Mode::Automatic;
    QString m_sheetId, m_sheetName, m_text, m_display;
    bool m_draft = false;
    Notation::Sheet m_sheet;
    Timing::SourceTiming m_source;
    QVector<int> m_sourceIndex;
    Timing::Plan m_plan;
    quint64 m_seed = 1;
    int m_shift = 0;
    int m_dropped = 0, m_folded = 0;
    bool m_keepInRange = true;
    int m_position = 0;
    int m_lastPlayed = -1;
    quint64 m_session = 0;     // bumps on stop/seek/pause, cancelling everything scheduled
    qint64 m_tailUs = 0;       // when the last key press of the notes played so far happens
    bool m_finishing = false;  // the last note was played; waiting for its last keys
    QSet<quint32> m_held;      // hotkeys currently down (auto-repeat guard)
    bool m_armed = false;
    int m_loopFirst = -1, m_loopLast = -1, m_loopCount = 0, m_loopsDone = 0;
    bool m_loopOn = false;

    // automatic scheduling
    QTimer m_countdownTimer;
    bool m_interrupted = false;
    QTimer m_resumeWatch;          // while interrupted: is the target back?
    QElapsedTimer m_backSince;     // since when it's been back
    qint64 m_remainingMs = -1; // kept across a pause
    int m_countdown = 0;
    // Hold to play (Manual): while the pause key is held, the notes play on in their own time.
    quint32 m_holdPlayKey = 0;   // the key being held (0: not playing on)
    void startHoldPlay(quint32 vk);
    void stopHoldPlay();
    // Key Repeater: a held key repeating
    quint32 m_holdKey = 0;
    // scheduled start
    QTimer m_scheduleTimer;
    int m_scheduleLeft = 0;
    int m_planSpeed = 100;
    int m_planHold = 0;
    bool m_planPending = false;
    bool m_original = false;
    bool m_keyLengths = true;      // the plan in use: each key of a chord its own length
    NaturalPlaying m_natural;

    // The session being recorded for Playback History.
    bool m_recording = false;
    PlaybackSession m_record;
    QElapsedTimer m_activeClock;
    qint64 m_activeMs = 0;
    qint64 m_lastNoteUs = -1;    // when the last note played (for the session's intervals)
    void noteInterval(qint64 atUs);

    // Natural and any keys
    NaturalInput::KeyGrouper m_grouper;
    QTimer m_groupTimer;
    QVector<NoteStatus> m_status;          // per note (Natural)
    int m_step = 0;                        // the step of the note you're on
    QString m_have;                        // keys of that step already played
    bool m_stepWrong = false;              // a wrong attempt at it
    NoteStatus m_eventStatus = NoteStatus::Pending;   // the worst of its finished steps
    NaturalStats m_stats;
    Heard m_heard;
    // Note Assist and your physical keys: a key Note Assist would put right is held back from the
    // game (in the hook) until its attempt is judged — a wrong key (within the tolerance, or any
    // with Any wrong key), a right key in the wrong case when either case counts, or every key
    // when your right keys don't play themselves. Put right: it stays out, and the right key
    // plays in its place, once, for as long as you hold yours. Not put right: it's sent on at
    // once (a tap as a tap, a held key held until you let go), so nothing you play is lost.
    // heldMs ≥ 0: let go already. dropped: ignoring wrong notes, it's never sent on (a wrong key).
    struct HeldBack { QChar key; qint64 downAt = 0; int heldMs = -1; bool judged = false; bool ignorable = false; };
    QHash<quint32, HeldBack> m_heldBack;       // vk → the key it types
    QHash<quint32, quint64> m_replayed;        // held-back keys sent on (or played for) and still down: vk → press
    QHash<quint32, QVector<quint64>> m_assistTied;   // keys of a chord Note Assist filled in, held with a key of yours: vk → presses
    bool m_attemptAssisted = false;
    bool assistHolds(QChar key) const;
    // Every reason a key waits for its attempt to be judged: Note Assist, Force Correct Case,
    // Ignore wrong notes. (The hook goes by the keys this is true for: see publish.)
    bool holdsBack(QChar key) const;
    // A held-back key is done with: it never reaches the game (its release stays out too).
    void keepBack(quint32 vk);
    // Held-back keys in the wrong case of a key of `keys`: the sheet's case plays in their place.
    // Returns the keys played; `vk`s are kept back.
    QString fixCase(const QVector<NaturalInput::Press>& keys, const QString& expected, const QString& among);
    void ignoredAttempt(const QVector<NaturalInput::Press>& keys, const QString& expected);
    // Note Assist plays `keys` in place of the held-back key `vk`, as long as you hold it.
    void playInPlaceOf(const QString& keys, quint32 vk);
    // Keys Note Assist adds that nothing of yours stands for: held with a key of the attempt still down.
    void playWith(const QString& keys, const QVector<NaturalInput::Press>& attempt);
    void settleHeldBack(const QVector<NaturalInput::Press>& keys, bool assisted);
    void dropHeldBack();
    void sendOn(quint32 vk);
};
