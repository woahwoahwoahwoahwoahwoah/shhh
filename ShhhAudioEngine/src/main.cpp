#include "ShhhAudioEngine/Engine.h"
#include "ShhhAudioEngine/SemiCRF.h"
#include <ATen/Parallel.h>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>
#ifdef _WIN32
#include <windows.h>
#endif

namespace {
using namespace ShhhAudioEngine;
using std::string;
const char* help = R"(ShhhAudioEngine 2.0 | Piano transcription and training

  ShhhAudioEngine [transcribe] AUDIO OUTPUT.mid
      [--device cpu|cuda] [--conf FILE] [--weight FILE.safetensors]
      [--segmentSize SECONDS] [--segmentHopSize SECONDS]
      [--velocity hamming|mae|mse|match] [--threads N] [--reference]
  ShhhAudioEngine dataset ROOT MAESTRO.csv OUTPUT_DIR [--noPedalExtension]
  ShhhAudioEngine train CHECKPOINT.safetensors --datasetPath ROOT
      --datasetMetaFile_train train.jsonl [--datasetMetaFile_val val.jsonl]
      [--modelConf FILE] [--weight FILE] [--device cpu|cuda] [--nProcess N]
      [--nIter N] [--batchSize N] [--chunkSize SECONDS] [--hopSize SECONDS]
      [--gradClippingQuantile Q] [--max_lr LR] [--weight_decay W]
      [--dataLoaderWorkers N] [--saveEvery N] [--allow_tf32] [--seed N]
      [--augment] [--noiseFolder DIR] [--irFolder DIR] [--threads N]
  ShhhAudioEngine eval ESTIMATE REFERENCE [--outputJSON FILE] [--nProcess N]
      [--alignOnset] [--dither SECONDS] [--onsetTolerance SECONDS]
      [--noPedalExtension] [--applyPedalExtensionOnEstimated] [--pedalOffset SECONDS]
  ShhhAudioEngine plot REPORT.json ... [--output FILE.svg] [--labels NAME ...]
      [--absolute] [--offset] [--cumulative] [--targetPitch MIDI] [--T MILLISECONDS]
  ShhhAudioEngine crf
)";

struct Args {
    std::vector<Path> paths;
    std::vector<string> labels;
    std::map<string, string> options;
    explicit Args(const std::vector<string>& args) {
        const std::set<string> flags = {"noPedalExtension", "applyPedalExtensionOnEstimated",
                                        "alignOnset",       "absolute",
                                        "offset",           "cumulative",
                                        "noDisplay",        "augment",
                                        "allow_tf32",       "reference"};
        for (size_t i = 0; i < args.size(); ++i) {
            auto s = args[i];
            if (s.rfind("--", 0) != 0) {
                paths.push_back(std::filesystem::u8path(s));
                continue;
            }
            s.erase(0, 2);
            if (s == "labels") {
                while (i + 1 < args.size() && args[i + 1].rfind("--", 0) != 0)
                    labels.push_back(args[++i]);
            } else if (flags.count(s))
                options[s] = "yes";
            else if (i + 1 < args.size() && args[i + 1].rfind("--", 0) != 0)
                options[s] = args[++i];
            else
                throw std::invalid_argument("Expected value for --" + s);
        }
    }
    string take(string name, string fallback = "") {
        auto node = options.extract(name);
        return node.empty() ? fallback : node.mapped();
    }
    bool flag(string name) { return take(name) == "yes"; }
    Path path(string name, Path fallback = {}) {
        return std::filesystem::u8path(take(name, fallback.u8string()));
    }
    double number(string name, double fallback) {
        auto s = take(name);
        if (s.empty())
            return fallback;
        size_t pos = 0;
        auto value = std::stod(s, &pos);
        if (pos != s.size() || !std::isfinite(value))
            throw std::invalid_argument("Invalid --" + name);
        return value;
    }
    int integer(string name, int fallback) {
        double n = number(name, fallback);
        if (n < 0 || n > 2147483647 || std::trunc(n) != n)
            throw std::invalid_argument("Invalid --" + name);
        return int(n);
    }
    void check(size_t count) {
        if (!options.empty())
            throw std::invalid_argument("Unknown option --" + options.begin()->first);
        if (count != paths.size())
            throw std::invalid_argument("Expected " + std::to_string(count) + " path arguments");
    }
};

int run(std::vector<string> args) {
    auto exe = std::filesystem::absolute(std::filesystem::u8path(args.front()));
#ifdef _WIN32
    std::wstring path(32768, 0);
    path.resize(GetModuleFileNameW(nullptr, path.data(), DWORD(path.size())));
    exe = path;
#elif defined(__linux__)
    exe = std::filesystem::read_symlink("/proc/self/exe");
#endif
    auto models = exe.parent_path() / "pretrained";
    args.erase(args.begin());
    if (args.empty() || std::find(args.begin(), args.end(), "--help") != args.end() ||
        std::find(args.begin(), args.end(), "-h") != args.end()) {
        std::cout << help;
        return 0;
    }
    string command = args.front();
    if (command == "train" || command == "eval" || command == "dataset" || command == "plot" ||
        command == "crf" || command == "transcribe")
        args.erase(args.begin());
    else
        command = "transcribe";
    Args a(args);
    int threads = a.integer("threads", 0);
    if (threads)
        at::set_num_threads(threads);
    if (command == "transcribe") {
        TranscriptionOptions o;
        o.config = a.path("conf", models / "2.0.conf");
        o.weights = a.path("weight", models / "2.0.safetensors");
        o.device = a.take("device", "cpu");
        o.segmentSize = a.number("segmentSize", 0);
        o.segmentHopSize = a.number("segmentHopSize", 0);
        o.velocity = a.take("velocity", "hamming");
        o.reference = a.flag("reference");
        a.check(2);
        if (std::filesystem::exists(a.paths[1]) && std::filesystem::equivalent(a.paths[0], a.paths[1]))
            throw std::invalid_argument("Use a separate MIDI output path");
        auto notes = transcribe(a.paths[0], o);
        writeMidi(a.paths[1], notes);
        std::cout << "Wrote " << notes.size() << " events to " << a.paths[1] << '\n';
    } else if (command == "dataset") {
        bool extend = !a.flag("noPedalExtension");
        a.check(3);
        createDataset(a.paths[0], a.paths[1], a.paths[2], extend);
    } else if (command == "eval") {
        EvaluationOptions o;
        o.output = a.path("outputJSON");
        o.extendReference = !a.flag("noPedalExtension");
        o.extendEstimate = a.flag("applyPedalExtensionOnEstimated");
        o.alignOnset = a.flag("alignOnset");
        o.pedalOffset = a.number("pedalOffset", 0);
        o.dither = a.number("dither", 0);
        o.onsetTolerance = a.number("onsetTolerance", 0.05);
        o.workers = a.integer("nProcess", 1);
        a.check(2);
        evaluate(a.paths[0], a.paths[1], o);
    } else if (command == "plot") {
        PlotOptions o;
        o.absolute = a.flag("absolute");
        o.cumulative = a.flag("cumulative");
        o.offset = a.flag("offset");
        a.flag("noDisplay");
        o.limit = a.number("T", 50);
        o.pitch = a.options.count("targetPitch") ? a.integer("targetPitch", 0) : -1;
        o.output = a.path("output", "deviation.svg");
        o.labels = a.labels;
        a.check(a.paths.size());
        plotDeviation(a.paths, o);
    } else if (command == "train") {
        TrainingOptions o;
        o.root = a.path("datasetPath");
        o.train = a.path("datasetMetaFile_train");
        o.validation = a.path("datasetMetaFile_val");
        o.config = a.path("modelConf", models / "2.0.conf");
        o.weights = a.path("weight");
        o.device = a.take("device", "cpu");
        o.seed = a.integer("seed", o.seed);
        o.batchSize = a.integer("batchSize", o.batchSize);
        o.iterations = a.integer("nIter", o.iterations);
        o.workers = a.integer("dataLoaderWorkers", o.workers);
        o.replicas = a.integer("nProcess", o.replicas);
        o.saveEvery = a.integer("saveEvery", o.saveEvery);
        o.maxLR = a.number("max_lr", o.maxLR);
        o.decay = a.number("weight_decay", o.decay);
        o.clipQuantile = a.number("gradClippingQuantile", o.clipQuantile);
        o.hop = a.number("hopSize", 0);
        o.chunk = a.number("chunkSize", 0);
        o.tf32 = a.flag("allow_tf32");
        o.augment = a.flag("augment");
        o.noise = a.path("noiseFolder");
        o.impulse = a.path("irFolder");
        a.check(1);
        o.checkpoint = a.paths[0];
        train(o);
    } else {
        a.check(0);
        crfExample();
    }
    return 0;
}
} // namespace
#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
    try {
        std::vector<std::string> args;
        for (int i = 0; i < argc; ++i)
            args.push_back(std::filesystem::path(argv[i]).u8string());
        return run(std::move(args));
    } catch (const std::exception& error) {
        std::cerr << "ShhhAudioEngine error: " << error.what() << "\nUse --help for usage.\n";
        return 1;
    }
}
