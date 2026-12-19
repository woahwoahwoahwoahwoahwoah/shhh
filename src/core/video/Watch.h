#pragma once
#include "AutoAdjust.h"
#include "Keyboard.h"
#include "core/audio/Transcription.h"

#include <atomic>
#include <functional>
#include <vector>

namespace Video {

struct Strip {
    int first = 21, last = 20;
    bool cutLow = false, cutHigh = false;
    std::vector<double> times;
    std::vector<std::uint8_t> keys;
    QVector<double> heights;
    std::vector<std::uint8_t> falling;
    std::vector<std::uint8_t> breaks;
    double breakAt = 0;
    int count() const { return last - first + 1; }
    int pictures() const { return int(times.size()); }
    QRgb key(int picture, int midi) const;
    QRgb above(int picture, int row, int midi) const;
    double pictureSeconds() const;
    int at(double seconds) const;
};

bool watch(File& video, const Keyboard& k, Strip* out, const std::atomic_bool* cancel, QString* error, const std::function<void(double seconds)>& progress = {});

struct Lit {
    int midi = 0, hand = 0;
    double clear = 0;
};
QVector<Lit> litIn(const QImage& picture, const QImage& rest, const Keyboard& k);
QRgb colorAt(const QImage& picture, const Keyboard& k, const QPointF& at, double radius);

struct Watched {
    QVector<Audio::Note> notes;
    QVector<Light> lights;
    std::vector<float> lit;
    std::vector<std::uint8_t> there;
    double hiddenSeconds = 0;
    bool bars = false;
    double barSpeed = 0;
    QVector<QPair<int, double>> perhaps;
    int splitByBars = 0;
    double litAround(const Strip& s, int midi, double from, double to) const;
};
Watched readNotes(const Strip& s, const Keyboard& k, int sensitivity);

}
