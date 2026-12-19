#pragma once
#include "Score.h"

#include <QSet>

namespace Transcribe {

struct Finding {
    enum class Kind { Missing, Rhythm, Timing, Pitch, Extra, Right };
    static constexpr double kLikely = 0.7;
    int id = 0;
    Kind kind = Kind::Missing;
    double sure = 0;
    bool likely() const { return sure >= kLikely; }
    int measure = 0, staff = 1;
    Frac offset;
    int page = -1;
    QRectF box;
    QString title, why, fix;
    bool wholeMeasure = false;
    struct Change {
        enum class Do { Add, Remove, Pitch, Move, Checked, Length };
        Do what = Do::Checked;
        int id = 0;
        int midi = 60, measure = 0, staff = 1;
        Frac offset, duration;
        int wasMidi = 0;
        Frac wasOffset, wasDuration;
    };
    QVector<Change> changes;
    QVector<int> notes() const;
};

QVector<Finding> checkScore(const Score& score, const Score* read = nullptr);

bool stillApplies(const Score& s, const Finding& f);
bool applyFinding(Score* s, const Finding& f);

}
