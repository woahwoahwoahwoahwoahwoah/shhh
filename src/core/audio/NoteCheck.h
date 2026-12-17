#pragma once
#include "Transcription.h"

#include <atomic>
#include <functional>

// Advanced Auto-Check for a recording: a second look at a transcription, by other means than made
// it. The notes came from a neural model's guesses; this goes back to the recording itself and
// measures it — the strength of each key's own overtones just before and just after a moment, those
// other notes can't explain — and compares that with what was written:
//
//   missing    the model half-heard a note, left it out, and its overtones do rise in the sound there
//              (or a held key is struck again)
//   pitch      a note's own overtones aren't there, and another key's are: an octave or a semitone off
//   extra      nothing of it is in the sound but the overtones of a louder note
//   timing     its sound starts clearly earlier or later than written
//   chord      notes that start together in the sound, written far enough apart to be split
//   right      notes marked doubtful whose sound is plainly there
//
// Nothing is changed by looking: every finding is a suggestion with its reason and what would be
// done, applied only when you say so.
namespace Audio {

struct Finding {
    enum class Kind { Missing, Pitch, Extra, Timing, Chord, Right };
    static constexpr double kLikely = 0.7;
    int id = 0;
    Kind kind = Kind::Missing;
    double sure = 0;                 // 0–1
    bool likely() const { return sure >= kLikely; }
    double at = 0;                   // seconds into the recording
    QString title, why, fix;         // what's wrong, how that was found, what applying it does
    // A note changed (by id, as it was when checked), removed, or a new one (id 0).
    struct Change {
        int id = 0;
        bool remove = false;
        int midi = 60, velocity = 80;
        double start = 0, end = 0;
        int wasMidi = 0;
        double wasStart = 0, wasEnd = 0;
    };
    QVector<Change> changes;
    QVector<int> notes() const;      // the ids of the notes it's about
};

// `sound`: the whole recording, mono at 22050 Hz, 16 bits. `progress` gets 0–1; empty when cancelled.
QVector<Finding> checkNotes(const Transcription& t, const Activations& a, const QVector<qint16>& sound, const Settings& s,
                            const std::atomic_bool* cancel = nullptr, const std::function<void(double)>& progress = {});

// Whether the notes a finding is about are still as they were when it was made.
bool stillApplies(const Transcription& t, const Finding& f);
// Makes its change (the notes count as checked by you). False, and nothing changed, when it no longer applies.
bool applyFinding(Transcription* t, const Finding& f);

} // namespace Audio
