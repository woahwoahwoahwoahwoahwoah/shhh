#pragma once
#include "Keyboard.h"
#include "VideoFile.h"

#include <atomic>
#include <functional>
#include <vector>

// Auto Adjustment: finds the piano keyboard in a video by itself — where it is, every white and black
// key, how wide they are, which notes they are, where best to look at each, and the colors they light
// up in — and says how sure it is of that, and of what not.
namespace Video {

// A few pictures from all over the video, made smaller (a big video's would fill the memory).
struct Samples {
    QSize picture;                               // the video's own size
    int scale = 1;                               // its pixels in one of these, across and down
    int width = 0, height = 0;
    std::vector<std::vector<std::uint8_t>> rgb;  // each: width × height × 3
    std::vector<double> times;
    bool isEmpty() const { return rgb.empty(); }
};
constexpr int kSamples = 24;
// `progress`: 0–1. False when cancelled (`error` empty) or the video can't be read.
bool takeSamples(File& video, double from, double to, Samples* out, const std::atomic_bool* cancel, QString* error, const std::function<void(double)>& progress = {});
// One picture more (what's on screen now), as they are.
void addSample(Samples* s, const Picture& p);

struct Adjustment {
    bool found = false;                          // a keyboard was seen at all
    Keyboard keyboard;                           // with its lights, if any key was seen lit
    double confidence = 0;                       // 0–1
    QImage rest;                                 // the video with nothing lit or falling (smaller than it, for a big one)
    QStringList facts;                           // what was found, in plain words
    QStringList doubts;                          // what isn't certain, and what to do about it
    bool certain() const { return found && doubts.isEmpty() && confidence >= kCertain; }
    static constexpr double kCertain = 0.75;
};
Adjustment findKeyboard(const Samples& s);

// One look at a key: its color then, and at rest.
struct Look {
    int midi;
    QRgb color, rest;
};
// The colors keys light up in, from looks at keys that changed: one for white and one for black keys
// for each hand, the lowest-playing hand first. `least`: looks a color needs to count.
QVector<Light> learnLights(const QVector<Look>& lit, int least);

// How different two colors are, as the engine measures it: the largest difference of red, green or blue.
inline int apart(QRgb a, QRgb b) {
    return std::max({std::abs(qRed(a) - qRed(b)), std::abs(qGreen(a) - qGreen(b)), std::abs(qBlue(a) - qBlue(b))});
}

} // namespace Video
