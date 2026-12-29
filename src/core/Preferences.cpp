#include "Preferences.h"
#include "Keys.h"
#include "Paths.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <QUuid>
#include <algorithm>

namespace {
constexpr int kDefaultHold = 30;
constexpr int kMaxBindings = Preferences::kMaxKeys;

const char* const kListKeys[] = {"keys/triggerList", "keys/restartList", "keys/repeatList", "keys/previousList", "keys/pauseList", "keys/startList"};
const char* const kLegacyKeys[] = {"keys/trigger", "keys/restart", "", "", "", ""};
constexpr int kConfigVersion = 3;

QList<quint32> readKeys(QSettings& s, const char* listKey, const char* legacyKey, quint32 fallback) {
    QList<quint32> out;
    if (s.contains(listKey)) {
        for (const QString& v : s.value(listKey).toString().split(',', Qt::SkipEmptyParts)) {
            bool ok = false;
            const quint32 vk = v.trimmed().toUInt(&ok);
            if (ok && Keys::validate(vk).isEmpty() && !out.contains(vk)) out << vk;
        }
    } else if (s.contains(legacyKey)) {
        const quint32 vk = s.value(legacyKey).toUInt();
        if (vk != Keys::kNone && Keys::validate(vk).isEmpty()) out << vk;
    } else if (fallback != Keys::kNone) {
        out << fallback;
    }
    return out.mid(0, kMaxBindings);
}

QVector<PlaybackProfile> builtinProfiles() {
    return {{"normal", "Normal", 30, 1, 100, true},
            {"slow", "Slow", 60, 1, 170, true},
            {"fast", "Fast", 20, 1, 60, true}};
}

PlaybackProfile clampProfile(PlaybackProfile p) {
    p.name = p.name.simplified().left(40);
    p.holdMs = std::clamp(p.holdMs, 5, 500);
    p.repeat = std::clamp(p.repeat, 1, 10);
    p.runSpacingMs = std::clamp(p.runSpacingMs, 20, 1000);
    return p;
}

QString joinKeys(const QList<quint32>& keys) {
    QStringList parts;
    for (quint32 vk : keys) parts << QString::number(vk);
    return parts.join(',');
}
}

Preferences& Preferences::instance() {
    static Preferences p;
    return p;
}

Preferences::Preferences() {
    QSettings& s = Paths::settings();
    const quint32 defaults[] = {Keys::kDefaultTrigger, Keys::kDefaultRestart, Keys::kRepeat, Keys::kPrevious, Keys::kPause, Keys::kStart};
    const int savedVersion = s.value("config/version", 0).toInt();
    for (int a = 0; a < kActionCount; ++a) {
        m_keys[a] = readKeys(s, kListKeys[a], kLegacyKeys[a], defaults[a]);
        for (int b = 0; b < a; ++b)
            m_keys[a].removeIf([this, b](quint32 vk) { return m_keys[b].contains(vk); });
    }
    if (m_keys[0].isEmpty()) m_keys[0] << Keys::kDefaultTrigger;
    if (savedVersion < 3 && m_keys[0] == QList<quint32>{Keys::kDefaultTrigger} && !isAnyBound(Keys::kMinus))
        m_keys[0] << Keys::kMinus;
    if (!s.contains("config/version") && !s.contains(kListKeys[0]) && !isAnyBound(Keys::kMinus) && m_keys[0].size() < kMaxBindings
        && !m_keys[0].contains(Keys::kMinus))
        m_keys[0] << Keys::kMinus;
    m_playbackMode = modeFromKey(s.value("playback/mode", "automatic").toString());
    m_detail = DetailLevel(std::clamp(s.value("ui/detailLevel", 0).toInt(), 0, 2));
    m_speed = std::clamp(s.value("playback/speed", 100).toInt(), kSpeedMin, kSpeedMax);
    m_repeaterNew = !s.contains("repeater/enabled");
    m_repeater.enabled = s.value("repeater/enabled", false).toBool();
    m_repeater.hold = KeyRepeater::Hold(std::clamp(s.value("repeater/hold", 1).toInt(), 0, 2));
    m_repeater.initialDelayMs = std::clamp(s.value("repeater/initialDelayMs", 350).toInt(), 0, 5000);
    m_repeater.intervalMs = std::clamp(s.value("repeater/intervalMs", 120).toInt(), 20, 5000);
    m_repeater.maxDurationMs = std::clamp(s.value("repeater/maxDurationMs", 0).toInt(), 0, 600000);
    m_repeater.bracket = s.value("repeater/bracket", true).toBool();
    for (const QString& v : s.value("repeater/keys").toString().split(',', Qt::SkipEmptyParts))
        if (const quint32 vk = v.toUInt(); vk && isTrigger(vk) && !m_repeater.keys.contains(vk)) m_repeater.keys << vk;
    m_previousPlays = s.value("keys/previousPlays", true).toBool();
    m_originalChosen = s.value("playback/originalChosen", false).toBool();
    m_original = m_originalChosen ? s.value("playback/original", true).toBool() : true;
    m_holdNote = s.value("keys/holdNote", true).toBool();
    m_holdKeepLength = s.value("keys/holdNoteKeepsLength", false).toBool();
    m_pauseKeyStarts = s.value("playback/pauseKeyStarts", false).toBool();
    m_holdToRun = s.value("playback/holdToRun", false).toBool();
    m_manualHoldToPlay = s.value("playback/manualHoldToPlay", false).toBool();
    m_instantPress = s.value("playback/instantPress", false).toBool();
    m_autoScheduling = s.value("playback/autoScheduling", true).toBool();
    m_autoResume = s.value("playback/autoResume", true).toBool();
    if (s.value("playback/schedulingVersion", 1).toInt() < 2) m_autoScheduling = true;
    m_natural = NaturalPlaying::fromJson(QJsonDocument::fromJson(s.value("humanizer/natural").toByteArray()).object());
    m_naturalMode = NaturalMode::fromJson(QJsonDocument::fromJson(s.value("natural/mode").toByteArray()).object());
    m_anyKeys = AnyKeyInput::fromJson(QJsonDocument::fromJson(s.value("input/anyKeys").toByteArray()).object());
    m_autoCountdown = std::clamp(s.value("playback/autoCountdown", 3).toInt(), 0, 10);
    m_keepInRange = s.value("pitch/keepInRange", true).toBool();
    m_chordKeyLengths = s.value("playback/chordKeyLengths", true).toBool();
    m_noDoubles = s.value("playback/noDoubles", false).toBool();
    m_sustain = s.value("playback/sustain", false).toBool();
    m_sustainCutoffMs = std::clamp(s.value("playback/sustainCutoffMs", 4000).toInt(), kSustainMinMs, kSustainMaxMs);
    m_sustainMode = sustainModeFromKey(s.value("playback/sustainMode").toString());
    m_sustainInverted = s.value("playback/sustainInverted", false).toBool();
    m_pedalKey = s.value("playback/pedalKey", Keys::kSpace).toUInt();
    if (m_pedalKey > 255) m_pedalKey = Keys::kSpace;
    m_fullKeyboard = s.value("midi/keys88", false).toBool();
    m_velocity = QJsonDocument::fromJson(s.value("midi/velocity").toByteArray()).object();
    m_keepMidiPlaying = s.value("midi/keepPlaying", true).toBool();
    m_smartTranspose = s.value("pitch/smartTranspose", false).toBool();
    m_checkUpdates = s.value("updates/check", true).toBool();
    m_installUpdates = s.value("updates/install", false).toBool();
    m_skippedUpdate = s.value("updates/skip").toString();
    m_onboarded = s.value("onboarding/done", s.contains("playback/mode")).toBool();
    m_historyOn = s.value("history/enabled", true).toBool();
    m_historyDays = s.value("history/retentionDays", 0).toInt();
    if (!historyRetentionChoices().contains(m_historyDays)) m_historyDays = 0;
    m_queue = s.value("playback/queue").toString().split(',', Qt::SkipEmptyParts);
    m_queueAdvances = s.value("playback/queueAdvances", true).toBool();
    m_startDelay = std::clamp(s.value("playback/startDelay", 0).toInt(), 0, kStartDelayMax);
    m_mode = s.value("target/mode", "system") == QStringLiteral("window") ? TargetMode::Window : TargetMode::SystemWide;
    m_transpose = std::clamp(s.value("pitch/transpose", 0).toInt(), kTransposeMin, kTransposeMax);
    m_octave = std::clamp(s.value("pitch/octave", 0).toInt(), kOctaveMin, kOctaveMax);
    for (const QJsonValue& v : QJsonDocument::fromJson(s.value("profiles/custom").toByteArray()).array()) {
        const QJsonObject o = v.toObject();
        PlaybackProfile p{o.value("id").toString(), o.value("name").toString(), o.value("holdMs").toInt(kDefaultHold),
                          o.value("repeat").toInt(1), o.value("runSpacingMs").toInt(100), false};
        p = clampProfile(p);
        if (!p.id.isEmpty() && !p.name.isEmpty()) m_custom << p;
    }
    m_activeProfile = s.value("profiles/active").toString();
    if (m_activeProfile.isEmpty()) {
        const int hold = std::clamp(s.value("playback/holdMs", kDefaultHold).toInt(), 5, 500);
        const int repeat = std::clamp(s.value("playback/repeat", 1).toInt(), 1, 10);
        m_activeProfile = "normal";
        if (hold != kDefaultHold || repeat != 1) {
            m_custom << PlaybackProfile{"custom-" + QUuid::createUuid().toString(QUuid::Id128).left(8), "My settings", hold, repeat, 100, false};
            m_activeProfile = m_custom.last().id;
        }
    }
    bool known = false;
    for (const auto& p : profiles()) known |= p.id == m_activeProfile;
    if (!known) m_activeProfile = "normal";
    m_startPage = s.value("startup/page", "dashboard").toString();
    if (!QStringList{"dashboard", "autoplayer", "sheets", "last"}.contains(m_startPage)) m_startPage = "dashboard";
    m_lastPage = s.value("startup/lastPage", "dashboard").toString();
    m_reopenLast = s.value("startup/reopenLastSheet", true).toBool();
    m_autoSave = s.value("editor/autoSave", true).toBool();
    m_loop = s.value("playback/loop", false).toBool();
    m_consume = s.value("keys/consumeTrigger", true).toBool();
    s.remove("target/background");
    m_confirmSwitch = s.value("playback/confirmSwitch", true).toBool();
    m_targetExe = s.value("target/exe").toString();
    m_targetTitle = s.value("target/title").toString();
    m_lastSheet = s.value("sheets/last").toString();
    m_closeToTray = s.value("window/closeToTray", true).toBool();
    m_confirmExit = s.value("window/confirmExit", true).toBool();
    m_onTop = s.value("window/alwaysOnTop", false).toBool();
    m_restoreSession = s.value("workspace/restoreSession", true).toBool();
    m_configHistory = s.value("config/history", true).toBool();
    m_perSheet = s.value("config/perSheet", false).toBool();
    m_newSheetDefaults = s.value("config/newSheetDefaults").toString();
}

void Preferences::endBatch() {
    if (m_batch > 0 && --m_batch == 0 && m_pendingSave) save();
}

void Preferences::save() {
    if (m_batch > 0) { m_pendingSave = true; return; }
    m_pendingSave = false;
    QSettings& s = Paths::settings();
    m_repeater.keys.removeIf([this](quint32 vk) { return !isTrigger(vk); });
    for (int a = 0; a < kActionCount; ++a) s.setValue(kListKeys[a], joinKeys(m_keys[a]));
    s.setValue("config/version", kConfigVersion);
    s.setValue("playback/mode", modeKey(m_playbackMode));
    s.setValue("ui/detailLevel", int(m_detail));
    s.setValue("playback/speed", m_speed);
    s.setValue("repeater/enabled", m_repeater.enabled);
    s.setValue("repeater/hold", int(m_repeater.hold));
    s.setValue("repeater/initialDelayMs", m_repeater.initialDelayMs);
    s.setValue("repeater/intervalMs", m_repeater.intervalMs);
    s.setValue("repeater/maxDurationMs", m_repeater.maxDurationMs);
    s.setValue("repeater/bracket", m_repeater.bracket);
    s.setValue("repeater/keys", joinKeys(m_repeater.keys));
    s.setValue("keys/previousPlays", m_previousPlays);
    s.setValue("playback/original", m_original);
    s.setValue("playback/originalChosen", m_originalChosen);
    s.setValue("keys/holdNote", m_holdNote);
    s.setValue("keys/holdNoteKeepsLength", m_holdKeepLength);
    s.setValue("playback/pauseKeyStarts", m_pauseKeyStarts);
    s.setValue("playback/holdToRun", m_holdToRun);
    s.setValue("playback/manualHoldToPlay", m_manualHoldToPlay);
    s.setValue("playback/instantPress", m_instantPress);
    s.setValue("playback/autoScheduling", m_autoScheduling);
    s.setValue("playback/autoResume", m_autoResume);
    s.setValue("playback/schedulingVersion", 2);
    s.setValue("humanizer/natural", QJsonDocument(m_natural.toJson()).toJson(QJsonDocument::Compact));
    s.setValue("natural/mode", QJsonDocument(m_naturalMode.toJson()).toJson(QJsonDocument::Compact));
    s.setValue("input/anyKeys", QJsonDocument(m_anyKeys.toJson()).toJson(QJsonDocument::Compact));
    s.setValue("playback/autoCountdown", m_autoCountdown);
    s.setValue("pitch/keepInRange", m_keepInRange);
    s.setValue("playback/chordKeyLengths", m_chordKeyLengths);
    s.setValue("playback/noDoubles", m_noDoubles);
    s.setValue("playback/sustain", m_sustain);
    s.setValue("playback/sustainCutoffMs", m_sustainCutoffMs);
    s.setValue("playback/sustainMode", sustainModeKey(m_sustainMode));
    s.setValue("playback/sustainInverted", m_sustainInverted);
    s.setValue("playback/pedalKey", m_pedalKey);
    s.setValue("midi/keys88", m_fullKeyboard);
    s.setValue("midi/velocity", QJsonDocument(m_velocity).toJson(QJsonDocument::Compact));
    s.setValue("midi/keepPlaying", m_keepMidiPlaying);
    s.setValue("pitch/smartTranspose", m_smartTranspose);
    s.remove("midi/smartTranspose");
    s.remove("midi/outputDelayMs");
    s.remove("midi/inputMinVelocity");
    s.remove("midi/inputGuardMs");
    s.setValue("updates/check", m_checkUpdates);
    s.setValue("updates/install", m_installUpdates);
    s.setValue("updates/skip", m_skippedUpdate);
    s.setValue("onboarding/done", m_onboarded);
    s.setValue("history/enabled", m_historyOn);
    s.setValue("history/retentionDays", m_historyDays);
    s.setValue("playback/queue", m_queue.join(','));
    s.setValue("playback/queueAdvances", m_queueAdvances);
    s.setValue("playback/startDelay", m_startDelay);
    s.remove("keys/trigger");
    s.remove("keys/restart");
    s.setValue("keys/consumeTrigger", m_consume);
    s.setValue("playback/confirmSwitch", m_confirmSwitch);
    s.setValue("target/mode", m_mode == TargetMode::Window ? "window" : "system");
    s.setValue("target/exe", m_targetExe);
    s.setValue("target/title", m_targetTitle);
    s.setValue("pitch/transpose", m_transpose);
    s.setValue("pitch/octave", m_octave);
    QJsonArray custom;
    for (const auto& p : m_custom)
        custom.append(QJsonObject{{"id", p.id}, {"name", p.name}, {"holdMs", p.holdMs}, {"repeat", p.repeat},
                                  {"runSpacingMs", p.runSpacingMs}});
    s.setValue("profiles/custom", QJsonDocument(custom).toJson(QJsonDocument::Compact));
    s.setValue("profiles/active", m_activeProfile);
    s.remove("playback/holdMs");
    s.remove("playback/repeat");
    s.setValue("startup/page", m_startPage);
    s.setValue("startup/lastPage", m_lastPage);
    s.setValue("startup/reopenLastSheet", m_reopenLast);
    s.setValue("editor/autoSave", m_autoSave);
    s.setValue("playback/loop", m_loop);
    s.setValue("sheets/last", m_lastSheet);
    s.setValue("window/closeToTray", m_closeToTray);
    s.setValue("window/confirmExit", m_confirmExit);
    s.setValue("window/alwaysOnTop", m_onTop);
    s.setValue("workspace/restoreSession", m_restoreSession);
    s.setValue("config/history", m_configHistory);
    s.setValue("config/perSheet", m_perSheet);
    s.setValue("config/newSheetDefaults", m_newSheetDefaults);
    s.sync();
    emit changed();
}

QString Preferences::actionName(Action a) {
    switch (a) {
    case Action::Trigger: return QStringLiteral("Trigger");
    case Action::Restart: return QStringLiteral("Restart");
    case Action::Repeat: return QStringLiteral("Repeat note");
    case Action::Previous: return QStringLiteral("Previous note");
    case Action::Pause: return QStringLiteral("Pause / resume");
    case Action::Start: return QStringLiteral("Start / Stop Autoplayer");
    }
    return {};
}

bool Preferences::isAnyBound(quint32 vk) const {
    for (const auto& l : m_keys) if (l.contains(vk)) return true;
    return false;
}

void Preferences::setPlaybackMode(PlaybackMode m) { if (m != m_playbackMode) { m_playbackMode = m; save(); } }

QString Preferences::modeKey(PlaybackMode m) {
    switch (m) {
    case PlaybackMode::Automatic: return QStringLiteral("automatic");
    case PlaybackMode::Natural: return QStringLiteral("natural");
    case PlaybackMode::Manual: break;
    }
    return QStringLiteral("manual");
}

Preferences::PlaybackMode Preferences::modeFromKey(const QString& key) {
    if (key == QLatin1String("automatic")) return PlaybackMode::Automatic;
    if (key == QLatin1String("natural")) return PlaybackMode::Natural;
    return PlaybackMode::Manual;
}

QString Preferences::modeName(PlaybackMode m) {
    switch (m) {
    case PlaybackMode::Automatic: return QStringLiteral("Automatic");
    case PlaybackMode::Natural: return QStringLiteral("Natural");
    case PlaybackMode::Manual: break;
    }
    return QStringLiteral("Manual");
}
void Preferences::setDetailLevel(DetailLevel d) { if (d != m_detail) { m_detail = d; save(); } }

void Preferences::setSpeedPercent(int percent) {
    percent = std::clamp(percent, kSpeedMin, kSpeedMax);
    if (percent != m_speed) { m_speed = percent; save(); }
}

void Preferences::setKeyRepeater(const KeyRepeater& r) {
    KeyRepeater c = r;
    c.initialDelayMs = std::clamp(c.initialDelayMs, 0, 5000);
    c.intervalMs = std::clamp(c.intervalMs, 20, 5000);
    c.maxDurationMs = std::clamp(c.maxDurationMs, 0, 600000);
    c.keys.removeIf([this](quint32 vk) { return !m_keys[0].contains(vk); });
    m_repeater = c;
    save();
}

void Preferences::setOriginalTiming(bool on) {
    if (on == m_original && m_originalChosen) return;
    m_original = on;
    m_originalChosen = true;
    save();
}

void Preferences::setPreviousPlays(bool on) { if (on != m_previousPlays) { m_previousPlays = on; save(); } }
void Preferences::setHoldNote(bool on) { if (on != m_holdNote) { m_holdNote = on; save(); } }
void Preferences::setHoldNoteKeepsLength(bool on) { if (on != m_holdKeepLength) { m_holdKeepLength = on; save(); } }
void Preferences::setPauseKeyStarts(bool on) { if (on != m_pauseKeyStarts) { m_pauseKeyStarts = on; save(); } }
void Preferences::setHoldToRun(bool on) { if (on != m_holdToRun) { m_holdToRun = on; save(); } }
void Preferences::setManualHoldToPlay(bool on) { if (on != m_manualHoldToPlay) { m_manualHoldToPlay = on; save(); } }
void Preferences::setInstantPress(bool on) { if (on != m_instantPress) { m_instantPress = on; save(); } }
QJsonObject NaturalPlaying::toJson() const {
    const QJsonObject m{{"enabled", manual.enabled}, {"missPercent", manual.missPercent}, {"miss", int(manual.miss)},
                        {"hesitatePercent", manual.hesitatePercent}, {"hesitateMs", manual.hesitateMs}, {"doublePercent", manual.doublePercent},
                        {"difficultyMisses", manual.difficultyMisses}, {"difficultyStrength", manual.difficultyStrength}};
    return {{"enabled", enabled}, {"missPercent", missPercent}, {"miss", int(miss)}, {"hesitatePercent", hesitatePercent},
            {"hesitateMs", hesitateMs}, {"driftPercent", driftPercent}, {"doublePercent", doublePercent},
            {"difficultyMisses", difficultyMisses}, {"difficultyStrength", difficultyStrength}, {"manual", m}};
}

NaturalPlaying NaturalPlaying::fromJson(const QJsonObject& o) {
    NaturalPlaying n;
    n.enabled = o.value("enabled").toBool(false);
    n.missPercent = std::clamp(o.value("missPercent").toInt(2), 0, 20);
    n.miss = Miss(std::clamp(o.value("miss").toInt(int(Either)), 0, 2));
    n.hesitatePercent = std::clamp(o.value("hesitatePercent").toInt(4), 0, 30);
    n.hesitateMs = std::clamp(o.value("hesitateMs").toInt(250), 20, 3000);
    n.driftPercent = std::clamp(o.value("driftPercent").toInt(4), 0, 20);
    n.doublePercent = std::clamp(o.value("doublePercent").toInt(0), 0, 10);
    n.difficultyMisses = o.value("difficultyMisses").toBool(false);
    n.difficultyStrength = std::clamp(o.value("difficultyStrength").toInt(50), 0, 100);
    const bool earlier = !o.contains("manual");
    const QJsonObject m = earlier ? o : o.value("manual").toObject();
    n.manual.enabled = earlier ? n.enabled && o.value("manualToo").toBool(true) : m.value("enabled").toBool(false);
    n.manual.missPercent = std::clamp(m.value("missPercent").toInt(2), 0, 20);
    n.manual.miss = Miss(std::clamp(m.value("miss").toInt(int(Either)), 0, 2));
    n.manual.hesitatePercent = std::clamp(m.value("hesitatePercent").toInt(4), 0, 30);
    n.manual.hesitateMs = std::clamp(m.value("hesitateMs").toInt(250), 20, 3000);
    n.manual.doublePercent = std::clamp(m.value("doublePercent").toInt(0), 0, 10);
    n.manual.difficultyMisses = m.value("difficultyMisses").toBool(false);
    n.manual.difficultyStrength = std::clamp(m.value("difficultyStrength").toInt(50), 0, 100);
    return n;
}

QStringList NaturalPlaying::missNames() { return {"Nothing plays", "A key next to it plays", "Either"}; }

QJsonObject NaturalMode::toJson() const {
    const QJsonObject a{{"enabled", assist.enabled}, {"strength", assist.strength}, {"tolerance", assist.tolerance},
                        {"scope", int(assist.scope)}, {"partial", assist.partial}, {"missed", assist.missed},
                        {"intensity", assist.intensity}, {"anyKey", assist.anyKey}, {"ownKeys", assist.ownKeys}, {"enforce", assist.enforce}};
    return {{"ignoreCase", ignoreCase}, {"chordWindowMs", chordWindowMs}, {"wrong", wrong == Wrong::MoveOn ? "moveOn" : "wait"},
            {"extraWrong", extraWrong}, {"allowSkip", allowSkip}, {"followAhead", followAhead}, {"forceCase", forceCase},
            {"chordCase", chordCase}, {"ignoreWrong", ignoreWrong}, {"assist", a},
            {"showWrong", showWrong}, {"showDone", showDone}, {"showAssist", showAssist}, {"showInput", showInput}};
}

NaturalMode NaturalMode::fromJson(const QJsonObject& o) {
    NaturalMode n;
    n.ignoreCase = o.value("ignoreCase").toBool(false);
    n.chordWindowMs = std::clamp(o.value("chordWindowMs").toInt(60), 20, 400);
    n.wrong = o.value("wrong").toString() == QLatin1String("moveOn") ? Wrong::MoveOn : Wrong::Wait;
    n.extraWrong = o.value("extraWrong").toBool(false);
    n.allowSkip = o.value("allowSkip").toBool(true);
    n.followAhead = std::clamp(o.value("followAhead").toInt(1), 0, 3);
    n.forceCase = o.value("forceCase").toBool(false);
    n.chordCase = o.value("chordCase").toBool(false);
    n.ignoreWrong = o.value("ignoreWrong").toBool(false);
    const QJsonObject a = o.value("assist").toObject();
    n.assist.enabled = a.value("enabled").toBool(false);
    n.assist.strength = std::clamp(a.value("strength").toInt(50), 10, 100);
    n.assist.tolerance = std::clamp(a.value("tolerance").toInt(1), 0, 3);
    n.assist.scope = Assist::Scope(std::clamp(a.value("scope").toInt(int(Assist::Both)), 0, 2));
    n.assist.partial = a.value("partial").toBool(true);
    n.assist.missed = a.value("missed").toBool(true);
    n.assist.intensity = std::clamp(a.value("intensity").toInt(100), 25, 100);
    n.assist.anyKey = a.value("anyKey").toBool(true);
    n.assist.ownKeys = a.value("ownKeys").toBool(true);
    n.assist.enforce = a.value("enforce").toBool(true);
    n.showWrong = o.value("showWrong").toBool(true);
    n.showDone = o.value("showDone").toBool(true);
    n.showAssist = o.value("showAssist").toBool(true);
    n.showInput = o.value("showInput").toBool(true);
    return n;
}

QJsonObject AnyKeyInput::toJson() const {
    return {{"enabled", enabled}, {"keys", keys == KeySet::Letters ? "letters" : keys == KeySet::Custom ? "custom" : "piano"},
            {"custom", custom}, {"chordWindowMs", chordWindowMs}, {"needAll", needAll}};
}

AnyKeyInput AnyKeyInput::fromJson(const QJsonObject& o) {
    AnyKeyInput a;
    a.enabled = o.value("enabled").toBool(false);
    const QString k = o.value("keys").toString();
    a.keys = k == QLatin1String("letters") ? KeySet::Letters : k == QLatin1String("custom") ? KeySet::Custom : KeySet::Piano;
    QString clean;
    for (const QChar c : o.value("custom").toString().left(64)) {
        const QChar l = c.toLower();
        if (!l.isSpace() && !clean.contains(l)) clean += l;
    }
    a.custom = clean;
    a.chordWindowMs = std::clamp(o.value("chordWindowMs").toInt(60), 20, 400);
    a.needAll = o.value("needAll").toBool(false);
    return a;
}

void Preferences::setNaturalMode(const NaturalMode& n) {
    const NaturalMode clean = NaturalMode::fromJson(n.toJson());
    if (clean == m_naturalMode) return;
    m_naturalMode = clean;
    save();
}

void Preferences::setAnyKeys(const AnyKeyInput& a) {
    const AnyKeyInput clean = AnyKeyInput::fromJson(a.toJson());
    if (clean == m_anyKeys) return;
    m_anyKeys = clean;
    save();
}

void Preferences::setNatural(const NaturalPlaying& n) {
    const NaturalPlaying clean = NaturalPlaying::fromJson(n.toJson());
    if (clean == m_natural) return;
    m_natural = clean;
    save();
}

void Preferences::setAutoScheduling(bool on) { if (on != m_autoScheduling) { m_autoScheduling = on; save(); } }
void Preferences::setAutoResume(bool on) { if (on != m_autoResume) { m_autoResume = on; save(); } }
void Preferences::setAutoCountdownSec(int seconds) {
    seconds = std::clamp(seconds, 0, 10);
    if (seconds != m_autoCountdown) { m_autoCountdown = seconds; save(); }
}
void Preferences::setKeepInRange(bool on) { if (on != m_keepInRange) { m_keepInRange = on; save(); } }
void Preferences::setChordKeyLengths(bool on) { if (on != m_chordKeyLengths) { m_chordKeyLengths = on; save(); } }
void Preferences::setNoDoubles(bool on) { if (on != m_noDoubles) { m_noDoubles = on; save(); } }
void Preferences::setSimulateSustain(bool on) { if (on != m_sustain) { m_sustain = on; save(); } }
void Preferences::setSustainCutoffMs(int ms) {
    ms = std::clamp(ms, kSustainMinMs, kSustainMaxMs);
    if (ms != m_sustainCutoffMs) { m_sustainCutoffMs = ms; save(); }
}
void Preferences::setSustainMode(SustainMode m) { if (m != m_sustainMode) { m_sustainMode = m; save(); } }
void Preferences::setSustainInverted(bool on) { if (on != m_sustainInverted) { m_sustainInverted = on; save(); } }
void Preferences::setPedalKey(quint32 vk) {
    if (vk > 255) return;
    if (vk != m_pedalKey) { m_pedalKey = vk; save(); }
}
QString Preferences::sustainModeName(SustainMode m) { return m == SustainMode::Toggle ? QStringLiteral("Toggle") : m == SustainMode::Always ? QStringLiteral("Always") : QStringLiteral("Pedal"); }
QString Preferences::sustainModeKey(SustainMode m) { return m == SustainMode::Toggle ? QStringLiteral("toggle") : m == SustainMode::Always ? QStringLiteral("always") : QStringLiteral("pedal"); }
Preferences::SustainMode Preferences::sustainModeFromKey(const QString& key) {
    return key == QLatin1String("toggle") ? SustainMode::Toggle : key == QLatin1String("always") ? SustainMode::Always : SustainMode::Pedal;
}
QStringList Preferences::sustainModeNames() { return {sustainModeName(SustainMode::Pedal), sustainModeName(SustainMode::Always), sustainModeName(SustainMode::Toggle)}; }
void Preferences::setFullKeyboard(bool on) { if (on != m_fullKeyboard) { m_fullKeyboard = on; save(); } }
void Preferences::setVelocity(const QJsonObject& v) { if (v != m_velocity) { m_velocity = v; save(); } }
void Preferences::setKeepMidiPlaying(bool on) { if (on != m_keepMidiPlaying) { m_keepMidiPlaying = on; save(); } }
void Preferences::setSmartTranspose(bool on) { if (on != m_smartTranspose) { m_smartTranspose = on; save(); } }
void Preferences::setCheckUpdates(bool on) { if (on != m_checkUpdates) { m_checkUpdates = on; save(); } }
void Preferences::setInstallUpdates(bool on) { if (on != m_installUpdates) { m_installUpdates = on; save(); } }
void Preferences::setSkippedUpdate(const QString& version) { if (version != m_skippedUpdate) { m_skippedUpdate = version; save(); } }
void Preferences::setOnboarded(bool on) { if (on != m_onboarded) { m_onboarded = on; save(); } }
void Preferences::setHistoryEnabled(bool on) { if (on != m_historyOn) { m_historyOn = on; save(); } }
void Preferences::setHistoryRetentionDays(int days) {
    if (!historyRetentionChoices().contains(days) || days == m_historyDays) return;
    m_historyDays = days;
    save();
}

void Preferences::setQueue(const QStringList& ids) {
    QStringList clean;
    for (const QString& id : ids)
        if (!id.isEmpty() && !id.contains(',')) clean << id;
    if (clean != m_queue) { m_queue = clean; save(); }
}

void Preferences::setStartDelaySec(int seconds) {
    seconds = std::clamp(seconds, 0, kStartDelayMax);
    if (seconds != m_startDelay) { m_startDelay = seconds; save(); }
}

bool Preferences::repeatsOnHold(quint32 vk) const {
    if (!m_repeater.enabled || m_repeater.hold == KeyRepeater::Hold::Off || !isTrigger(vk)) return false;
    return m_repeater.keys.isEmpty() || m_repeater.keys.contains(vk);
}

QString Preferences::keyNames(Action a, const QString& separator) const {
    QStringList names;
    for (quint32 vk : keys(a)) names << Keys::name(vk);
    return names.join(separator);
}

QString Preferences::checkFree(Action a, quint32 vk, int ignoreIndex) const {
    if (const QString err = Keys::validate(vk); !err.isEmpty()) return err;
    for (int o = 0; o < kActionCount; ++o) {
        const Action other = Action(o);
        const QList<quint32>& l = keys(other);
        for (int i = 0; i < l.size(); ++i) {
            if (l[i] != vk || (other == a && i == ignoreIndex)) continue;
            return other == a ? QStringLiteral("%1 is already a %2 key").arg(Keys::name(vk), actionName(a))
                              : QStringLiteral("%1 is already bound to %2").arg(Keys::name(vk), actionName(other));
        }
    }
    return {};
}

QString Preferences::addKey(Action a, quint32 vk) {
    if (keys(a).size() >= kMaxBindings)
        return QStringLiteral("%1 already has the maximum of %2 keys").arg(actionName(a)).arg(kMaxBindings);
    if (const QString err = checkFree(a, vk, -1); !err.isEmpty()) return err;
    list(a) << vk;
    save();
    return {};
}

QString Preferences::replaceKey(Action a, int index, quint32 vk) {
    if (index < 0 || index >= keys(a).size()) return QStringLiteral("That binding no longer exists");
    if (keys(a)[index] == vk) return {};
    if (const QString err = checkFree(a, vk, index); !err.isEmpty()) return err;
    list(a)[index] = vk;
    save();
    return {};
}

QString Preferences::removeKey(Action a, int index) {
    if (index < 0 || index >= keys(a).size()) return QStringLiteral("That binding no longer exists");
    if (a == Action::Trigger && keys(a).size() == 1) return QStringLiteral("Playback needs at least one trigger key");
    list(a).removeAt(index);
    save();
    return {};
}

QString Preferences::setAllKeys(const QVector<QList<quint32>>& keys) {
    if (keys.size() != kActionCount) return QStringLiteral("Every action needs its list of keys");
    QList<quint32> seen;
    for (int a = 0; a < kActionCount; ++a) {
        if (keys[a].size() > kMaxBindings)
            return QStringLiteral("%1 can have up to %2 keys").arg(actionName(Action(a))).arg(kMaxBindings);
        for (quint32 vk : keys[a]) {
            if (const QString err = Keys::validate(vk); !err.isEmpty()) return err;
            if (seen.contains(vk)) return QStringLiteral("%1 is bound to two actions").arg(Keys::name(vk));
            seen << vk;
        }
    }
    if (keys[0].isEmpty()) return QStringLiteral("Playback needs at least one trigger key");
    bool same = true;
    for (int a = 0; a < kActionCount; ++a) same &= m_keys[a] == keys[a];
    if (same) return {};
    for (int a = 0; a < kActionCount; ++a) m_keys[a] = keys[a];
    save();
    return {};
}

void Preferences::setTargetMode(TargetMode mode) { if (mode != m_mode) { m_mode = mode; save(); } }
void Preferences::setTarget(const QString& exe, const QString& title) { m_targetExe = exe; m_targetTitle = title; save(); }

void Preferences::setTranspose(int semitones) {
    semitones = std::clamp(semitones, kTransposeMin, kTransposeMax);
    if (semitones != m_transpose) { m_transpose = semitones; save(); }
}

void Preferences::setOctave(int octaves) {
    octaves = std::clamp(octaves, kOctaveMin, kOctaveMax);
    if (octaves != m_octave) { m_octave = octaves; save(); }
}

QVector<PlaybackProfile> Preferences::profiles() const { return builtinProfiles() + m_custom; }

PlaybackProfile Preferences::activeProfile() const {
    for (const auto& p : profiles())
        if (p.id == m_activeProfile) return p;
    return builtinProfiles().first();
}

void Preferences::setActiveProfile(const QString& id) {
    if (id == m_activeProfile) return;
    for (const auto& p : profiles())
        if (p.id == id) { m_activeProfile = id; save(); return; }
}

PlaybackProfile* Preferences::customProfile(const QString& id) {
    for (auto& p : m_custom)
        if (p.id == id) return &p;
    return nullptr;
}

QString Preferences::uniqueProfileName(const QString& base) const {
    auto taken = [this](const QString& n) {
        for (const auto& p : profiles()) if (p.name.compare(n, Qt::CaseInsensitive) == 0) return true;
        return false;
    };
    const QString stem = base.simplified().isEmpty() ? QStringLiteral("Custom") : base.simplified().left(34);
    QString name = stem;
    for (int n = 2; taken(name); ++n) name = QStringLiteral("%1 %2").arg(stem).arg(n);
    return name;
}

QString Preferences::createProfile(const QString& name, const PlaybackProfile& from) {
    PlaybackProfile p = clampProfile(from);
    p.id = "custom-" + QUuid::createUuid().toString(QUuid::Id128).left(8);
    p.name = uniqueProfileName(name);
    p.builtin = false;
    m_custom << p;
    save();
    return p.id;
}

bool Preferences::updateProfile(const PlaybackProfile& profile, QString* error) {
    PlaybackProfile* p = customProfile(profile.id);
    if (!p) { if (error) *error = QStringLiteral("Built-in profiles can't be changed. Duplicate one instead"); return false; }
    PlaybackProfile clean = clampProfile(profile);
    if (clean.name.isEmpty()) { if (error) *error = QStringLiteral("Give the profile a name"); return false; }
    for (const auto& other : profiles())
        if (other.id != clean.id && other.name.compare(clean.name, Qt::CaseInsensitive) == 0) {
            if (error) *error = QStringLiteral("There's already a profile called “%1”").arg(clean.name);
            return false;
        }
    clean.builtin = false;
    *p = clean;
    save();
    return true;
}

bool Preferences::removeProfile(const QString& id) {
    const auto before = m_custom.size();
    m_custom.erase(std::remove_if(m_custom.begin(), m_custom.end(), [&](const PlaybackProfile& p) { return p.id == id; }),
                   m_custom.end());
    if (m_custom.size() == before) return false;
    if (m_activeProfile == id) m_activeProfile = "normal";
    save();
    return true;
}

void Preferences::editActive(const std::function<void(PlaybackProfile&)>& change) {
    PlaybackProfile* p = customProfile(m_activeProfile);
    if (!p) {
        PlaybackProfile copy = activeProfile();
        change(copy);
        m_activeProfile = createProfile(QStringLiteral("Custom"), copy);
        save();
        return;
    }
    change(*p);
    *p = clampProfile(*p);
    save();
}

void Preferences::setHoldMs(int ms) { editActive([ms](PlaybackProfile& p) { p.holdMs = ms; }); }
void Preferences::setRepeat(int times) { editActive([times](PlaybackProfile& p) { p.repeat = times; }); }
void Preferences::setRunSpacingMs(int ms) { editActive([ms](PlaybackProfile& p) { p.runSpacingMs = ms; }); }

void Preferences::setStartPage(const QString& page) {
    if (!QStringList{"dashboard", "autoplayer", "sheets", "last"}.contains(page) || page == m_startPage) return;
    m_startPage = page;
    save();
}

void Preferences::setLastPage(const QString& page) {
    if (page == m_lastPage || page.isEmpty()) return;
    m_lastPage = page;
    Paths::settings().setValue("startup/lastPage", page);
}

void Preferences::setReopenLastSheet(bool on) { if (on != m_reopenLast) { m_reopenLast = on; save(); } }
void Preferences::setAutoSave(bool on) { if (on != m_autoSave) { m_autoSave = on; save(); } }
void Preferences::setLoop(bool on) { m_loop = on; save(); }
void Preferences::setConsumeTrigger(bool on) { m_consume = on; save(); }
void Preferences::setQueueAdvances(bool on) { if (on != m_queueAdvances) { m_queueAdvances = on; save(); } }
void Preferences::setConfirmSwitch(bool on) { if (on != m_confirmSwitch) { m_confirmSwitch = on; save(); } }
void Preferences::setLastSheet(const QString& id) { if (id != m_lastSheet) { m_lastSheet = id; save(); } }

void Preferences::setAlwaysOnTop(bool on) { if (on != m_onTop) { m_onTop = on; save(); } }
void Preferences::setRestoreSession(bool on) { if (on != m_restoreSession) { m_restoreSession = on; save(); } }
void Preferences::setConfigHistory(bool on) { if (on != m_configHistory) { m_configHistory = on; save(); } }
void Preferences::setPerSheetConfig(bool on) { if (on != m_perSheet) { m_perSheet = on; save(); } }
void Preferences::setNewSheetDefaults(const QString& value) { if (value != m_newSheetDefaults) { m_newSheetDefaults = value; save(); } }

void Preferences::setCloseToTray(bool on) { if (on != m_closeToTray) { m_closeToTray = on; save(); } }
void Preferences::setConfirmExit(bool on) { if (on != m_confirmExit) { m_confirmExit = on; save(); } }

void Preferences::resetPlayback() {
    m_keys[0] = {Keys::kDefaultTrigger, Keys::kMinus};
    m_keys[1] = {Keys::kDefaultRestart};
    m_keys[2] = {Keys::kRepeat};
    m_keys[3] = {Keys::kPrevious};
    m_keys[4] = {Keys::kPause};
    m_keys[5] = {Keys::kStart};
    m_playbackMode = PlaybackMode::Automatic;
    m_speed = 100;
    m_repeater = KeyRepeater{};
    m_previousPlays = true;
    m_holdNote = true;
    m_holdKeepLength = false;
    m_pauseKeyStarts = false;
    m_holdToRun = false;
    m_manualHoldToPlay = false;
    m_instantPress = false;
    m_anyKeys = AnyKeyInput{};
    m_autoScheduling = true;
    m_autoResume = true;
    m_autoCountdown = 3;
    m_keepInRange = true;
    m_chordKeyLengths = true;
    m_noDoubles = false;
    m_sustain = false;
    m_sustainCutoffMs = 4000;
    m_sustainMode = SustainMode::Pedal;
    m_sustainInverted = false;
    m_pedalKey = Keys::kSpace;
    m_fullKeyboard = false;
    m_velocity = {};
    m_keepMidiPlaying = true;
    m_smartTranspose = false;
    m_startDelay = 0;
    m_original = true;
    m_originalChosen = false;
    m_natural.enabled = false;
    m_natural.manual.enabled = false;
    m_activeProfile = "normal";
    m_loop = false;
    m_consume = true;
    m_transpose = 0;
    m_octave = 0;
    m_mode = TargetMode::SystemWide;
    save();
}
