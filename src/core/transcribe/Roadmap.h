#pragma once
#include <QList>
#include <QString>
#include <QVector>

namespace Transcribe {

struct RoadMark {
    QString label;
    bool atEnd = false;
};

struct RoadJump {
    QString to, until, then;
    bool repeats = false;
};

struct RoadMeasure {
    bool repeatStart = false;
    int repeatEnd = 0;
    bool sectionEnd = false;
    QVector<RoadMark> marks;
    QVector<RoadJump> jumps;
};

struct RoadEnding {
    int first = 0, last = 0;
    QList<int> passes;
    bool closed = true;
};

struct Roadmap {
    QVector<RoadMeasure> measures;
    QVector<RoadEnding> endings;

    bool isPlain() const;
    QVector<int> order() const;
};

}
