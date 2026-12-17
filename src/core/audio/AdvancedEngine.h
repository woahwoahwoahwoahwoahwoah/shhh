#pragma once
#include "Transcription.h"

#include <QString>
#include <QVector>
#include <atomic>
#include <memory>

// Audio Reader's Shhh Audio Engine: ShhhAudioEngine (in this repository), compiled into shhh. A
// transformer network hears 16 seconds of the sound at a time, both channels of it at 44.1 kHz,
// and gives whole notes: key, start, release and how hard each was struck, with how sure it is of
// each. Much slower than the Legacy engine's small network and significantly more accurate. Its
// two files (the network's shape and its weights) are beside shhh.exe, in audio-reader\advanced.
// Everything runs on this computer.
namespace Audio {

class AdvancedEngine {
public:
    static constexpr int kRate = 44100;

    // False (and `why`, in plain words) when its files aren't there.
    static bool locate(QString* shape, QString* weights, QString* why = nullptr);
    static bool available(QString* why = nullptr) { return locate(nullptr, nullptr, why); }
    static QString engineName() { return QStringLiteral("Shhh Audio Engine"); }
    // Whether this processor has the instructions (AVX2, in PCs since about 2013) it's quick with;
    // without them it gives the same notes, several times slower.
    static bool quick();

    // Used from one thread. `cancel` stops it within a moment, whatever it's doing.
    explicit AdvancedEngine(const std::atomic_bool* cancel);
    ~AdvancedEngine();
    bool load(QString* error);
    // The next interleaved frames at kRate, always as many channels (1 or 2). Returns once they're
    // heard as far as they can be. False when cancelled (`error` is empty) or when it failed.
    bool add(const float* samples, qint64 frames, int channels, QString* error);
    double heard() const;            // seconds of the recording gone through so far
    bool finish(QVector<Note>* notes, QVector<Pedal>* pedals, QString* error);

private:
    struct State;
    std::unique_ptr<State> d;
    const std::atomic_bool* m_cancel;
};

} // namespace Audio
