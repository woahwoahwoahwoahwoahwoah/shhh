#pragma once
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace ShhhAudioEngine {
using Path = std::filesystem::path;
struct Note {
    double start, end;   // seconds
    int pitch, velocity; // negative pitch encodes a MIDI control number
    bool hasOnset = true, hasOffset = true;
    // How sure the network is, 0-1 (Transcriber only): that the key sounds between these times,
    // and that it is struck at the first of them.
    float presence = 1, attack = 1;
};
using Notes = std::vector<Note>;
struct Audio {
    int sampleRate, channels;
    std::vector<float> samples; // interleaved
    int64_t frames() const { return static_cast<int64_t>(samples.size()) / channels; }
};
// A positive duration selects a slice, zero padded beyond either boundary.
Audio readAudio(const Path&, int sampleRate, double start = 0, double duration = 0);
Notes resolveOverlaps(Notes notes);
Notes readMidi(const Path&, bool extendSustain = false, double pedalOffset = 0);
void writeMidi(const Path&, const Notes&);

struct TranscriptionOptions {
    Path weights, config;
    std::string device = "cpu", velocity = "hamming";
    double segmentSize = 0, segmentHopSize = 0; // zero uses the model default
    bool reference = false; // original dense FP32 implementation for comparisons
};
Notes transcribe(const Path& audio, const TranscriptionOptions& options);
// The same for sound that arrives piece by piece: only one segment is ever held in memory.
class Transcriber {
  public:
    explicit Transcriber(const TranscriptionOptions& options);
    ~Transcriber();
    int sampleRate() const;
    double lookahead() const; // seconds of sound a moment needs after it before its notes settle
    // The next interleaved frames at sampleRate(), with the same channels every time.
    void add(const float* samples, int64_t frames, int channels);
    Notes finish();

  private:
    struct State;
    std::unique_ptr<State> state;
};

void createDataset(const Path& root, const Path& csv, const Path& out, bool extendSustain);
struct EvaluationOptions {
    bool extendReference = true, extendEstimate = false, alignOnset = false;
    double dither = 0, pedalOffset = 0, onsetTolerance = 0.05;
    int workers = 1;
    Path output;
};
void evaluate(const Path& estimate, const Path& reference, const EvaluationOptions& options);
struct PlotOptions {
    bool offset = false, absolute = false, cumulative = false;
    int pitch = -1;
    double limit = 50;
    std::vector<std::string> labels;
    Path output = "deviation.svg";
};
void plotDeviation(const std::vector<Path>& inputs, const PlotOptions&);
struct TrainingOptions {
    Path checkpoint, config, weights, root, train, validation, noise, impulse;
    std::string device = "cpu";
    int batchSize = 4, iterations = 180000, saveEvery = 500, workers = 2, replicas = 1;
    double hop = 0, chunk = 0, clipQuantile = 0.8, maxLR = 2e-4, decay = 1e-4;
    bool augment = false, tf32 = false;
    uint32_t seed = 1234;
};
void train(const TrainingOptions&);
} // namespace ShhhAudioEngine
