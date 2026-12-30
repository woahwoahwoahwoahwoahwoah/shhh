#pragma once
#include "PianistModel.h"
#include "Randomizer.h"

#include <QVector>

namespace Humanize {

struct Performance {
    struct Press { double sure = 0; int event = 0; double part = 0; };
    QVector<double> velocity;
    QVector<Press> pedal;
    QVector<int> order;
    double pedalMean = 0, pedalSpread = 0;
};

class Pianist {
public:
    static constexpr double kOwnBias = -0.53;
    bool perform(int number, const QVector<Note>& notes, Performance* out, QString* error, const std::atomic_bool* cancel,
                 const std::function<void(double)>& progress = {});

    static QVector<qint64> eventTimes(const QVector<Note>& notes, const QVector<int>& order);
    static QVector<int> eventOrder(const QVector<Note>& notes);
    static QVector<qint64> pedal(const Performance& p, const PedalSettings& s, const QVector<qint64>& times);
    static QVector<int> velocities(const Performance& p, const VelocitySettings& s, const QVector<Note>& notes);
    static double lineFor(const Performance& p, const PedalSettings& s);

private:
    PianistModel m_model;
    int m_number = 0;
};

QVector<qint64> tidyPedal(QVector<qint64> changes, qint64 shortest);
QVector<qint64> movedPedal(const QVector<qint64>& changes, const QVector<qint64>& before, const QVector<qint64>& after);

}
