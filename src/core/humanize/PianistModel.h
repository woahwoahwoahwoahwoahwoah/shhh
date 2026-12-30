#pragma once
#include <QString>
#include <array>
#include <atomic>
#include <functional>
#include <vector>

namespace Humanize {

class PianistModel {
public:
    struct Event { float pitch = 60, seconds = 0, on = 0; };
    using Answer = std::array<float, 5>;

    static QString pathFor(int number);
    static bool available(QString* why = nullptr);
    static constexpr int kNumbers[] = {5, 6, 7};

    bool load(const QString& path, QString* error);
    bool loaded() const { return !m_layers.empty(); }
    bool perform(const std::vector<Event>& events, std::vector<Answer>* answers, const std::atomic_bool* cancel = nullptr,
                 const std::function<void(double)>& progress = {}) const;
    double pedalScale() const { return m_pedalScale; }
    static inline bool olderCpu = false;

    static constexpr int kLength = 25000, kQuiet = 2000;

private:
    struct Way { std::vector<float> kernel, recurrent, inBias, backBias; };
    struct Layer { int inputs = 0, units = 0; Way forward, backward; std::vector<float> scale, shift; };
    struct Dense { int inputs = 0, outputs = 0; std::vector<float> kernel, bias; };
    std::vector<Layer> m_layers;
    Dense m_hidden, m_out;
    std::array<float, 3> m_inMean{}, m_inScale{};
    std::array<float, 5> m_outMean{}, m_outScale{};
    double m_pedalScale = 1;
};

}
