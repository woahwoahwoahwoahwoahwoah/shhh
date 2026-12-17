#pragma once
#include "AdvancedEngine.h"
#include "NoteModel.h"
#include "Transcription.h"

#include <atomic>
#include <functional>
#include <memory>

// Hearing a recording's whole sound once, piece by piece (a long one is never held in memory
// whole): by the Legacy engine's note model, by the Shhh Audio Engine, or by both in one pass.
// Used from a worker thread.
namespace Audio {

// What came of it.
struct Hearing {
    Activations activations;     // what the note model heard, per frame and key (empty when it didn't listen)
    Waveform waveform;
    Heard advanced;              // the Shhh Audio Engine's notes (when it listened)
    double seconds = 0;
};

class Ears {
public:
    explicit Ears(const std::atomic_bool* cancel) : m_cancel(cancel) {}
    // Makes ready who listens: the Shhh Audio Engine with the Legacy one beside it as a second opinion
    // (left out when its model is missing), the Legacy engine alone, or nobody (Off: only the waveform). False, and why, when the one
    // asked for can't.
    bool load(Engine engine, QString* error);
    QString name() const { return m_name; }          // "Shhh Audio Engine", "Basic Pitch · ONNX Runtime 1.32.0"
    // `progress`: seconds heard so far and in all (0: not known yet). False when cancelled (`error`
    // is empty) or it couldn't: nothing partial is ever given back as if it were whole.
    bool listen(const QString& path, Hearing* out, QString* error, const std::function<void(double heard, double total)>& progress = {});

private:
    const std::atomic_bool* m_cancel;
    std::unique_ptr<NoteModel> m_model;
    std::unique_ptr<AdvancedEngine> m_advanced;
    QString m_name;
};

QString clockText(double seconds);                   // "3:07", "1:02:40"
// How much longer something takes, roughly, from how far it got: "about 2 min left" (empty: can't tell yet).
QString timeLeft(double elapsedSeconds, double part);

} // namespace Audio
