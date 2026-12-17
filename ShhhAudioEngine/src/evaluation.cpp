#include "model.h"
#include "json.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <fstream>
#include <future>
#include <iostream>
#include <numeric>
#include <random>
#include <stdexcept>

namespace ShhhAudioEngine {
namespace {
using json = nlohmann::json;
using Matches = std::vector<std::pair<int, int>>;
using Scores = std::array<double, 4>;
namespace fs = std::filesystem;

double intersection(const Note& a, const Note& b) {
    return std::max(0., std::min(a.end, b.end) - std::max(a.start, b.start));
}
Scores scores(double hits, double estimated, double expected, double overlap) {
    return {estimated ? hits / estimated : 0, expected ? hits / expected : 0,
            estimated + expected ? 2 * hits / (estimated + expected) : 0, overlap};
}
Scores frame(const Notes& est, const Notes& gt) {
    double predicted = 0, truth = 0, shared = 0;
    std::map<int, Notes> refs;
    for (auto& n : gt) {
        if (n.pitch >= 0 && (n.pitch < 21 || n.pitch > 108))
            continue;
        truth += n.end - n.start;
        refs[n.pitch].push_back(n);
    }
    std::map<int, size_t> indices;
    for (auto& n : est) {
        if (n.pitch >= 0 && (n.pitch < 21 || n.pitch > 108))
            continue;
        predicted += n.end - n.start;
        auto& list = refs[n.pitch];
        auto& i = indices[n.pitch];
        while (i < list.size() && list[i].end <= n.start)
            ++i;
        for (auto j = i; j < list.size() && list[j].start < n.end; ++j)
            shared += intersection(list[j], n);
    }
    return scores(shared, predicted, truth, shared / std::max(1e-12, predicted + truth - shared));
}

// Maximum cardinality matching, one estimated note per reference.
Matches match(const Notes& est, const Notes& gt, double onset, double offset) {
    std::vector<std::vector<int>> edges(gt.size());
    size_t lo = 0;
    for (size_t i = 0; i < gt.size(); ++i) {
        auto& a = gt[i];
        while (lo < est.size() && est[lo].start < a.start - onset - 0.00005)
            ++lo;
        double tolerance = std::max(offset, 0.2 * (a.end - a.start));
        for (size_t j = lo; j < est.size() && est[j].start <= a.start + onset + 0.00005; ++j) {
            auto& b = est[j];
            auto diff = [](double x) { return std::round(std::abs(x) * 10000) / 10000; };
            if (a.pitch == b.pitch && diff(a.start - b.start) <= onset &&
                (offset < 0 || diff(a.end - b.end) <= tolerance))
                edges[i].push_back(int(j));
        }
    }
    std::vector<int> owner(est.size(), -1), seen(est.size(), -1);
    for (int i = 0; i < int(gt.size()); ++i) {
        auto augment = [&](auto&& self, int ref) -> bool {
            for (auto e : edges[ref]) {
                if (seen[e] == i)
                    continue;
                seen[e] = i;
                if (owner[e] < 0 || self(self, owner[e])) {
                    owner[e] = ref;
                    return true;
                }
            }
            return false;
        };
        augment(augment, i);
    }
    Matches result;
    for (int j = 0; j < int(owner.size()); ++j)
        if (owner[j] >= 0)
            result.emplace_back(owner[j], j);
    std::sort(result.begin(), result.end());
    return result;
}

Scores scoreMatches(const Notes& est, const Notes& gt, const Matches& pairs, bool velocity) {
    double low = 127, high = 0;
    for (auto& n : gt) {
        low = std::min(low, double(n.velocity));
        high = std::max(high, double(n.velocity));
    }
    auto normalized = [&](int i) { return (gt[i].velocity - low) / std::max(1., high - low); };
    double mx = 0, my = 0, xx = 0, xy = 0;
    for (auto [i, j] : pairs) {
        mx += est[j].velocity;
        my += normalized(i);
    }
    if (!pairs.empty()) {
        mx /= pairs.size();
        my /= pairs.size();
    }
    for (auto [i, j] : pairs) {
        double dx = est[j].velocity - mx;
        xx += dx * dx;
        xy += dx * (normalized(i) - my);
    }
    double slope = xx > 0 ? xy / xx : 0;
    int hits = 0;
    double overlap = 0;
    for (auto [i, j] : pairs) {
        const auto& a = gt[i];
        const auto& b = est[j];
        if (velocity && std::abs(my + slope * (b.velocity - mx) - normalized(i)) >= 0.1)
            continue;
        ++hits;
        overlap += intersection(a, b) / (std::max(a.end, b.end) - std::min(a.start, b.start));
    }
    return scores(hits, double(est.size()), double(gt.size()), hits ? overlap / hits : 0);
}
Notes select(const Notes& notes, int pitch) {
    Notes out;
    for (auto& n : notes)
        if (pitch == 0 ? n.pitch >= 0 : n.pitch == pitch)
            out.push_back(n);
    return out;
}
json compare(const Path& a, const Path& b, const EvaluationOptions& o) {
    Notes predictions = readMidi(a, o.extendEstimate);
    auto references = readMidi(b, o.extendReference, o.pedalOffset);
    if (o.alignOnset) {
        auto est = select(predictions, 0), gt = select(references, 0);
        std::vector<double> delta;
        for (auto [i, j] : match(est, gt, 0.8, 0.8))
            delta.push_back(gt[i].start - est[j].start);
        if (!delta.empty()) {
            std::sort(delta.begin(), delta.end());
            double shift = (delta[(delta.size() - 1) / 2] + delta[delta.size() / 2]) / 2;
            for (auto& n : predictions) {
                n.start += shift;
                n.end += shift;
            }
        }
    }
    if (o.dither > 0) {
        std::mt19937 rng(1234);
        std::uniform_real_distribution<double> dist(-o.dither, o.dither);
        for (auto& n : predictions) {
            auto d = dist(rng);
            n.start += d;
            n.end += d;
        }
        predictions = resolveOverlaps(std::move(predictions));
    }
    json m;
    for (int pedal : {0, 64, 67}) {
        auto est = select(predictions, -pedal), gt = select(references, -pedal);
        if (pedal && gt.empty())
            continue;
        std::string prefix = pedal ? "pedal" + std::to_string(pedal) : "";
        m[prefix + "frame"] = frame(est, gt);
        m[prefix + "nGT"] = gt.size();
        m[prefix + "nEst"] = est.size();
        for (bool off : {false, true}) {
            auto pairs = match(est, gt, o.onsetTolerance, off ? 0.05 : -1.);
            std::string suffix = off ? "+offset" : "";
            m[(pedal ? prefix : "note") + suffix] = scoreMatches(est, gt, pairs, false);
            if (!pedal)
                m["note+velocity" + suffix] = scoreMatches(est, gt, pairs, true);
        }
        if (!pedal) {
            m["deviations"] = json::array();
            for (auto [i, j] : match(est, gt, 0.8, 0.8))
                m["deviations"].push_back({est[j].pitch, gt[i].start - est[j].start, gt[i].end - est[j].end});
        }
    }
    return m;
}

json normality(std::vector<double> data) {
    if (data.size() < 2)
        return nullptr;
    std::sort(data.begin(), data.end());
    double n = double(data.size()), mean = std::accumulate(data.begin(), data.end(), 0.) / n;
    double ss = 0;
    for (double v : data)
        ss += (v - mean) * (v - mean);
    if (ss == 0)
        return nullptr;
    double scale = std::sqrt(2 * ss / (n - 1)), sum = 0;
    auto logPhi = [](double x) { return std::log(std::max(1e-300, 0.5 * std::erfc(-x))); };
    for (size_t i = 0; i < data.size(); ++i)
        sum += (2 * i + 1) *
               (logPhi((data[i] - mean) / scale) + logPhi((mean - data[data.size() - 1 - i]) / scale));
    return -n - sum / n;
}
} // namespace

void ValidationStats::addNotes(const Notes& prediction, const Notes& reference) {
    auto gt = reference;
    gt.erase(std::remove_if(gt.begin(), gt.end(), [](const Note& n) { return n.pitch == -66; }), gt.end());
    notes += gt.size();
    estimated += prediction.size();
    matched += match(prediction, gt, 0.05, 0.05).size();
}
void ValidationStats::addPaths(const Paths& prediction, const Paths& reference, int64_t frames) {
    for (size_t i = 0; i < prediction.size(); ++i) {
        std::vector<bool> expected(frames), actual(frames);
        target += reference[i].size();
        decoded += prediction[i].size();
        for (auto [a, b] : reference[i])
            std::fill(expected.begin() + a, expected.begin() + b + 1, true);
        for (auto interval : prediction[i]) {
            auto [a, b] = interval;
            std::fill(actual.begin() + a, actual.begin() + b + 1, true);
            exact += std::binary_search(reference[i].begin(), reference[i].end(), interval);
        }
        for (int64_t j = 0; j < frames; ++j) {
            targetFrames += expected[j];
            decodedFrames += actual[j];
            matchedFrames += expected[j] && actual[j];
        }
    }
}
std::map<std::string, double> ValidationStats::metrics() const {
    auto ratio = [](double a, double b) { return b > 0 ? a / b : 0.; };
    return {{"meanNLL", ratio(loss, seconds)},
            {"precision", ratio(matched, estimated)},
            {"recall", ratio(matched, notes)},
            {"f1", ratio(2 * matched, notes + estimated)},
            {"intervalF1", ratio(2 * exact, target + decoded)},
            {"frameF1", ratio(2 * matchedFrames, targetFrames + decodedFrames)},
            {"velocityMSE", ratio(velocityError, target)},
            {"endpointMSE", ratio(timeError, 2 * target)}};
}

void evaluate(const Path& estimate, const Path& reference, const EvaluationOptions& o) {
    if (o.workers < 1 || o.onsetTolerance < 0 || o.dither < 0)
        throw std::invalid_argument("Invalid evaluation options");
    std::vector<Path> pairs;
    bool single = fs::is_regular_file(estimate);
    if (single)
        pairs.push_back(estimate.filename());
    else
        for (auto& e : fs::recursive_directory_iterator(estimate)) {
            auto ext = e.path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(),
                           [](unsigned char c) { return char(std::tolower(c)); });
            auto rel = e.path().lexically_relative(estimate);
            if (e.is_regular_file() && (ext == ".mid" || ext == ".midi") &&
                fs::is_regular_file(reference / rel))
                pairs.push_back(rel);
        }
    if (pairs.empty())
        throw std::runtime_error("No matching MIDI files");
    std::sort(pairs.begin(), pairs.end());
    std::vector<json> detailed(pairs.size());
    std::atomic<size_t> index{0};
    std::vector<std::future<void>> workers;
    for (size_t k = 0; k < std::min<size_t>(o.workers, pairs.size()); ++k)
        workers.push_back(std::async(std::launch::async, [&] {
            for (size_t i = index++; i < pairs.size(); i = index++) {
                auto& p = pairs[i];
                auto m = compare(single ? estimate : estimate / p, single ? reference : reference / p, o);
                detailed[i] = {{"name", p.generic_u8string()}, {"metrics", std::move(m)}};
            }
        }));
    for (auto& worker : workers)
        worker.get();
    json agg;
    std::map<std::string, int> counts;
    std::vector<double> starts, ends;
    for (auto& item : detailed)
        for (auto& [key, value] : item["metrics"].items()) {
            if (key == "deviations") {
                for (auto& d : value) {
                    starts.push_back(d[1]);
                    ends.push_back(d[2]);
                }
            } else if (++counts[key] == 1)
                agg[key] = value;
            else if (value.is_array()) {
                for (size_t i = 0; i < value.size(); ++i)
                    agg[key][i] = agg[key][i].get<double>() + value[i].get<double>();
            } else
                agg[key] = agg[key].get<double>() + value.get<double>();
        }
    for (auto& [key, value] : agg.items())
        for (auto& v : value)
            v = v.get<double>() / counts[key];
    agg["deviation_onset_normality"] = normality(std::move(starts));
    agg["deviation_offset_normality"] = normality(std::move(ends));
    std::cout << agg.dump(2) << '\n';
    if (!o.output.empty()) {
        std::ofstream out(o.output);
        out.exceptions(std::ios::badbit | std::ios::failbit);
        out << json{{"aggregated", agg}, {"detailed", detailed}}.dump(2) << '\n';
    }
}
} // namespace ShhhAudioEngine
