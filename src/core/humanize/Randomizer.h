#pragma once
#include "Settings.h"

#include <QByteArray>
#include <QVector>
#include <functional>

namespace Humanize {

struct Note {
    int event = 0, step = 0, key = 0;
    int pitch = 60;
    qint64 start = 0, length = 0;
    int velocity = 0;
    qint64 end() const { return start + length; }
    bool operator==(const Note&) const = default;
};

double seededRandom(const QByteArray& seed);
double seededRandom(const QByteArray& seed, double power);

class DriftCurve {
public:
    DriftCurve(const RandomSettings& s, qint64 length);
    double at(qint64 us) const;
    bool flat() const { return m_values.size() < 2; }
private:
    QVector<double> m_values;
    double m_length = 1;
};

void randomize(QVector<Note>* notes, const RandomSettings& s, qint64 length);

}
