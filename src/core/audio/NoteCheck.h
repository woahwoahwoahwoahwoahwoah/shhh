#pragma once
#include "Transcription.h"

#include <atomic>
#include <functional>

namespace Audio {

struct Finding {
    enum class Kind { Missing, Pitch, Extra, Timing, Chord, Right };
    static constexpr double kLikely = 0.7;
    int id = 0;
    Kind kind = Kind::Missing;
    double sure = 0;
    bool likely() const { return sure >= kLikely; }
    double at = 0;
    QString title, why, fix;
    struct Change {
        int id = 0;
        bool remove = false;
        int midi = 60, velocity = 80;
        double start = 0, end = 0;
        int wasMidi = 0;
        double wasStart = 0, wasEnd = 0;
    };
    QVector<Change> changes;
    QVector<int> notes() const;
};

QVector<Finding> checkNotes(const Transcription& t, const Activations& a, const QVector<qint16>& sound, const Settings& s,
                            const std::atomic_bool* cancel = nullptr, const std::function<void(double)>& progress = {});

bool stillApplies(const Transcription& t, const Finding& f);
bool applyFinding(Transcription* t, const Finding& f);

}
