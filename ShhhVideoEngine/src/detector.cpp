#include <ShhhVideoEngine.h>
#include <algorithm>
#include <array>
#include <cmath>

namespace shhh {
using Components = std::array<double, 3>;
static Components compareColor(Color c, bool hsv) {
    double r = c.r, g = c.g, b = c.b;
    if (!hsv)
        return {r, g, b};
    double v = std::max({r, g, b}), d = v - std::min({r, g, b});
    if (d == 0)
        return {0, 0, v};
    double h = v == r ? (g - b) / d : v == g ? 2 + (b - r) / d : 4 + (r - g) / d;
    if (h < 0)
        h += 6;
    return {h * 255 / 6, d * 255 / v, v};
}
static Components difference(Components a, Components b) {
    return {std::abs(a[0] - b[0]), std::abs(a[1] - b[1]), std::abs(a[2] - b[2])};
}

static bool sparkActive(const Settings &s, FrameView image, int x, const ColorRule &rule) {
    Components sum{};
    for (int j = 0; j < s.sparkHeight; ++j) {
        Point p{x, int(std::lround(s.y + s.sparkY)) - j};
        if (!image.valid(p))
            continue;
        auto rgb = compareColor(image.pixelColor(p), false);
        for (int k = 0; k < 3; ++k)
            sum[k] += rgb[k];
    }
    auto ref = compareColor(rule.color, false);
    for (int k = 0; k < 3; ++k)
        if (sum[k] / s.sparkHeight - ref[k] > rule.spark)
            return true;
    return false;
}

std::vector<int> detect(const Settings &s, FrameView image) {
    if (!image.data || image.width <= 0 || image.height <= 0 ||
        (image.components != 3 && image.components != 4) ||
        image.stride < std::ptrdiff_t(image.width) * image.components)
        fail("Invalid RGB frame");
    if (s.count < 1 || s.keys.size() != size_t(s.count) || s.colors.empty() ||
        (s.alternate && (s.resting.size() < s.keys.size() || s.keyTolerance.size() < s.keys.size())))
        fail("Invalid settings. Call layout() after changing count.");
    std::vector<int> channels(s.count, -1);
    std::vector<Components> palette;
    for (const auto &rule : s.colors)
        palette.push_back(compareColor(rule.color, s.hsv));
    for (int i = 0; i < s.count; ++i) {
        auto p = s.point(i);
        if (!image.valid(p))
            continue;
        auto sample = compareColor(image.pixelColor(p), s.hsv);
        if (s.alternate) {
            auto diff = difference(sample, compareColor(s.resting[i], s.hsv));
            if (*std::min_element(diff.begin(), diff.end()) > s.tolerance + s.keyTolerance[i])
                channels[i] = s.colors.front().channel;
        } else {
            double best = 1000;
            for (int j = 0; j < s.colors.size(); ++j) {
                const auto &r = s.colors[j];
                if (!r.color.r && !r.color.g && !r.color.b)
                    continue;
                auto diff = difference(sample, palette[j]);
                double dist = diff[0] + diff[1] + diff[2];
                if (dist >= best ||
                    *std::max_element(diff.begin(), diff.end()) >= (s.perColor ? r.tolerance : s.tolerance))
                    continue;
                if (s.sparks && !sparkActive(s, image, p.x, r))
                    continue;
                channels[i] = r.channel;
                best = dist;
            }
        }
        if (s.split >= 0 && channels[i] >= 0)
            channels[i] = i <= s.split ? 1 : 0;
    }
    if (s.roll) {
        auto raw = channels;
        for (int i = 0; i < s.count; ++i) {
            if (blackKey(i) != s.preferWhite)
                continue;
            for (int j : {i - 1, i + 1}) {
                if (j >= 0 && j < s.count && blackKey(j) != blackKey(i) && raw[j] >= 0)
                    channels[i] = -1;
            }
        }
    }
    return channels;
}
Tracker::Tracker(const Settings &settings, double rate) : s(settings), active(s.count), fps(rate) {
    if (!std::isfinite(fps) || fps <= 0)
        fail("Invalid video frame rate");
}
void Tracker::release(int i, int frame) {
    auto &key = active[i];
    double start = key.frame / fps, duration = (frame - key.frame) / fps;
    if (s.snap) {
        start = 1 + std::floor((key.frame - origin) * s.grid / fps) / s.grid;
        duration = std::floor(duration * s.grid) / s.grid;
    }
    if (duration >= s.minDuration || !s.ignoreShort)
        notes.push_back({i, key.channel, start, std::max({.000001, duration, s.minDuration}), s.volume});
    key.channel = -1;
}
void Tracker::step(const std::vector<int> &channels, int frame) {
    if (channels.size() != active.size())
        fail("Channel count mismatch");
    for (int i = 0; i < active.size(); ++i) {
        auto &key = active[i];
        int channel = channels[i];
        if (key.channel >= 0 && (channel < 0 || (s.overlap && channel != key.channel)))
            release(i, frame);
        if (channel >= 0 && key.channel < 0) {
            key = {channel, frame};
            if (origin < 0)
                origin = frame;
        }
    }
}
std::vector<Note> Tracker::finish(int nextFrame) {
    for (int i = 0; i < active.size(); ++i)
        if (active[i].channel >= 0)
            release(i, nextFrame);
    // Order simultaneous notes by pitch regardless of which key was released first.
    std::sort(notes.begin(), notes.end(), [](const Note &a, const Note &b) {
        return a.start == b.start ? a.key < b.key : a.start < b.start;
    });
    return std::move(notes);
}
bool splitNote(std::vector<Note> &notes, int index, double time) {
    if (index < 0 || index >= notes.size())
        return false;
    auto &ev = notes[index];
    double end = ev.start + ev.duration;
    if (time - ev.start < .02 || end - time < .02)
        return false;
    auto tail = ev;
    ev.duration = time - ev.start;
    tail.start = time;
    tail.duration = end - time;
    notes.push_back(tail);
    return true;
}
} // namespace shhh
