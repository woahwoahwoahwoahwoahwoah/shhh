#pragma once
#include <QString>
#include <QStringList>
#include <atomic>
#include <functional>

// Reading a recording's sound: any audio file, or a video's soundtrack — decoded by Windows'
// own decoders (Media Foundation), or Qt Multimedia's FFmpeg for what those can't read — mixed
// to mono and resampled to the rate the note model hears (22050 Hz), piece by piece, so a long
// recording never has to fit in memory at once. Nothing waits forever: a decoder that stops
// giving sound is stopped and said so.
namespace Audio {

struct SourceInfo {
    qint64 durationMs = -1;      // -1: not known (yet)
    qint64 samples = 0;          // decoded, at 22050 Hz
    bool converted = false;      // mixed down or resampled here
    QString decoder;             // "Windows" (Media Foundation) or "FFmpeg" (Qt Multimedia)
};

// The file types offered in the file picker (anything FFmpeg reads is still tried).
QStringList mediaExtensions();   // "mp3", "wav", …
bool isVideoExtension(const QString& suffix);
QString mediaFilter();           // for QFileDialog

// Decodes `path`, calling `sink` with each piece of mono samples at 22050 Hz, in order; `sink`
// returns false to stop. `progress` gets the position and the length (ms) as it goes. Runs an
// event loop of its own until it's done: call it from a worker thread. False (and `error`, in
// plain words) when the file has no sound that can be read, or it was cancelled.
using SampleSink = std::function<bool(const float* samples, qint64 count)>;
bool decode(const QString& path, const SampleSink& sink, const std::atomic_bool* cancel, SourceInfo* info, QString* error,
            const std::function<void(qint64 positionMs, qint64 durationMs)>& progress = {});

// The same sound at another rate, in stereo when it has two channels: `channels` (1 or 2, the same
// throughout) interleaved samples a frame.
struct WideSink {
    int rate = 44100;
    std::function<bool(const float* samples, qint64 frames, int channels)> sink;
};
// Both at once, in one pass over the file: each piece goes to `sink`, then to `wide`.
bool decode(const QString& path, const SampleSink& sink, const WideSink& wide, const std::atomic_bool* cancel, SourceInfo* info, QString* error,
            const std::function<void(qint64 positionMs, qint64 durationMs)>& progress = {});

} // namespace Audio
