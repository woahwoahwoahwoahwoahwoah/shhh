#include "dataset.h"
#include "json.hpp"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>

namespace ShhhAudioEngine {
using json = nlohmann::json;
using std::string;
using Row = std::vector<string>;

static bool readRow(std::istream& file, Row& out) {
    out.assign(1, "");
    bool quoted = false;
    char ch;
    while (file.get(ch)) {
        if (ch == '"') {
            if (quoted && file.peek() == '"') {
                file.get();
                out.back() += '"';
            } else
                quoted = !quoted;
        } else if (quoted)
            out.back() += ch;
        else if (ch == ',')
            out.emplace_back();
        else if (ch == '\n')
            return true;
        else if (ch != '\r')
            out.back() += ch;
    }
    if (quoted)
        throw std::runtime_error("Unterminated CSV field");
    return out.size() > 1 || !out.front().empty();
}

void createDataset(const Path& root, const Path& csv, const Path& out, bool extend) {
    std::ifstream input(csv, std::ios::binary);
    Row keys, fields;
    if (!readRow(input, keys))
        throw std::runtime_error("Missing or empty CSV " + csv.string());
    if (keys[0].substr(0, 3) == "\xef\xbb\xbf")
        keys[0].erase(0, 3);
    std::filesystem::create_directories(out);
    std::map<string, std::ofstream> files;
    for (string split : {"train", "val", "test"}) {
        files[split].exceptions(std::ios::badbit | std::ios::failbit);
        files[split].open(out / (split + ".jsonl"));
    }
    int total = 0;
    while (readRow(input, fields)) {
        if (fields.size() == 1 && fields[0].empty())
            continue;
        if (fields.size() != keys.size())
            throw std::runtime_error("Malformed MAESTRO CSV row");
        json entry;
        for (size_t k = 0; k < keys.size(); ++k)
            entry[keys[k]] = fields[k];
        string split = entry.at("split");
        if (split == "validation")
            split = "val";
        if (!files.count(split))
            throw std::runtime_error("Unknown split " + split);
        auto audio = root / std::filesystem::u8path(entry.at("audio_filename").get<string>());
        if (!std::filesystem::is_regular_file(audio))
            throw std::runtime_error("Missing audio " + audio.string());
        auto midi = root / std::filesystem::u8path(entry.at("midi_filename").get<string>());
        entry["duration"] = std::stod(entry.at("duration").get<string>());
        entry["notes"] = json::array();
        for (auto& n : readMidi(midi, extend))
            entry["notes"].push_back({n.start, n.end, n.pitch, n.velocity});
        files.at(split) << entry.dump() << '\n';
        ++total;
    }
    for (auto& [split, file] : files)
        file.close();
    std::cout << "Prepared " << total << " recordings\n";
}

std::vector<Recording> readDataset(const Path& root, const Path& metadata) {
    std::ifstream input(metadata);
    if (!input)
        throw std::runtime_error("Cannot read dataset " + metadata.string());
    std::vector<Recording> data;
    string line;
    while (std::getline(input, line)) {
        if (line.empty())
            continue;
        auto e = json::parse(line);
        Recording r{
            root / std::filesystem::u8path(e.at("audio_filename").get<string>()), e.at("duration"), {}};
        if (!(r.duration > 0))
            throw std::runtime_error("Invalid recording duration");
        for (auto& n : e.at("notes"))
            r.notes.push_back({n.at(0), n.at(1), n.at(2), n.at(3)});
        data.push_back(std::move(r));
    }
    return data;
}

Notes sliceNotes(const Recording& recording, double begin, double length) {
    Notes result;
    double end = begin + length;
    for (const auto& n : recording.notes) {
        if (n.start >= end)
            break;
        if (n.end > begin)
            result.push_back({std::max(n.start, begin) - begin, std::min(n.end, end) - begin, n.pitch,
                              n.velocity, n.start >= begin, n.end < end});
    }
    return result;
}
} // namespace ShhhAudioEngine
