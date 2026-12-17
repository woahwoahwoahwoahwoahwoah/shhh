#include "ShhhAudioEngine/SemiCRF.h"
#include <ATen/ATen.h>
#include <ATen/core/grad_mode.h>
#include <algorithm>
#include <iostream>

namespace ShhhAudioEngine {
using at::Tensor;
SemiCRF::SemiCRF(Tensor s, Tensor b) : scores_(std::move(s)), skips_(std::move(b)) {
    TORCH_CHECK(scores_.dim() == 3 && scores_.size(0) > 0 && scores_.size(0) == scores_.size(1) &&
                    skips_.dim() == 2 && skips_.size(0) == scores_.size(0) - 1 &&
                    skips_.size(1) == scores_.size(2) && scores_.device() == skips_.device() &&
                    scores_.is_floating_point() && scores_.scalar_type() == skips_.scalar_type(),
                "Invalid semi-CRF dimensions or dtype");
}

Paths SemiCRF::decode(const std::vector<int64_t>& forced, bool forward) const {
    at::NoGradGuard guard;
    const int64_t t = scores_.size(0), n = scores_.size(2);
    TORCH_CHECK(forced.empty() || forced.size() == n, "One boundary required per track");
    auto value = at::empty({t, n}, scores_.options());
    auto ptr = at::empty({t, n}, scores_.options().dtype(at::kLong));
    auto diag = scores_.diagonal(0, 0, 1).transpose(0, 1);
    for (int64_t i = 0; i < t; ++i) {
        int64_t j = forward ? i : t - 1 - i;
        Tensor v = diag[j].clamp_min(0);
        if (i) {
            auto spans = forward ? scores_[j].narrow(0, 0, i) : scores_.select(1, j).narrow(0, j + 1, i);
            auto previous = forward ? value.narrow(0, 0, i) : value.narrow(0, j + 1, i);
            auto skip = value[forward ? j - 1 : j + 1] + skips_[forward ? j - 1 : j];
            auto best = at::cat({skip.unsqueeze(0), previous + spans}).max(0);
            ptr[j].copy_(std::get<1>(best));
            v += std::get<0>(best);
        }
        value[j].copy_(v);
    }
    auto selected = ptr.cpu().contiguous();
    auto single = (diag > 0).cpu().contiguous();
    const auto back = selected.accessor<int64_t, 2>();
    const auto include = single.accessor<bool, 2>();
    Paths result(n);
    for (int64_t k = 0; k < n; ++k) {
        int64_t j = forced.empty() ? (forward ? t - 1 : 0) : forced[k];
        TORCH_CHECK(j >= 0 && j < t, "Invalid forced boundary");
        while (true) {
            if (include[j][k])
                result[k].emplace_back(j, j);
            if (j == (forward ? 0 : t - 1))
                break;
            auto choice = back[j][k];
            auto next = forward ? (choice ? choice - 1 : j - 1) : j + (choice ? choice : 1);
            if (choice)
                result[k].emplace_back(std::min(j, next), std::max(j, next));
            j = next;
        }
        if (forward)
            std::reverse(result[k].begin(), result[k].end());
    }
    return result;
}

Tensor SemiCRF::logPartition() const {
    const auto t = scores_.size(0), n = scores_.size(2);
    // Compute both directions without retaining a quadratic sequence of autograd graphs.
    Tensor logZ, intervalMarginals, skipMarginals;
    bool grad = at::GradMode::is_enabled() && (scores_.requires_grad() || skips_.requires_grad());
    {
        at::NoGradGuard guard;
        auto unit = at::softplus(scores_.diagonal(0, 0, 1)).transpose(0, 1);
        auto left = at::empty({t, n}, scores_.options());
        left[0].copy_(unit[0]);
        for (int64_t i = 1; i < t; ++i) {
            auto spans = (left.narrow(0, 0, i) + scores_[i].narrow(0, 0, i)).logsumexp(0);
            left[i].copy_(at::logaddexp(left[i - 1] + skips_[i - 1], spans) + unit[i]);
        }
        logZ = left[t - 1];
        if (!grad)
            return logZ;
        auto right = at::empty_like(left);
        right[t - 1].copy_(unit[t - 1]);
        for (int64_t i = t - 2; i >= 0; --i) {
            auto spans =
                (right.narrow(0, i + 1, t - i - 1) + scores_.select(1, i).narrow(0, i + 1, t - i - 1))
                    .logsumexp(0);
            right[i].copy_(at::logaddexp(right[i + 1] + skips_[i], spans) + unit[i]);
        }
        // The left and right messages both include the optional singleton at a shared endpoint.
        intervalMarginals = left.unsqueeze(0) + right.unsqueeze(1) - logZ;
        intervalMarginals.add_(scores_);
        intervalMarginals.diagonal(0, 0, 1).sub_(2 * unit.transpose(0, 1));
        intervalMarginals.permute({2, 0, 1}).tril_();
        intervalMarginals.exp_().permute({2, 0, 1}).tril_();
        skipMarginals = (left.narrow(0, 0, t - 1) + right.narrow(0, 1, t - 1) + skips_ - logZ).exp();
    }
    // Attach the analytic first derivative to the exact partition value.
    auto surrogate = (scores_ * intervalMarginals).flatten(0, 1).sum(0) + (skips_ * skipMarginals).sum(0);
    return logZ + (surrogate - surrogate.detach());
}

Tensor SemiCRF::pathScore(const Paths& paths) const {
    auto t = scores_.size(0), n = scores_.size(2);
    TORCH_CHECK(paths.size() == n, "One interval list required per track");
    std::vector<int64_t> spans, track, starts, ends;
    for (int64_t k = 0; k < n; ++k) {
        int64_t last = 0;
        for (auto [a, b] : paths[k]) {
            TORCH_CHECK(a >= last && b >= a && b < t, "Invalid or overlapping interval");
            spans.push_back((b * t + a) * n + k);
            starts.push_back(a * n + k);
            ends.push_back(b * n + k);
            track.push_back(k);
            last = b;
        }
    }
    auto sum = at::cat({at::zeros({1, n}, skips_.options()), skips_.cumsum(0)});
    if (track.empty())
        return sum[t - 1];
    auto idx = [&](const auto& v) { return at::tensor(v, at::kLong).to(scores_.device()); };
    auto gain = scores_.flatten().index_select(0, idx(spans)) + sum.flatten().index_select(0, idx(starts)) -
                sum.flatten().index_select(0, idx(ends));
    return sum[t - 1].scatter_add(0, idx(track), gain);
}

void crfExample() {
    SemiCRF crf(at::randn({20, 20, 4}), at::randn({19, 4}));
    Paths paths{{{0, 2}, {4, 6}, {6, 6}, {7, 8}}, {{1, 2}, {3, 5}, {19, 19}}, {{0, 0}, {4, 7}}, {}};
    std::cout << "Log probabilities\n" << crf.logProbability(paths);
    for (auto& path : crf.decode({4, 4, 4, 4})) {
        for (auto [a, b] : path)
            std::cout << " [" << a << ',' << b << ']';
        std::cout << '\n';
    }
}
} // namespace ShhhAudioEngine
