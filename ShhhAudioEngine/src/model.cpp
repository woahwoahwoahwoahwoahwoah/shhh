#include "model.h"
#include "input_cache.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace ShhhAudioEngine {
Tensor Model::input(const Audio& audio) const {
    return at::from_blob(const_cast<float*>(audio.samples.data()), {audio.frames(), audio.channels},
                         at::kFloat)
        .transpose(0, 1)
        .to(device, at::kFloat, false, true);
}

Attributes Model::attributes(const Tensor& ctx, const Paths& paths) const {
    std::vector<int64_t> a, b, k;
    for (int64_t track = 0; track < int64_t(paths.size()); ++track) {
        auto base = (c.ablation ? track / symbols : track) * ctx.size(2);
        for (auto [start, end] : paths[track]) {
            a.push_back(base + start);
            b.push_back(base + end);
            k.push_back(track);
        }
    }
    if (k.empty())
        return {};
    auto flat = ctx.flatten(0, 2);
    auto u = flat.index_select(0, at::tensor(a, at::kLong).to(device));
    auto v = flat.index_select(0, at::tensor(b, at::kLong).to(device));
    auto tracks = at::tensor(k, at::kLong).to(device);
    auto x = at::cat({u, v, u * v}, -1);
    if (c.ablation)
        x = at::cat({x, w("pitchEmbedding.weight").index_select(0, tracks.remainder(symbols))}, -1);
    return {mlp("velocityPredictor", x, c.velDrop, c.ablation),
            mlp("refinedOFPredictor", x, c.timeDrop, c.ablation), tracks};
}

// Log density of a continuous Bernoulli parameterized by its logit.
// Near zero use the series of log(expm1(x)/x) to avoid cancellation.
static Tensor timeLogProb(Tensor logits, Tensor target) {
    Tensor magnitude = logits.abs().clamp_min(1e-3);
    auto normalizer = logits.clamp_min(0) + (-(-magnitude).expm1()).log() - magnitude.log();
    normalizer = at::where(logits.abs() < 1e-3, logits / 2 + logits.square() / 24, normalizer);
    return logits * target - normalizer;
}

static double refinement(double x);
Tensor Model::logProbability(const Tensor& audio, const std::vector<Notes>& truth,
                             ValidationStats* stats) const {
    auto prediction = predict(audio);
    const auto t = prediction.context.size(2);
    TORCH_CHECK(audio.size(0) == truth.size(), "Batch length mismatch");
    Paths paths(truth.size() * symbols);
    std::vector<float> offsets, presence;
    std::vector<int64_t> velocities;
    for (size_t i = 0; i < truth.size(); ++i) {
        for (int k = 0; k < symbols; ++k) {
            auto& track = paths[i * symbols + k];
            for (const auto& note : truth[i]) {
                if (pitch(k) != note.pitch)
                    continue;
                double start = note.start * c.fs / c.hop, end = note.end * c.fs / c.hop;
                int64_t a = int64_t(std::nearbyint(start)), b = int64_t(std::nearbyint(end));
                TORCH_CHECK(0 <= a && a <= b && b < t && note.velocity >= 0 && note.velocity < 128,
                            "Invalid training annotation");
                if (!track.empty() && (a < track.back().second || track.back() == Interval(a, b))) {
                    track.back().second = b;
                    offsets.back() = float(end - b);
                    presence.back() = note.hasOffset;
                    continue;
                }
                track.emplace_back(a, b);
                velocities.push_back(note.velocity);
                offsets.insert(offsets.end(), {float(start - a), float(end - b)});
                presence.insert(presence.end(), {float(note.hasOnset), float(note.hasOffset)});
            }
        }
    }
    auto result = prediction.crf.logProbability(paths);
    if (stats) {
        TORCH_CHECK(truth.size() == 1, "Validation requires a single segment");
        stats->addPaths(prediction.crf.decode(), paths, t);
        std::vector<int64_t> starts;
        auto notes = decode(prediction, starts, t - 1, "hamming");
        stats->addNotes(resolveOverlaps(std::move(notes)), truth.front());
    }
    if (!velocities.empty()) {
        auto attr = attributes(prediction.context, paths);
        auto velocity = at::tensor(velocities, at::kLong).to(device).unsqueeze(1);
        auto logp = attr.velocities.log_softmax(-1).gather(1, velocity).squeeze(1);
        auto refined = at::tensor(offsets).to(device).view({-1, 2}) * 0.99 + 0.5;
        if (stats) {
            auto means = at::matmul(attr.velocities.softmax(-1), at::arange(128, attr.velocities.options()));
            stats->velocityError += (means - velocity.squeeze(1)).square().sum().item<double>();
            auto times = attr.times.narrow(1, 0, 2).cpu().contiguous();
            for (size_t i = 0; i < offsets.size(); ++i)
                stats->timeError += std::pow(refinement(times.data_ptr<float>()[i]) - offsets[i], 2);
        }
        logp = logp + timeLogProb(attr.times.narrow(1, 0, 2), refined).sum(1);
        if (!c.ablation) {
            auto flags = at::tensor(presence).to(device).view({-1, 2});
            auto logits = attr.times.narrow(1, 2, 2);
            logp = logp + (flags * logits - at::softplus(logits)).sum(1);
        }
        result = result.scatter_add(0, attr.tracks, logp);
    }
    return result.view({-1, symbols});
}

static double refinement(double x) {
    if (std::abs(x) < 1e-3)
        return x / (12 * 0.99);
    return std::clamp((-1 / std::expm1(-x) - 1 / x - 0.5) / 0.99, -0.5, 0.5);
}

Notes Model::decode(const Prediction& prediction, std::vector<int64_t>& starts, int64_t lastFrame,
                    const std::string& criterion) const {
    return render(prediction.context, prediction.crf.decode(starts), starts, lastFrame, criterion);
}

Notes Model::render(const Tensor& context, const Paths& paths, std::vector<int64_t>& starts,
                    int64_t lastFrame, const std::string& criterion) const {
    auto attr = attributes(context, paths);
    starts.assign(symbols, 0);
    if (!attr.tracks.defined())
        return {};
    auto probs = attr.velocities.softmax(-1);
    auto values = at::arange(128, probs.options());
    Tensor v;
    if (criterion == "hamming")
        v = probs.argmax(-1);
    else if (criterion == "mse")
        v = (probs * values).sum(-1).round();
    else if (criterion == "mae")
        v = (probs.cumsum(-1) > 0.5).to(at::kInt).argmax(-1);
    else if (criterion == "match")
        v = at::matmul(probs, ((values.unsqueeze(1) - values).abs() < 12.8).to(at::kFloat)).argmax(-1);
    else
        throw std::invalid_argument("Unknown velocity criterion");
    v = v.to(at::kCPU, at::kLong);
    auto times = attr.times.cpu();
    auto velocities = v.accessor<int64_t, 1>();
    auto timesData = times.accessor<float, 2>();
    const double frame = double(c.hop) / c.fs;
    Notes result;
    int64_t i = 0;
    for (int k = 0; k < symbols; ++k) {
        double last = 0;
        for (auto [a, b] : paths[k]) {
            auto row = timesData[i];
            auto start = std::max(last, (a + refinement(row[0])) * frame);
            auto end = std::max(start + 1e-8, (b + refinement(row[1])) * frame);
            bool onset = c.ablation || a > 0 || row[2] > 0;
            bool offset = c.ablation || b < lastFrame || row[3] > 0;
            result.push_back({start, end, pitch(k), int(velocities[i]), onset, offset});
            if (offset)
                starts[k] = b;
            last = end;
            ++i;
        }
    }
    return result;
}

Notes transcribe(const Path& path, const TranscriptionOptions& options) {
    at::NoGradGuard guard;
    Model model(options.config, options.weights, options.device);
    const auto& c = model.c;
    double segment = options.segmentSize ? options.segmentSize : c.segment;
    double step = options.segmentHopSize ? options.segmentHopSize : std::min(c.step, segment);
    if (!(step > 0 && segment >= step) || !std::isfinite(segment))
        throw std::invalid_argument("Require 0 < segment hop <= segment duration");
    auto audio = readAudio(path, c.fs);
    auto width = int64_t(std::ceil(segment * c.fs));
    auto stride = int64_t(std::ceil(step * c.fs / c.hop)) * c.hop;
    double lead = segment - step;
    int64_t pad = int64_t(std::ceil(lead * c.fs));
    const auto length = audio.frames();
    const bool fast = c.inner && !options.reference;
    std::optional<InputCache> input;
    InferenceWorkspace workspace;
    Tensor x;
    if (fast)
        input.emplace(std::move(audio), width, model.device);
    else
        x = at::constant_pad_nd(model.input(audio), {pad, pad});
    std::vector<int64_t> starts(symbols, int64_t(std::floor(lead * c.fs / c.hop)));
    Stitcher stitcher(c.ablation);
    // A window that starts beyond the recording only contains artificial padding.
    const auto stop = fast ? length + pad : x.size(1);
    for (int64_t i = 0; i < stop; i += stride) {
        auto part = fast ? input->get(i - pad) : x.slice(1, i, i + width);
        if (part.size(1) < width && !c.ablation)
            part = at::constant_pad_nd(part, {0, width - part.size(1)});
        for (auto& a : starts)
            a = std::min(a, (part.size(1) + c.hop - 1) / c.hop);
        auto lastFrame = int64_t(std::nearbyint(double(width) / c.hop));
        auto notes =
            fast ? model.infer(part.unsqueeze(0), starts, lastFrame, options.velocity, workspace)
                 : model.decode(model.predict(part.unsqueeze(0)), starts, lastFrame, options.velocity);
        for (auto& a : starts)
            a = std::max<int64_t>(0, a - stride / c.hop);
        stitcher.add(std::move(notes), double(i) / c.fs - lead);
    }
    return stitcher.finish();
}

void Stitcher::add(Notes notes, double offset) {
    for (auto& e : notes) {
        e.start = std::max(0., e.start + offset);
        e.end = std::max(e.start, e.end + offset);
        auto& track = tracks[e.pitch];
        if (!ablation && !track.empty() && e.start < track.back().end) {
            auto& previous = track.back();
            if (e.hasOnset)
                previous = e;
            else {
                previous.hasOffset = e.hasOffset;
                previous.end = std::max(previous.end, e.end);
            }
        } else if (e.hasOnset)
            track.push_back(e);
    }
}

Notes Stitcher::finish() {
    Notes result;
    for (auto& [key, track] : tracks) {
        if (!track.empty())
            track.back().hasOffset = true;
        for (auto& e : track)
            if (e.hasOffset)
                result.push_back(e);
    }
    tracks.clear();
    return resolveOverlaps(std::move(result));
}

struct Transcriber::State {
    Model model;
    InferenceWorkspace workspace;
    Stitcher stitcher;
    std::string velocity;
    int channels = 0;
    int64_t width, stride, pad;       // samples
    double lead;                      // seconds
    int64_t segment = 0, total = 0;   // where the next segment starts (padded), frames so far
    std::vector<float> pending;       // interleaved frames from `base` on
    int64_t base = 0;
    std::vector<int64_t> starts;

    explicit State(const TranscriptionOptions& options)
        : model(options.config, options.weights, options.device), stitcher(model.c.ablation), velocity(options.velocity) {
        const auto& c = model.c;
        if (!c.inner)
            throw std::invalid_argument("This network reads whole recordings only");
        const double seconds = options.segmentSize ? options.segmentSize : c.segment;
        const double step = options.segmentHopSize ? options.segmentHopSize : std::min(c.step, seconds);
        if (!(step > 0 && seconds >= step) || !std::isfinite(seconds))
            throw std::invalid_argument("Require 0 < segment hop <= segment duration");
        width = int64_t(std::ceil(seconds * c.fs));
        stride = int64_t(std::ceil(step * c.fs / c.hop)) * c.hop;
        lead = seconds - step;
        pad = int64_t(std::ceil(lead * c.fs));
        starts.assign(symbols, int64_t(std::floor(lead * c.fs / c.hop)));
        workspace.measure = true;
    }
    void hear() {
        const auto& c = model.c;
        auto part = at::zeros({channels, width}, at::TensorOptions().dtype(at::kFloat).device(at::kCPU));
        const int64_t first = segment - pad, from = std::max<int64_t>(0, first), to = std::min(total, first + width);
        float* out = part.data_ptr<float>();
        for (int64_t i = from; i < to; ++i)
            for (int ch = 0; ch < channels; ++ch)
                out[ch * width + i - first] = pending[size_t((i - base) * channels + ch)];
        for (auto& a : starts)
            a = std::min(a, (width + c.hop - 1) / c.hop);
        const auto lastFrame = int64_t(std::nearbyint(double(width) / c.hop));
        stitcher.add(model.infer(part.to(model.device).unsqueeze(0), starts, lastFrame, velocity, workspace),
                     double(segment) / c.fs - lead);
        for (auto& a : starts)
            a = std::max<int64_t>(0, a - stride / c.hop);
        segment += stride;
        const int64_t keep = std::clamp<int64_t>(segment - pad, base, total);
        pending.erase(pending.begin(), pending.begin() + (keep - base) * channels);
        base = keep;
    }
};

Transcriber::Transcriber(const TranscriptionOptions& options) : state(std::make_unique<State>(options)) {}
Transcriber::~Transcriber() = default;
int Transcriber::sampleRate() const { return state->model.c.fs; }
double Transcriber::lookahead() const { return double(state->width - state->pad) / state->model.c.fs; }
void Transcriber::add(const float* samples, int64_t frames, int channels) {
    auto& s = *state;
    if (channels < 1 || (s.channels && s.channels != channels))
        throw std::invalid_argument("Expected the same channels throughout");
    s.channels = channels;
    s.pending.insert(s.pending.end(), samples, samples + frames * channels);
    s.total += frames;
    at::NoGradGuard guard;
    while (s.total >= s.segment - s.pad + s.width)
        s.hear();
}
Notes Transcriber::finish() {
    auto& s = *state;
    if (!s.total)
        throw std::runtime_error("Empty audio input");
    at::NoGradGuard guard;
    while (s.segment < s.total + s.pad)
        s.hear();
    return s.stitcher.finish();
}
} // namespace ShhhAudioEngine
