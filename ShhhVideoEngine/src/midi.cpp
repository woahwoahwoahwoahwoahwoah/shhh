#include <ShhhVideoEngine.h>
#include <map>
#include <fstream>
#include <filesystem>
#include <algorithm>
#include <array>
#include <cmath>

namespace shhh {
namespace {
constexpr int division = 960;
void bigEndian(std::string &out, uint32_t value, int bytes) {
    while (bytes--)
        out.push_back(char(value >> (bytes * 8)));
}
void variable(std::string &out, int64_t value) {
    if (value < 0 || value > 0x0fffffff)
        fail("MIDI event gap exceeds four bytes");
    int shift = 0;
    while ((value >> shift) > 127)
        shift += 7;
    for (; shift; shift -= 7)
        out.push_back(char(128 | ((value >> shift) & 127)));
    out.push_back(char(value & 127));
}
void track(std::string &out, std::string data) {
    data.append("\0\xff\x2f\0", 4);
    out += "MTrk";
    bigEndian(out, data.size(), 4);
    out += data;
}

struct Event {
    int64_t tick;
    int status, key, velocity;
};
std::string encode(const Settings &s, const std::vector<Note> &notes, int channel) {
    std::string out = "MThd";
    bigEndian(out, 6, 4);
    bigEndian(out, s.format, 2);
    bigEndian(out, s.format == 1 ? 2 : 1, 2);
    bigEndian(out, division, 2);
    std::string data;
    data.append("\0\xff\x51\x03", 4);
    int tempo = std::lround(60000000. / s.tempo);
    bigEndian(data, tempo, 3);
    if (s.format == 1) {
        track(out, data);
        data.clear();
    }
    auto name = s.track;
    if (channel >= 0)
        name += " channel=" + std::to_string(channel + 1);
    data.append("\0\xff\x03", 3);
    variable(data, name.size());
    data += name;
    std::array<int, 16> programs{};
    for (const auto &rule : s.colors)
        if (rule.channel < 0 || rule.channel > 15 || rule.program < 0 || rule.program > 127)
            fail("Invalid MIDI mapping");
        else if (rule.program)
            programs[rule.channel] = rule.program;
    std::array<bool, 16> used{};
    std::vector<Event> events;
    auto tick = [tempo](double sec) {
        if (!std::isfinite(sec) || sec < 0 || sec > 1e9)
            fail("Invalid note time");
        return int64_t(std::llround(sec * division * 1e6 / tempo));
    };
    for (auto n : notes) {
        if (channel >= 0 && n.channel != channel)
            continue;
        if (n.channel < 0 || n.channel > 15 || n.volume < 1 || n.volume > 127 || !(n.duration > 0))
            fail("Invalid MIDI note");
        int pitch = s.base + n.key;
        if (pitch < 0 || pitch > 127)
            fail("Pitch outside MIDI range: " + std::to_string(pitch));
        int64_t start = tick(n.start), end = std::max(start + 1, tick(n.start + n.duration));
        used[n.channel] = true;
        events.push_back({start, 0x90 | n.channel, pitch, n.volume});
        events.push_back({end, 0x80 | n.channel, pitch, 0});
    }
    for (int i = 0; i < 16; ++i)
        if (used[i]) {
            data.push_back(char(0));
            data.push_back(char(0xc0 | i));
            data.push_back(char(programs[i]));
        }
    // Note-off precedes re-attack at the same tick.
    std::sort(events.begin(), events.end(), [](const Event &a, const Event &b) {
        return std::tie(a.tick, a.status, a.key, a.velocity) < std::tie(b.tick, b.status, b.key, b.velocity);
    });
    int64_t previous = 0;
    for (auto e : events) {
        variable(data, e.tick - previous);
        data.push_back(char(e.status));
        data.push_back(char(e.key));
        data.push_back(char(e.velocity));
        previous = e.tick;
    }
    track(out, data);
    return out;
}
std::map<int, std::string> paths(const Settings &s, std::string path) {
    if (!s.perChannel)
        return {{-1, path}};
    if (path.size() >= 4 &&
        (path.substr(path.size() - 4) == ".mid" || path.substr(path.size() - 4) == ".MID"))
        path.resize(path.size() - 4);
    std::map<int, std::string> result;
    for (const auto &n : s.notes)
        result[n.channel] = path + "_channel_" + std::to_string(n.channel + 1) + ".mid";
    return result;
}
} // namespace
std::string outputPath(const Settings &s, const std::string &video) {
    for (int i = -1;; ++i) {
        auto name = video + (i < 0 ? std::string() : "_" + std::to_string(i)) + "_output.mid";
        auto files = paths(s, name);
        if (std::none_of(files.begin(), files.end(), [](const auto &item) {
                return std::filesystem::exists(std::filesystem::u8path(item.second));
            }))
            return name;
    }
}
std::vector<std::string> saveMidi(const Settings &s, const std::string &path) {
    if (s.tempo < 4 || s.tempo > 999 || s.format < 0 || s.format > 2)
        fail("Invalid MIDI settings");
    if (s.notes.empty())
        fail("No notes to export. Check key positions, colors and frame range.");
    auto notes = s.notes;
    if (s.sync) {
        std::stable_sort(notes.begin(), notes.end(), [](auto a, auto b) { return a.start < b.start; });
        double anchor = notes.front().start;
        for (auto &n : notes) {
            if (n.start - anchor < s.syncMs / 1000)
                n.start = anchor;
            else
                anchor = n.start;
        }
    }
    auto files = paths(s, path);
    std::map<std::string, std::string> outputs;
    for (auto &[channel, name] : files)
        outputs[name] = encode(s, notes, channel);
    std::vector<std::string> written;
    for (auto &[name, data] : outputs) {
        std::ofstream file(std::filesystem::u8path(name), std::ios::binary);
        file.write(data.data(), data.size());
        file.close();
        if (!file)
            fail("Could not write MIDI: " + name);
        written.push_back(name);
    }
    return written;
}
} // namespace shhh
