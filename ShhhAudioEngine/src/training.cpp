#include "model.h"
#include "dataset.h"
#include "events.h"
#include <algorithm>
#include <cmath>
#include <deque>
#include <fstream>
#include <future>
#include <iostream>
#include <limits>
#include <memory>
#include <numeric>
#include <random>
#include <stdexcept>

namespace ShhhAudioEngine {
namespace {
namespace fs = std::filesystem;
using std::string;
using RNG = std::mt19937;
struct Chunk {
    size_t recording;
    double begin;
};
struct Sample {
    Audio audio;
    Notes notes;
};

std::vector<Chunk> chunks(const std::vector<Recording>& data, double length, double hop, RNG* random) {
    std::vector<Chunk> out;
    for (size_t i = 0; i < data.size(); ++i) {
        for (int j = -int(std::ceil(length / hop)); j < 1 + (data[i].duration + length) / hop; ++j) {
            double shift = random ? std::uniform_real_distribution<>(-0.5, 0.5)(*random) : 0;
            double begin = (j + shift) * hop - length / 2;
            if (begin < data[i].duration && begin + length > 0)
                out.push_back({i, begin});
        }
    }
    if (random)
        std::shuffle(out.begin(), out.end(), *random);
    return out;
}
std::vector<Path> wavFiles(const Path& dir) {
    std::vector<Path> result;
    if (!dir.empty()) {
        for (const auto& e : fs::recursive_directory_iterator(dir))
            if (e.is_regular_file() && e.path().extension() == ".wav")
                result.push_back(e.path());
        if (result.empty())
            throw std::runtime_error("No WAV files in " + dir.string());
    }
    return result;
}

class Augment {
    std::vector<Path> noise, ir;

  public:
    explicit Augment(const TrainingOptions& o) : noise(wavFiles(o.noise)), ir(wavFiles(o.impulse)) {}
    Tensor apply(Tensor x, int fs, RNG& rng) const {
        auto uniform = [&](double a = 0, double b = 1) {
            return std::uniform_real_distribution<>(a, b)(rng);
        };
        auto external = [&](const std::vector<Path>& files) {
            auto a = readAudio(files[rng() % files.size()], fs);
            return at::from_blob(a.samples.data(), {a.frames(), a.channels}, at::kFloat)
                .mean(1)
                .to(x.device());
        };
        auto count = x.size(1);
        auto mix = at::rand({x.size(0), 1}, x.options()) * 2 - 1;
        x = (x * mix).sum(0) / (mix.abs().sum() + 1e-8);
        if (uniform() < 0.5) {
            // Two crossfaded delay lines shift pitch without moving annotation boundaries.
            auto t = at::arange(count, x.options());
            auto phase = t * ((1 - std::pow(2., uniform(-0.2, 0.2) / 12)) / (fs * 0.025));
            auto delay = [&](Tensor p) {
                p = p.remainder(1.);
                auto idx = (t - (p - 0.5) * (fs * 0.025)).clamp(0, count - 1);
                auto lo = idx.floor().to(at::kLong), hi = (lo + 1).clamp_max(count - 1);
                auto signal = at::lerp(x.index_select(0, lo), x.index_select(0, hi), idx - lo);
                return signal * (p * 3.14159265359).sin().square();
            };
            x = delay(phase) + delay(phase + 0.5);
        }
        if (uniform() < 0.5) {
            auto spectrum = at::fft_rfft(x);
            auto freq = at::linspace(0, fs / 2., spectrum.numel(), x.options()).clamp_min(1).log2();
            Tensor gain = at::zeros_like(freq);
            for (int band = 0; band < 7; ++band)
                gain = gain + uniform(-3, 3) * (-0.5 * ((freq - (6 + band * 1.2)) / 0.6).square()).exp();
            x = at::fft_irfft(spectrum * at::pow(10, gain / 20), count);
        }
        auto rms = [](Tensor z) { return z.square().mean().sqrt().clamp_min(1e-8); };
        if (!ir.empty() && uniform() < 0.5) {
            auto impulse = external(ir);
            int64_t n = 1;
            while (n < count + impulse.numel() - 1)
                n *= 2;
            auto wet = at::fft_irfft(at::fft_rfft(x, n) * at::fft_rfft(impulse, n), n).narrow(0, 0, count);
            x = at::lerp(x, wet * rms(x) / rms(wet), uniform());
        }
        auto add = [&](Tensor y) { x = x + y * (rms(x) / rms(y)) * std::pow(10., -uniform(3, 40) / 20); };
        if (!noise.empty() && uniform() < 0.5) {
            auto y = external(noise);
            if (uniform() < 0.5)
                y = -y;
            if (uniform() < 0.5)
                y = y.flip(0);
            if (y.numel() < count)
                y = y.repeat({(count + y.numel() - 1) / y.numel()});
            add(y.narrow(0, rng() % (y.numel() - count + 1), count));
        }
        if (uniform() < 0.5)
            add(at::randn_like(x));
        return x.unsqueeze(0);
    }
};

struct Optimizer {
    Tensors state;
    int step = 0;
    double best = std::numeric_limits<float>::max();
    std::deque<float> norms{40};

    void resume(const Path& file, at::Device device) {
        state = loadWeights(file);
        step = state.at("step").item<int>();
        best = state.at("best").item<double>();
        auto history = state.at("history");
        norms.assign(history.data_ptr<float>(), history.data_ptr<float>() + history.numel());
        for (auto& [name, x] : state)
            x = x.to(device);
    }
    void save(const Path& file) {
        state["step"] = at::full({1}, double(step), at::kFloat);
        state["best"] = at::full({1}, best, at::kFloat);
        state["history"] = at::tensor(std::vector<float>(norms.begin(), norms.end()));
        saveWeights(file, state);
    }
    double update(Model& m, const TrainingOptions& o) {
        at::NoGradGuard guard;
        double progress = double(step) / std::max(1, o.iterations - 1);
        auto cosine = [](double t) { return 0.5 * (1 - std::cos(3.14159265359 * t)); };
        double lr = o.maxLR * (progress < 0.05 ? 0.05 + 0.95 * cosine(progress / 0.05)
                                               : 1 - 0.975 * cosine((progress - 0.05) / 0.95));
        std::vector<Tensor> squares;
        for (auto& [name, x] : m.weights)
            if (x.grad().defined())
                squares.push_back(x.grad().square().sum());
        double norm = at::stack(squares).sum().sqrt().item<double>();
        if (!std::isfinite(norm))
            throw std::runtime_error("Non-finite gradient");
        std::vector<float> sorted(norms.begin(), norms.end());
        auto nth = sorted.begin() + size_t((sorted.size() - 1) * o.clipQuantile);
        std::nth_element(sorted.begin(), nth, sorted.end());
        double clip = std::min(1., double(*nth) / (norm + 1e-6));
        norms.push_back(float(norm));
        if (norms.size() > 10000)
            norms.pop_front();
        ++step;
        constexpr double beta1 = 0.9, beta2 = 0.999;
        double b2 = std::pow(beta2, step), rhoInf = 2 / (1 - beta2) - 1;
        double rho = rhoInf - 2 * step * b2 / (1 - b2);
        double rate = lr / (1 - std::pow(beta1, step));
        // Rectified AdaBelief with decoupled weight decay.
        for (auto& [name, x] : m.weights) {
            if (!x.grad().defined())
                continue;
            auto g = x.grad() * clip;
            auto& mean = state["mean." + name];
            auto& variance = state["variance." + name];
            if (!mean.defined()) {
                mean = at::zeros_like(x);
                variance = at::zeros_like(x);
            }
            if (!m.noDecay.count(name))
                x.mul_(1 - lr * o.decay);
            mean.lerp_(g, 1 - beta1);
            auto error = g - mean;
            variance.mul_(beta2).addcmul_(error, error, 1 - beta2);
            if (rho > 4) {
                double rect = std::sqrt((1 - b2) * (rho - 4) * (rho - 2) * rhoInf /
                                        ((rhoInf - 4) * (rhoInf - 2) * rho));
                x.addcdiv_(mean, variance.sqrt() + 1e-8, -rate * rect);
            } else
                x.add_(mean, -rate);
            x.mutable_grad() = Tensor();
        }
        return lr;
    }
};

ValidationStats validate(Model& m, const std::vector<Recording>& data, double duration) {
    at::NoGradGuard guard;
    m.training = false;
    ValidationStats stats;
    auto list = chunks(data, duration, duration, nullptr);
    for (auto [idx, begin] : list) {
        auto& r = data.at(idx);
        auto x = m.input(readAudio(r.path, m.c.fs, begin, duration));
        stats.loss -=
            m.logProbability(x.unsqueeze(0), {sliceNotes(r, begin, duration)}, &stats).sum().item<double>();
        stats.seconds += duration;
    }
    return stats;
}
} // namespace

void train(const TrainingOptions& o) {
    if (o.iterations < 1 || o.batchSize < 1 || o.saveEvery < 1 || o.replicas < 1 || o.workers < 0 ||
        o.clipQuantile < 0 || o.clipQuantile > 1 || o.decay < 0 || o.maxLR <= 0 || o.hop < 0 || o.chunk < 0)
        throw std::invalid_argument("Invalid training options");
    auto data = readDataset(o.root, o.train);
    if (data.empty())
        throw std::runtime_error("Empty training split");
    std::vector<Recording> val;
    if (!o.validation.empty())
        val = readDataset(o.root, o.validation);
    if (!o.checkpoint.parent_path().empty())
        fs::create_directories(o.checkpoint.parent_path());
    Path optimizer = o.checkpoint;
    optimizer += ".optim.safetensors";
    Path best = o.checkpoint;
    best += ".best.safetensors";
    Path log = o.checkpoint;
    log += ".csv";
    bool resume = fs::exists(o.checkpoint);
    if (resume && !fs::exists(optimizer))
        throw std::runtime_error(
            "No optimizer state for existing checkpoint. Use --weight and a new output path to fine-tune.");
    at::manual_seed(o.seed);
    if (o.tf32) {
        at::globalContext().setAllowTF32CuBLAS(true);
        at::globalContext().setAllowTF32CuDNN(true);
    }
    auto initial = resume ? o.checkpoint : o.weights;
    Model m(o.config, initial, o.device);
    Optimizer opt;
    if (resume)
        opt.resume(optimizer, m.device);
    double duration = o.chunk ? o.chunk : m.c.segment, hop = o.hop ? o.hop : m.c.step;
    if (hop > duration || duration * m.c.fs < 1)
        throw std::invalid_argument("Require 0 < hop <= chunk and at least one sample");
    if (o.batchSize > std::numeric_limits<int>::max() / o.replicas)
        throw std::invalid_argument("Batch too large");
    const int batch = o.batchSize * o.replicas;
    // Batch normalization in the recurrent model uses the complete logical batch.
    // The transformer uses independent group normalization, allowing sharded forward passes.
    std::vector<std::unique_ptr<Model>> replicas;
    if (!m.c.ablation && m.device.is_cuda())
        for (int i = 1; i < o.replicas; ++i)
            replicas.emplace_back(std::make_unique<Model>(
                o.config, initial, "cuda:" + std::to_string(std::max(0, int(m.device.index())) + i)));
    for (auto& [name, x] : m.weights)
        if (!m.buffers.count(name))
            x.set_requires_grad(true);
    std::ofstream csv(log, std::ios::app);
    Events writer(o.checkpoint);
    if (!resume)
        csv << "step,lr,loss,validation\n";
    Augment aug(o);
    RNG rng(o.seed + opt.step);
    std::vector<Chunk> list;
    size_t next = 0;
    while (opt.step < o.iterations) {
        std::vector<Sample> samples(batch);
        std::vector<std::future<void>> pending;
        for (int j = 0; j < batch; ++j) {
            if (next == list.size()) {
                list = chunks(data, duration, hop, &rng);
                next = 0;
            }
            auto load = [&, j, chunk = list.at(next++)] {
                auto& r = data[chunk.recording];
                samples[j] = {readAudio(r.path, m.c.fs, chunk.begin, duration),
                              sliceNotes(r, chunk.begin, duration)};
            };
            if (o.workers == 0)
                load();
            else {
                pending.push_back(std::async(std::launch::async, load));
                if (pending.size() >= o.workers) {
                    pending.front().get();
                    pending.erase(pending.begin());
                }
            }
        }
        for (auto& f : pending)
            f.get();
        m.training = true;
        std::vector<Tensor> losses;
        int channels = samples.front().audio.channels;
        for (auto& sample : samples)
            if (sample.audio.channels != channels)
                channels = 1;
        const int shards = int(replicas.size()) + 1, size = batch / shards;
        for (int r = 0; r < shards; ++r) {
            Model& local = r ? *replicas[r - 1] : m;
            local.training = true;
            if (r)
                for (auto& [key, x] : m.weights)
                    local.weights[key] = x.to(local.device);
            std::vector<Notes> notes;
            std::vector<Tensor> audio;
            for (int j = r * size; j < (r + 1) * size; ++j) {
                auto x = local.input(samples[j].audio);
                if (o.augment)
                    x = aug.apply(x, m.c.fs, rng);
                else if (x.size(0) != channels)
                    x = x.mean(0, true);
                notes.push_back(std::move(samples[j].notes));
                audio.push_back(x);
            }
            losses.push_back(-local.logProbability(at::stack(audio), notes).sum().to(m.device));
        }
        auto loss = at::stack(losses).sum() / batch;
        double value = loss.item<double>();
        if (!std::isfinite(value))
            throw std::runtime_error("Non-finite loss");
        (loss / 50).backward();
        double lr = opt.update(m, o);
        writer.scalar(opt.step, "Loss/train", value / duration);
        writer.scalar(opt.step, "Optimizer/lr", lr);
        writer.scalar(opt.step, "Optimizer/gradNorm", opt.norms.back());
        std::cout << "Step " << opt.step << "  loss " << value << "  lr " << lr << std::endl;
        csv << opt.step << ',' << lr << ',' << value << ',';
        if (opt.step % o.saveEvery == 0 || opt.step == o.iterations) {
            if (!val.empty()) {
                auto metrics = validate(m, val, duration).metrics();
                for (auto& [name, valMetric] : metrics)
                    writer.scalar(opt.step, "Validation/" + name, valMetric);
                auto score = metrics.at("meanNLL");
                csv << score;
                std::cout << "Validation loss " << score << std::endl;
                if (score < opt.best) {
                    opt.best = score;
                    saveWeights(best, m.weights);
                }
            }
            saveWeights(o.checkpoint, m.weights);
            opt.save(optimizer);
        }
        csv << std::endl;
    }
}
} // namespace ShhhAudioEngine
