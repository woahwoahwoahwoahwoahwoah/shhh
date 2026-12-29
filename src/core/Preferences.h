#pragma once
#include <QJsonObject>
#include <QStringList>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>
#include <functional>

struct PlaybackProfile {
    QString id;
    QString name;
    int holdMs = 30;
    int repeat = 1;
    int runSpacingMs = 100;
    bool builtin = false;
};

struct KeyRepeater {
    enum class Hold { Off, NextNote, SameNote };
    bool enabled = false;
    Hold hold = Hold::NextNote;
    int initialDelayMs = 350;
    int intervalMs = 120;
    int maxDurationMs = 0;
    QList<quint32> keys;
    bool bracket = true;
};

struct NaturalPlaying {
    enum Miss { Skip, WrongKey, Either };
    bool enabled = false;
    int missPercent = 2;
    Miss miss = Either;
    int hesitatePercent = 4;
    int hesitateMs = 250;
    int driftPercent = 4;
    int doublePercent = 0;
    bool difficultyMisses = false;
    int difficultyStrength = 50;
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

struct NaturalMode {
    enum class Wrong { Wait, MoveOn };
    bool ignoreCase = false;
    int chordWindowMs = 60;
    Wrong wrong = Wrong::Wait;
    bool extraWrong = false;
    bool allowSkip = true;
    int followAhead = 1;
    bool forceCase = false;
    bool chordCase = false;
    bool ignoreWrong = false;
    bool anyCaseMatches() const { return ignoreCase || forceCase; }
    struct Assist {
        enum Scope { Notes, Chords, Both };
        bool enabled = false;
        bool enforce = true;
        int strength = 50;
        int tolerance = 1;
        Scope scope = Both;
        bool partial = true;
        bool missed = true;
        int intensity = 100;
        bool anyKey = true;
        bool ownKeys = true;
    } assist;
    bool showWrong = true;
    bool showDone = true;
    bool showAssist = true;
    bool showInput = true;
    QJsonObject toJson() const;
    static NaturalMode fromJson(const QJsonObject& o);
    bool operator==(const NaturalMode& o) const { return toJson() == o.toJson(); }
};

struct AnyKeyInput {
    enum class KeySet { Piano, Letters, Custom };
    bool enabled = false;
    KeySet keys = KeySet::Piano;
    QString custom;
    int chordWindowMs = 60;
    bool needAll = false;
    QJsonObject toJson() const;
    static AnyKeyInput fromJson(const QJsonObject& o);
    bool operator==(const AnyKeyInput& o) const { return toJson() == o.toJson(); }
    static QStringList keySetNames() { return {"Piano keys", "Letters", "Your own keys"}; }
};

class Preferences : public QObject {
    Q_OBJECT
public:
    enum class Action { Trigger, Restart, Repeat, Previous, Pause, Start };
    static constexpr int kActionCount = 6;
    static QString actionName(Action a);
    enum class PlaybackMode { Manual, Automatic, Natural };
    static QString modeKey(PlaybackMode m);
    static int modeIndex(PlaybackMode m) { return m == PlaybackMode::Automatic ? 0 : m == PlaybackMode::Manual ? 1 : 2; }
    static PlaybackMode modeAt(int i) { return i <= 0 ? PlaybackMode::Automatic : i == 1 ? PlaybackMode::Manual : PlaybackMode::Natural; }
    static PlaybackMode modeFromKey(const QString& key);
    static QString modeName(PlaybackMode m);
    enum class DetailLevel { Basic, Advanced, Expert };
    enum class TargetMode { SystemWide, Window };

    static Preferences& instance();
    static constexpr int kMaxKeys = 3;

    const QList<quint32>& keys(Action a) const { return m_keys[int(a)]; }
    bool isTrigger(quint32 vk) const { return m_keys[0].contains(vk); }
    bool isRestart(quint32 vk) const { return m_keys[1].contains(vk); }
    bool isBound(Action a, quint32 vk) const { return m_keys[int(a)].contains(vk); }
    bool isAnyBound(quint32 vk) const;
    QString keyNames(Action a, const QString& separator = QStringLiteral(" or ")) const;
    QString addKey(Action a, quint32 vk);
    QString replaceKey(Action a, int index, quint32 vk);
    QString removeKey(Action a, int index);
    QString setAllKeys(const QVector<QList<quint32>>& keys);

    TargetMode targetMode() const { return m_mode; }
    QString targetExe() const { return m_targetExe; }
    QString targetTitle() const { return m_targetTitle; }
    void setTargetMode(TargetMode mode);
    void setTarget(const QString& exe, const QString& title);

    static constexpr int kTransposeMin = -24, kTransposeMax = 24;
    static constexpr int kOctaveMin = -4, kOctaveMax = 4;
    int transpose() const { return m_transpose; }
    int octave() const { return m_octave; }
    int pitchShift() const { return m_transpose + 12 * m_octave; }
    void setTranspose(int semitones);
    void setOctave(int octaves);

    QVector<PlaybackProfile> profiles() const;
    PlaybackProfile activeProfile() const;
    QString activeProfileId() const { return m_activeProfile; }
    void setActiveProfile(const QString& id);
    QString createProfile(const QString& name, const PlaybackProfile& from);
    bool updateProfile(const PlaybackProfile& profile, QString* error = nullptr);
    bool removeProfile(const QString& id);
    QString uniqueProfileName(const QString& base) const;

    int holdMs() const { return activeProfile().holdMs; }
    int repeat() const { return activeProfile().repeat; }
    int runSpacingMs() const { return activeProfile().runSpacingMs; }
    bool loop() const { return m_loop; }
    bool consumeTrigger() const { return m_consume; }
    bool confirmSwitch() const { return m_confirmSwitch; }
    void setConfirmSwitch(bool on);
    QString lastSheet() const { return m_lastSheet; }
    bool closeToTray() const { return m_closeToTray; }
    void setCloseToTray(bool on);
    bool confirmExit() const { return m_confirmExit; }
    void setConfirmExit(bool on);
    void setHoldMs(int ms);
    void setRepeat(int times);
    void setRunSpacingMs(int ms);

    QString startPage() const { return m_startPage; }
    void setStartPage(const QString& page);
    QString lastPage() const { return m_lastPage; }
    void setLastPage(const QString& page);
    bool reopenLastSheet() const { return m_reopenLast; }
    void setReopenLastSheet(bool on);
    PlaybackMode playbackMode() const { return m_playbackMode; }
    void setPlaybackMode(PlaybackMode m);
    DetailLevel detailLevel() const { return m_detail; }
    void setDetailLevel(DetailLevel d);
    static constexpr int kSpeedMin = 25, kSpeedMax = 400;
    int speedPercent() const { return m_speed; }
    void setSpeedPercent(int percent);
    const KeyRepeater& keyRepeater() const { return m_repeater; }
    void setKeyRepeater(const KeyRepeater& r);
    bool repeatsOnHold(quint32 vk) const;
    bool repeaterIsNew() const { return m_repeaterNew; }
    bool originalTiming() const { return m_original; }
    void setOriginalTiming(bool on);
    bool originalTimingChosen() const { return m_originalChosen; }
    bool previousPlays() const { return m_previousPlays; }
    void setPreviousPlays(bool on);
    bool holdNote() const { return m_holdNote; }
    void setHoldNote(bool on);
    bool holdNoteKeepsLength() const { return m_holdKeepLength; }
    void setHoldNoteKeepsLength(bool on);
    bool pauseKeyStarts() const { return m_pauseKeyStarts; }
    void setPauseKeyStarts(bool on);
    bool holdToRun() const { return m_holdToRun; }
    void setHoldToRun(bool on);
    bool manualHoldToPlay() const { return m_manualHoldToPlay; }
    void setManualHoldToPlay(bool on);
    bool holdToPlay(PlaybackMode mode) const {
        return mode == PlaybackMode::Automatic ? m_holdToRun : mode == PlaybackMode::Manual && m_manualHoldToPlay;
    }
    bool instantPress() const { return m_instantPress; }
    void setInstantPress(bool on);
    const NaturalPlaying& natural() const { return m_natural; }
    void setNatural(const NaturalPlaying& n);
    const NaturalMode& naturalMode() const { return m_naturalMode; }
    void setNaturalMode(const NaturalMode& n);
    const AnyKeyInput& anyKeys() const { return m_anyKeys; }
    void setAnyKeys(const AnyKeyInput& a);
    bool autoScheduling() const { return m_autoScheduling; }
    void setAutoScheduling(bool on);
    bool autoResume() const { return m_autoResume; }
    void setAutoResume(bool on);
    int autoCountdownSec() const { return m_autoCountdown; }
    void setAutoCountdownSec(int seconds);
    bool keepInRange() const { return m_keepInRange; }
    bool foldsInRange() const { return m_keepInRange || m_smartTranspose; }
    void setKeepInRange(bool on);
    bool chordKeyLengths() const { return m_chordKeyLengths; }
    void setChordKeyLengths(bool on);
    bool noDoubles() const { return m_noDoubles; }
    void setNoDoubles(bool on);
    bool simulateSustain() const { return m_sustain; }
    void setSimulateSustain(bool on);
    int sustainCutoffMs() const { return m_sustainCutoffMs; }
    void setSustainCutoffMs(int ms);
    static constexpr int kSustainMinMs = 100, kSustainMaxMs = 30000;
    enum class SustainMode { Pedal, Always, Toggle };
    SustainMode sustainMode() const { return m_sustainMode; }
    void setSustainMode(SustainMode m);
    static QString sustainModeName(SustainMode m);
    static QString sustainModeKey(SustainMode m);
    static SustainMode sustainModeFromKey(const QString& key);
    static QStringList sustainModeNames();
    bool sustainInverted() const { return m_sustainInverted; }
    void setSustainInverted(bool on);
    quint32 pedalKey() const { return m_pedalKey; }
    void setPedalKey(quint32 vk);
    bool fullKeyboard() const { return m_fullKeyboard; }
    void setFullKeyboard(bool on);
    QJsonObject velocity() const { return m_velocity; }
    void setVelocity(const QJsonObject& v);
    bool keepMidiPlaying() const { return m_keepMidiPlaying; }
    void setKeepMidiPlaying(bool on);
    bool smartTranspose() const { return m_smartTranspose; }
    void setSmartTranspose(bool on);
    bool checkUpdates() const { return m_checkUpdates; }
    void setCheckUpdates(bool on);
    QString skippedUpdate() const { return m_skippedUpdate; }
    void setSkippedUpdate(const QString& version);
    bool installUpdates() const { return m_installUpdates; }
    void setInstallUpdates(bool on);
    bool onboarded() const { return m_onboarded; }
    void setOnboarded(bool on);
    bool historyEnabled() const { return m_historyOn; }
    void setHistoryEnabled(bool on);
    int historyRetentionDays() const { return m_historyDays; }
    void setHistoryRetentionDays(int days);
    static QList<int> historyRetentionChoices() { return {0, 7, 30, 90, 180, 365}; }
    const QStringList& queue() const { return m_queue; }
    void setQueue(const QStringList& ids);
    bool queueAdvances() const { return m_queueAdvances; }
    void setQueueAdvances(bool on);
    static constexpr int kStartDelayMax = 3600;
    int startDelaySec() const { return m_startDelay; }
    void setStartDelaySec(int seconds);
    bool autoSave() const { return m_autoSave; }
    void setAutoSave(bool on);
    void setLoop(bool on);
    void setConsumeTrigger(bool on);
    void setLastSheet(const QString& id);
    void resetPlayback();

    bool alwaysOnTop() const { return m_onTop; }
    void setAlwaysOnTop(bool on);
    bool restoreSession() const { return m_restoreSession; }
    void setRestoreSession(bool on);
    bool configHistory() const { return m_configHistory; }
    void setConfigHistory(bool on);
    bool perSheetConfig() const { return m_perSheet; }
    void setPerSheetConfig(bool on);
    QString newSheetDefaults() const { return m_newSheetDefaults; }
    void setNewSheetDefaults(const QString& value);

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
    bool m_noDoubles = false, m_sustain = false, m_fullKeyboard = false;
    int m_sustainCutoffMs = 4000;
    SustainMode m_sustainMode = SustainMode::Pedal;
    bool m_sustainInverted = false;
    quint32 m_pedalKey = 0x20;
    QJsonObject m_velocity;
    bool m_keepMidiPlaying = true, m_smartTranspose = false;
    bool m_checkUpdates = true, m_installUpdates = false, m_onboarded = false;
    QString m_skippedUpdate;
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
    bool m_confirmSwitch = true;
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
