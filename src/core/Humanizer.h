#pragma once
#include "DelayPattern.h"

#include <QJsonObject>
#include <QObject>
#include <QPoint>
#include <QVector>

// A conditional timing rule: "when <condition>, <action> <value> to <target>".
struct HumanizerRule {
    enum class When { Chord, Run, SingleNote, AfterBar, AfterDash, LineStart, Repeated, EveryNth, Above, Below, FirstNote, LongGap };
    enum class Do { Add, Scale, Set };          // add ms / scale by percent / set to ms
    enum class Target { Gap, Press, Roll, Run }; // Gap: automatic only · Press: manual only · Roll, Run: both
    When when = When::Chord;
    int param = 0;            // EveryNth: n · Above/Below: pitch index · LongGap: ms
    Do action = Do::Add;
    int value = 0;
    Target target = Target::Gap;
    bool enabled = true;

    static QStringList whenNames();
    static QStringList doNames();
    static QStringList targetNames();
    static bool needsParam(When w);
    QString describe() const;
    QJsonObject toJson() const;
    static HumanizerRule fromJson(const QJsonObject& o);
};

// Manual Humanizer: you press the trigger key for every note, so it shapes what happens
// *inside* each press: a delay before the note sounds, the spread of a [chord]'s keys,
// the spacing of a {run}'s notes, and how the repeat key re-strikes a note.
// Its bracket form reads like the sheet notation it acts on:  <press> [chord] {run}
struct ManualProfile {
    QString id, name, basedOn;
    bool builtin = false;
    DelayPattern press;            // < >  delay from the trigger press to the note
    DelayPattern roll;             // [ ]  delay between successive keys of a chord
    DelayPattern run{100};         // { }  delay between the notes of a run
    int repeatIntervalMs = 120;    // repeat key held: time between strikes
    int repeatLimit = 0;           // 0 = for as long as the key is held
    int variationMs = 0;           // ± random added to every delay
    int intensity = 100;           // % of every random variation that is applied (0 = none, 200 = twice)
    bool consistentPatterns = false;   // repeated phrases are played with the same timing each time
    int maxPressMs = 1000;
    QVector<HumanizerRule> rules;
    // Note length: how long each note's keys stay down. Profile = the playback profile's key
    // hold; Fixed = lengthMs. Variation (± ms) applies in both. Holding the trigger key to
    // hold the note (Settings › Key Repeater) takes priority over all of it.
    int lengthMode = 0;            // NoteLength
    int lengthMs = 120;
    int lengthVariationMs = 0;
    int chordVariationMs = 0;      // each chord key after the first: up to this much later, at random

    QString bracketConfig() const;   // "<0-12> [6-10] {90;110}"
    // Parses the bracket form back into press/roll/run; blocks left out keep their values.
    static bool applyBracketConfig(const QString& text, ManualProfile* p, QString* error = nullptr, int* errorPos = nullptr);
    QJsonObject toJson() const;
    static ManualProfile fromJson(const QJsonObject& o);
    int advancedCount() const;       // settings beyond Basic that are in effect
};

// Automatic Humanizer: shhh plays the whole sheet by itself, so it decides when every
// note starts. Timing comes from the sheet's own timing (an imported MIDI file) or, for
// text sheets, from a base delay plus the sheet's pauses (dashes, bar lines, line breaks).
struct AutoProfile {
    QString id, name, basedOn;
    bool builtin = false;
    int baseDelayMs = 300;         // between notes of a text sheet
    int tempoPercent = 100;        // 25–400: speeds every gap up or down
    int dashPauseMs = 150;         // per dash between two notes
    int barPauseMs = 0;            // per bar line
    int linePauseMs = 0;           // per line break (none by default: a new line is just layout)
    DelayPattern sequence;         // optional: base delays by position, instead of baseDelayMs
    DelayPattern run{100};         // spacing inside {runs}
    DelayPattern roll;             // spread of [chord] keys
    int chordExtraMs = 0;          // extra delay before every chord
    int runExtraMs = 0;            // extra delay before every run
    int variationMs = 0;           // ± random ms per gap
    int variationPercent = 0;      // ± random percent per gap
    int minDelayMs = 20, maxDelayMs = 5000;
    bool useSourceTiming = true;   // follow an imported MIDI file's timing when the sheet has it
    int countdownSec = 0;          // time to switch to the game after pressing Play (0 = none, the default)
    // Note length: Profile = the playback profile's key hold · Fixed = lengthMs · Until the
    // next note = held until releaseGapMs before the next note starts. Variation (± ms)
    // applies to the first two. When a key would still be down as the next note presses it
    // again, its release comes releaseGapMs before that press, so releases never overlap.
    int chordVariationMs = 0;      // each chord key after the first: up to this much later, at random
    int lengthMode = 3;            // NoteLength (AsWritten)
    int lengthMs = 120;
    int lengthVariationMs = 0;
    int releaseGapMs = 20;
    int intensity = 100;           // % of every random variation that is applied (0 = none, 200 = twice)
    bool consistentPatterns = false;   // repeated phrases are played with the same timing each time
    // Timing curve: speed (%) through the sheet, x = 0–100 % of the way, y = 25–400 %.
    // Empty = flat. Points are kept sorted by x.
    QVector<QPoint> curve;
    QVector<HumanizerRule> rules;

    double curveAt(double t) const;          // speed % at t (0..1) through the sheet
    static QStringList curveNames();          // built-in shapes
    static QVector<QPoint> curvePreset(int index);
    static QVector<QPoint> cleanCurve(QVector<QPoint> points);
    QJsonObject toJson() const;
    static AutoProfile fromJson(const QJsonObject& o);
    int advancedCount() const;
};

// How long a note's keys stay down. UntilNext is Automatic only. AsWritten: the length the
// sheet gives the note — an imported MIDI file's note lengths, else until the next note
// starts (as Automatic plays it); Automatic's default, so notes really sound for their time.
enum class NoteLength { Profile, Fixed, UntilNext, AsWritten };
QVector<NoteLength> noteLengthModes(bool automatic);   // in the order offered
QString noteLengthName(NoteLength mode);
QString noteLengthDescription(NoteLength mode);

// Both profile systems, stored separately (humanizer.json, versioned) with their own
// active profile. Built-in profiles never change; adjusting one makes a custom copy.
class HumanizerStore : public QObject {
    Q_OBJECT
public:
    // 2: note lengths; a line break no longer pauses by default (an untouched 200 ms becomes 0).
    // 3: Automatic holds notes for their written length, and has no countdown, by default
    //    (an untouched key-hold length and 3 s countdown become those).
    static constexpr int kVersion = 3;
    static HumanizerStore& instance();

    static QVector<ManualProfile> builtinManual();
    static QVector<AutoProfile> builtinAuto();

    QVector<ManualProfile> manualProfiles() const;
    QVector<AutoProfile> autoProfiles() const;
    ManualProfile manual() const;              // the active manual profile
    AutoProfile automatic() const;             // the active automatic profile
    QString activeManualId() const { return m_activeManual; }
    QString activeAutoId() const { return m_activeAuto; }
    const ManualProfile* findManual(const QString& id) const;
    const AutoProfile* findAuto(const QString& id) const;

    void setActiveManual(const QString& id);
    void setActiveAuto(const QString& id);
    // Saves changes to a profile. A built-in one is copied first (the copy becomes active);
    // returns the id that now holds the change.
    QString saveManual(ManualProfile p);
    QString saveAuto(AutoProfile p);
    QString duplicateManual(const QString& id, const QString& name = {});
    QString duplicateAuto(const QString& id, const QString& name = {});
    bool renameManual(const QString& id, const QString& name, QString* error = nullptr);
    bool renameAuto(const QString& id, const QString& name, QString* error = nullptr);
    bool removeManual(const QString& id);
    bool removeAuto(const QString& id);
    bool resetManual(const QString& id);       // back to the built-in it came from
    bool resetAuto(const QString& id);
    void restoreDefaults();                    // the default profiles become active again; yours are kept

    // Files: {"format":"shhh-humanizer","mode":"manual"|"automatic","profile":{…}}.
    // Importing checks the mode, so a profile can never land in the other Humanizer.
    bool exportManual(const QString& id, const QString& path, QString* error = nullptr) const;
    bool exportAuto(const QString& id, const QString& path, QString* error = nullptr) const;
    QString importManual(const QString& path, QString* error = nullptr);
    QString importAuto(const QString& path, QString* error = nullptr);

    QString uniqueManualName(const QString& base) const;
    QString uniqueAutoName(const QString& base) const;
    void reload();

signals:
    void changed();

private:
    HumanizerStore();
    bool save() const;
    QString newId(const char* prefix) const;
    QVector<ManualProfile> m_manual;   // custom only
    QVector<AutoProfile> m_auto;
    QString m_activeManual = QStringLiteral("manual-default");
    QString m_activeAuto = QStringLiteral("auto-default");
};
