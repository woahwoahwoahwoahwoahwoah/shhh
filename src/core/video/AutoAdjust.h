#pragma once
#include "Keyboard.h"
#include "VideoFile.h"

#include <atomic>
#include <functional>
#include <vector>

namespace Video {

struct Samples {
    QSize picture;
    int scale = 1;
    int width = 0, height = 0;
    std::vector<std::vector<std::uint8_t>> rgb;
    std::vector<double> times;
    bool isEmpty() const { return rgb.empty(); }
};
constexpr int kSamples = 24;
bool takeSamples(File& video, double from, double to, Samples* out, const std::atomic_bool* cancel, QString* error, const std::function<void(double)>& progress = {});
void addSample(Samples* s, const Picture& p);

struct Adjustment {
    bool found = false;
    Keyboard keyboard;
    double confidence = 0;
    QImage rest;
    QStringList facts;
    QStringList doubts;
    bool certain() const { return found && doubts.isEmpty() && confidence >= kCertain; }
    static constexpr double kCertain = 0.75;
};
Adjustment findKeyboard(const Samples& s);

struct Look {
    int midi;
    QRgb color, rest;
};
QVector<Light> learnLights(const QVector<Look>& lit, int least);

inline int apart(QRgb a, QRgb b) {
    return std::max({std::abs(qRed(a) - qRed(b)), std::abs(qGreen(a) - qGreen(b)), std::abs(qBlue(a) - qBlue(b))});
}

}
