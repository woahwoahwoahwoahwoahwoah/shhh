#include "model.h"
#include <cmath>
#include <stdexcept>

namespace ShhhAudioEngine {
using std::string;
using std::to_string;

Model::Model(const Path& config, const Path& file, const string& deviceName) : c(config), device(deviceName) {
    const bool load = !file.empty();
    if (load)
        weights = loadWeights(file);
    auto add = [&](const string& key, at::IntArrayRef shape, double bound, bool buffer = false) {
        if (buffer)
            buffers.insert(key);
        if (key.find("bias") != string::npos || key.find("posEmbed") != string::npos)
            noDecay.insert(key);
        if (load) {
            auto found = weights.find(key);
            if (found == weights.end() || found->second.sizes() != shape)
                throw std::runtime_error("Missing or incompatible weight " + key);
            found->second = found->second.to(device);
        } else {
            auto t = at::empty(shape, at::TensorOptions().device(device).dtype(at::kFloat));
            if (bound > 0)
                t.uniform_(-bound, bound);
            else
                t.zero_();
            weights.emplace(key, t);
        }
        return weights.at(key);
    };
    auto dense = [&](const string& key, int in, int out) {
        double b = 1 / std::sqrt(in);
        add(key + ".weight", {out, in}, b);
        add(key + ".bias", {out}, b);
    };
    auto kernel = [&](const string& key, int in, int out, int k) {
        double b = 1 / (std::sqrt(in) * k);
        add(key + ".weight", {out, in, k, k}, b);
        add(key + ".bias", {out}, b);
    };
    auto norm = [&](const string& key, int dim, bool batch = false) {
        auto scale = add(key + ".weight", {dim}, 0);
        if (!load)
            scale.fill_(1);
        noDecay.insert(key + ".weight");
        add(key + ".bias", {dim}, 0);
        if (batch) {
            add(key + ".running_mean", {dim}, 0, true);
            auto variance = add(key + ".running_var", {dim}, 0, true);
            if (!load)
                variance.fill_(1);
        }
    };
    auto mlpInit = [&](const string& p, int in, int hidden, int out, int extra = 0) {
        dense(p + ".0", in, hidden);
        dense(p + ".3", hidden, extra ? extra : out);
        if (extra)
            dense(p + ".6", extra, out);
    };
    string prefix = "framewiseFeatureExtractor.";
    auto mel = add(prefix + "freq2mels", {c.window / 2 + 1, c.mels}, 0, true);
    prefix += "spectrogramExtractor.";
    auto win = add(prefix + "win", {c.window}, 0, true);
    if (!load) {
        win.copy_(at::hann_window(c.window, win.options()));
        auto hz = at::linspace(0, c.fs / 2, c.window / 2 + 1, mel.options()).unsqueeze(1);
        auto toMel = [](double f) { return 2595 * std::log10(1 + f / 700); };
        auto m = at::linspace(toMel(c.fMin), toMel(c.fMax), c.mels + 2, mel.options());
        auto edges = 700 * (at::pow(10, m / 2595) - 1);
        auto a = edges.narrow(0, 0, c.mels), b = edges.narrow(0, 1, c.mels), d = edges.narrow(0, 2, c.mels);
        mel.copy_(at::minimum((hz - a) / (b - a), (d - hz) / (d - b)).clamp_min(0));
    }
    if (c.extra) {
        auto sigma = add(prefix + "winGen.sigma", {c.extra}, 0);
        auto centers = add(prefix + "winGen.center", {c.extra}, 0);
        if (!load) {
            sigma.fill_(-1);
            centers.copy_(at::logit(at::arange(1, c.extra + 1, centers.options()) / (c.extra + 1)));
        }
    }
    const int d = c.base * 4, target = c.base * c.expansion;
    if (c.ablation) {
        int channels = c.extra + 1, bins = c.mels, i = 0;
        for (const auto& block : c.conv) {
            string p = "preLayer.layers." + to_string(i++) + ".";
            kernel(p + "conv1", channels, block.hidden, block.kernel);
            norm(p + "bn1", block.hidden, true);
            kernel(p + "conv2", block.hidden, block.output, block.kernel);
            norm(p + "bn2", block.output, true);
            channels = block.output;
            bins /= block.stride;
        }
        dense("inputProj.0", channels * bins, c.ctx);
        for (int l = 0; l < c.rnnLayers; ++l)
            for (string direction : {"", "_reverse"}) {
                string suffix = "_l" + to_string(l) + direction;
                double b = 1 / std::sqrt(c.rnnHidden);
                for (string part : {"ih", "hh"}) {
                    int input = part == "hh" ? c.rnnHidden : l == 0 ? c.ctx : 2 * c.rnnHidden;
                    add("contextModel.grus.weight_" + part + suffix, {3 * c.rnnHidden, input}, b);
                    add("contextModel.grus.bias_" + part + suffix, {3 * c.rnnHidden}, b);
                }
            }
        dense("contextModel.outProj", c.rnnHidden * 2, c.ctx);
        auto embed = add("pitchEmbedding.weight", {symbols, c.pitchDim}, 0);
        if (!load)
            embed.normal_();
        mlpInit("velocityPredictor", 3 * c.ctx + c.pitchDim, 512, 128, 512);
        mlpInit("refinedOFPredictor", 3 * c.ctx + c.pitchDim, 512, 2, 128);
    } else {
        auto position = [&](string name, int coords, int size) {
            string p = "backbone.posEmbedBuilder" + name;
            dense(p + ".proj", coords, size);
            if (!load) {
                weights.at(p + ".proj.weight").normal_(0, 1 / c.gamma);
                weights.at(p + ".proj.bias").uniform_(-3.14159265, 3.14159265);
            }
            mlpInit(p + ".mlp", size, 4 * size, size);
        };
        position("", 1, c.base);
        position("AttnTF", 2, d);
        position("AttnTE", 2, d);
        kernel("backbone.inputConv", c.extra + 1, c.base, 3);
        int in = c.base;
        for (int i = 0; i < 4; ++i) {
            int out = i == 0 ? d / 2 : d;
            kernel("backbone.downConv." + to_string(4 * i + 1), in, out, 3);
            norm("backbone.downConv." + to_string(4 * i + 2), out);
            in = out;
        }
        add("backbone.upConv1dSkip.weight", {d, target, 8}, 1 / std::sqrt(target * 8));
        add("backbone.upConv1dSkip.bias", {target}, 1 / std::sqrt(target * 8));
        int h = int(std::ceil(d * c.attentionFactor / c.heads)) * c.heads;
        for (int i = 0; i < c.layers; ++i) {
            string p = "backbone.encoderLayers." + to_string(i) + ".";
            for (string axis : {"F", "T", "All0"}) {
                if (!c.attention.count(axis) && !(axis == "All0" && c.attention.count("0All")))
                    continue;
                for (string block : {"mha", "fnn"}) {
                    auto scale = add(p + block + "Block" + axis + ".scale", {d}, 0);
                    if (!load)
                        scale.fill_(0.01);
                }
                auto attn = p + "mhaBlock" + axis + ".module.";
                for (string qkv : {"q", "k", "v"})
                    add(attn + qkv + "_proj_weight", {d, h}, std::sqrt(6. / (d + h)));
                dense(attn + "out_proj", h, d);
                mlpInit(p + "fnnBlock" + axis + ".module", d, int(std::ceil(d * c.hiddenFactor)), d);
            }
        }
        mlpInit("velocityPredictor", target * 3, c.velHidden, 128);
        mlpInit("refinedOFPredictor", target * 3, c.timeHidden, 4);
        if (c.inner)
            dense("scorer.map.0", target, 2 * target + 1);
        else
            dense("scorerProj", symbols * target, 512);
    }
    if (!c.inner) {
        string p = c.ablation ? "pairwiseScore." : "scorer.";
        int in = c.ablation ? c.ctx : 512;
        mlpInit(p + "scoreMap", 6 * in, symbols * 4, symbols, symbols * 4);
        mlpInit(p + "scoreMapSkip", 3 * in, symbols * 4, symbols, symbols * 4);
        if (c.post) {
            kernel(p + "post.map.0", symbols, symbols * 3, 3);
            kernel(p + "post.map.3", symbols * 3, symbols, 3);
        }
    }
}
} // namespace ShhhAudioEngine
