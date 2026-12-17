#pragma once
#include <QString>
#include <QVector>

// Audio Reader's note model: Basic Pitch (Spotify, Apache-2.0), a neural network that hears
// which piano keys sound and start in a stretch of audio, run by ONNX Runtime (Microsoft, MIT).
// Both ship in an "audio-reader" folder beside shhh.exe; the runtime is loaded only when a
// recording is read. Everything runs on this computer, and the runtime's telemetry is off.
//
// The model hears windows of kWindow samples (mono, 22050 Hz, 2 seconds) and gives back, for
// each of kFrames frames in it (one every 256 samples, centered on them), how strongly each of
// the 88 keys sounds ("note") and starts ("onset"), 0–1.
//
// Another model can take its place behind the same interface: see `Model`.
namespace Audio {

class NoteModel {
public:
    static constexpr int kWindow = 43844;            // samples a window
    static constexpr int kFrames = 172;              // frames a window gives
    static constexpr int kEdge = 15;                 // frames at each end left out (less context there)
    static constexpr int kUsable = kFrames - 2 * kEdge;   // 142 frames a window keeps
    static constexpr int kStep = kUsable * 256;      // windows start this far apart (frames fall evenly)
    static constexpr int kLead = kEdge * 256;        // silence before the first window: frame 0 at the recording's start

    NoteModel();
    ~NoteModel();
    NoteModel(const NoteModel&) = delete;
    NoteModel& operator=(const NoteModel&) = delete;

    // Where the runtime and the model are: beside shhh.exe ("audio-reader"), else a development
    // checkout's third_party folder. False (and `why`, in plain words) when they aren't there.
    static bool locate(QString* runtime, QString* model, QString* why = nullptr);
    static bool available(QString* why = nullptr) { return locate(nullptr, nullptr, why); }
    static QString engineName();                     // "Basic Pitch · ONNX Runtime 1.32.0"

    // Loads the runtime and the model. False (and `error`) when either can't be used: missing
    // files, a missing Visual C++ runtime, a damaged model.
    bool load(QString* error);
    bool loaded() const { return m_session != nullptr; }
    // `count` windows of kWindow samples one after another; `note` and `onset` get count ×
    // kFrames × 88 values each.
    bool run(const float* windows, int count, float* note, float* onset, QString* error);
    // When the runtime couldn't load for want of the Visual C++ runtime (links to it).
    static bool missingVcRuntime();

private:
    struct Api;
    Api* m_api = nullptr;
    void* m_env = nullptr;
    void* m_session = nullptr;
    void* m_memory = nullptr;
    void release();
};

} // namespace Audio
