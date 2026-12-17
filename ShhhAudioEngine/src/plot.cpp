#include "ShhhAudioEngine/Engine.h"
#include "json.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <numeric>
#include <stdexcept>

namespace ShhhAudioEngine {
static std::string escape(const std::string& text) {
    std::string out;
    for (char c : text) {
        if (c == '&')
            out += "&amp;";
        else if (c == '<')
            out += "&lt;";
        else if (c == '>')
            out += "&gt;";
        else
            out += c;
    }
    return out;
}
void plotDeviation(const std::vector<Path>& inputs, const PlotOptions& o) {
    if (inputs.empty() || o.limit <= 0 || (!o.labels.empty() && o.labels.size() != inputs.size()))
        throw std::invalid_argument("Provide at least one report, a positive range and one label per series");
    if (o.output.extension() != ".svg")
        throw std::invalid_argument("Choose an .svg output file");
    const double start = o.absolute ? 0 : -o.limit;
    const double span = o.limit - start;
    constexpr int resolution = 800;
    std::vector<std::vector<double>> curves;
    double maxY = o.cumulative ? 1 : 1e-9;
    for (auto& path : inputs) {
        std::ifstream file(path);
        if (!file)
            throw std::runtime_error("Cannot read " + path.string());
        auto data = nlohmann::json::parse(file);
        std::vector<double> values;
        for (auto& item : data.at("detailed"))
            for (auto& d : item.at("metrics").at("deviations")) {
                if (o.pitch >= 0 && d[0] != o.pitch)
                    continue;
                auto value = d.at(o.offset ? 2 : 1).get<double>() * 1000;
                values.push_back(o.absolute ? std::abs(value) : value);
            }
        if (values.empty())
            throw std::runtime_error("No matching deviations in " + path.string());
        std::sort(values.begin(), values.end());
        double n = double(values.size());
        double mean = std::accumulate(values.begin(), values.end(), 0.) / n, ss = 0;
        for (double x : values)
            ss += (x - mean) * (x - mean);
        double bw = std::max(span / resolution, std::sqrt(ss / std::max(1., n - 1)) * std::pow(n, -0.2));
        auto& line = curves.emplace_back();
        for (int j = 0; j <= resolution; ++j) {
            double x = start + j * span / resolution, y = 0;
            if (o.cumulative)
                y = (std::upper_bound(values.begin(), values.end(), x) - values.begin()) / n;
            else {
                auto it = std::lower_bound(values.begin(), values.end(), x - 6 * bw);
                for (; it != values.end() && *it < x + 6 * bw; ++it) {
                    double z = (x - *it) / bw;
                    y += std::exp(-0.5 * z * z);
                }
                y /= n * bw * std::sqrt(2 * 3.14159265359);
            }
            maxY = std::max(y, maxY);
            line.push_back(y);
        }
    }
    std::ofstream out(o.output);
    out.exceptions(std::ios::failbit | std::ios::badbit);
    const char* colors[] = {"#00716e", "#d24c28", "#4642af", "#bd7b06", "#923265", "#3773bb"};
    out << "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 960 " << 535 + curves.size() * 24
        << "'><rect width='100%' height='100%' fill='white'/><g font-family='sans-serif' fill='#142d3f'>"
        << "<text x='80' y='38' font-size='22' font-weight='600'>" << (o.absolute ? "Absolute " : "")
        << (o.offset ? "Offset" : "Onset") << " deviation (ms)</text>"
        << "<text x='880' y='38' text-anchor='end'>"
        << (o.cumulative ? "Cumulative probability" : "Probability density")
        << "</text><g font-size='13' text-anchor='middle'>";
    for (int i = 0; i <= 10; ++i) {
        int x = 80 + i * 80, y = 470 - i * 40;
        out << "<path d='M" << x << " 70V470 M80 " << y << "H880' fill='none' stroke='#dae3ea'/>"
            << "<text x='" << x << "' y='493'>" << std::setprecision(4) << start + span * i / 10 << "</text>"
            << "<text x='43' y='" << y + 4 << "'>" << std::setprecision(3) << maxY * i / 10 << "</text>";
    }
    out << "</g>";
    for (size_t i = 0; i < curves.size(); ++i) {
        auto color = colors[i % 6];
        out << "<polyline fill='none' stroke-width='2.5' stroke='" << color << "' points='"
            << std::setprecision(6);
        for (int j = 0; j <= resolution; ++j)
            out << 80 + j << ',' << 470 - curves[i][j] / maxY * 400 << ' ';
        out << "'/><text x='80' y='" << 528 + 24 * i << "' fill='" << color << "'>"
            << escape(o.labels.empty() ? inputs[i].stem().u8string() : o.labels[i]) << "</text>";
    }
    out << "</g></svg>\n";
}
} // namespace ShhhAudioEngine
