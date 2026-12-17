#pragma once
#include <QJsonObject>
#include <QStringList>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>
#include <functional>

// How notes are performed: how long keys stay down, how many times each is struck,
// and how quickly the notes of a {run} follow each other.
struct PlaybackProfile {
    QString id;
    QString name;
    int holdMs = 30;
    int repeat = 1;
    int runSpacingMs = 100;
    bool builtin = false;
};

// The Key Repeater: what holding a key does. Off by default.
struct KeyRepeater {
    enum class Hold { Off, NextNote, SameNote };
    bool enabled = false;
    Hold hold = Hold::NextNote;      // holding a trigger key: play on through the next notes, or strike the same one
    int initialDelayMs = 350;        // how long to wait before repeating starts
    int intervalMs = 120;            // time between repetitions
    int maxDurationMs = 0;           // stop repeating after this long (0 = as long as the key is held)
    QList<quint32> keys;             // trigger keys that repeat when held (empty = every trigger key)
    bool bracket = true;             // the repeat key ([) strikes the current note while held
};

// Humanization (natural playing): the slips a real player makes — a missed or wrong key, a
// hesitation, a key struck twice and (Automatic) a wandering tempo. Each playback mode has
// its own: the fields here are Automatic's, `manual` is Manual's. Off by default; when on, it
// applies to configured timing (not Original), the same way every time for a given variation.
struct NaturalPlaying {
    enum Miss { Skip, WrongKey, Either };
    // ---- Automatic playback
    bool enabled = false;
    int missPercent = 2;           // chance a note is missed (0–20)
    Miss miss = Either;            // what a miss does
    int hesitatePercent = 4;       // chance of a hesitation before a note (0–30)
    int hesitateMs = 250;          // the longest hesitation
    int driftPercent = 4;          // the tempo wanders up to this much either way (0–20)
    int doublePercent = 0;         // chance a key is struck twice by accident (0–10)
    // Harder passages miss more: the miss chance grows with how demanding the notes around a
    // note are (density, keys at once, uneven timing) — up to 3× at full strength, never past 25%.
    bool difficultyMisses = false;
    int difficultyStrength = 50;   // 0–100%
    // ---- Manual playback: the same slips, set on their own (no tempo drift: you set the pace).
    // A hesitation delays the note after your press.
    struct ManualSlips {
        bool enabled = false;
        int missPercent = 2;
        Miss miss = Either;
        int hesitatePercent = 4;
        int hesitateMs = 250;
        int doublePercent = 0;
        bool difficultyMisses = false;
        int difficultyStrength = 50;
    } manual;
    QJsonObject toJson() const;
    static NaturalPlaying fromJson(const QJsonObject& o);
    static QStringList missNames();
    bool operator==(const NaturalPlaying& o) const { return toJson() == o.toJson(); }
};

// Natural mode: you play the sheet yourself on your own keyboard (your keys reach the game as
// they are) and shhh follows along — each note marked right or wrong as you play it, the
// viewers keeping your place. shhh never plays the sheet for you; Note Assist (off by default)
// only plays the part of a note or chord you nearly got.
struct NaturalMode {
    enum class Wrong { Wait, MoveOn };
    // ---- Natural Playback
    bool ignoreCase = false;        // 'e' counts for 'E' and the other way round (Shift doesn't matter)
    int chordWindowMs = 60;         // keys pressed this close to the first one are one chord (20–400)
    Wrong wrong = Wrong::Wait;      // a wrong or incomplete note: wait until it's right, or mark it and move on
    bool extraWrong = false;        // keys pressed with a chord that aren't in it make it wrong
    bool allowSkip = true;          // the trigger key (and Skip) passes over the note you're on
    int followAhead = 1;            // playing one of the next notes moves there, the ones before it missed (0–3)
    // Force Correct Case: the sheet's case is what plays. The right key in the other case is kept
    // from the game and the sheet's own key plays in its place (the note counts as assisted:
    // the other case isn't taken as the same note). Takes the place of ignoreCase while on.
    bool forceCase = false;
    // A chord with both cases of a key ([oO]): pressing either one plays both (Shift can't be
    // down and up at once). Off by default.
    bool chordCase = false;
    // Ignore wrong notes: a key that isn't the note's (nor one of the next notes', played ahead
    // in full) never reaches the game and doesn't count — no red note, no mistake. Note Assist,
    // when on, still puts wrong keys right first.
    bool ignoreWrong = false;
    // Case-insensitive matching: either case counts, or the sheet's case is forced.
    bool anyCaseMatches() const { return ignoreCase || forceCase; }
    // ---- Note Assist
    struct Assist {
        enum Scope { Notes, Chords, Both };
        bool enabled = false;
        // Always play the right note (on, the default): every wrong key is kept from the game and
        // the note's own key plays in its place, however far off — strength, tolerance, missed
        // notes and intensity don't apply. Off: only an attempt that came close enough is helped.
        bool enforce = true;
        int strength = 50;          // 10–100%: how close is close enough (more strength, less of the note needed)
        int tolerance = 1;          // semitones: a key this close to the right one counts as nearly right (0–3)
        Scope scope = Both;         // single notes, chords or both
        bool partial = true;        // completes a chord you played part of
        bool missed = true;         // plays the right key for one you nearly hit
        int intensity = 100;        // how much of what's missing shhh plays (25–100%)
        // Wrong keys: any key that isn't the note's stands for the right one (on, the default) —
        // shhh keeps it from the game and plays the right key in its place — or only a key
        // within the tolerance (off).
        bool anyKey = true;
        // Right keys you press reach the game as you play them (on, the default). Off: Note
        // Assist plays every note — each key you press is kept from the game and the note's own
        // keys are played in its place, so each note sounds exactly as the sheet has it.
        bool ownKeys = true;
    } assist;
    // ---- Visual Feedback
    bool showWrong = true;          // wrong notes turn red
    bool showDone = true;           // notes you've played are marked done
    bool showAssist = true;         // notes Note Assist helped with are marked
    bool showInput = true;          // what shhh heard you play is shown as you play
    QJsonObject toJson() const;
    static NaturalMode fromJson(const QJsonObject& o);
    bool operator==(const NaturalMode& o) const { return toJson() == o.toJson(); }
};

// Playing with any keys (Manual): the keys you press stand in for the trigger. Keys pressed
// together are one press: they play the next note or chord — Q, I, P and S at once play [qet].
// Off by default. While a session listens, the keys it uses don't reach the game.
struct AnyKeyInput {
    enum class KeySet { Piano, Letters, Custom };
    bool enabled = false;
    KeySet keys = KeySet::Piano;    // the 61 note keys (letters and digits), letters only, or your own
    QString custom;                 // Custom: the keys, as typed ("asdfjkl")
    int chordWindowMs = 60;         // keys pressed this close to the first one are one press (20–400)
    bool needAll = false;           // a chord plays only once as many keys as it has are pressed together
    QJsonObject toJson() const;
    static AnyKeyInput fromJson(const QJsonObject& o);
    bool operator==(const AnyKeyInput& o) const { return toJson() == o.toJson(); }
    static QStringList keySetNames() { return {"Piano keys", "Letters", "Your own keys"}; }
};

// Persisted autoplayer preferences (settings.ini). Every setter saves and emits changed().
class Preferences : public QObject {
    Q_OBJECT
public:
    // Trigger: play the next note (manual) · Restart: back to the first note ·
    // Repeat: re-strike the current note while held (manual) · Previous: back one note ·
    // Pause: pause or resume (both modes).
    enum class Action { Trigger, Restart, Repeat, Previous, Pause };
    static constexpr int kActionCount = 5;
    static QString actionName(Action a);
    enum class PlaybackMode { Manual, Automatic, Natural };
    static QString modeKey(PlaybackMode m);          // "manual" | "automatic" | "natural" (saved)
    // The modes in the order they're offered everywhere: Automatic (the default), Manual, Natural.
    static int modeIndex(PlaybackMode m) { return m == PlaybackMode::Automatic ? 0 : m == PlaybackMode::Manual ? 1 : 2; }
    static PlaybackMode modeAt(int i) { return i <= 0 ? PlaybackMode::Automatic : i == 1 ? PlaybackMode::Manual : PlaybackMode::Natural; }
    static PlaybackMode modeFromKey(const QString& key);   // unknown: Manual
    static QString modeName(PlaybackMode m);         // "Manual" | "Automatic" | "Natural"
    enum class DetailLevel { Basic, Advanced, Expert };
    enum class TargetMode { SystemWide, Window };

    static Preferences& instance();
    static constexpr int kMaxKeys = 3;   // per action: up to three trigger and three restart keys

    // Key bindings: each action may have several keys; Trigger always keeps at least one.
    const QList<quint32>& keys(Action a) const { return m_keys[int(a)]; }
    bool isTrigger(quint32 vk) const { return m_keys[0].contains(vk); }
    bool isRestart(quint32 vk) const { return m_keys[1].contains(vk); }
    bool isBound(Action a, quint32 vk) const { return m_keys[int(a)].contains(vk); }
    bool isAnyBound(quint32 vk) const;
    QString keyNames(Action a, const QString& separator = QStringLiteral(" or ")) const;
    // These validate and return an error message, or an empty string on success.
    QString addKey(Action a, quint32 vk);
    QString replaceKey(Action a, int index, quint32 vk);
    QString removeKey(Action a, int index);
    // Every binding at once (restoring a configuration): checked like single changes.
    QString setAllKeys(const QVector<QList<quint32>>& keys);

    TargetMode targetMode() const { return m_mode; }
    QString targetExe() const { return m_targetExe; }
    QString targetTitle() const { return m_targetTitle; }
    void setTargetMode(TargetMode mode);
    void setTarget(const QString& exe, const QString& title);

    // Pitch: total shift = transpose + 12 × octave semitones.
    static constexpr int kTransposeMin = -24, kTransposeMax = 24;
    static constexpr int kOctaveMin = -4, kOctaveMax = 4;
    int transpose() const { return m_transpose; }
    int octave() const { return m_octave; }
    int pitchShift() const { return m_transpose + 12 * m_octave; }
    void setTranspose(int semitones);
    void setOctave(int octaves);

    // Playback profiles: built-in Normal / Slow / Fast plus the user's own.
    QVector<PlaybackProfile> profiles() const;
    PlaybackProfile activeProfile() const;
    QString activeProfileId() const { return m_activeProfile; }
    void setActiveProfile(const QString& id);
    QString createProfile(const QString& name, const PlaybackProfile& from);   // returns the new id
    bool updateProfile(const PlaybackProfile& profile, QString* error = nullptr);   // custom profiles only
    bool removeProfile(const QString& id);
    QString uniqueProfileName(const QString& base) const;

    int holdMs() const { return activeProfile().holdMs; }
    int repeat() const { return activeProfile().repeat; }
    int runSpacingMs() const { return activeProfile().runSpacingMs; }
    bool loop() const { return m_loop; }
    bool consumeTrigger() const { return m_consume; }
    // Target window: Automatic playback carries on while the game isn't in front, its keys sent
    // to the game's window as window messages. Off: playback pauses when the game loses focus.
    bool backgroundTarget() const { return m_backgroundTarget; }
    QString lastSheet() const { return m_lastSheet; }
    // Closing the window keeps shhh running in the system tray (default) instead of exiting.
    bool closeToTray() const { return m_closeToTray; }
    void setCloseToTray(bool on);
    bool confirmExit() const { return m_confirmExit; }
    void setConfirmExit(bool on);
    // Adjust the active profile; a built-in one is first copied into a "Custom" profile.
    void setHoldMs(int ms);
    void setRepeat(int times);
    void setRunSpacingMs(int ms);

    // Startup: which page opens, and whether the last sheet is loaded again.
    QString startPage() const { return m_startPage; }          // dashboard | autoplayer | sheets | last
    void setStartPage(const QString& page);
    QString lastPage() const { return m_lastPage; }
    void setLastPage(const QString& page);
    bool reopenLastSheet() const { return m_reopenLast; }
    void setReopenLastSheet(bool on);
    // Manual (you press a key for every note; the default) or Automatic (shhh plays the sheet).
    PlaybackMode playbackMode() const { return m_playbackMode; }
    void setPlaybackMode(PlaybackMode m);
    // How much of the configuration is shown. Changing it never changes a setting.
    DetailLevel detailLevel() const { return m_detail; }
    void setDetailLevel(DetailLevel d);
    // Playback speed for the session (25–400%): applied live, never to the sheet itself.
    static constexpr int kSpeedMin = 25, kSpeedMax = 400;
    int speedPercent() const { return m_speed; }
    void setSpeedPercent(int percent);
    const KeyRepeater& keyRepeater() const { return m_repeater; }
    void setKeyRepeater(const KeyRepeater& r);
    bool repeatsOnHold(quint32 vk) const;     // this trigger key repeats when held
    bool repeaterIsNew() const { return m_repeaterNew; }
    // Play the original timing, without the Humanizer (for comparing). Off by default.
    // Original by default: humanized timing is something you switch to (once you have, that choice stays).
    bool originalTiming() const { return m_original; }
    void setOriginalTiming(bool on);
    bool originalTimingChosen() const { return m_originalChosen; }   // no Key Repeater settings were saved before
    // The previous-note key plays the note it goes back to (on), or only moves back (off).
    bool previousPlays() const { return m_previousPlays; }
    void setPreviousPlays(bool on);
    // Manual: holding a trigger key holds the note it played, released with the key (on by
    // default). It takes priority over the Humanizer's note length; a trigger key the Key
    // Repeater makes repeat when held repeats instead. With keepLength the note is never
    // shorter than its humanized length.
    bool holdNote() const { return m_holdNote; }
    void setHoldNote(bool on);
    bool holdNoteKeepsLength() const { return m_holdKeepLength; }
    void setHoldNoteKeepsLength(bool on);
    // Automatic: Start arms playback, and the pause key begins it at once (no countdown).
    bool pauseKeyStarts() const { return m_pauseKeyStarts; }
    void setPauseKeyStarts(bool on);
    // Automatic: plays only while the pause key (its activation key) is held down — letting go
    // stops the notes at once, holding it again carries on. Off by default.
    bool holdToRun() const { return m_holdToRun; }
    void setHoldToRun(bool on);
    // Manual: while the pause key is held, shhh plays on through the notes in their own time
    // (as Automatic would), stopping the moment it's let go; the trigger key still plays one
    // note at a time. Off by default; Manual's own setting, beside Automatic's.
    bool manualHoldToPlay() const { return m_manualHoldToPlay; }
    void setManualHoldToPlay(bool on);
    // Hold to play for the mode it belongs to (Manual or Automatic; Natural has none).
    bool holdToPlay(PlaybackMode mode) const {
        return mode == PlaybackMode::Automatic ? m_holdToRun : mode == PlaybackMode::Manual && m_manualHoldToPlay;
    }
    // How notes are pressed, in both modes: held for their length (off, the default), or
    // pressed and let go at once (Instant press).
    bool instantPress() const { return m_instantPress; }
    void setInstantPress(bool on);
    // Automatic: scheduling — a countdown before the first note, the start delay and the
    // Schedule button. Off by default: Start plays at once.
    const NaturalPlaying& natural() const { return m_natural; }
    void setNatural(const NaturalPlaying& n);
    // Natural mode (Note Configuration › Natural) and playing with any keys (Manual).
    const NaturalMode& naturalMode() const { return m_naturalMode; }
    void setNaturalMode(const NaturalMode& n);
    const AnyKeyInput& anyKeys() const { return m_anyKeys; }
    void setAnyKeys(const AnyKeyInput& a);
    bool autoScheduling() const { return m_autoScheduling; }
    void setAutoScheduling(bool on);
    // Auto Resume (on by default): Automatic, paused because the target window lost focus,
    // carries on by itself once it's back in front. A pause or stop of your own is never undone.
    bool autoResume() const { return m_autoResume; }
    void setAutoResume(bool on);
    int autoCountdownSec() const { return m_autoCountdown; }   // 0–10, when scheduling is on
    void setAutoCountdownSec(int seconds);
    // Notes a transposition pushes out of the keyboard's range move by octaves back into it
    // (on, the default), instead of being left out.
    bool keepInRange() const { return m_keepInRange; }
    void setKeepInRange(bool on);
    // Each key of a chord or a group from a MIDI file or a transcription is held for its own
    // length (on, the default); off, all of them for as long as the longest.
    bool chordKeyLengths() const { return m_chordKeyLengths; }
    void setChordKeyLengths(bool on);
    // Playback History: whether new sessions are recorded, and how long they are kept
    // (days; 0 = for good). Sessions already recorded stay when recording is turned off.
    bool historyEnabled() const { return m_historyOn; }
    void setHistoryEnabled(bool on);
    int historyRetentionDays() const { return m_historyDays; }
    void setHistoryRetentionDays(int days);
    static QList<int> historyRetentionChoices() { return {0, 7, 30, 90, 180, 365}; }
    // Playback queue: sheet ids that play one after another.
    const QStringList& queue() const { return m_queue; }
    void setQueue(const QStringList& ids);
    // The queue moves on by itself when a sheet finishes (on by default); off, it waits.
    bool queueAdvances() const { return m_queueAdvances; }
    void setQueueAdvances(bool on);
    // Start delay: Start waits this long (a countdown is shown) before playback begins. 0 = at once.
    static constexpr int kStartDelayMax = 3600;
    int startDelaySec() const { return m_startDelay; }
    void setStartDelaySec(int seconds);
    // Sheet edits save themselves a moment after typing stops.
    bool autoSave() const { return m_autoSave; }
    void setAutoSave(bool on);
    void setLoop(bool on);
    void setConsumeTrigger(bool on);
    void setBackgroundTarget(bool on);
    void setLastSheet(const QString& id);
    void resetPlayback();

    // Window: the main window stays above other windows.
    bool alwaysOnTop() const { return m_onTop; }
    void setAlwaysOnTop(bool on);
    // Workspace: reopen pages, the sheet being edited, viewer positions and panels as they were.
    bool restoreSession() const { return m_restoreSession; }
    void setRestoreSession(bool on);
    // Configurations: keep a history of earlier configurations (automatic snapshots).
    bool configHistory() const { return m_configHistory; }
    void setConfigHistory(bool on);
    // Each sheet remembers the configuration it was played with, and gets it back when loaded.
    bool perSheetConfig() const { return m_perSheet; }
    void setPerSheetConfig(bool on);
    // What a sheet new to the library starts with: "" nothing, "current" the configuration at
    // that moment, or a preset id.
    QString newSheetDefaults() const { return m_newSheetDefaults; }
    void setNewSheetDefaults(const QString& value);

    // Many changes as one: changed() is emitted once, when the outermost batch ends.
    void beginBatch() { ++m_batch; }
    void endBatch();

signals:
    void changed();

private:
    Preferences();
    void save();
    QString checkFree(Action a, quint32 vk, int ignoreIndex) const;
    QList<quint32>& list(Action a) { return m_keys[int(a)]; }

    QList<quint32> m_keys[kActionCount];
    PlaybackMode m_playbackMode = PlaybackMode::Automatic;
    DetailLevel m_detail = DetailLevel::Basic;
    int m_speed = 100;
    KeyRepeater m_repeater;
    bool m_repeaterNew = false;
    bool m_original = true;
    bool m_originalChosen = false;
    bool m_previousPlays = true;
    bool m_holdNote = true, m_holdKeepLength = false, m_pauseKeyStarts = false, m_keepInRange = true, m_chordKeyLengths = true;
    bool m_holdToRun = false, m_instantPress = false, m_manualHoldToPlay = false;
    bool m_historyOn = true;
    bool m_autoScheduling = true;
    bool m_autoResume = true;
    NaturalPlaying m_natural;
    NaturalMode m_naturalMode;
    AnyKeyInput m_anyKeys;
    int m_autoCountdown = 3;
    int m_historyDays = 0;
    QStringList m_queue;
    int m_startDelay = 0;
    TargetMode m_mode = TargetMode::SystemWide;
    int m_transpose = 0, m_octave = 0;
    QVector<PlaybackProfile> m_custom;
    QString m_activeProfile = QStringLiteral("normal");
    QString m_startPage = QStringLiteral("dashboard"), m_lastPage = QStringLiteral("dashboard");
    bool m_reopenLast = true;
    bool m_autoSave = true;
    PlaybackProfile* customProfile(const QString& id);
    void editActive(const std::function<void(PlaybackProfile&)>& change);
    bool m_loop;
    bool m_consume;
    bool m_queueAdvances = true;
    bool m_backgroundTarget = false;
    bool m_closeToTray = true;
    bool m_confirmExit = true;
    bool m_onTop = false;
    bool m_restoreSession = true;
    bool m_configHistory = true;
    bool m_perSheet = false;
    QString m_newSheetDefaults;
    int m_batch = 0;
    bool m_pendingSave = false;
    QString m_targetExe, m_targetTitle, m_lastSheet;
};
