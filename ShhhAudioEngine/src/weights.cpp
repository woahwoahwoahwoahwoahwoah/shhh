#include "model.h"
#include "json.hpp"
#include <cmath>
#include <fstream>

namespace ShhhAudioEngine {
using json = nlohmann::json;
Config::Config(const Path& file) {
    std::ifstream in(file);
    if (!in)
        throw std::runtime_error("Cannot open configuration " + file.string());
    auto model = json::parse(in).at("Model");
    auto module = model.at("module").get<std::string>();
    ablation = module.find("Ablation") != std::string::npos || module.find("ablation") != std::string::npos;
    if (!ablation && module.find("Transformer") == std::string::npos)
        throw std::runtime_error("Unknown model " + module);
    const auto& j = model.at("config");
    fs = j.at("fs");
    hop = j.at("hopSize");
    window = j.at("windowSize");
    extra = j.at("nExtraWins");
    mels = j.at("n_mels");
    fMin = j.at("f_min");
    fMax = j.at("f_max");
    segment = j.value("segmentSizeInSecond", ablation ? 20. : 16.);
    step = j.value("segmentHopSizeInSecond", ablation ? 10. : 8.);
    base = j.value("baseSize", 64);
    heads = j.value("nHead", 8);
    layers = j.value("nLayers", 6);
    expansion = j.value("scoringExpansionFactor", 4);
    gamma = j.value("posEmbedInitGamma", 1.);
    attentionFactor = j.value("hiddenFactorAttn", 1.);
    hiddenFactor = j.value("hiddenFactor", 4.);
    velHidden = j.value("velocityPredictorHiddenSize", 512);
    timeHidden = j.value("refinedOFPredictorHiddenSize", 512);
    dropout = j.value("contextDropoutProb", 0.);
    scoreDrop = j.value("scoreDropoutProb", 0.1);
    velDrop = j.value("velocityDropoutProb", 0.1);
    timeDrop = j.value("refinedOFDropoutProb", 0.1);
    downsample = j.value("downsampleF", true);
    inner = !ablation && j.value("useInnerProductScorer", true);
    attention = j.value("enabledAttn", std::set<std::string>{"F", "T"});
    for (auto& axis : attention)
        if (axis != "F" && axis != "T" && axis != "All0" && axis != "0All")
            throw std::runtime_error("Unsupported attention axis " + axis);
    ctx = j.value("ctxSize", 512);
    rnnHidden = j.value("rnnHiddenSize", 256);
    rnnLayers = j.value("nLayersCtx", 2);
    pitchDim = j.value("pitchEmbedSize", 256);
    post = j.value("postConv", true);
    scaling = j.value("lengthScaling", true);
    disableSkip = j.value("disableUnitary", false);
    if (ablation)
        for (const auto& layer : j.at("preConvSpec")) {
            auto stride = layer.at("stride");
            if (!stride.is_array() || stride.size() != 2 || stride[0] != 1 || stride[1].get<int>() < 1)
                throw std::invalid_argument("Expected convolution stride [1, positive integer]");
            conv.push_back(
                {layer.at("hiddenSize"), layer.at("outputSize"), layer.at("kernelSize"), stride[1]});
        }
    if (fs <= 0 || hop <= 0 || window <= hop || window % 2 || mels <= 0 || extra < 0 || heads <= 0 ||
        base <= 0 || base % 2 || gamma <= 0 || expansion <= 0 || layers < 1 || step <= 0 || segment < step ||
        fMin < 0 || fMax <= fMin || fMax > fs / 2. || hiddenFactor <= 0 || attentionFactor <= 0)
        throw std::invalid_argument("Invalid model configuration");
}

// Safetensors stores a little-endian header length, JSON index and contiguous tensor bytes.
Tensors loadWeights(const Path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in)
        throw std::runtime_error("Cannot open weights " + path.string());
    uint64_t size = 0;
    in.read(reinterpret_cast<char*>(&size), 8);
    if (!in || size < 2 || size > 100000000)
        throw std::runtime_error("Expected a Safetensors file " + path.string());
    std::string header(size, ' ');
    in.read(header.data(), size);
    if (!in)
        throw std::runtime_error("Truncated Safetensors header");
    auto index = json::parse(header);
    auto length = std::filesystem::file_size(path);
    Tensors result;
    for (const auto& [name, desc] : index.items()) {
        if (name == "__metadata__")
            continue;
        auto shape = desc.at("shape").get<std::vector<int64_t>>();
        auto offsets = desc.at("data_offsets").get<std::array<uint64_t, 2>>();
        auto dtype = desc.at("dtype").get<std::string>();
        if (dtype == "I64" && name.find("num_batches_tracked") != std::string::npos)
            continue;
        if (dtype != "F32" || offsets[0] > offsets[1] || offsets[1] > length - 8 - size)
            throw std::runtime_error("Invalid tensor or unsupported dtype " + name);
        uint64_t bytes = 4;
        for (auto d : shape) {
            if (d <= 0 || uint64_t(d) > length / bytes)
                throw std::runtime_error("Invalid shape " + name);
            bytes *= d;
        }
        if (bytes != offsets[1] - offsets[0])
            throw std::runtime_error("Incorrect tensor size " + name);
        Tensor t = at::empty(shape, at::kFloat);
        in.seekg(8 + size + offsets[0]);
        in.read(static_cast<char*>(t.data_ptr()), bytes);
        if (!in)
            throw std::runtime_error("Truncated tensor " + name);
        result.emplace(name, std::move(t));
    }
    return result;
}

void saveWeights(const Path& path, const Tensors& tensors) {
    json header = json::object();
    uint64_t pos = 0;
    for (auto& [name, t] : tensors) {
        auto end = pos + t.numel() * 4;
        header[name] = {{"dtype", "F32"}, {"shape", t.sizes().vec()}, {"data_offsets", {pos, end}}};
        pos = end;
    }
    auto str = header.dump();
    str.append((8 - str.size() % 8) % 8, ' ');
    uint64_t size = str.size();
    auto temp = path;
    temp += ".tmp";
    std::ofstream out(temp, std::ios::binary);
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out.write(reinterpret_cast<const char*>(&size), 8);
    out.write(str.data(), size);
    for (auto& [name, t] : tensors) {
        auto cpu = t.detach().to(at::kCPU, at::kFloat).contiguous();
        out.write(static_cast<const char*>(cpu.data_ptr()), cpu.numel() * 4);
    }
    out.close();
    std::filesystem::rename(temp, path);
}
} // namespace ShhhAudioEngine
