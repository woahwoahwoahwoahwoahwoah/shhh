#pragma once
#include "DelayProfiles.h"
#include "Humanizer.h"
#include "Notation.h"
#include "Preferences.h"

#include <QJsonObject>
#include <QStringList>
#include <QVector>

namespace Timing {

struct SourceTiming {
    bool valid = false;
    QString source;
    QVector<qint64> onsetUs;
    QVector<qint64> durationUs;
    QVector<int> velocity;
    QVector<QVector<qint64>> keyOffsetUs;
    QVector<qint64> heldUs;
    QVector<QVector<qint64>> keyHeldUs;
    bool keyLengths = false;
    QVector<QVector<int>> keyVelocity;
    QVector<QVector<int>> keyTrack;
    QVector<QVector<int>> keyFold;
    struct Track { int index = 0; QString name; };
    QVector<Track> tracks;
    QVector<qint64> pedalUs;
};
constexpr int kKeyLengths = 3;
QString textHash(const QString& text);
QVector<qint64> pedalOf(const QJsonObject& timing);
QJsonObject withPedal(const QJsonObject& timing, const QVector<qint64>& changes);
SourceTiming sourceFor(const QJsonObject& timing, const QString& text, int eventCount);

QStringList noteIds(const QString& text, const Notation::Sheet& sheet);

struct Perf {
    int pressMs = 0;
    QVector<int> stepOffsetMs;
    QVector<QVector<int>> keyOffsetMs;
    int holdMs = 30;
    QVector<QVector<int>> keyHoldMs;
    int strikes = 0;
    int velocity = 0;
    bool ownLength = false;
    int miss = 0;
    QChar wrongFrom, wrongTo;
    QStringList why;
    int lengthMs() const;
    int holdOf(int step, int key) const;
    int endMs() const;
};

struct PedalMove {
    int atMs = 0;
    bool down = false;
    bool late = false;
    bool operator==(const PedalMove&) const = default;
};
constexpr int kLeastLiftMs = 40;

struct NotePlan {
    int index = 0;
    QString id;
    QString display;
    qint64 originalStartMs = 0;
    qint64 startMs = 0;
    int baseGapMs = 0;
    int gapMs = 0;
    QStringList gapWhy;
    int durationMs = 0;
    QVector<QVector<int>> keyDurationMs;
    int velocity = -1;
    bool hasOverride = false;
    bool customHold = false;
    Perf manual, automatic;
    bool pedalDown = false;
    QVector<PedalMove> pedal;
};

struct Plan {
    QVector<NotePlan> notes;
    bool original = false;
    qint64 totalMs = 0;
    qint64 originalTotalMs = 0;
    bool sourceTiming = false;
    quint64 seed = 0;
    int pedals = 0;
};

struct Input {
    QString text;
    const Notation::Sheet* sheet = nullptr;
    SourceTiming source;
    QVector<int> sourceIndex;
    ManualProfile manual;
    AutoProfile automatic;
    DelayProfile manualDelays, autoDelays;
    quint64 seed = 0;
    int holdMs = 30;
    int speedPercent = 100;
    struct Section { int first = 0, last = -1; bool hasManual = false, hasAuto = false; ManualProfile manual; AutoProfile automatic; };
    QVector<Section> sections;
    bool original = false;
    NaturalPlaying natural;
    bool keyLengths = true;
};
using Section = Input::Section;
Plan resolve(const Input& in);
QVector<double> difficulty(const Plan& plan, const QVector<Notation::Event>& events);

struct Pattern { QStringList notes; QVector<int> starts; };
QVector<Pattern> findPatterns(const QStringList& notes, int minLength = 3, int maxLength = 8);
QVector<int> patternSources(const QVector<Pattern>& patterns, int count);

}
