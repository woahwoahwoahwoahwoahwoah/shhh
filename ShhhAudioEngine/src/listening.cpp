#include "model.h"
#include <ATen/Parallel.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>

namespace ShhhAudioEngine {
namespace {
constexpr double same = 0.06;

float softplus(float x) {
    return x > 0 ? x + std::log1p(std::exp(-x)) : std::log1p(std::exp(x));
}
float either(float a, float b) {
    const float high = std::max(a, b), low = std::min(a, b);
    return high - low > 20 ? high : high + std::log1p(std::exp(low - high));
}
inline float power(float x) {
    x = std::max(x, -20.f) * 1.44269504f + 127.f;
    const int32_t whole = int32_t(x);
    const float part = x - float(whole);
    float y = 1.8775767e-3f;
    y = y * part + 8.9893397e-3f;
    y = y * part + 5.5826318e-2f;
    y = y * part + 2.4015361e-1f;
    y = y * part + 6.9315308e-1f;
    y = y * part + 9.9999994e-1f;
    const int32_t bits = whole << 23;
    float scale;
    std::memcpy(&scale, &bits, sizeof(scale));
    return y * scale;
}
float total(const float* terms, int count) {
    constexpr int lanes = 8;
    float high[lanes], sums[lanes] = {};
    std::fill(high, high + lanes, -std::numeric_limits<float>::infinity());
    const int even = count - count % lanes;
    for (int i = 0; i < even; i += lanes)
        for (int l = 0; l < lanes; ++l)
            high[l] = terms[i + l] > high[l] ? terms[i + l] : high[l];
    float top = *std::max_element(high, high + lanes);
    for (int i = even; i < count; ++i)
        top = std::max(top, terms[i]);
    for (int i = 0; i < even; i += lanes)
        for (int l = 0; l < lanes; ++l)
            sums[l] += power(terms[i + l] - top);
    float sum = 0;
    for (float part : sums)
        sum += part;
    for (int i = even; i < count; ++i)
        sum += power(terms[i] - top);
    return top + std::log(sum);
}

struct Weigher {
    std::vector<float> single, forward, backward, spans, terms, start;
    std::vector<std::pair<Interval, InferenceWorkspace::Certainty>> found;

    void weigh(const float* matrix, const float* scores, int frames, float least) {
        found.clear();
        single.resize(frames);
        for (int i = 0; i < frames; ++i)
            single[i] = softplus(scores[i]);
        forward.resize(frames);
        terms.resize(frames);
        forward[0] = single[0];
        for (int end = 1; end < frames; ++end) {
            const float* row = matrix + int64_t(end) * frames;
            const float* before = forward.data();
            float* out = terms.data();
            for (int j = 0; j < end; ++j)
                out[j] = before[j] + row[j] * float(end - j);
            forward[end] = either(forward[end - 1], total(out, end)) + single[end];
        }
        const float all = forward[frames - 1];
        if (1 - std::exp(-all) < least)
            return;
        const auto share = [all](float x) { return std::clamp(std::exp(x - all), 0.f, 1.f); };
        backward.resize(frames);
        spans.assign(frames, -std::numeric_limits<float>::infinity());
        backward[frames - 1] = single[frames - 1];
        for (int j = frames - 2; j >= 0; --j) {
            for (int end = j + 1; end < frames; ++end)
                terms[end - j - 1] = backward[end] + matrix[int64_t(end) * frames + j] * float(end - j);
            spans[j] = total(terms.data(), frames - 1 - j);
            backward[j] = either(backward[j + 1], spans[j]) + single[j];
        }
        start.resize(frames);
        const auto alone = [&](int i) { return share(forward[i] + backward[i] - 2 * single[i] + scores[i]); };
        for (int i = 0; i < frames; ++i)
            start[i] = share(forward[i] + spans[i]) + alone(i);
        std::vector<std::pair<int, float>> peaks;
        for (int i = 0; i < frames; ++i) {
            float sum = 0;
            bool top = true;
            for (int d = -2; d <= 2; ++d)
                if (i + d >= 0 && i + d < frames)
                    sum += start[i + d];
            for (int d = 1; d <= 2 && top; ++d)
                top = (i < d || start[i] >= start[i - d]) && (i + d >= frames || start[i] > start[i + d]);
            if (top && sum >= least)
                peaks.emplace_back(i, std::min(1.f, sum));
        }
        for (size_t p = 0; p < peaks.size(); ++p) {
            const auto [at, struck] = peaks[p];
            const int until = p + 1 < peaks.size() ? peaks[p + 1].first : frames - 1;
            int last = at;
            float best = scores[at] > 0 || at == until ? scores[at] + backward[at] - single[at]
                                                       : -std::numeric_limits<float>::infinity();
            for (int end = at + 1; end <= until; ++end) {
                const float value = backward[end] + matrix[int64_t(end) * frames + at] * float(end - at);
                if (value > best) {
                    best = value;
                    last = end;
                }
            }
            double sounding = 0;
            for (int i = at; i < last; ++i)
                sounding += 1 - share(forward[i] + backward[i + 1]);
            found.push_back({{at, last}, {float(last > at ? sounding / double(last - at) : alone(at)), struck}});
        }
    }
};
}

Paths InferenceWorkspace::suspect(const Tensor& projected, float least) {
    TORCH_CHECK(projected.dim() == 4 && projected.size(0) == 1 && projected.device().is_cpu() &&
                    projected.scalar_type() == at::kFloat && projected.size(3) % 2 == 1,
                "Invalid CPU score projection");
    const int frames = int(projected.size(2)), tracks = int(projected.size(1));
    const int64_t dim = projected.size(-1) / 2;
    const int tile = std::min(tracks, 6);
    if (!scoreTile.defined() || scoreTile.size(1) != frames || scoreTile.size(0) != tile)
        scoreTile = at::empty({tile, frames, frames}, projected.options());
    std::vector<Weigher> weighers(static_cast<size_t>(tile));
    Paths paths(static_cast<size_t>(tracks));
    certainty.clear();
    for (int k = 0; k < tracks; k += tile) {
        const int count = std::min(tile, tracks - k);
        auto block = projected[0].narrow(0, k, count);
        auto queries = block.narrow(2, 0, dim) / std::sqrt(double(dim));
        auto keys = block.narrow(2, dim, dim);
        auto scores = scoreTile.narrow(0, 0, count);
        at::bmm_out(scores, queries, keys.transpose(1, 2));
        const auto diagonal = block.select(2, 2 * dim).contiguous();
        const float* matrix = scores.data_ptr<float>();
        const float* alone = diagonal.data_ptr<float>();
        at::parallel_for(0, count, 1, [&](int64_t from, int64_t to) {
            for (int64_t s = from; s < to; ++s)
                weighers[size_t(s)].weigh(matrix + s * frames * frames, alone + s * frames, frames, least);
        });
        for (int s = 0; s < count; ++s)
            for (const auto& [interval, sure] : weighers[size_t(s)].found) {
                paths[size_t(k + s)].push_back(interval);
                certainty.push_back(sure);
            }
    }
    return paths;
}

Notes Model::listen(const Tensor& audio, float least, const std::string& criterion,
                    InferenceWorkspace& workspace) const {
    TORCH_CHECK(!training && !at::GradMode::is_enabled(), "Inference only");
    auto context = transformer(features(audio, &workspace), &workspace);
    const auto paths = workspace.suspect(linear("scorer.map.0", context), least);
    std::vector<int64_t> starts;
    const auto lastFrame = int64_t(std::nearbyint(double(audio.size(-1)) / c.hop));
    auto notes = render(context, paths, starts, lastFrame, criterion);
    TORCH_CHECK(notes.size() == workspace.certainty.size(), "Every note needs its certainty");
    for (size_t i = 0; i < notes.size(); ++i) {
        notes[i].presence = workspace.certainty[i].presence;
        notes[i].attack = workspace.certainty[i].attack;
    }
    return notes;
}

struct Listener::State {
    Model model;
    InferenceWorkspace workspace;
    std::string velocity;
    float least;
    int64_t width;
    bool any = false;
    double until = 0;
    std::map<int, Notes> tracks;

    State(const TranscriptionOptions& options, float least)
        : model(options.config, options.weights, options.device), velocity(options.velocity), least(least) {
        if (!model.c.inner)
            throw std::invalid_argument("This network reads whole recordings only");
        width = int64_t(std::ceil(model.c.segment * model.c.fs));
    }

    void weave(Notes& old, const Notes& fresh, double from, double seam) {
        size_t keep = old.size();
        while (keep > 0 && old[keep - 1].start >= seam)
            --keep;
        const Notes beyond(old.begin() + int64_t(keep), old.end());
        old.resize(keep);
        for (const Note& n : fresh) {
            if (!n.hasOnset || n.start >= seam || n.start < seam - same)
                continue;
            const bool moved = std::any_of(beyond.begin(), beyond.end(),
                                           [&](const Note& b) { return b.start - n.start < same; });
            if (moved && (old.empty() || n.start - old.back().start >= same))
                old.push_back(n);
        }
        if (!old.empty() && (!old.back().hasOffset || old.back().end >= seam))
            follow(old.back(), fresh, from);
        const size_t joined = old.size();
        for (const Note& n : fresh)
            if (n.hasOnset && n.start >= seam && (old.empty() || n.start - old.back().start >= same))
                old.push_back(n);
        for (size_t i = std::max<size_t>(joined, 1); i < old.size(); ++i)
            old[i - 1].end = std::min(old[i - 1].end, old[i].start);
    }

  private:
    static void follow(Note& last, const Notes& fresh, double from) {
        const Note* on = nullptr;
        for (const Note& f : fresh) {
            const bool cut = last.start < from && f.start < from + same;
            if (f.end > last.start && (cut || (f.hasOnset && std::abs(f.start - last.start) < same)))
                on = &f;
        }
        if (on)
            last.end = std::max(on->end, last.start + 0.01);
        last.hasOffset = !on || on->hasOffset;
    }
};

Listener::Listener(const TranscriptionOptions& options, float least)
    : state(std::make_unique<State>(options, least)) {}
Listener::~Listener() = default;
int Listener::sampleRate() const { return state->model.c.fs; }
int64_t Listener::window() const { return state->width; }
double Listener::until() const { return state->until; }

void Listener::listen(const float* samples, int channels, double from) {
    auto& s = *state;
    at::NoGradGuard guard;
    auto part = at::from_blob(const_cast<float*>(samples), {s.width, channels}, at::kFloat).transpose(0, 1).contiguous();
    auto heard = s.model.listen(part.unsqueeze(0), s.least, s.velocity, s.workspace);
    const double to = from + double(s.width) / s.model.c.fs;
    const double seam = !s.any ? -std::numeric_limits<double>::infinity() : from < s.until ? (from + s.until) / 2 : from;
    std::map<int, Notes> fresh;
    for (Note& n : heard) {
        n.start += from;
        n.end += from;
        if (n.end > 0)
            fresh[n.pitch].push_back(n);
    }
    for (auto& [pitch, track] : s.tracks)
        fresh[pitch];
    for (auto& [pitch, notes] : fresh)
        s.weave(s.tracks[pitch], notes, from, seam);
    s.any = true;
    s.until = to;
}

Notes Listener::notes() const {
    Notes out;
    for (const auto& [pitch, track] : state->tracks)
        out.insert(out.end(), track.begin(), track.end());
    std::stable_sort(out.begin(), out.end(), [](const Note& a, const Note& b) { return a.start < b.start; });
    return out;
}
}
