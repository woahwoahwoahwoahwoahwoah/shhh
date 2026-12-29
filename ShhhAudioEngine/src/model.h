#pragma once
#include "ShhhAudioEngine/Engine.h"
#include "ShhhAudioEngine/SemiCRF.h"
#include <ATen/ATen.h>
#include <ATen/core/grad_mode.h>
#include <map>
#include <set>

namespace ShhhAudioEngine {
using at::Tensor;
using Tensors = std::map<std::string, Tensor>;
constexpr int symbols = 90;
inline int pitch(int k) {
    return k == 0 ? -64 : k == 1 ? -67 : k + 19;
}
struct ConvSpec {
    int hidden, output, kernel, stride;
};
struct Config {
    bool ablation = false, downsample = true, inner = true, post = true, scaling = true, disableSkip = false;
    int fs, hop, window, extra, mels, base, heads, layers, expansion, velHidden, timeHidden;
    int ctx, rnnHidden, rnnLayers, pitchDim;
    double segment, step, fMin, fMax, gamma, attentionFactor, hiddenFactor, dropout, scoreDrop, velDrop,
        timeDrop;
    std::set<std::string> attention;
    std::vector<ConvSpec> conv;
    explicit Config(const Path&);
};
Tensors loadWeights(const Path&);
void saveWeights(const Path&, const Tensors&);
struct Prediction {
    SemiCRF crf;
    Tensor context;
};
struct Attributes {
    Tensor velocities, times, tracks;
};
struct InferenceWorkspace {
    Tensor windows, inputPosition, frequencyPosition, targetPosition;
    Tensor scoreTile;
    std::vector<float> best;
    std::vector<int> next;
    struct Certainty {
        float presence, attack;
    };
    bool measure = false;
    std::vector<Certainty> certainty;
    Paths decode(const Tensor& projected, const std::vector<int64_t>& starts);
    Paths suspect(const Tensor& projected, float least);

  private:
    std::vector<float> single, forward, backward, spans, terms;
    void weigh(const float* matrix, int frames, int first, const std::vector<Interval>& path);
};
class Stitcher {
    std::map<int, Notes> tracks;
    bool ablation;

  public:
    explicit Stitcher(bool ablation) : ablation(ablation) {}
    void add(Notes notes, double offset);
    Notes soFar() const;
    Notes finish();
};
struct ValidationStats {
    double seconds = 0, loss = 0, velocityError = 0, timeError = 0;
    int64_t notes = 0, estimated = 0, matched = 0, exact = 0, target = 0, decoded = 0;
    int64_t targetFrames = 0, decodedFrames = 0, matchedFrames = 0;
    void addNotes(const Notes& prediction, const Notes& reference);
    void addPaths(const Paths& prediction, const Paths& reference, int64_t frames);
    std::map<std::string, double> metrics() const;
};
class Model {
  public:
    Config c;
    at::Device device;
    Tensors weights;
    std::set<std::string> buffers, noDecay;
    bool training = false;
    Model(const Path& config, const Path& file, const std::string& deviceName);
    Prediction predict(const Tensor& audio) const;
    Tensor logProbability(const Tensor& audio, const std::vector<Notes>& truth,
                          ValidationStats* stats = nullptr) const;
    Notes decode(const Prediction&, std::vector<int64_t>& starts, int64_t lastFrame,
                 const std::string& criterion) const;
    Tensor input(const Audio&) const;
    Notes infer(const Tensor& audio, std::vector<int64_t>& starts, int64_t lastFrame,
                const std::string& criterion, InferenceWorkspace& workspace) const;
    Notes listen(const Tensor& audio, float least, const std::string& criterion,
                 InferenceWorkspace& workspace) const;

  private:
    Tensor w(const std::string& name) const { return weights.at(name); }
    Tensor linear(const std::string&, const Tensor&) const;
    Tensor conv(const std::string&, const Tensor&, int padding = 1, int t = 1, int f = 1) const;
    Tensor mlp(const std::string&, Tensor, double dropout, bool deep = false) const;
    Tensor features(Tensor, InferenceWorkspace* workspace = nullptr) const;
    Tensor transformer(Tensor, InferenceWorkspace* workspace = nullptr) const;
    Notes render(const Tensor& context, const Paths&, std::vector<int64_t>& starts,
                 int64_t lastFrame, const std::string& criterion) const;
    Tensor recurrent(Tensor) const;
    SemiCRF pairwise(Tensor) const;
    Attributes attributes(const Tensor&, const Paths&) const;
};
}
