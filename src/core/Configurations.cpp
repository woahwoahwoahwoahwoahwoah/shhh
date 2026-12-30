#include "Configurations.h"
#include "Autoplayer.h"
#include "DelayProfiles.h"
#include "Humanizer.h"
#include "Keys.h"
#include "Paths.h"
#include "Preferences.h"
#include "Presets.h"
#include "SheetStore.h"
#include "Velocity.h"

#include <QCryptographicHash>
#include <QHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QUuid>
#include <algorithm>

namespace {
const char* const kActionKeys[] = {"trigger", "restart", "repeat", "previous", "pause", "start"};

QJsonArray keyArray(const QList<quint32>& keys) {
    QJsonArray a;
    for (quint32 vk : keys) a.append(qint64(vk));
    return a;
}

QList<quint32> keyList(const QJsonValue& v) {
    QList<quint32> out;
    for (const QJsonValue& k : v.toArray()) {
        const quint32 vk = quint32(k.toInteger());
        if (vk && !out.contains(vk)) out << vk;
    }
    return out;
}

QString keyNames(const QJsonValue& v) {
    QStringList names;
    for (quint32 vk : keyList(v)) names << Keys::name(vk);
    return names.isEmpty() ? QStringLiteral("None") : names.join(QStringLiteral(", "));
}

QString onOff(bool on) { return on ? QStringLiteral("On") : QStringLiteral("Off"); }
QString ms(int v) { return QStringLiteral("%1 ms").arg(v); }
QString signedValue(int v, const QString& unit) { return v == 0 ? QStringLiteral("0") : QStringLiteral("%1%2 %3").arg(v > 0 ? "+" : "").arg(v).arg(unit); }
QString pattern(const QString& p) { return p.trimmed().isEmpty() ? QStringLiteral("None") : p + QStringLiteral(" ms"); }

QString rulesText(const QJsonValue& v) {
    const QJsonArray a = v.toArray();
    if (a.isEmpty()) return QStringLiteral("None");
    QStringList parts;
    for (const QJsonValue& r : a) {
        const HumanizerRule rule = HumanizerRule::fromJson(r.toObject());
        parts << (rule.enabled ? rule.describe() : rule.describe() + QStringLiteral(" (off)"));
    }
    return parts.join(QStringLiteral(", "));
}

QJsonObject profileJson(const PlaybackProfile& p) {
    return {{"id", p.id}, {"name", p.name}, {"holdMs", p.holdMs}, {"repeat", p.repeat}, {"runSpacingMs", p.runSpacingMs}, {"builtin", p.builtin}};
}

QString filePath() { return QDir(Paths::dataDir()).filePath(QStringLiteral("config-history.json")); }
}

namespace Config {

QJsonObject capture(Scope scope) {
    const Preferences& p = Preferences::instance();
    const HumanizerStore& h = HumanizerStore::instance();
    QJsonObject c{{"format", "shhh-config"}, {"version", kVersion}};
    c["mode"] = Preferences::modeKey(p.playbackMode());
    c["speed"] = p.speedPercent();
    c["originalTiming"] = p.originalTiming();
    c["transpose"] = p.transpose();
    c["octave"] = p.octave();
    c["keepInRange"] = p.keepInRange();
    c["chordKeyLengths"] = p.chordKeyLengths();
    c["noDoubles"] = p.noDoubles();
    c["sustain"] = p.simulateSustain();
    c["sustainCutoffMs"] = p.sustainCutoffMs();
    c["sustainMode"] = Preferences::sustainModeKey(p.sustainMode());
    c["sustainInverted"] = p.sustainInverted();
    c["pedalKey"] = int(p.pedalKey());
    c["keys88"] = p.fullKeyboard();
    c["keepMidiPlaying"] = p.keepMidiPlaying();
    c["pitchSmartTranspose"] = p.smartTranspose();
    c["velocity"] = Velocity::Settings::fromJson(p.velocity()).toJson();
    c["loopSheet"] = p.loop();
    c["startDelaySec"] = p.startDelaySec();
    c["pauseKeyStarts"] = p.pauseKeyStarts();
    c["autoScheduling"] = p.autoScheduling();
    c["autoCountdownSec"] = p.autoCountdownSec();
    c["playbackProfile"] = profileJson(p.activeProfile());
    const KeyRepeater& r = p.keyRepeater();
    c["keyRepeater"] = QJsonObject{{"enabled", r.enabled}, {"hold", int(r.hold)}, {"initialDelayMs", r.initialDelayMs},
                                   {"intervalMs", r.intervalMs}, {"maxDurationMs", r.maxDurationMs}, {"bracket", r.bracket},
                                   {"keys", keyArray(r.keys)}};
    const ManualProfile m = h.manual();
    QJsonObject mj = m.toJson();
    mj["builtin"] = m.builtin;
    if (h.changedManual(m.id)) mj["changed"] = true;
    c["manualHumanizer"] = mj;
    const AutoProfile a = h.automatic();
    QJsonObject aj = a.toJson();
    aj["builtin"] = a.builtin;
    if (h.changedAuto(a.id)) aj["changed"] = true;
    c["autoHumanizer"] = aj;
    c["naturalMode"] = p.naturalMode().toJson();
    c["anyKeys"] = p.anyKeys().toJson();
    if (scope == Scope::Full) {
        QJsonObject keys;
        for (int i = 0; i < Preferences::kActionCount; ++i) keys[kActionKeys[i]] = keyArray(p.keys(Preferences::Action(i)));
        c["keys"] = keys;
        c["previousPlays"] = p.previousPlays();
        c["consumeTrigger"] = p.consumeTrigger();
        c["holdNote"] = p.holdNote();
        c["holdNoteKeepsLength"] = p.holdNoteKeepsLength();
        c["target"] = QJsonObject{{"mode", p.targetMode() == Preferences::TargetMode::Window ? "window" : "system"},
                                  {"exe", p.targetExe()}, {"title", p.targetTitle()}};
    }
    return c;
}

bool isValid(const QJsonObject& c) {
    return c.value("format").toString() == QLatin1String("shhh-config") && c.value("version").toInt() <= kVersion;
}

QString hash(const QJsonObject& c) {
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(c).toJson(QJsonDocument::Compact), QCryptographicHash::Sha1).toHex());
}

QJsonObject fromPreset(const PlaybackPreset& p) {
    QJsonObject c{{"format", "shhh-config"}, {"version", kVersion}};
    c["mode"] = Preferences::modeKey(p.mode);
    c["speed"] = p.speed;
    c["transpose"] = p.transpose;
    c["octave"] = p.octave;
    c["loopSheet"] = p.loopSheet;
    c["startDelaySec"] = p.startDelaySec;
    for (const PlaybackProfile& pp : Preferences::instance().profiles())
        if (pp.id == p.playbackProfile) c["playbackProfile"] = profileJson(pp);
    const HumanizerStore& h = HumanizerStore::instance();
    if (const ManualProfile* m = h.findManual(p.manualHumanizer)) {
        QJsonObject mj = m->toJson();
        mj["builtin"] = m->builtin;
        if (h.changedManual(m->id)) mj["changed"] = true;
        c["manualHumanizer"] = mj;
    }
    if (const AutoProfile* a = h.findAuto(p.autoHumanizer)) {
        QJsonObject aj = a->toJson();
        aj["builtin"] = a->builtin;
        if (h.changedAuto(a->id)) aj["changed"] = true;
        c["autoHumanizer"] = aj;
    }
    return c;
}

QStringList apply(const QJsonObject& c) {
    QStringList problems;
    Preferences& p = Preferences::instance();
    HumanizerStore& h = HumanizerStore::instance();
    p.beginBatch();
    if (c.contains("keys")) {
        QVector<QList<quint32>> keys(Preferences::kActionCount);
        const QJsonObject k = c.value("keys").toObject();
        for (int i = 0; i < Preferences::kActionCount; ++i) keys[i] = keyList(k.value(kActionKeys[i]));
        const int start = int(Preferences::Action::Start);
        if (!k.contains(kActionKeys[start])) {
            keys[start] = p.keys(Preferences::Action::Start);
            keys[start].removeIf([&keys, start](quint32 vk) {
                for (int i = 0; i < start; ++i) if (keys[i].contains(vk)) return true;
                return false;
            });
        }
        if (const QString err = p.setAllKeys(keys); !err.isEmpty()) problems << QStringLiteral("the key bindings (%1)").arg(err);
    }
    if (c.contains("mode")) p.setPlaybackMode(Preferences::modeFromKey(c.value("mode").toString()));
    if (c.contains("naturalMode")) p.setNaturalMode(NaturalMode::fromJson(c.value("naturalMode").toObject()));
    if (c.contains("anyKeys")) p.setAnyKeys(AnyKeyInput::fromJson(c.value("anyKeys").toObject()));
    if (c.contains("speed")) p.setSpeedPercent(c.value("speed").toInt(100));
    if (c.contains("originalTiming")) p.setOriginalTiming(c.value("originalTiming").toBool());
    if (c.contains("transpose")) p.setTranspose(c.value("transpose").toInt());
    if (c.contains("octave")) p.setOctave(c.value("octave").toInt());
    if (c.contains("loopSheet") && c.value("loopSheet").toBool() != p.loop()) p.setLoop(c.value("loopSheet").toBool());
    if (c.contains("startDelaySec")) p.setStartDelaySec(c.value("startDelaySec").toInt());
    if (c.contains("previousPlays")) p.setPreviousPlays(c.value("previousPlays").toBool(true));
    if (c.contains("keepInRange")) p.setKeepInRange(c.value("keepInRange").toBool(true));
    if (c.contains("chordKeyLengths")) p.setChordKeyLengths(c.value("chordKeyLengths").toBool(true));
    if (c.contains("noDoubles")) p.setNoDoubles(c.value("noDoubles").toBool());
    if (c.contains("sustain")) p.setSimulateSustain(c.value("sustain").toBool());
    if (c.contains("sustainCutoffMs")) p.setSustainCutoffMs(c.value("sustainCutoffMs").toInt(4000));
    if (c.contains("sustainMode")) p.setSustainMode(Preferences::sustainModeFromKey(c.value("sustainMode").toString()));
    if (c.contains("sustainInverted")) p.setSustainInverted(c.value("sustainInverted").toBool());
    if (c.contains("pedalKey")) p.setPedalKey(quint32(c.value("pedalKey").toInt(int(Keys::kSpace))));
    if (c.contains("keys88")) p.setFullKeyboard(c.value("keys88").toBool());
    if (c.contains("keepMidiPlaying")) p.setKeepMidiPlaying(c.value("keepMidiPlaying").toBool(true));
    if (c.contains("pitchSmartTranspose")) p.setSmartTranspose(c.value("pitchSmartTranspose").toBool());
    if (c.contains("velocity")) p.setVelocity(Velocity::Settings::fromJson(c.value("velocity").toObject()).toJson());
    if (c.contains("pauseKeyStarts")) p.setPauseKeyStarts(c.value("pauseKeyStarts").toBool());
    if (c.contains("autoScheduling")) p.setAutoScheduling(c.value("autoScheduling").toBool());
    if (c.contains("autoCountdownSec")) p.setAutoCountdownSec(c.value("autoCountdownSec").toInt(3));
    if (c.contains("holdNote")) p.setHoldNote(c.value("holdNote").toBool());
    if (c.contains("holdNoteKeepsLength")) p.setHoldNoteKeepsLength(c.value("holdNoteKeepsLength").toBool());
    if (c.contains("consumeTrigger") && c.value("consumeTrigger").toBool(true) != p.consumeTrigger()) p.setConsumeTrigger(c.value("consumeTrigger").toBool(true));
    if (c.contains("keyRepeater")) {
        const QJsonObject r = c.value("keyRepeater").toObject();
        KeyRepeater k;
        k.enabled = r.value("enabled").toBool();
        k.hold = KeyRepeater::Hold(std::clamp(r.value("hold").toInt(1), 0, 2));
        k.initialDelayMs = r.value("initialDelayMs").toInt(350);
        k.intervalMs = r.value("intervalMs").toInt(120);
        k.maxDurationMs = r.value("maxDurationMs").toInt(0);
        k.bracket = r.value("bracket").toBool(true);
        k.keys = keyList(r.value("keys"));
        const KeyRepeater& now = p.keyRepeater();
        if (now.enabled != k.enabled || now.hold != k.hold || now.initialDelayMs != k.initialDelayMs || now.intervalMs != k.intervalMs
            || now.maxDurationMs != k.maxDurationMs || now.bracket != k.bracket || now.keys != k.keys)
            p.setKeyRepeater(k);
    }
    if (c.contains("target")) {
        const QJsonObject t = c.value("target").toObject();
        const auto mode = t.value("mode").toString() == QLatin1String("window") ? Preferences::TargetMode::Window : Preferences::TargetMode::SystemWide;
        if (t.value("exe").toString() != p.targetExe() || t.value("title").toString() != p.targetTitle())
            p.setTarget(t.value("exe").toString(), t.value("title").toString());
        p.setTargetMode(mode);
    }
    if (c.contains("playbackProfile")) {
        const QJsonObject o = c.value("playbackProfile").toObject();
        PlaybackProfile want{o.value("id").toString(), o.value("name").toString(), o.value("holdMs").toInt(30), o.value("repeat").toInt(1),
                             o.value("runSpacingMs").toInt(100), o.value("builtin").toBool()};
        const PlaybackProfile* have = nullptr;
        const QVector<PlaybackProfile> all = p.profiles();
        for (const PlaybackProfile& x : all) if (x.id == want.id) have = &x;
        if (have) {
            if (!have->builtin && (have->holdMs != want.holdMs || have->repeat != want.repeat || have->runSpacingMs != want.runSpacingMs)) {
                PlaybackProfile updated = *have;
                updated.holdMs = want.holdMs;
                updated.repeat = want.repeat;
                updated.runSpacingMs = want.runSpacingMs;
                p.updateProfile(updated);
            }
            p.setActiveProfile(want.id);
        } else if (want.builtin) {
            problems << QStringLiteral("the playback profile “%1” (not in this version of shhh)").arg(want.name);
        } else {
            p.setActiveProfile(p.createProfile(want.name.isEmpty() ? QStringLiteral("Restored") : want.name, want));
        }
    }
    p.endBatch();
    if (c.contains("manualHumanizer")) {
        const QJsonObject o = c.value("manualHumanizer").toObject();
        ManualProfile want = ManualProfile::fromJson(o);
        const ManualProfile* have = h.findManual(want.id);
        const bool there = have, shipped = there && have->builtin, same = there && have->toJson() == want.toJson();
        if (shipped && o.value("changed").toBool()) h.changeManual(want);
        else if (shipped) h.resetManual(want.id);
        if (shipped || same) h.setActiveManual(want.id);
        else if (there) { h.saveManual(want); h.setActiveManual(want.id); }
        else if (o.value("builtin").toBool()) problems << QStringLiteral("the Manual Configuration profile “%1”").arg(want.name);
        else h.setActiveManual(h.saveManual(want));
    }
    if (c.contains("autoHumanizer")) {
        const QJsonObject o = c.value("autoHumanizer").toObject();
        AutoProfile want = AutoProfile::fromJson(o);
        const AutoProfile* have = h.findAuto(want.id);
        const bool there = have, shipped = there && have->builtin, same = there && have->toJson() == want.toJson();
        if (shipped && o.value("changed").toBool()) h.changeAuto(want);
        else if (shipped) h.resetAuto(want.id);
        if (shipped || same) h.setActiveAuto(want.id);
        else if (there) { h.saveAuto(want); h.setActiveAuto(want.id); }
        else if (o.value("builtin").toBool()) problems << QStringLiteral("the Automatic Configuration profile “%1”").arg(want.name);
        else h.setActiveAuto(h.saveAuto(want));
    }
    return problems;
}

QVector<Row> describe(const QJsonObject& c) {
    QVector<Row> rows;
    auto add = [&](const QString& group, const QString& label, const QString& value) { rows.push_back({group, label, value}); };
    const QString play = QStringLiteral("Playback");
    if (c.contains("mode")) add(play, "Mode", Preferences::modeName(Preferences::modeFromKey(c.value("mode").toString())));
    if (c.contains("anyKeys")) {
        const AnyKeyInput a = AnyKeyInput::fromJson(c.value("anyKeys").toObject());
        add(play, "Play with any keys", a.enabled ? QStringLiteral("On · %1 · %2 ms").arg(AnyKeyInput::keySetNames().value(int(a.keys))).arg(a.chordWindowMs)
                                                  : QStringLiteral("Off"));
    }
    if (c.contains("naturalMode")) {
        const NaturalMode n = NaturalMode::fromJson(c.value("naturalMode").toObject());
        const QString nat = QStringLiteral("Natural");
        add(nat, "Upper and lowercase", n.ignoreCase ? QStringLiteral("Either counts") : QStringLiteral("Must match"));
        add(nat, "Keys pressed together", QStringLiteral("Within %1 ms").arg(n.chordWindowMs));
        add(nat, "Wrong notes", n.wrong == NaturalMode::Wrong::MoveOn ? QStringLiteral("Marked, then on to the next") : QStringLiteral("Wait for the right note"));
        add(nat, "Skipping", onOff(n.allowSkip));
        add(nat, "Note Assist", n.assist.enabled ? QStringLiteral("On · strength %1%").arg(n.assist.strength) : QStringLiteral("Off"));
    }
    if (c.contains("speed")) add(play, "Speed", QStringLiteral("%1%").arg(c.value("speed").toInt()));
    if (c.contains("originalTiming")) add(play, "Configuration", c.value("originalTiming").toBool() ? "Original (no Note Configuration)" : "Configured");
    if (c.contains("transpose")) add(play, "Transpose", signedValue(c.value("transpose").toInt(), "semitones"));
    if (c.contains("octave")) add(play, "Octave", signedValue(c.value("octave").toInt(), "octaves"));
    if (c.contains("keepInRange")) add(play, "Notes out of range", c.value("keepInRange").toBool() ? "Moved by octaves into range" : "Left out");
    if (c.contains("chordKeyLengths")) add(play, "Keep each chord key's own length", onOff(c.value("chordKeyLengths").toBool()));
    if (c.contains("noDoubles")) add(play, "No Doubles", onOff(c.value("noDoubles").toBool()));
    if (c.contains("sustain")) {
        QString mode = Preferences::sustainModeName(Preferences::sustainModeFromKey(c.value("sustainMode").toString()));
        if (c.value("sustainInverted").toBool() && mode == QLatin1String("Pedal")) mode += QStringLiteral(", inverted");
        const quint32 key = quint32(c.value("pedalKey").toInt(int(Keys::kSpace)));
        add(play, "Sustain", c.value("sustain").toBool() ? QStringLiteral("%1, %2, %3 s at most").arg(mode, key ? Keys::name(key) : QStringLiteral("no key"))
                                                               .arg(c.value("sustainCutoffMs").toInt(4000) / 1000.0, 0, 'g', 3)
                                                         : QStringLiteral("Off"));
    }
    if (c.contains("keys88")) add(play, "88 Keys", onOff(c.value("keys88").toBool()));
    if (c.contains("keepMidiPlaying")) add(play, "Keep MIDI Playing", onOff(c.value("keepMidiPlaying").toBool()));
    if (c.contains("pitchSmartTranspose")) add(play, "Smart Transpose", onOff(c.value("pitchSmartTranspose").toBool()));
    if (c.contains("velocity")) {
        const Velocity::Settings v = Velocity::Settings::fromJson(c.value("velocity").toObject());
        QString what = v.on ? Velocity::modeName(v.mode) : onOff(false);
        if (v.on) switch (v.mode) {
        case Velocity::Mode::Constant: what += QStringLiteral(", %1").arg(v.constant); break;
        case Velocity::Mode::Random: what += QStringLiteral(", %1 to %2").arg(v.randomMin).arg(v.randomMax); break;
        case Velocity::Mode::Dynamic: what += QStringLiteral(", %1 %2 to %3").arg(Velocity::shapeName(v.shape).toLower()).arg(v.from).arg(v.to); break;
        case Velocity::Mode::Curve: what += QStringLiteral(", %1 points").arg(v.curve.size()); break;
        case Velocity::Mode::Sheet: what += QStringLiteral(", %1 without its own").arg(v.constant); break;
        case Velocity::Mode::Speed: what += QStringLiteral(", %1 to %2").arg(v.speedMin).arg(v.speedMax); break;
        }
        add(play, "MIDI velocity", what);
    }
    if (c.contains("loopSheet")) add(play, "Loop the whole sheet", onOff(c.value("loopSheet").toBool()));
    if (c.contains("pauseKeyStarts")) add(play, "Pause key starts Automatic playback", onOff(c.value("pauseKeyStarts").toBool()));
    if (c.contains("autoScheduling"))
        add(play, "Scheduling in Automatic", c.value("autoScheduling").toBool()
                ? QStringLiteral("On, %1 s countdown").arg(c.value("autoCountdownSec").toInt()) : QStringLiteral("Off"));
    if (c.contains("startDelaySec")) add(play, "Start delay", c.value("startDelaySec").toInt() ? QStringLiteral("%1 s").arg(c.value("startDelaySec").toInt()) : "Off");
    if (c.contains("playbackProfile")) {
        const QJsonObject o = c.value("playbackProfile").toObject();
        const QString g = QStringLiteral("Playback profile");
        add(g, "Profile", o.value("name").toString() + (o.value("builtin").toBool() ? QStringLiteral(" (built in)") : QString()));
        add(g, "Key hold time", ms(o.value("holdMs").toInt()));
        add(g, "Strike each note", QStringLiteral("%1×").arg(o.value("repeat").toInt()));
    }
    if (c.contains("keys")) {
        const QJsonObject k = c.value("keys").toObject();
        const QString g = QStringLiteral("Keys");
        for (int i = 0; i < Preferences::kActionCount; ++i)
            if (k.contains(kActionKeys[i])) add(g, Preferences::actionName(Preferences::Action(i)), keyNames(k.value(kActionKeys[i])));
        if (c.contains("previousPlays")) add(g, "Previous note plays it", onOff(c.value("previousPlays").toBool()));
        if (c.contains("consumeTrigger")) add(g, "Keep hotkeys from the game", onOff(c.value("consumeTrigger").toBool()));
        if (c.contains("holdNote")) add(g, "Holding a trigger key holds the note", onOff(c.value("holdNote").toBool()));
        if (c.contains("holdNoteKeepsLength")) add(g, "Held notes keep their own length", onOff(c.value("holdNoteKeepsLength").toBool()));
    }
    if (c.contains("keyRepeater")) {
        const QJsonObject r = c.value("keyRepeater").toObject();
        const QString g = QStringLiteral("Key Repeater");
        static const QStringList holds = {"Nothing", "Plays the next notes", "Repeats the same note"};
        add(g, "Key Repeater", onOff(r.value("enabled").toBool()));
        add(g, "Holding a trigger key", holds.value(r.value("hold").toInt()));
        add(g, "Pause before repeating", r.value("initialDelayMs").toInt() ? ms(r.value("initialDelayMs").toInt()) : "At once");
        add(g, "Time between repeats", ms(r.value("intervalMs").toInt()));
        add(g, "Keep repeating for", r.value("maxDurationMs").toInt() ? QStringLiteral("%1 s").arg(r.value("maxDurationMs").toInt() / 1000) : "While held");
        add(g, "Holding the repeat key", onOff(r.value("bracket").toBool()));
        add(g, "Trigger keys that repeat", r.value("keys").toArray().isEmpty() ? QStringLiteral("All") : keyNames(r.value("keys")));
    }
    if (c.contains("target")) {
        const QJsonObject t = c.value("target").toObject();
        add("Target", "Send notes to", t.value("mode").toString() == QLatin1String("window")
                                           ? (t.value("exe").toString().isEmpty() ? QStringLiteral("A window (none chosen)") : t.value("exe").toString())
                                           : QStringLiteral("System-wide"));
    }
    if (c.contains("manualHumanizer")) {
        const QJsonObject o = c.value("manualHumanizer").toObject();
        const ManualProfile m = ManualProfile::fromJson(o);
        const QString g = QStringLiteral("Manual Configuration");
        add(g, "Profile", m.name + (o.value("changed").toBool() ? QStringLiteral(" (changed)") : o.value("builtin").toBool() ? QStringLiteral(" (built in)") : QString()));
        add(g, "Press delay", pattern(m.press.toString()));
        add(g, "Chord spread", pattern(m.roll.toString()));
        add(g, "Run spacing", pattern(m.run.toString()));
        add(g, "Chord key variation", m.chordVariationMs ? QStringLiteral("up to %1 ms").arg(m.chordVariationMs) : "None");
        add(g, "Variation", m.variationMs ? QStringLiteral("± %1 ms").arg(m.variationMs) : "None");
        add(g, "Intensity", QStringLiteral("%1%").arg(m.intensity));
        add(g, "Same timing for repeated phrases", onOff(m.consistentPatterns));
        add(g, "Longest press delay", ms(m.maxPressMs));
        add(g, "Note length", NoteLength(m.lengthMode) == NoteLength::Fixed ? ms(m.lengthMs) : noteLengthName(NoteLength(m.lengthMode)));
        add(g, "Note length variation", m.lengthVariationMs ? QStringLiteral("± %1 ms").arg(m.lengthVariationMs) : "None");
        add(g, "Rules", rulesText(o.value("rules")));
    }
    if (c.contains("autoHumanizer")) {
        const QJsonObject o = c.value("autoHumanizer").toObject();
        const AutoProfile a = AutoProfile::fromJson(o);
        const QString g = QStringLiteral("Automatic Configuration");
        add(g, "Profile", a.name + (o.value("changed").toBool() ? QStringLiteral(" (changed)") : o.value("builtin").toBool() ? QStringLiteral(" (built in)") : QString()));
        add(g, "Base delay", ms(a.baseDelayMs));
        add(g, "Tempo", QStringLiteral("%1%").arg(a.tempoPercent));
        add(g, "Pause per dash", ms(a.dashPauseMs));
        add(g, "Pause per bar line", ms(a.barPauseMs));
        add(g, "Pause per line break", ms(a.linePauseMs));
        add(g, "Delay sequence", pattern(a.sequence.toString()));
        add(g, "Run spacing", pattern(a.run.toString()));
        add(g, "Chord spread", pattern(a.roll.toString()));
        add(g, "Extra before chords", signedValue(a.chordExtraMs, "ms"));
        add(g, "Chord key variation", a.chordVariationMs ? QStringLiteral("up to %1 ms").arg(a.chordVariationMs) : "None");
        add(g, "Extra before runs", signedValue(a.runExtraMs, "ms"));
        add(g, "Variation", QStringLiteral("± %1 ms · ± %2%").arg(a.variationMs).arg(a.variationPercent));
        add(g, "Shortest and longest delay", QStringLiteral("%1 to %2 ms").arg(a.minDelayMs).arg(a.maxDelayMs));
        add(g, "MIDI timing", a.useSourceTiming ? "Followed" : "Ignored");
        add(g, "Intensity", QStringLiteral("%1%").arg(a.intensity));
        add(g, "Same timing for repeated phrases", onOff(a.consistentPatterns));
        add(g, "Note length", NoteLength(a.lengthMode) == NoteLength::Fixed ? ms(a.lengthMs) : noteLengthName(NoteLength(a.lengthMode)));
        add(g, "Note length variation", a.lengthVariationMs ? QStringLiteral("± %1 ms").arg(a.lengthVariationMs) : "None");
        add(g, "Gap before a key is pressed again", ms(a.releaseGapMs));
        QStringList curve;
        for (const QPoint& pt : a.curve) curve << QStringLiteral("%1%→%2%").arg(pt.x()).arg(pt.y());
        add(g, "Timing curve", curve.isEmpty() ? QStringLiteral("Flat") : curve.join(QStringLiteral(", ")));
        add(g, "Rules", rulesText(o.value("rules")));
    }
    return rows;
}

QVector<Difference> compare(const QJsonObject& a, const QJsonObject& b) {
    const QVector<Row> ra = describe(a), rb = describe(b);
    QVector<Difference> out;
    auto key = [](const Row& r) { return r.group + QChar(0x1F) + r.label; };
    QHash<QString, QString> bValues;
    for (const Row& r : rb) bValues.insert(key(r), r.value);
    QSet<QString> seen;
    const QString none = QStringLiteral("None");
    for (const Row& r : ra) {
        const QString k = key(r);
        seen.insert(k);
        const QString other = bValues.value(k, none);
        out.push_back({r.group, r.label, r.value, other, r.value != other});
    }
    for (const Row& r : rb) {
        if (seen.contains(key(r))) continue;
        out.push_back({r.group, r.label, none, r.value, true});
    }
    return out;
}

QStringList changedLabels(const QJsonObject& before, const QJsonObject& after, int max) {
    QStringList labels;
    int more = 0;
    for (const Difference& d : compare(before, after)) {
        if (!d.differs) continue;
        const bool grouped = d.group.endsWith(QLatin1String("Configuration")) || d.group == QLatin1String("Key Repeater");
        const QString label = grouped && d.label != d.group ? d.group + QStringLiteral(": ") + d.label.toLower() : d.label;
        if (labels.size() < max) labels << label;
        else ++more;
    }
    if (more) labels << QStringLiteral("%1 more").arg(more);
    return labels;
}

}

Configurations& Configurations::instance() {
    static Configurations c;
    return c;
}

Configurations::Configurations() {
    reload();
    m_debounce.setSingleShot(true);
    connect(&m_debounce, &QTimer::timeout, this, [this] { if (Preferences::instance().configHistory()) record(); });
    m_sheetSave.setSingleShot(true);
    connect(&m_sheetSave, &QTimer::timeout, this, &Configurations::rememberForLoadedSheet);
    connect(&Preferences::instance(), &Preferences::changed, this, &Configurations::onConfigChanged);
    connect(&HumanizerStore::instance(), &HumanizerStore::changed, this, &Configurations::onConfigChanged);
    connect(&Autoplayer::instance(), &Autoplayer::sheetChanged, this, &Configurations::onSheetChanged);
    connect(&SheetStore::instance(), &SheetStore::changed, this, &Configurations::onLibraryChanged);
    const auto& ap = Autoplayer::instance();
    m_loadedSheet = ap.hasDraft() ? QString() : ap.sheetId();
    for (const SheetEntry& e : SheetStore::instance().all()) m_knownSheets.insert(e.id);
    if (Preferences::instance().configHistory()) record(m_items.isEmpty() ? QStringLiteral("First snapshot") : QString());
}

void Configurations::reload() {
    m_items.clear();
    QFile f(filePath());
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
        if (root.value("format").toString() == QLatin1String("shhh-config-history") && root.value("version").toInt() <= kFormatVersion) {
            for (const QJsonValue& v : root.value("snapshots").toArray()) {
                const QJsonObject o = v.toObject();
                ConfigSnapshot s;
                s.id = o.value("id").toString();
                s.when = QDateTime::fromString(o.value("when").toString(), Qt::ISODate);
                s.reason = o.value("reason").toString().left(200);
                s.config = o.value("config").toObject();
                s.pinned = o.value("pinned").toBool();
                if (s.id.isEmpty() || !Config::isValid(s.config) || find(s.id)) continue;
                s.hash = Config::hash(s.config);
                m_items << s;
            }
        }
    }
    emit changed();
}

bool Configurations::write() const {
    QJsonArray arr;
    for (const ConfigSnapshot& s : m_items) {
        QJsonObject o{{"id", s.id}, {"when", s.when.toString(Qt::ISODate)}, {"reason", s.reason}, {"config", s.config}};
        if (s.pinned) o["pinned"] = true;
        arr.append(o);
    }
    QSaveFile f(filePath());
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(QJsonObject{{"format", "shhh-config-history"}, {"version", kFormatVersion}, {"snapshots", arr}}).toJson(QJsonDocument::Compact));
    return f.commit();
}

const ConfigSnapshot* Configurations::find(const QString& id) const {
    for (const ConfigSnapshot& s : m_items) if (s.id == id) return &s;
    return nullptr;
}

QString Configurations::record(const QString& reason) {
    m_debounce.stop();
    const QJsonObject c = Config::capture(Config::Scope::Full);
    const QString h = Config::hash(c);
    if (!m_items.isEmpty() && m_items.first().hash == h) return m_items.first().id;
    QString why = reason;
    if (why.isEmpty()) {
        why = m_items.isEmpty() ? QStringLiteral("First snapshot") : Config::changedLabels(m_items.first().config, c).join(QStringLiteral(", "));
        if (why.isEmpty()) why = QStringLiteral("Changed");
    }
    for (int i = 1; i < m_items.size(); ++i) {
        if (m_items[i].hash != h) continue;
        ConfigSnapshot s = m_items.takeAt(i);
        s.when = QDateTime::currentDateTime();
        s.reason = why;
        m_items.prepend(s);
        write();
        emit changed();
        return s.id;
    }
    ConfigSnapshot s;
    s.id = QUuid::createUuid().toString(QUuid::Id128).left(12);
    s.when = QDateTime::currentDateTime();
    s.reason = why;
    s.config = c;
    s.hash = h;
    m_items.prepend(s);
    for (int i = int(m_items.size()) - 1; i >= 0 && m_items.size() > kMax; --i)
        if (!m_items[i].pinned) m_items.removeAt(i);
    write();
    emit changed();
    return s.id;
}

QStringList Configurations::restore(const QString& id, bool* ok) {
    const ConfigSnapshot* s = find(id);
    if (ok) *ok = s != nullptr;
    if (!s) return {QStringLiteral("that configuration is no longer in the history")};
    const QJsonObject config = s->config;
    const QString when = s->when.toString(QStringLiteral("d MMM, HH:mm"));
    ++m_applying;
    const QStringList problems = Config::apply(config);
    --m_applying;
    m_debounce.stop();
    record(QStringLiteral("Restored the configuration from %1").arg(when));
    if (Preferences::instance().perSheetConfig() && !m_loadedSheet.isEmpty()) m_sheetSave.start(0);
    return problems;
}

bool Configurations::remove(const QString& id) {
    const auto n = m_items.removeIf([&](const ConfigSnapshot& s) { return s.id == id; });
    if (!n) return false;
    write();
    emit changed();
    return true;
}

bool Configurations::setPinned(const QString& id, bool pinned) {
    for (ConfigSnapshot& s : m_items) {
        if (s.id != id) continue;
        if (s.pinned == pinned) return true;
        s.pinned = pinned;
        write();
        emit changed();
        return true;
    }
    return false;
}

void Configurations::clear() {
    if (!m_items.removeIf([](const ConfigSnapshot& s) { return !s.pinned; })) return;
    write();
    emit changed();
}

void Configurations::flush() {
    if (m_debounce.isActive()) { m_debounce.stop(); if (Preferences::instance().configHistory()) record(); }
    if (m_sheetSave.isActive()) { m_sheetSave.stop(); rememberForLoadedSheet(); }
}

void Configurations::rememberForLoadedSheet() {
    if (Preferences::instance().perSheetConfig() && !m_loadedSheet.isEmpty() && SheetStore::instance().find(m_loadedSheet))
        saveForSheet(m_loadedSheet);
}

void Configurations::onConfigChanged() {
    if (m_applying) return;
    if (Preferences::instance().configHistory()) m_debounce.start(debounceMs);
    if (Preferences::instance().perSheetConfig() && !m_loadedSheet.isEmpty()) m_sheetSave.start(debounceMs);
}

void Configurations::onSheetChanged() {
    const auto& ap = Autoplayer::instance();
    const QString id = ap.hasDraft() ? QString() : ap.sheetId();
    if (id == m_loadedSheet) return;
    if (m_sheetSave.isActive()) {
        m_sheetSave.stop();
        if (Preferences::instance().perSheetConfig() && SheetStore::instance().find(m_loadedSheet)) saveForSheet(m_loadedSheet);
    }
    m_loadedSheet = id;
    if (id.isEmpty()) return;
    const QJsonObject own = SheetStateStore::instance().get(id).config;
    if (own.isEmpty() || Config::hash(own) == Config::hash(Config::capture(Config::Scope::Sheet))) return;
    ++m_applying;
    Config::apply(own);
    --m_applying;
    if (Preferences::instance().configHistory()) record(QStringLiteral("Settings of “%1”").arg(ap.sheetName()));
    emit sheetConfigApplied(ap.sheetName());
}

void Configurations::onLibraryChanged() {
    QSet<QString> now;
    for (const SheetEntry& e : SheetStore::instance().all()) now.insert(e.id);
    const QSet<QString> added = now - m_knownSheets;
    m_knownSheets = now;
    if (added.isEmpty()) return;
    const QJsonObject defaults = defaultsForNewSheets();
    if (defaults.isEmpty()) return;
    for (const QString& id : added) {
        SheetState st = SheetStateStore::instance().get(id);
        if (!st.config.isEmpty()) continue;
        st.config = defaults;
        SheetStateStore::instance().set(id, st);
    }
}

bool Configurations::sheetHasConfig(const QString& sheetId) const {
    return !SheetStateStore::instance().get(sheetId).config.isEmpty();
}

bool Configurations::saveForSheet(const QString& sheetId) {
    if (!SheetStore::instance().find(sheetId)) return false;
    SheetState st = SheetStateStore::instance().get(sheetId);
    const QJsonObject c = Config::capture(Config::Scope::Sheet);
    if (st.config == c) return true;
    st.config = c;
    SheetStateStore::instance().set(sheetId, st);
    return true;
}

bool Configurations::forgetSheet(const QString& sheetId) {
    SheetState st = SheetStateStore::instance().get(sheetId);
    if (st.config.isEmpty()) return false;
    st.config = QJsonObject();
    SheetStateStore::instance().set(sheetId, st);
    return true;
}

QJsonObject Configurations::defaultsForNewSheets() const {
    const QString v = Preferences::instance().newSheetDefaults();
    if (v.isEmpty()) return {};
    if (v == QLatin1String("current")) return Config::capture(Config::Scope::Sheet);
    const PlaybackPreset* p = PresetStore::instance().find(v);
    return p ? Config::fromPreset(*p) : QJsonObject();
}

QString Configurations::defaultsName() const {
    const QString v = Preferences::instance().newSheetDefaults();
    if (v.isEmpty()) return QStringLiteral("Nothing");
    if (v == QLatin1String("current")) return QStringLiteral("The configuration at the time");
    const PlaybackPreset* p = PresetStore::instance().find(v);
    return p ? p->name : QStringLiteral("Nothing (the preset was deleted)");
}
