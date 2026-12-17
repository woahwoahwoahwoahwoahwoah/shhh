#include "model.h"
#include "interval_kernel.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace ShhhAudioEngine {
// Exact specialization for the transformer's inner-product scorer (zero skip scores).
// Only a handful of tracks live at once. The general CRF remains available for training,
// CUDA, learned skip scores and reference decoding.
Paths InferenceWorkspace::decode(const Tensor& projected, const std::vector<int64_t>& starts) {
    TORCH_CHECK(projected.dim() == 4 && projected.size(0) == 1 && projected.device().is_cpu() &&
                    projected.scalar_type() == at::kFloat && projected.size(3) % 2 == 1 &&
                    projected.size(2) > 0 && projected.size(2) <= 16777216,
                "Invalid CPU score projection");
    const int frames = int(projected.size(2)), tracks = int(projected.size(1));
    const int64_t dim = projected.size(-1) / 2;
    TORCH_CHECK(starts.size() == tracks && dim > 0, "Invalid decoding boundaries");
    const int tile = std::min(tracks, 6);
    if (!scoreTile.defined() || scoreTile.size(1) != frames || scoreTile.size(0) != tile)
        scoreTile = at::empty({tile, frames, frames}, projected.options());
    best.resize(frames);
    next.resize(frames);
    Paths paths(tracks);
    certainty.clear();
    auto update = selectUpdate();
    for (int k = 0; k < tracks; k += tile) {
        int count = std::min(tile, tracks - k);
        auto block = projected[0].narrow(0, k, count);
        auto q = block.narrow(2, 0, dim) / std::sqrt(double(dim));
        auto keys = block.narrow(2, dim, dim);
        auto scores = scoreTile.narrow(0, 0, count);
        at::bmm_out(scores, q, keys.transpose(1, 2));
        const auto diagonal = block.select(2, 2 * dim);
        const auto singleton = diagonal.accessor<float, 2>();
        for (int s = 0; s < count; ++s) {
            TORCH_CHECK(starts[k + s] >= 0 && starts[k + s] < frames, "Invalid forced start");
            int first = int(starts[k + s]);
            std::fill(best.begin() + first, best.end(), -std::numeric_limits<float>::infinity());
            const float* matrix = scores.data_ptr<float>() + int64_t(s) * frames * frames;
            float skip = 0;
            // Push each end score to earlier starts in row order. Equal candidates
            // prefer the shortest interval, and skipping wins the final tie.
            for (int end = frames - 1; end >= first; --end) {
                if (skip >= best[end]) {
                    best[end] = skip;
                    next[end] = -1;
                }
                skip = best[end] + std::max(singleton[s][end], 0.f);
                update(matrix + int64_t(end) * frames, skip, end, first, best.data(), next.data());
            }
            auto& path = paths[k + s];
            for (int j = first; j < frames;) {
                if (singleton[s][j] > 0)
                    path.emplace_back(j, j);
                if (next[j] < 0)
                    ++j;
                else {
                    path.emplace_back(j, next[j]);
                    j = next[j];
                }
            }
            if (measure && !path.empty()) {
                single.resize(frames);
                for (int j = 0; j < frames; ++j)
                    single[j] = singleton[s][j];
                weigh(matrix, frames, first, path);
            }
        }
    }
    return paths;
}

// Every path through the score table has a weight: e to the sum of its scores. An interval is as sure
// as the share of all paths that agree with it. `forward[i]` and `backward[i]` are the logarithms of the
// weight of everything up to and from frame i, both with the optional singleton at i.
void InferenceWorkspace::weigh(const float* matrix, int frames, int first, const std::vector<Interval>& path) {
    const auto softplus = [](float x) { return x > 0 ? x + std::log1p(std::exp(-x)) : std::log1p(std::exp(x)); };
    const auto either = [](float a, float b) {
        const float high = std::max(a, b), low = std::min(a, b);
        return high - low > 20 ? high : high + std::log1p(std::exp(low - high));
    };
    const auto total = [this](int count) {
        float top = -std::numeric_limits<float>::infinity();
        for (int i = 0; i < count; ++i)
            top = std::max(top, terms[i]);
        float sum = 0;
        for (int i = 0; i < count; ++i)
            if (terms[i] > top - 18)
                sum += std::exp(terms[i] - top);
        return top + std::log(sum);
    };
    forward.resize(frames);
    backward.resize(frames);
    spans.assign(frames, -std::numeric_limits<float>::infinity());
    terms.resize(frames);
    forward[first] = softplus(single[first]);
    for (int end = first + 1; end < frames; ++end) {
        const float* row = matrix + int64_t(end) * frames;
        for (int j = first; j < end; ++j)
            terms[j - first] = forward[j] + row[j] * float(end - j);
        forward[end] = either(forward[end - 1], total(end - first)) + softplus(single[end]);
    }
    backward[frames - 1] = softplus(single[frames - 1]);
    for (int j = frames - 2; j >= first; --j) {
        for (int end = j + 1; end < frames; ++end)
            terms[end - j - 1] = backward[end] + matrix[int64_t(end) * frames + j] * float(end - j);
        spans[j] = total(frames - 1 - j);
        backward[j] = either(backward[j + 1], spans[j]) + softplus(single[j]);
    }
    const float all = forward[frames - 1];
    const auto share = [all](float x) { return std::clamp(std::exp(x - all), 0.f, 1.f); };
    const auto alone = [&](int i) { // a singleton at i
        return share(forward[i] + backward[i] - 2 * softplus(single[i]) + single[i]);
    };
    for (auto [a, b] : path) {
        double sounding = 0, struck = 0;
        for (int64_t i = a; i < b; ++i)
            sounding += 1 - share(forward[i] + backward[i + 1]);
        sounding = a < b ? sounding / double(b - a) : alone(int(a));
        for (int64_t i = std::max<int64_t>(first, a - 2); i <= std::min<int64_t>(frames - 1, a + 2); ++i)
            struck += share(forward[i] + spans[i]) + (a == b ? alone(int(i)) : 0);
        certainty.push_back({float(sounding), float(std::min(1., struck))});
    }
}

Notes Model::infer(const Tensor& audio, std::vector<int64_t>& starts, int64_t lastFrame,
                   const std::string& criterion, InferenceWorkspace& workspace) const {
    TORCH_CHECK(!training && !at::GradMode::is_enabled(), "Inference only");
    auto ctx = transformer(features(audio, &workspace), &workspace);
    Paths paths;
    if (device.is_cpu()) {
        paths = workspace.decode(linear("scorer.map.0", ctx), starts);
    } else {
        auto n = ctx.size(2), d = ctx.size(3);
        auto parts = linear("scorer.map.0", ctx).split_with_sizes({d, d, 1}, -1);
        auto scores = at::matmul(parts[0] / std::sqrt(double(d)), parts[1].transpose(-1, -2));
        auto t = at::arange(n, ctx.options());
        scores.mul_((t.unsqueeze(1) - t).abs());
        scores.diagonal(0, 2, 3).copy_(parts[2].squeeze(-1));
        SemiCRF crf(scores.permute({2, 3, 0, 1}).flatten(2), at::zeros({n - 1, symbols}, ctx.options()));
        paths = crf.decode(starts);
    }
    auto notes = render(ctx, paths, starts, lastFrame, criterion);
    if (workspace.measure && workspace.certainty.size() == notes.size())
        for (size_t i = 0; i < notes.size(); ++i) {
            notes[i].presence = workspace.certainty[i].presence;
            notes[i].attack = workspace.certainty[i].attack;
        }
    return notes;
}
} // namespace ShhhAudioEngine
