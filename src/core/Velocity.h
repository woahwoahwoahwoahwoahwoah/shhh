#pragma once
#include "Notation.h"
#include "Timing.h"

#include <QJsonObject>
#include <QString>
#include <QVector>

namespace Velocity {

enum class Mode { Constant, Random, Dynamic, Curve, Sheet, Speed };
enum class Shape { Rise, Fall, Swell, Wave };
enum class Preset { Linear, Log, Exp, SCurve };
struct Point {
    double x = 0;
    int v = 100;
    bool operator==(const Point&) const = default;
};

struct Settings {
    bool on = true;
    Mode mode = Mode::Sheet;
    int constant = 100;
    int randomMin = 80, randomMax = 112;
    int randomStep = 12;
    Shape shape = Shape::Swell;
    int from = 70, to = 115;
    int waveNotes = 16;
    QVector<Point> curve = defaultCurve();
    int curveEvery = 0;
    bool curveSmooth = false;
    int speedMin = 45, speedMax = 115;
    int speedSensitivity = 50, speedResponse = 50, speedSmoothing = 40;

    static QVector<Point> defaultCurve();
    static constexpr int kMin = 1, kMax = 127, kPlain = 100;
    QJsonObject toJson() const;
    static Settings fromJson(const QJsonObject& o);
    bool operator==(const Settings&) const = default;
};

QVector<QVector<int>> resolve(const Settings& s, const Notation::Sheet& played, const QVector<int>& perNote,
                              const Timing::SourceTiming& source, const QVector<int>& sourceIndex, quint64 seed);
int modeAt(const Settings& s, int index, int count, quint64 seed, int previous);
double curveAt(const QVector<Point>& points, double x);
double curveAt(const QVector<Point>& points, double x, bool smooth);
QVector<Point> presetCurve(Preset preset, int low, int high);
QVector<Point> presetCurve(Preset preset, const QVector<Point>& like);
int presetOf(const QVector<Point>& points);
QStringList presetNames();
QString presetName(Preset preset);
Settings current();
int typical(const Settings& s);
QString dynamic(int velocity);
QString describe(int velocity);
QString modeName(Mode m);
QVector<Mode> modeOrder();
class SpeedTracker {
public:
    void configure(const Settings& s);
    int strike(qint64 atUs);
    void reset();
    static constexpr qint64 kChordUs = 35000;
private:
    int m_min = 45, m_max = 115;
    double m_span = 2.5, m_response = 0.54, m_weight = 0.64;
    qint64 m_lastUs = -1;
    double m_pace = -1, m_velocity = -1;
};
QString shapeName(Shape s);

}
