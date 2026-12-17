#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace shhh {
struct Point {
    int x, y;
};
struct Offset {
    double x, y;
};
struct Size {
    int width, height;
};
struct Color {
    int r = 0, g = 0, b = 0;
};

// Non-owning, top-down interleaved RGB or RGBA pixels. Stride is in bytes.
struct FrameView {
    const std::uint8_t *data;
    int width, height;
    std::ptrdiff_t stride;
    int components = 3;
    bool valid(Point p) const { return p.x >= 0 && p.y >= 0 && p.x < width && p.y < height; }
    Color pixelColor(Point p) const {
        if (!valid(p))
            throw std::out_of_range("Pixel outside frame");
        auto pixel = data + p.y * stride + std::ptrdiff_t(p.x) * components;
        return {pixel[0], pixel[1], pixel[2]};
    }
};
struct Frame {
    int width = 0, height = 0;
    std::vector<std::uint8_t> pixels;
    FrameView view() const { return {pixels.data(), width, height, 4 * std::ptrdiff_t(width), 4}; }
};
[[noreturn]] inline void fail(const std::string &message) {
    throw std::runtime_error(message);
}

struct Note {
    int key, channel;
    double start, duration; // Seconds in the source timeline
    int volume = 100;
};

struct ColorRule {
    Color color;
    int channel = 0, program = 0;
    double tolerance = 90, spark = 50;
};

struct Settings {
    std::string track = "Sample Track";
    bool overlap = false, resize = false, ignoreShort = false;
    bool sparks = false, alternate = false, roll = false, preferWhite = false;
    bool perColor = false, hsv = false, snap = false, sync = false, perChannel = false;

    int width = 1280, height = 720, refWidth = 0, refHeight = 0;
    int octave = 3, tempo = 120, first = 0, last = -1, format = 0;
    int count = 89, split = -1, sparkHeight = 1, grid = 32, volume = 100;
    double minDuration = 0.1, tolerance = 90, syncMs = 25;
    double x = 60, y = 673, blackY = -30, spacing = 24.6, blackRatio = .4;
    double angle = 0, sparkY = -110;

    int base = 36;
    std::vector<ColorRule> colors;
    std::vector<Offset> keys;
    std::vector<Color> resting;
    std::vector<int> keyTolerance;
    std::vector<Note> notes;

    Settings();
    void extendPalette(int size);
    void layout();
    void adapt(Size size);
    Point point(int i) const {
        return {int(std::lround(keys.at(i).x + x)), int(std::lround(keys.at(i).y + y))};
    }
    void load(const std::string &path);
    void save(const std::string &path) const;
};
bool blackKey(int key);
std::vector<int> detect(const Settings &s, FrameView image);
class Tracker {
    Settings s;
    struct Active {
        int channel = -1, frame = 0;
    };
    std::vector<Active> active;
    double fps;
    int origin = -1;
    std::vector<Note> notes;
    void release(int key, int frame);

  public:
    Tracker(const Settings &s, double fps);

    void step(const std::vector<int> &channels, int frame);
    std::vector<Note> finish(int nextFrame);
};
bool splitNote(std::vector<Note> &notes, int index, double time);
std::vector<std::string> saveMidi(const Settings &s, const std::string &path);
std::string outputPath(const Settings &s, const std::string &video);

#ifdef SHHH_WITH_FFMPEG
class Video {
    struct Decoder;
    std::unique_ptr<Decoder> d;

  public:
    explicit Video(const std::string &path);
    ~Video();
    double fps() const;
    int frames() const;
    Frame read(int index);
};
using Progress = std::function<bool(int frame, int total)>;
std::vector<Note> analyze(const std::string &path, Settings settings, Progress progress = {});
#endif
} // namespace shhh
