#pragma once
#include "DelayPattern.h"

#include <QJsonObject>
#include <QObject>
#include <QPoint>
#include <QVector>

struct HumanizerRule {
    enum class When { Chord, Run, SingleNote, AfterBar, AfterDash, LineStart, Repeated, EveryNth, Above, Below, FirstNote, LongGap };
    enum class Do { Add, Scale, Set };
    enum class Target { Gap, Press, Roll, Run };
    When when = When::Chord;
    int param = 0;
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

struct ManualProfile {
    QString id, name, basedOn;
    bool builtin = false;
    DelayPattern press;
    DelayPattern roll;
    DelayPattern run{100};
    int repeatIntervalMs = 120;
    int repeatLimit = 0;
    int variationMs = 0;
    int intensity = 100;
    bool consistentPatterns = false;
    int maxPressMs = 1000;
    QVector<HumanizerRule> rules;
    int lengthMode = 0;
    int lengthMs = 120;
    int lengthVariationMs = 0;
    int chordVariationMs = 0;

    QString bracketConfig() const;
    static bool applyBracketConfig(const QString& text, ManualProfile* p, QString* error = nullptr, int* errorPos = nullptr);
    QJsonObject toJson() const;
    static ManualProfile fromJson(const QJsonObject& o);
    int advancedCount() const;
};

struct AutoProfile {
    QString id, name, basedOn;
    bool builtin = false;
    int baseDelayMs = 300;
    int tempoPercent = 100;
    int dashPauseMs = 150;
    int barPauseMs = 0;
    int linePauseMs = 0;
    DelayPattern sequence;
    DelayPattern run{100};
    DelayPattern roll;
    int chordExtraMs = 0;
    int runExtraMs = 0;
    int variationMs = 0;
    int variationPercent = 0;
    int minDelayMs = 20, maxDelayMs = 5000;
    bool useSourceTiming = true;
    int countdownSec = 0;
    int chordVariationMs = 0;
    int lengthMode = 3;
    int lengthMs = 120;
    int lengthVariationMs = 0;
    int releaseGapMs = 20;
    int intensity = 100;
    bool consistentPatterns = false;
    QVector<QPoint> curve;
    QVector<HumanizerRule> rules;

    double curveAt(double t) const;
    static QStringList curveNames();
    static QVector<QPoint> curvePreset(int index);
    static QVector<QPoint> cleanCurve(QVector<QPoint> points);
    QJsonObject toJson() const;
    static AutoProfile fromJson(const QJsonObject& o);
    int advancedCount() const;
};

enum class NoteLength { Profile, Fixed, UntilNext, AsWritten };
QVector<NoteLength> noteLengthModes(bool automatic);
QString noteLengthName(NoteLength mode);
QString noteLengthDescription(NoteLength mode);

class HumanizerStore : public QObject {
    Q_OBJECT
public:
    static constexpr int kVersion = 3;
    static HumanizerStore& instance();

    static QVector<ManualProfile> builtinManual();
    static QVector<AutoProfile> builtinAuto();

    QVector<ManualProfile> manualProfiles() const;
    QVector<AutoProfile> autoProfiles() const;
    ManualProfile manual() const;
    AutoProfile automatic() const;
    QString activeManualId() const { return m_activeManual; }
    QString activeAutoId() const { return m_activeAuto; }
    const ManualProfile* findManual(const QString& id) const;
    const AutoProfile* findAuto(const QString& id) const;

    void setActiveManual(const QString& id);
    void setActiveAuto(const QString& id);
    QString saveManual(ManualProfile p);
    QString saveAuto(AutoProfile p);
    void changeManual(ManualProfile p);
    void changeAuto(AutoProfile p);
    bool changedManual(const QString& id) const;
    bool changedAuto(const QString& id) const;
    QString saveManualAs(const QString& name);
    QString saveAutoAs(const QString& name);
    QString duplicateManual(const QString& id, const QString& name = {});
    QString duplicateAuto(const QString& id, const QString& name = {});
    bool renameManual(const QString& id, const QString& name, QString* error = nullptr);
    bool renameAuto(const QString& id, const QString& name, QString* error = nullptr);
    bool removeManual(const QString& id);
    bool removeAuto(const QString& id);
    bool resetManual(const QString& id);
    bool resetAuto(const QString& id);
    void restoreDefaults();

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
    QVector<ManualProfile> m_manual, m_manualChanged;
    QVector<AutoProfile> m_auto, m_autoChanged;
    QString m_activeManual = QStringLiteral("manual-default");
    QString m_activeAuto = QStringLiteral("auto-default");
};
