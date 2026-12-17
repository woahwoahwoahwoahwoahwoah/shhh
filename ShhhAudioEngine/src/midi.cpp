#include "ShhhAudioEngine/Engine.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <map>
#include <stdexcept>
#include <tuple>

namespace ShhhAudioEngine {
namespace {
using Byte = uint8_t;
struct Event {
    int64_t tick;
    int status, a, b;
};
struct Reader {
    std::ifstream file;
    int64_t left;
    explicit Reader(const Path& path) : file(path, std::ios::binary), left(INT64_MAX) {
        if (!file)
            throw std::runtime_error("Cannot read MIDI " + path.string());
    }
    int get() {
        int b = file.get();
        if (--left < 0 || b < 0)
            throw std::runtime_error("Truncated MIDI data");
        return b;
    }
    uint32_t number(int bytes) {
        uint32_t value = 0;
        while (bytes--)
            value = (value << 8) | get();
        return value;
    }
    int variable() {
        int value = 0;
        for (int i = 0; i < 4; ++i) {
            int b = get();
            value = (value << 7) | (b & 127);
            if (!(b & 128))
                return value;
        }
        throw std::runtime_error("Invalid MIDI delta time");
    }
    void skip(int64_t n) {
        if (n < 0 || n > left)
            throw std::runtime_error("Invalid MIDI block length");
        file.ignore(n);
        if (file.gcount() != n)
            throw std::runtime_error("Unexpected end of MIDI");
        left -= n;
    }
    void track(std::vector<Event>& events) {
        left = INT64_MAX;
        if (number(4) != 0x4d54726b)
            throw std::runtime_error("Missing MIDI track");
        left = number(4);
        int status = 0;
        int64_t tick = 0;
        while (left) {
            tick += variable();
            int b = get();
            if (b == 255) {
                int type = get(), len = variable();
                if (type == 81 && len == 3)
                    events.push_back({tick, 255, int(number(3)), 0});
                else
                    skip(len);
                if (type == 47) {
                    skip(left);
                    break;
                }
                continue;
            }
            if (b == 240 || b == 247) {
                skip(variable());
                status = 0;
                continue;
            }
            if (b >= 128) {
                status = b;
                b = get();
            }
            if (status < 128 || status >= 240 || b >= 128)
                throw std::runtime_error("Invalid MIDI status");
            int kind = status & 240;
            int v = (kind == 192 || kind == 208) ? 0 : get();
            if (v >= 128)
                throw std::runtime_error("Invalid MIDI value");
            if (kind == 128 || kind == 144 || kind == 176)
                events.push_back({tick, status, b, v});
        }
        events.push_back({tick, 0, 0, 0});
    }
};

void delta(std::vector<Byte>& bytes, int64_t ticks) {
    if (ticks < 0 || ticks > 0x0fffffff)
        throw std::runtime_error("MIDI delta exceeds four bytes");
    for (int shift = 21; shift > 0; shift -= 7)
        if (ticks >> shift)
            bytes.push_back(Byte(128 | ((ticks >> shift) & 127)));
    bytes.push_back(Byte(ticks & 127));
}
bool earlier(const Note& a, const Note& b) {
    return std::tie(a.start, a.end, a.pitch) < std::tie(b.start, b.end, b.pitch);
}
} // namespace

Notes resolveOverlaps(Notes notes) {
    std::stable_sort(notes.begin(), notes.end(), earlier);
    std::map<int, Note*> last;
    for (auto& note : notes) {
        auto& prev = last[note.pitch];
        if (prev)
            prev->end = std::min(prev->end, note.start);
        prev = &note;
    }
    notes.erase(std::remove_if(notes.begin(), notes.end(), [](auto& n) { return n.end <= n.start; }),
                notes.end());
    std::stable_sort(notes.begin(), notes.end(), earlier);
    return notes;
}

Notes readMidi(const Path& path, bool extend, double offset) {
    Reader r(path);
    if (r.number(4) != 0x4d546864)
        throw std::runtime_error("Missing MIDI header");
    int len = int(r.number(4));
    if (len < 6 || r.number(2) > 1)
        throw std::runtime_error("Expected format 0 or 1 MIDI");
    int count = r.number(2), resolution = r.number(2);
    if (!count || !resolution || resolution >= 32768)
        throw std::runtime_error("Expected MIDI PPQ timing");
    r.skip(len - 6);
    std::vector<Event> events;
    for (int i = 0; i < count; ++i)
        r.track(events);
    std::stable_sort(events.begin(), events.end(), [](auto& a, auto& b) { return a.tick < b.tick; });
    double time = 0, tempo = 0.5;
    int64_t last = 0;
    Notes notes;
    std::map<int, Note> down;
    for (auto e : events) {
        time += (e.tick - last) * tempo / resolution;
        last = e.tick;
        if (e.status == 255) {
            tempo = e.a / 1e6;
            continue;
        }
        if (!e.status)
            continue;
        int kind = e.status & 240;
        bool control = kind == 176;
        if (control && e.a != 64 && e.a != 66 && e.a != 67)
            continue;
        int key = (e.status & 15) * 256 + e.a + (control ? 128 : 0);
        bool on = control ? e.b >= 64 : kind == 144 && e.b > 0;
        auto it = down.find(key);
        if (it != down.end()) {
            if (control && on)
                continue;
            it->second.end = time;
            if (it->second.start < time)
                notes.push_back(it->second);
            down.erase(it);
        }
        if (on)
            down[key] = {time, time, control ? -e.a : e.a, control ? 127 : e.b};
    }
    double lastNote = 0;
    for (auto& n : notes)
        if (n.pitch >= 0)
            lastNote = std::max(lastNote, n.end);
    for (auto& [key, n] : down) {
        n.end = n.pitch < 0 && lastNote > 0 ? lastNote : time;
        if (n.end > n.start)
            notes.push_back(n);
    }
    if (extend) {
        std::vector<std::pair<double, double>> sustain;
        for (auto& n : notes)
            if (n.pitch == -64)
                sustain.emplace_back(n.start + offset, n.end + offset);
        std::sort(sustain.begin(), sustain.end());
        for (auto& n : notes)
            if (n.pitch >= 0) {
                auto it = std::lower_bound(sustain.begin(), sustain.end(), std::make_pair(n.end, 0.));
                if (it != sustain.begin())
                    n.end = std::max(n.end, std::prev(it)->second);
            }
    }
    return resolveOverlaps(std::move(notes));
}

void writeMidi(const Path& path, const Notes& notes) {
    std::vector<Event> events;
    for (auto& note : notes) {
        if (note.pitch < -127 || note.pitch > 127 || !std::isfinite(note.start) || !std::isfinite(note.end) ||
            note.start < 0 || note.end <= note.start)
            throw std::invalid_argument("Invalid MIDI note");
        int64_t start = std::llround(note.start * 1920);
        int64_t end = std::max<int64_t>(start + 1, std::llround(note.end * 1920));
        events.push_back(
            {start, note.pitch < 0 ? 176 : 144, std::abs(note.pitch), std::clamp(note.velocity, 1, 127)});
        events.push_back({end, note.pitch < 0 ? 176 : 128, std::abs(note.pitch), 0});
    }
    std::stable_sort(events.begin(), events.end(),
                     [](auto& a, auto& b) { return a.tick != b.tick ? a.tick < b.tick : a.b < b.b; });
    // Format 0, 960 ticks per quarter note, 120 BPM and acoustic grand piano.
    std::vector<Byte> data = {0, 255, 81, 3, 7, 161, 32, 0, 192, 0};
    int64_t tick = 0;
    for (auto e : events) {
        delta(data, e.tick - tick);
        tick = e.tick;
        data.insert(data.end(), {Byte(e.status), Byte(e.a), Byte(e.b)});
    }
    data.insert(data.end(), {0, 255, 47, 0});
    std::ofstream file(path, std::ios::binary);
    if (!file)
        throw std::runtime_error("Cannot create MIDI " + path.string());
    file.exceptions(std::ios::failbit | std::ios::badbit);
    const Byte header[] = {'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1, 3, 192, 'M', 'T', 'r', 'k'};
    file.write(reinterpret_cast<const char*>(header), sizeof(header));
    for (int shift : {24, 16, 8, 0})
        file.put(char(data.size() >> shift));
    file.write(reinterpret_cast<const char*>(data.data()), data.size());
    file.close();
}
} // namespace ShhhAudioEngine
