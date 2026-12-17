#pragma once
#include "AutoAdjust.h"
#include "Keyboard.h"
#include "core/audio/Transcription.h"

#include <atomic>
#include <functional>
#include <vector>

// Watching a video's keys: every picture is looked at once, and what's seen at each key (and at a few
// heights above the keyboard, where notes fall or rise) is kept — a few hundred bytes a picture. The
// video engine (ShhhVideoEngine) then says which keys are lit in each and follows them into notes.
namespace Video {

struct Strip {
    int first = 21, last = 20;                       // its keys
    bool cutLow = false, cutHigh = false;            // the keyboard may go on past the picture's left and right edge
    std::vector<double> times;                       // of each picture, seconds
    std::vector<std::uint8_t> keys;                  // red, green, blue of each key in each picture
    QVector<double> heights;                         // of the rows above the keyboard, in the video's pixels
    std::vector<std::uint8_t> falling;               // the same for each key at each of them
    // Just above the keyboard, over each key: the line across its falling note that differs most from the
    // rest of it (the gap between two notes on one key): how much (0–255), how far up from the lowest
    // height (pixels), and its color.
    std::vector<std::uint8_t> breaks;
    double breakAt = 0;                              // the height of the lowest of the lines looked at, in the video's pixels
    int count() const { return last - first + 1; }
    int pictures() const { return int(times.size()); }
    QRgb key(int picture, int midi) const;
    QRgb above(int picture, int row, int midi) const;
    double pictureSeconds() const;                   // how long one shows (the middle of all)
    int at(double seconds) const;                    // the picture shown then
};

// Looks at every picture of the part the keyboard says. `progress`: seconds in. False when cancelled
// (`error` empty) or the video can't be read.
bool watch(File& video, const Keyboard& k, Strip* out, const std::atomic_bool* cancel, QString* error, const std::function<void(double seconds)>& progress = {});

// A key seen lit in one picture.
struct Lit {
    int midi = 0, hand = 0;
    double clear = 0;                                // 0–1
};
// Which keys are lit in a picture of any size (the same shape as the video's). `rest`: the video with no
// key lit, if it's known (Adjustment::rest); else what most keys look like in this one.
QVector<Lit> litIn(const QImage& picture, const QImage& rest, const Keyboard& k);
// The color around a place (in the video's pixels) of such a picture.
QRgb colorAt(const QImage& picture, const Keyboard& k, const QPointF& at, double radius);

// What the engine made of it.
struct Watched {
    QVector<Audio::Note> notes;                      // `seen`: how clearly each key was lit; `hand`
    QVector<Light> lights;                           // the colors it went by (yours, or learned)
    std::vector<float> lit;                          // how clearly each key is lit in each picture, 0–1
    std::vector<std::uint8_t> there;                 // 1: the keyboard is in this picture
    double hiddenSeconds = 0;                        // without it
    bool bars = false;                               // notes fall to (or rise from) the keyboard, and were followed
    double barSpeed = 0;                             // video pixels a second, downward
    QVector<QPair<int, double>> perhaps;             // keys that may have been played again at a moment (seconds): too close to a name written there to be sure
    int splitByBars = 0;                             // notes struck again while their key stayed lit, told apart by their bars
    // Around a time: how clearly a key is lit at most (−1: the keyboard isn't there then, or not that key).
    double litAround(const Strip& s, int midi, double from, double to) const;
};
// `sensitivity`: 0 only keys clearly in their color … 100 faint ones too.
Watched readNotes(const Strip& s, const Keyboard& k, int sensitivity);

} // namespace Video
