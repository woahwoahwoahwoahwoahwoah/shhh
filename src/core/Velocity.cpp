#include "Velocity.h"
#include "Preferences.h"

#include <QJsonArray>
#include <algorithm>
#include <cmath>

namespace Velocity {

namespace {
constexpr double kPi = 3.14159265358979323846;

int clampV(double v) { return std::clamp(int(std::lround(v)), Settings::kMin, Settings::kMax); }

double unit(quint64 seed, quint64 index) {
    quint64 x = seed ^ (index + 0x9E3779B97F4A7C15ull) * 0xBF58476D1CE4E5B9ull;
    x ^= x >> 31;
    x *= 0x94D049BB133111EBull;
    x ^= x >> 29;
    return double(x >> 11) / double(1ull << 53);
}

double smooth(double t) { t = std::clamp(t, 0.0, 1.0); return t * t * (3 - 2 * t); }

QVector<Point> tidy(QVector<Point> pts) {
    for (Point& p : pts) { p.x = std::clamp(p.x, 0.0, 1.0); p.v = std::clamp(p.v, Settings::kMin, Settings::kMax); }
    std::sort(pts.begin(), pts.end(), [](const Point& a, const Point& b) { return a.x < b.x; });
    QVector<Point> out;
    for (const Point& p : pts) {
        if (!out.isEmpty() && std::abs(out.last().x - p.x) < 1e-6) out.last() = p;
        else out << p;
    }
    if (out.size() < 2) return Settings::defaultCurve();
    out.first().x = 0;
    out.last().x = 1;
    return out;
}
}

QVector<Point> Settings::defaultCurve() { return {{0.0, 72}, {0.35, 96}, {0.7, 110}, {1.0, 88}}; }

QJsonObject Settings::toJson() const {
    static const char* modes[] = {"constant", "random", "dynamic", "curve", "sheet", "speed"};
    static const char* shapes[] = {"rise", "fall", "swell", "wave"};
    QJsonArray pts;
    for (const Point& p : curve) pts.append(QJsonArray{p.x, p.v});
    QJsonObject o{{"mode", modes[int(mode)]}, {"constant", constant}, {"randomMin", randomMin}, {"randomMax", randomMax},
                       {"randomStep", randomStep}, {"shape", shapes[int(shape)]}, {"from", from}, {"to", to}, {"waveNotes", waveNotes},
                       {"curve", pts}, {"curveEvery", curveEvery}, {"curveSmooth", curveSmooth}, {"speedMin", speedMin}, {"speedMax", speedMax},
                       {"speedSensitivity", speedSensitivity}, {"speedResponse", speedResponse}, {"speedSmoothing", speedSmoothing}};
    if (!on) o["on"] = false;
    return o;
}

Settings Settings::fromJson(const QJsonObject& o) {
    Settings s;
    s.on = o.value("on").toBool(true);
    const QString mode = o.value("mode").toString();
    s.mode = mode == "random" ? Mode::Random : mode == "dynamic" ? Mode::Dynamic : mode == "curve" ? Mode::Curve
           : mode == "speed" ? Mode::Speed : mode == "constant" ? Mode::Constant : Mode::Sheet;
    if (mode == "constant" && o.value("useSheet").toBool(false)) s.mode = Mode::Sheet;
    auto v = [&](const char* key, int fallback) { return std::clamp(o.value(QLatin1String(key)).toInt(fallback), kMin, kMax); };
    s.constant = v("constant", s.constant);
    s.randomMin = v("randomMin", s.randomMin);
    s.randomMax = v("randomMax", s.randomMax);
    if (s.randomMax < s.randomMin) std::swap(s.randomMin, s.randomMax);
    s.randomStep = std::clamp(o.value("randomStep").toInt(s.randomStep), 1, 126);
    const QString shape = o.value("shape").toString();
    s.shape = shape == "rise" ? Shape::Rise : shape == "fall" ? Shape::Fall : shape == "wave" ? Shape::Wave : Shape::Swell;
    s.from = v("from", s.from);
    s.to = v("to", s.to);
    s.waveNotes = std::clamp(o.value("waveNotes").toInt(s.waveNotes), 2, 512);
    QVector<Point> pts;
    for (const QJsonValue& p : o.value("curve").toArray()) {
        const QJsonArray a = p.toArray();
        if (a.size() == 2) pts << Point{a[0].toDouble(), a[1].toInt()};
    }
    s.curve = pts.size() >= 2 ? tidy(pts) : defaultCurve();
    s.curveEvery = std::clamp(o.value("curveEvery").toInt(0), 0, 4096);
    if (s.curveEvery == 1) s.curveEvery = 0;
    s.curveSmooth = o.value("curveSmooth").toBool(false);
    s.speedMin = v("speedMin", s.speedMin);
    s.speedMax = v("speedMax", s.speedMax);
    if (s.speedMax < s.speedMin) std::swap(s.speedMin, s.speedMax);
    auto percent = [&](const char* key, int fallback) { return std::clamp(o.value(QLatin1String(key)).toInt(fallback), 0, 100); };
    s.speedSensitivity = percent("speedSensitivity", s.speedSensitivity);
    s.speedResponse = percent("speedResponse", s.speedResponse);
    s.speedSmoothing = percent("speedSmoothing", s.speedSmoothing);
    return s;
}

double curveAt(const QVector<Point>& raw, double x) {
    const QVector<Point> p = tidy(raw);
    x = std::clamp(x, 0.0, 1.0);
    const int n = int(p.size());
    QVector<double> d(n - 1), m(n);
    for (int i = 0; i + 1 < n; ++i) d[i] = (p[i + 1].v - p[i].v) / std::max(1e-9, p[i + 1].x - p[i].x);
    m[0] = d[0];
    m[n - 1] = d[n - 2];
    for (int i = 1; i + 1 < n; ++i) m[i] = d[i - 1] * d[i] <= 0 ? 0 : (d[i - 1] + d[i]) / 2;
    for (int i = 0; i + 1 < n; ++i) {
        if (d[i] == 0) { m[i] = m[i + 1] = 0; continue; }
        const double a = m[i] / d[i], b = m[i + 1] / d[i];
        const double h = a * a + b * b;
        if (h > 9) {
            const double t = 3 / std::sqrt(h);
            m[i] = t * a * d[i];
            m[i + 1] = t * b * d[i];
        }
    }
    int i = 0;
    while (i + 2 < n && x > p[i + 1].x) ++i;
    const double h = std::max(1e-9, p[i + 1].x - p[i].x), t = (x - p[i].x) / h;
    const double t2 = t * t, t3 = t2 * t;
    const double v = (2 * t3 - 3 * t2 + 1) * p[i].v + (t3 - 2 * t2 + t) * h * m[i] + (-2 * t3 + 3 * t2) * p[i + 1].v + (t3 - t2) * h * m[i + 1];
    return std::clamp(v, double(Settings::kMin), double(Settings::kMax));
}

double curveAt(const QVector<Point>& points, double x, bool smooth) {
    if (!smooth) return curveAt(points, x);
    constexpr double kSigma = 0.045;
    constexpr int kSide = 6;
    double sum = 0, weights = 0;
    for (int i = -kSide; i <= kSide; ++i) {
        const double u = 2.0 * i / kSide;
        const double w = std::exp(-0.5 * u * u);
        double at = x + u * kSigma;
        if (at < 0) at = -at;
        if (at > 1) at = 2 - at;
        sum += w * curveAt(points, std::clamp(at, 0.0, 1.0));
        weights += w;
    }
    return std::clamp(sum / weights, double(Settings::kMin), double(Settings::kMax));
}

QVector<Point> presetCurve(Preset preset, int low, int high) {
    low = std::clamp(low, Settings::kMin, Settings::kMax);
    high = std::clamp(high, Settings::kMin, Settings::kMax);
    if (high < low) std::swap(low, high);
    auto logistic = [](double t) { return 1.0 / (1.0 + std::exp(-10.0 * (t - 0.5))); };
    auto shape = [&](double t) {
        switch (preset) {
        case Preset::Log: return std::log1p(9.0 * t) / std::log(10.0);
        case Preset::Exp: return std::expm1(2.5 * t) / std::expm1(2.5);
        case Preset::SCurve: return (logistic(t) - logistic(0)) / (logistic(1) - logistic(0));
        case Preset::Linear: break;
        }
        return t;
    };
    QVector<double> xs;
    switch (preset) {
    case Preset::Linear: xs = {0.0, 0.5, 1.0}; break;
    case Preset::Log: xs = {0.0, 0.1, 0.25, 0.5, 0.75, 1.0}; break;
    case Preset::Exp: xs = {0.0, 0.25, 0.5, 0.75, 0.9, 1.0}; break;
    case Preset::SCurve: xs = {0.0, 0.2, 0.35, 0.5, 0.65, 0.8, 1.0}; break;
    }
    QVector<Point> out;
    for (const double x : xs) out << Point{x, clampV(low + shape(x) * (high - low))};
    return out;
}

QVector<Point> presetCurve(Preset preset, const QVector<Point>& like) {
    int low = Settings::kMax, high = Settings::kMin;
    for (const Point& p : like) { low = std::min(low, p.v); high = std::max(high, p.v); }
    if (like.isEmpty() || high - low < 24) { low = 48; high = 118; }
    return presetCurve(preset, low, high);
}

int presetOf(const QVector<Point>& points) {
    for (int i = 0; i < 4; ++i)
        if (tidy(points) == presetCurve(Preset(i), points)) return i;
    return -1;
}

QString presetName(Preset preset) {
    switch (preset) {
    case Preset::Log: return QStringLiteral("Log");
    case Preset::Exp: return QStringLiteral("Exp");
    case Preset::SCurve: return QStringLiteral("S-curve");
    case Preset::Linear: break;
    }
    return QStringLiteral("Linear");
}

QStringList presetNames() { return {presetName(Preset::Linear), presetName(Preset::Log), presetName(Preset::Exp), presetName(Preset::SCurve)}; }

int modeAt(const Settings& s, int index, int count, quint64 seed, int previous) {
    const double t = count > 1 ? double(index) / double(count - 1) : 0.0;
    switch (s.mode) {
    case Mode::Constant:
    case Mode::Sheet: return clampV(s.constant);
    case Mode::Speed: return clampV((s.speedMin + s.speedMax) / 2.0);
    case Mode::Random: {
        const int lo = std::min(s.randomMin, s.randomMax), hi = std::max(s.randomMin, s.randomMax);
        const double r = unit(seed ^ 0x5E10C17ull, quint64(index));
        if (previous < 1) return clampV(lo + r * (hi - lo));
        const int step = std::max(1, s.randomStep);
        const int from = std::max(lo, previous - step), to = std::min(hi, previous + step);
        return clampV(from + r * (to - from));
    }
    case Mode::Dynamic: {
        double w = 0;
        switch (s.shape) {
        case Shape::Rise: w = smooth(t); break;
        case Shape::Fall: w = 1 - smooth(t); break;
        case Shape::Swell: w = std::sin(kPi * t); break;
        case Shape::Wave: w = (1 - std::cos(2 * kPi * index / double(std::max(2, s.waveNotes)))) / 2; break;
        }
        return clampV(s.from + (s.to - s.from) * w);
    }
    case Mode::Curve: {
        double x = t;
        if (s.curveEvery > 1) x = double(index % s.curveEvery) / double(s.curveEvery - 1);
        return clampV(curveAt(s.curve, x, s.curveSmooth));
    }
    }
    return clampV(s.constant);
}

QVector<QVector<int>> resolve(const Settings& s, const Notation::Sheet& played, const QVector<int>& perNote,
                              const Timing::SourceTiming& source, const QVector<int>& sourceIndex, quint64 seed) {
    const int count = int(played.events.size());
    QVector<QVector<int>> out(count);
    int previous = 0;
    for (int i = 0; i < count; ++i) {
        const Notation::Event& e = played.events[i];
        int keys = 0;
        for (const auto& st : e.steps) keys += int(st.keys.size());
        const int mode = s.on ? modeAt(s, i, count, seed, previous) : Settings::kPlain;
        previous = mode;
        QVector<int>& v = out[i];
        v.fill(mode, keys);
        if (!s.on) continue;
        const int own = perNote.value(i, -1);
        if (own >= Settings::kMin) { v.fill(std::min(own, int(Settings::kMax)), keys); continue; }
        if (s.mode == Mode::Speed) { v.fill(-1, keys); continue; }
        if (s.mode != Mode::Sheet || !source.valid) continue;
        const int si = sourceIndex.value(i, -1);
        if (si < 0) continue;
        const QVector<int> each = source.keyVelocity.value(si);
        if (each.size() == keys) {
            for (int k = 0; k < keys; ++k) if (each[k] >= 1) v[k] = std::min(each[k], int(Settings::kMax));
        } else if (const int whole = source.velocity.value(si, -1); whole >= 1) {
            v.fill(std::min(whole, int(Settings::kMax)), keys);
        }
    }
    return out;
}

Settings current() { return Settings::fromJson(Preferences::instance().velocity()); }

int typical(const Settings& s) {
    if (!s.on) return Settings::kPlain;
    switch (s.mode) {
    case Mode::Constant:
    case Mode::Sheet: return clampV(s.constant);
    case Mode::Speed: return clampV((s.speedMin + s.speedMax) / 2.0);
    case Mode::Random: return clampV((s.randomMin + s.randomMax) / 2.0);
    case Mode::Dynamic: return clampV((s.from + s.to) / 2.0);
    case Mode::Curve: return clampV(curveAt(s.curve, 0.5, s.curveSmooth));
    }
    return 100;
}

QString dynamic(int v) {
    if (v <= 0) return QStringLiteral("silent");
    if (v < 24) return QStringLiteral("ppp");
    if (v < 40) return QStringLiteral("pp");
    if (v < 56) return QStringLiteral("p");
    if (v < 72) return QStringLiteral("mp");
    if (v < 88) return QStringLiteral("mf");
    if (v < 104) return QStringLiteral("f");
    if (v < 120) return QStringLiteral("ff");
    return QStringLiteral("fff");
}

QString describe(int v) {
    static const QHash<QString, QString> words{{"ppp", "very, very soft"}, {"pp", "very soft"}, {"p", "soft"}, {"mp", "moderately soft"},
                                              {"mf", "moderately loud"}, {"f", "loud"}, {"ff", "very loud"}, {"fff", "as loud as it goes"}};
    const QString d = dynamic(v);
    return QStringLiteral("%1 · %2, %3").arg(v).arg(d, words.value(d));
}

QString modeName(Mode m) {
    switch (m) {
    case Mode::Constant: return QStringLiteral("Constant");
    case Mode::Random: return QStringLiteral("Randomized");
    case Mode::Dynamic: return QStringLiteral("Dynamic");
    case Mode::Curve: return QStringLiteral("Curve");
    case Mode::Sheet: return QStringLiteral("From the sheet");
    case Mode::Speed: return QStringLiteral("Playing speed");
    }
    return {};
}

QVector<Mode> modeOrder() { return {Mode::Sheet, Mode::Constant, Mode::Random, Mode::Dynamic, Mode::Curve, Mode::Speed}; }

void SpeedTracker::configure(const Settings& s) {
    m_min = std::min(s.speedMin, s.speedMax);
    m_max = std::max(s.speedMin, s.speedMax);
    m_span = 4.0 - 3.0 * std::clamp(s.speedSensitivity, 0, 100) / 100.0;
    m_response = 0.08 + 0.92 * std::clamp(s.speedResponse, 0, 100) / 100.0;
    m_weight = 1.0 - 0.9 * std::clamp(s.speedSmoothing, 0, 100) / 100.0;
}

void SpeedTracker::reset() {
    m_lastUs = -1;
    m_pace = -1;
    m_velocity = -1;
}

int SpeedTracker::strike(qint64 atUs) {
    if (m_lastUs >= 0 && m_velocity > 0 && atUs - m_lastUs >= 0 && atUs - m_lastUs < kChordUs) return clampV(m_velocity);
    constexpr double kCenterMs = 250, kFastestMs = 40, kSlowestMs = 4000;
    const double interval = m_lastUs < 0 ? kCenterMs : std::clamp((atUs - m_lastUs) / 1000.0, kFastestMs, kSlowestMs);
    m_lastUs = atUs;
    const double x = std::log2(interval);
    m_pace = m_pace < 0 ? x : m_pace + m_weight * (x - m_pace);
    const double t = std::clamp(0.5 - (m_pace - std::log2(kCenterMs)) / m_span, 0.0, 1.0);
    const double target = m_min + (m_max - m_min) * t;
    m_velocity = m_velocity < 0 ? target : m_velocity + m_response * (target - m_velocity);
    return clampV(m_velocity);
}

QString shapeName(Shape s) {
    switch (s) {
    case Shape::Rise: return QStringLiteral("Rise");
    case Shape::Fall: return QStringLiteral("Fall");
    case Shape::Swell: return QStringLiteral("Swell");
    case Shape::Wave: return QStringLiteral("Wave");
    }
    return {};
}

}
