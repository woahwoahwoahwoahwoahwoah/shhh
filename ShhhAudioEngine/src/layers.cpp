#include "model.h"
#include <cmath>

namespace ShhhAudioEngine {
using std::string;
using std::to_string;

Tensor Model::linear(const string& p, const Tensor& x) const {
    return at::linear(x, w(p + ".weight"), w(p + ".bias"));
}
Tensor Model::conv(const string& p, const Tensor& x, int pad, int t, int f) const {
    return at::conv2d(x, w(p + ".weight"), w(p + ".bias"), {t, f}, {pad, pad});
}
Tensor Model::mlp(const string& p, Tensor x, double dropout, bool deep) const {
    if (!training && !at::GradMode::is_enabled()) {
        x = linear(p + ".0", x);
        at::gelu_(x);
    } else {
        x = at::dropout(at::gelu(linear(p + ".0", x)), dropout, training);
    }
    x = linear(p + ".3", x);
    return deep ? linear(p + ".6", at::dropout(at::gelu(x), dropout, training)) : x;
}

Tensor Model::features(Tensor x, InferenceWorkspace* workspace) const {
    const auto n = x.size(-1);
    const int left = c.window / 2;
    const int right = left + int((c.hop - n % c.hop) % c.hop);
    x = at::constant_pad_nd(x, {left, right}).unfold(-1, c.window, c.hop);
    const int64_t dims[] = {1, 2, 3};
    x = (x - x.mean(dims, true)) / (x.std(dims, true, true) + 1e-8);
    const string p = "framewiseFeatureExtractor.spectrogramExtractor.";
    auto windows = workspace ? workspace->windows : Tensor{};
    if (!windows.defined()) {
        windows = w(p + "win").unsqueeze(0);
        if (c.extra) {
            auto width = w(p + "winGen.sigma").sigmoid() * c.window / 2;
            auto centers = w(p + "winGen.center").sigmoid() * c.window;
            auto coord = at::arange(c.window, x.options()).unsqueeze(1);
            auto gauss = (-0.5 * ((coord - centers) / width).square()).exp();
            windows = at::cat({windows, gauss.t()});
        }
        if (workspace)
            workspace->windows = windows;
    }
    // Average power across channels before mel projection to avoid phase cancellation.
    auto spectrum = at::fft_rfft(x.unsqueeze(-2) * windows, std::nullopt, -1, "ortho");
    auto power = spectrum.abs();
    if (workspace) {
        spectrum = Tensor{};
        power.square_();
    } else
        power = power.square();
    auto mel = at::matmul(power.mean(1), w("framewiseFeatureExtractor.freq2mels"));
    return (((mel + 1e-5).log() - std::log(1e-5)) / (-std::log(1e-5))).permute({0, 2, 1, 3});
}

Tensor Model::transformer(Tensor x, InferenceWorkspace* workspace) const {
    auto pos = [&](const string& name, const Tensor& coordinates) {
        auto p = "backbone.posEmbedBuilder" + name;
        auto phi = linear(p + ".proj", coordinates);
        return mlp(p + ".mlp", phi.cos() / std::sqrt(phi.size(-1) / 2.), c.dropout);
    };
    const auto frames = x.size(2), batch = x.size(0);
    auto inputPosition = workspace ? workspace->inputPosition : Tensor{};
    if (!inputPosition.defined()) {
        auto freq = at::arange(x.size(-1), x.options());
        inputPosition = pos("", freq.unsqueeze(1)).t().unsqueeze(1);
        if (workspace)
            workspace->inputPosition = inputPosition;
    }
    auto h = conv("backbone.inputConv", x);
    if (workspace)
        h.add_(inputPosition);
    else
        h = h + inputPosition;
    h = at::constant_pad_nd(h, {c.downsample ? 2 : 0, c.downsample ? 1 : 0, 4, 3});
    for (int i = 0; i < 4; ++i) {
        const string prefix = "backbone.downConv.";
        h = conv(prefix + to_string(i * 4 + 1), h, 1, i < 3 ? 2 : 1,
                 c.downsample && (i == 1 || i == 2) ? 2 : 1);
        auto norm = prefix + to_string(i * 4 + 2);
        h = at::group_norm(h, 4, w(norm + ".weight"), w(norm + ".bias"));
        if (i < 3) {
            if (workspace)
                at::gelu_(h);
            else
                h = at::feature_dropout(at::gelu(h), c.dropout, training);
        }
    }
    h = at::constant_pad_nd(h.permute({0, 2, 3, 1}), {0, 0, 1, 0, 1, 0});
    const auto bins = h.size(2);
    Tensor target = workspace ? workspace->targetPosition : Tensor{};
    Tensor frequency = workspace ? workspace->frequencyPosition : Tensor{};
    if (!target.defined() || target.size(0) != h.size(1) || frequency.size(1) != bins) {
        auto time = at::arange(h.size(1), x.options());
        auto grid = [&](Tensor y) { return at::stack(at::meshgrid({time, y}, "ij"), -1); };
        std::vector<float> pitches;
        for (int k = 0; k < symbols; ++k)
            pitches.push_back(float(pitch(k)));
        target = pos("AttnTE", grid(at::tensor(pitches).to(device)));
        frequency = pos("AttnTF", grid(at::arange(bins, x.options())));
        if (workspace) {
            workspace->targetPosition = target;
            workspace->frequencyPosition = frequency;
        }
    }
    h = h + frequency;
    h = at::cat({h, target.unsqueeze(0).expand({batch, -1, -1, -1})}, 2);

    auto norm = [](Tensor z) { return z * at::rsqrt(z.square().mean(-1, true) + 1e-6); };
    for (int i = 0; i < c.layers; ++i) {
        const auto p = "backbone.encoderLayers." + to_string(i) + ".";
        auto residual = [&](const string& key, Tensor z, Tensor delta) {
            if (workspace) {
                delta.mul_(w(key + ".scale"));
                delta.add_(z);
                return delta;
            }
            return z + at::dropout(delta, c.dropout, training) * w(key + ".scale");
        };
        auto attn = [&](const string& axis, Tensor z, Tensor memory) {
            auto key = p + "mhaBlock" + axis;
            auto qkv = [&](Tensor a, const string& component) {
                auto proj = at::matmul(a, w(key + ".module." + component + "_proj_weight"));
                return proj.unflatten(-1, {c.heads, -1}).transpose(-2, -3);
            };
            auto q = qkv(norm(z), "q"), k = qkv(memory, "k"), v = qkv(memory, "v");
            // Flatten the two batch axes so the fused CPU kernel can handle long segments.
            auto b = std::max(q.size(1), k.size(1));
            auto flatten = [&](Tensor a) { return a.expand({batch, b, -1, -1, -1}).flatten(0, 1); };
            auto result = at::scaled_dot_product_attention(flatten(q), flatten(k), flatten(v));
            result = result.unflatten(0, {batch, b}).transpose(-2, -3).flatten(-2, -1);
            return residual(key, z, linear(key + ".module.out_proj", result));
        };
        auto ff = [&](const string& axis, Tensor z) {
            auto key = p + "fnnBlock" + axis;
            return residual(key, z, mlp(key + ".module", norm(z), c.dropout));
        };
        // The two attention axes share the unnormalized input of this layer as memory.
        auto memory = h;
        if (c.attention.count("F"))
            h = ff("F", attn("F", h, memory));
        h = h.transpose(1, 2);
        memory = memory.transpose(1, 2);
        if (c.attention.count("T"))
            h = ff("T", attn("T", h, memory));
        if (c.attention.count("All0") || c.attention.count("0All")) {
            auto first = h.narrow(1, 0, 1), rest = h.narrow(1, 1, h.size(1) - 1);
            if (c.attention.count("All0"))
                rest = attn("All0", rest, memory.narrow(1, 0, 1));
            if (c.attention.count("0All"))
                first = attn("All0", first, memory.flatten(1, 2).unsqueeze(1));
            h = ff("All0", at::cat({first, rest}, 1));
        }
        h = h.transpose(1, 2);
    }
    h = h.narrow(2, bins, symbols).slice(1, 1).permute({0, 2, 3, 1}).flatten(0, 1);
    h = at::conv_transpose1d(h, w("backbone.upConv1dSkip.weight"), w("backbone.upConv1dSkip.bias"), 8);
    return h.unflatten(0, {batch, symbols}).narrow(-1, 0, frames).transpose(2, 3);
}

Tensor Model::recurrent(Tensor h) const {
    int i = 0;
    for (auto& spec : c.conv) {
        string p = "preLayer.layers." + to_string(i++) + ".";
        for (string j : {"1", "2"}) {
            auto bn = p + "bn" + j;
            h = conv(p + "conv" + j, h, spec.kernel / 2);
            h = at::batch_norm(h, w(bn + ".weight"), w(bn + ".bias"), w(bn + ".running_mean"),
                               w(bn + ".running_var"), training, 0.01, 1e-5, true);
            h = at::gelu(h);
        }
        h = at::avg_pool2d(h, {1, spec.stride});
    }
    h = linear("inputProj.0", h.transpose(1, 2).flatten(2)).transpose(0, 1);
    std::vector<Tensor> params;
    for (int l = 0; l < c.rnnLayers; ++l)
        for (string direction : {"", "_reverse"})
            for (string key : {"weight_ih", "weight_hh", "bias_ih", "bias_hh"})
                params.push_back(w("contextModel.grus." + key + "_l" + to_string(l) + direction));
    auto init = at::zeros({2 * c.rnnLayers, h.size(1), c.rnnHidden}, h.options());
    auto result = at::gru(h, init, params, true, c.rnnLayers, c.dropout, training, true, false);
    return linear("contextModel.outProj", std::get<0>(result));
}

SemiCRF Model::pairwise(Tensor x) const {
    string p = c.ablation ? "pairwiseScore." : "scorer.";
    auto n = x.size(0), batch = x.size(1);
    auto indices = at::tril_indices(n, n, 0, x.options().dtype(at::kLong));
    std::vector<Tensor> moments, chunks;
    for (int degree = 1; degree <= 3; ++degree)
        moments.push_back(at::constant_pad_nd(x.pow(degree), {0, 0, 0, 0, 1, 0}).cumsum(0));
    for (int64_t i = 0; i < indices.size(1); i += 4000) {
        auto a = indices[0].slice(0, i, i + 4000), b = indices[1].slice(0, i, i + 4000);
        auto u = x.index_select(0, a), v = x.index_select(0, b);
        std::vector<Tensor> input{u, v, u * v};
        for (auto& m : moments)
            input.push_back((m.index_select(0, a + 1) - m.index_select(0, b)) / (a - b + 1).view({-1, 1, 1}));
        chunks.push_back(mlp(p + "scoreMap", at::cat(input, -1), c.scoreDrop, true));
    }
    auto scores = at::zeros({n * n, batch, symbols}, x.options())
                      .index_copy(0, indices[0] * n + indices[1], at::cat(chunks))
                      .view({n, n, batch, symbols});
    if (c.post) {
        auto z = conv(p + "post.map.0", scores.permute({2, 3, 0, 1}), 2);
        z = conv(p + "post.map.3", at::dropout(at::gelu(z), c.scoreDrop, training), 0);
        scores = z.permute({2, 3, 0, 1}).contiguous();
    }
    if (c.scaling) {
        auto t = at::arange(n, x.options());
        scores = scores * (t.unsqueeze(1) - t).abs().clamp_min(1).view({n, n, 1, 1});
    }
    auto u = x.narrow(0, 0, n - 1), v = x.narrow(0, 1, n - 1);
    auto skip = mlp(p + "scoreMapSkip", at::cat({u, v, u * v}, -1), c.scoreDrop, true);
    if (c.disableSkip)
        skip = skip * 0;
    return SemiCRF(scores.flatten(2), skip.flatten(1));
}

Prediction Model::predict(const Tensor& audio) const {
    auto x = features(audio);
    if (c.ablation) {
        auto ctx = recurrent(x);
        return {pairwise(ctx), ctx.transpose(0, 1).unsqueeze(1)};
    }
    auto ctx = transformer(x);
    if (!c.inner)
        return {pairwise(linear("scorerProj", ctx.permute({2, 0, 1, 3}).flatten(2))), ctx};
    auto n = ctx.size(2), d = ctx.size(3);
    auto parts = linear("scorer.map.0", ctx).split_with_sizes({d, d, 1}, -1);
    auto scores = at::matmul(parts[0] / std::sqrt(double(d)), parts[1].transpose(-1, -2));
    auto t = at::arange(n, x.options());
    scores = scores * (t.unsqueeze(1) - t).abs() + at::diag_embed(parts[2].squeeze(-1));
    auto skips = at::zeros({n - 1, ctx.size(0) * symbols}, x.options());
    return {SemiCRF(scores.permute({2, 3, 0, 1}).flatten(2), skips), ctx};
}
} // namespace ShhhAudioEngine
