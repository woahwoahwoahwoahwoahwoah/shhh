#include <ShhhVideoEngine.h>
#include <fstream>
#include <filesystem>
#include <map>
#include <algorithm>
#include <iomanip>
#include <sstream>
#include <climits>
#include <cctype>
namespace shhh {
Settings::Settings() {
    extendPalette(24);
    const Color defaults[] = {{166, 250, 103}, {58, 146, 0},  {102, 185, 207}, {8, 113, 174},
                              {255, 255, 85},  {254, 210, 0}, {255, 212, 85},  {255, 138, 0},
                              {253, 125, 114}, {255, 37, 9}};
    for (int i = 0; i < 10; ++i)
        colors[i].color = defaults[i];
    layout();
}
void Settings::extendPalette(int size) {
    while (colors.size() < size) {
        ColorRule rule;
        rule.channel = (colors.size() / 2) % 16;
        colors.push_back(rule);
    }
}
bool blackKey(int key) {
    int k = key % 12;
    return k == 1 || k == 3 || k == 6 || k == 8 || k == 10;
}
void Settings::layout() {
    if (count < 1 || count > 144)
        fail("Invalid key count");
    double a = angle * std::acos(-1.) / 180, cs = std::cos(a), sn = std::sin(a);
    keys.clear();
    int white = 0;
    for (int i = 0; i < count; ++i) {
        int k = i % 12;
        double fraction = k == 8 ? .5 : (k == 1 || k == 6 ? blackRatio : 1 - blackRatio);
        double offset = blackKey(i) ? white - 1 + fraction : white++;
        double px = std::round(offset * spacing), py = blackKey(i) ? blackY : 0;
        keys.push_back({px * cs - py * sn, px * sn + py * cs});
    }
    resting.resize(count, Color{});
    keyTolerance.resize(count);
}
void Settings::adapt(Size size) {
    if (size.width <= 0 || size.height <= 0)
        return;
    if (refWidth <= 0 || refHeight <= 0) {
        refWidth = resize ? width : size.width;
        refHeight = resize ? height : size.height;
    }
    double sx = double(size.width) / refWidth, sy = double(size.height) / refHeight;
    for (auto &p : keys) {
        p.x *= sx;
        p.y *= sy;
    }
    x *= sx;
    spacing *= sx;
    y *= sy;
    blackY *= sy;
    sparkY *= sy;

    sparkHeight = std::clamp(int(std::lround(sparkHeight * sy)), 1, 4096);
    refWidth = size.width;
    refHeight = size.height;
}

// All scalar fields use the same names and limits on both paths.
template <class S, class F> static void fields(S &s, F field) {

    field("notes_overlap", s.overlap);
    field("resize", s.resize);
    field("resize_width", s.width, 1, 65536);
    field("resize_height", s.height, 1, 65536);
    field("keys_ref_width", s.refWidth, 0, 65536);
    field("keys_ref_height", s.refHeight, 0, 65536);
    field("minimal_note_duration", s.minDuration, 0, 3600);
    field("ignore_notes_with_minimal_duration", s.ignoreShort);
    field("sensitivity", s.tolerance, 0, 256);
    field("octave", s.octave, 0, 10);
    field("output_midi_tempo", s.tempo, 4, 999);
    field("frame_start", s.first, 0, INT_MAX - 1);
    field("frame_end", s.last, -1, INT_MAX - 1);
    field("blackkey_relative_position", s.blackRatio, 0, 1);
    field("keys_pos_count", s.count, 1, 144);
    field("keyp_spark_y_pos", s.sparkY);
    field("sparks_height", s.sparkHeight, 1, 4096);
    field("use_sparks", s.sparks);
    field("rollcheck", s.roll);
    field("rollcheck_priority", s.preferWhite);
    field("use_alternate_keys", s.alternate);
    field("use_hsv_compare", s.hsv);
    field("use_percolor_sensitivity", s.perColor);
    field("xoffset_whitekeys", s.x);
    field("yoffset_whitekeys", s.y);
    field("yoffset_blackkeys", s.blackY);
    field("whitekey_width", s.spacing, 0.001, 100000);
    field("rotation_degrees", s.angle, -360, 360);

    field("notes_events_basenote", s.base, 0, 127);
    field("midi_file_format", s.format, 0, 2);
    field("separate_note_id", s.split, -1, 143);
    field("snap_notes_to_grid", s.snap);
    field("notes_grid_size", s.grid, 1, 1000);
    field("sync_notes_start_pos", s.sync);
    field("sync_ms", s.syncMs, 0, 10000);
    field("save_to_disk_per_channel", s.perChannel);
    field("volume", s.volume, 1, 127);
}

using std::string;
static string trim(string v) {
    auto p = v.find_first_not_of(" \r\n\t");
    return p == string::npos ? "" : v.substr(p, v.find_last_not_of(" \r\n\t") - p + 1);
}
static string lower(string s) {
    for (char &c : s)
        c = char(std::tolower((unsigned char)c));
    return s;
}
static std::vector<string> splitList(const string &s, char sep) {
    std::istringstream stream(s);
    string item;
    std::vector<string> result;
    while (std::getline(stream, item, sep))
        result.push_back(trim(item));
    return result;
}
static double number(const string &s, double lo = -1e6, double hi = 1e6) {
    std::istringstream in(s);
    in.imbue(std::locale::classic());
    double d;
    if (!(in >> d) || !std::isfinite(d) || d < lo || d > hi || !in.eof())
        fail("Invalid number: " + s);
    return d;
}
static Color rgb(const string &s) {
    auto v = splitList(s, ':');
    if (v.size() != 3)
        fail("Invalid color");
    return {int(number(v[0], 0, 255)), int(number(v[1], 0, 255)), int(number(v[2], 0, 255))};
}
// Legacy notes_events is an array of flat objects with numeric fields.
static std::vector<Note> readNotes(const string &data) {
    std::istringstream in(data);
    in.imbue(std::locale::classic());
    auto expect = [&](char c) {
        char token;
        if (!(in >> token) || token != c)
            fail("Malformed notes_events");
    };
    auto next = [&](char c) {
        in >> std::ws;
        return in.peek() == c;
    };
    std::vector<Note> result;
    if (data.empty())
        return result;
    expect('[');
    if (!next(']'))
        for (;;) {
            expect('{');
            std::map<string, double> values;
            for (;;) {
                if (!next('"'))
                    fail("Missing note field");
                string name;
                in >> std::quoted(name);
                expect(':');
                double d;
                if (!(in >> d) || !std::isfinite(d))
                    fail("Invalid note field");
                values[name] = d;
                if (next('}'))
                    break;
                expect(',');
            }
            expect('}');
            auto integer = [&](string name, int max) {
                double n = values.at(name);
                if (n < 0 || n > max || n != std::floor(n))
                    fail("Invalid " + name);
                return int(n);
            };
            Note n{integer("key", 143), integer("channel", 15), values.at("start"), values.at("duration"),
                   values.count("volume") ? integer("volume", 127) : 100};
            if (n.start < 0 || n.duration <= 0 || n.volume == 0)
                fail("Invalid note");
            result.push_back(n);
            if (next(']'))
                break;
            expect(',');
        }
    expect(']');
    in >> std::ws;
    if (!in.eof())
        fail("Unexpected text after notes");
    return result;
}
void Settings::load(const string &path) {
    std::ifstream file(std::filesystem::u8path(path));
    if (!file)
        fail("Cannot read " + path);
    std::map<string, string> ini;
    bool options = false, found = false;
    string line;
    while (std::getline(file, line)) {
        line = trim(line);
        if (line.empty() || line.front() == '#' || line.front() == ';')
            continue;
        if (line.front() == '[') {
            options = lower(line) == "[options]";
            found |= options;
            continue;
        }
        auto pos = line.find('=');
        if (options && pos != string::npos)
            ini[lower(trim(line.substr(0, pos)))] = trim(line.substr(pos + 1));
    }
    if (!found)
        fail("Missing [options] section");
    Settings s = *this;
    if (ini.count("midi_track_name"))
        s.track = ini.at("midi_track_name");
    fields(s, [&](string name, auto &value, double lo = -1e6, double hi = 1e6) {
        if (!ini.count(name))
            return;
        auto v = lower(ini[name]);
        using T = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<T, bool>) {
            if (v == "1" || v == "true" || v == "on" || v == "yes")
                value = true;
            else if (v == "0" || v == "false" || v == "off" || v == "no")
                value = false;
            else
                fail("Invalid flag: " + name);
        } else
            value = T(number(v, lo, hi));
    });
    if (!ini.count("notes_events_basenote"))
        s.base = s.octave * 12;
    auto list = [&](string key) { return splitList(ini[key], ','); };
    const auto positions = list("keys_pos");
    if (!positions.empty()) {
        if (positions.size() > 144)
            fail("Too many keys in " + path);
        s.count = positions.size();
    }
    s.layout();
    for (int i = 0; i < positions.size(); ++i) {
        auto p = splitList(positions[i], ':');
        if (p.size() != 2)
            fail("Invalid key position");
        s.keys[i] = {number(p[0]), number(p[1])};
    }
    auto colors = list("keyp_colors"), channels = list("color_channel_accordance"),
         programs = list("channel_prog_accordance"), deltas = list("percolor_sensitivity"),
         sparks = list("keyp_colors_sparks_sensitivity");
    if (!colors.empty()) {
        s.colors.clear();
        s.extendPalette(std::max({colors.size(), channels.size(), programs.size()}));
    }
    for (int i = 0; i < s.colors.size(); ++i) {
        auto &rule = s.colors[i];
        if (i < colors.size())
            rule.color = rgb(colors[i]);
        if (i < channels.size())
            rule.channel = int(number(channels[i], 0, 15));
        if (i < programs.size())
            rule.program = int(number(programs[i], 0, 127));
        if (i < deltas.size())
            rule.tolerance = number(deltas[i], 0, 256);
        if (i < sparks.size())
            rule.spark = number(sparks[i], -255, 255);
    }
    auto resting = list("keyp_colors_alternate"), offsets = list("keyp_colors_alternate_sensitivity");
    if (offsets.empty())
        offsets = list("keyp_colors_alternate_sensetivity");
    for (int i = 0; i < s.count; ++i) {
        if (i < resting.size())
            s.resting[i] = rgb(resting[i]);
        if (i < offsets.size())
            s.keyTolerance[i] = int(number(offsets[i], -255, 255));
    }
    if (ini.count("notes_events"))
        s.notes = readNotes(ini.at("notes_events"));
    *this = std::move(s);
}
void Settings::save(const string &path) const {
    std::ofstream file(std::filesystem::u8path(path));
    file.imbue(std::locale::classic());
    file << std::setprecision(17) << "[options]\nmidi_track_name = " << track << '\n';
    fields(*this, [&](string name, auto value, auto...) { file << name << " = " << value << '\n'; });
    auto list = [&](string name, const auto &items, auto write) {
        file << name << " = ";
        bool first = true;
        for (const auto &item : items) {
            if (!first)
                file << ',';
            first = false;
            write(item);
        }
        file << '\n';
    };
    auto color = [&](Color c) { file << c.r << ':' << c.g << ':' << c.b; };
    list("keyp_colors", colors, [&](auto r) { color(r.color); });
    list("color_channel_accordance", colors, [&](auto r) { file << r.channel; });
    list("channel_prog_accordance", colors, [&](auto r) { file << r.program; });
    list("percolor_sensitivity", colors, [&](auto r) { file << r.tolerance; });
    list("keyp_colors_sparks_sensitivity", colors, [&](auto r) { file << r.spark; });
    list("keys_pos", keys, [&](auto p) { file << p.x << ':' << p.y; });
    list("keyp_colors_alternate", resting, color);
    list("keyp_colors_alternate_sensitivity", keyTolerance, [&](int d) { file << d; });
    file << "notes_events = [";
    for (size_t i = 0; i < notes.size(); ++i) {
        auto n = notes[i];
        if (i)
            file << ',';
        file << "{\"key\":" << n.key << ",\"channel\":" << n.channel << ",\"start\":" << n.start
             << ",\"duration\":" << n.duration << ",\"volume\":" << n.volume << '}';
    }
    file << "]\n";
    file.close();
    if (!file)
        fail("Cannot save " + path);
}
} // namespace shhh
