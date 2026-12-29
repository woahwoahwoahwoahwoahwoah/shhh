#pragma once
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace ShhhAudioEngine {
using Path = std::filesystem::path;
struct Note {
    double start, end;
    int pitch, velocity;
    bool hasOnset = true, hasOffset = true;
    float presence = 1, attack = 1;
};
using Notes = std::vector<Note>;
struct Audio {
    int sampleRate, channels;
    std::vector<float> samples;
    int64_t frames() const { return static_cast<int64_t>(samples.size()) / channels; }
};
Audio readAudio(const Path&, int sampleRate, double start = 0, double duration = 0);
Notes resolveOverlaps(Notes notes);
Notes readMidi(const Path&, bool extendSustain = false, double pedalOffset = 0);
void writeMidi(const Path&, const Notes&);

struct TranscriptionOptions {
    Path weights, config;
    std::string device = "cpu", velocity = "hamming";
    double segmentSize = 0, segmentHopSize = 0;
    bool reference = false;
};
Notes transcribe(const Path& audio, const TranscriptionOptions& options);
class Transcriber {
  public:
    explicit Transcriber(const TranscriptionOptions& options);
    ~Transcriber();
    int sampleRate() const;
    double lookahead() const;
    void add(const float* samples, int64_t frames, int channels);
    Notes soFar() const;
    Notes finish();

  private:
    struct State;
    std::unique_ptr<State> state;
};

class Listener {
  public:
    explicit Listener(const TranscriptionOptions& options, float least = 0.5f);
    ~Listener();
    int sampleRate() const;
    int64_t window() const;
    void listen(const float* samples, int channels, double from);
    double until() const;
    Notes notes() const;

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
}
