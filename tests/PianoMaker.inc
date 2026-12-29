#include <QFile>
#include <QHash>
#include <QMap>
#include <QString>
#include <QVector>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <functional>
#include <random>
#include <vector>

namespace PianoMaker {

constexpr int kRate = 44100;

struct Key {
    double on = 0, off = 0;
    int midi = 60, velocity = 64;
    double sounds = 0;
};
struct Pedal { double down = 0, up = 0; };

struct Piece {
    QString name;
    QVector<Key> keys;
    QVector<Pedal> pedals;
    double seconds = 0;

    void settle() {
        std::stable_sort(keys.begin(), keys.end(), [](const Key& a, const Key& b) { return a.on != b.on ? a.on < b.on : a.midi < b.midi; });
        QHash<int, int> last;
        for (int i = 0; i < keys.size(); ++i) {
            Key& k = keys[i];
            k.sounds = k.off;
            for (const Pedal& p : pedals) if (k.off >= p.down && k.off < p.up) k.sounds = p.up;
            if (const int before = last.value(k.midi, -1); before >= 0) {
                keys[before].off = std::min(keys[before].off, k.on);
                keys[before].sounds = std::min(keys[before].sounds, k.on);
            }
            last.insert(k.midi, i);
        }
        seconds = 0;
        for (const Key& k : keys) seconds = std::max(seconds, k.sounds);
        seconds += 1.0;
    }
};

struct Sound {
    std::vector<float> stereo;
    explicit Sound(double seconds = 0) : stereo(2 * size_t(seconds * kRate)) {}
    size_t frames() const { return stereo.size() / 2; }
    void toPeak(double db) {
        float top = 0;
        for (const float v : stereo) top = std::max(top, std::abs(v));
        if (top > 0) for (float& v : stereo) v *= float(std::pow(10.0, db / 20)) / top;
    }
    void mix(const Sound& other, double by) {
        for (size_t i = 0; i < std::min(stereo.size(), other.stereo.size()); ++i) stereo[i] += float(by) * other.stereo[i];
    }
};

inline double ringing(int midi) {
    static const double at[] = {21, 36, 48, 60, 72, 84, 96, 108}, seconds[] = {20, 15, 11.5, 8, 5.2, 2.8, 1.2, 0.45};
    if (midi <= 21) return seconds[0];
    for (int i = 1; i < 8; ++i) if (midi <= at[i]) return seconds[i - 1] + (seconds[i] - seconds[i - 1]) * (midi - at[i - 1]) / (at[i] - at[i - 1]);
    return seconds[7];
}

inline double stiffness(int midi) { return midi < 45 ? 0.00033 * std::pow(2.0, -(midi - 21) / 14.0) + 0.00004 : 0.000125 * std::pow(2.0, (midi - 45) / 9.6); }

struct Voice { double brightness = 1, hardness = 1, range = 45, room = 0.1, echo = 0.7; bool wide = false; unsigned seed = 7; };

inline void addRoom(Sound* s, double level, double seconds) {
    static const int lengths[8] = {1123, 1327, 1511, 1777, 1999, 2239, 2503, 2741};
    std::array<std::vector<float>, 8> line;
    std::array<size_t, 8> at{};
    std::array<float, 8> low{}, gain{};
    for (size_t i = 0; i < 8; ++i) {
        line[i].assign(size_t(lengths[i]), 0.f);
        gain[i] = float(std::pow(10.0, -3.0 * lengths[i] / kRate / seconds));
    }
    for (size_t n = 0; n < s->frames(); ++n) {
        float out[8], sum = 0;
        for (size_t i = 0; i < 8; ++i) {
            low[i] += 0.6f * (line[i][at[i]] - low[i]);
            out[i] = low[i] * gain[i];
            sum += out[i];
        }
        sum *= 0.25f;
        float &left = s->stereo[2 * n], &right = s->stereo[2 * n + 1];
        for (size_t i = 0; i < 8; ++i) {
            line[i][at[i]] = out[i] - sum + (i % 2 ? right : left);
            if (++at[i] == line[i].size()) at[i] = 0;
        }
        left += float(level) * (out[0] - out[2] + out[4] - out[6]);
        right += float(level) * (out[1] - out[3] + out[5] - out[7]);
    }
}

inline Sound play(const Piece& piece, const Voice& voice = {}) {
    Sound out(piece.seconds);
    std::mt19937 dice(voice.seed);
    std::uniform_real_distribution<double> even(-1, 1);
    std::array<double, 128> tuned{}, spread{};
    for (int m = 0; m < 128; ++m) {
        tuned[size_t(m)] = 12 * std::pow((m - 64) / 44.0, 3) + 1.2 * even(dice);
        spread[size_t(m)] = 0.5 + 0.4 * even(dice);
    }
    QHash<int, double> next;
    std::vector<double> again(size_t(piece.keys.size()), 1e9);
    for (int i = int(piece.keys.size()) - 1; i >= 0; --i) {
        const Key& k = piece.keys[i];
        again[size_t(i)] = next.value(k.midi, 1e9);
        next.insert(k.midi, k.on);
    }
    for (int i = 0; i < piece.keys.size(); ++i) {
        const Key& k = piece.keys[i];
        const double struckAgain = again[size_t(i)], release = k.midi >= 89 ? 1e6 : k.sounds, damp = 6.91 / (k.midi < 40 ? 0.42 : k.midi < 60 ? 0.26 : 0.16);
        const double ends = std::min({release + (k.midi < 40 ? 0.5 : 0.3), struckAgain + 0.06, k.on + 1.1 * ringing(k.midi)});
        const size_t from = size_t(k.on * kRate);
        if (from >= out.frames()) continue;
        const size_t count = std::min(out.frames() - from, size_t(std::max(0.05, ends - k.on) * kRate));
        std::vector<float> left(count), right(voice.wide ? count : 0);
        const double v = k.velocity / 127.0, level = 0.11 * std::pow(10.0, (v - 1) * voice.range / 20);
        const double cut = 430 * std::exp(2.05 * v) * voice.brightness * (1 + std::max(0, k.midi - 40) / 55.0);
        const double base = 440 * std::pow(2.0, (k.midi - 69 + tuned[size_t(k.midi)] / 100) / 12.0), stiff = stiffness(k.midi);
        const int strings = k.midi < 30 ? 1 : k.midi < 45 ? 2 : 3;
        const double fade = 6.91 / ringing(k.midi), rise = voice.hardness * (0.0006 + 0.0016 * (1 - v)) * (k.midi < 50 ? 1.6 : 1);
        for (int h = 1; h <= 40; ++h) {
            const double hz = base * h * std::sqrt(1 + stiff * h * h);
            if (hz > 15000) break;
            const double loud = level * (std::abs(std::sin(M_PI * h / 7.7)) * 0.9 + 0.1) * std::pow(h, -0.35) / (1 + std::pow(hz / cut, 2.2)) * (hz < 90 ? std::pow(hz / 90, 1.6) : 1.0);
            if (loud < level * 1e-4) continue;
            const double sigma = fade * (1 + 0.10 * (h - 1)) + 1.1e-7 * hz * hz;
            for (int s = 0; s < strings; ++s) {
                const double turn = 2 * M_PI * hz * std::pow(2.0, (s == 1 ? spread[size_t(k.midi)] : s == 2 ? -spread[size_t(k.midi)] : 0) / 1200) / kRate;
                const double phase = 0.6 * even(dice) + (h % 2 ? 0 : M_PI), apart = voice.wide ? M_PI * even(dice) * std::min(1.0, hz / 700) : 0;
                float re = float(std::cos(phase)), im = float(std::sin(phase)), fast = float(0.72 * loud / strings), slow = float(0.28 * loud / strings);
                const float cr = float(std::cos(turn)), ci = float(std::sin(turn)), df = float(std::exp(-2.1 * sigma / kRate)), ds = float(std::exp(-0.55 * sigma / kRate));
                const float ac = float(std::cos(apart)), as = float(std::sin(apart));
                for (size_t t = 0; t < count; ++t) {
                    const float x = re * cr - im * ci;
                    im = re * ci + im * cr;
                    re = x;
                    left[t] += im * (fast + slow);
                    if (voice.wide) right[t] += (im * ac + re * as) * (fast + slow);
                    fast *= df;
                    slow *= ds;
                }
            }
        }
        for (const double hz : {95.0, 142.0, 215.0, 310.0, 440.0, 620.0}) {
            const double turn = 2 * M_PI * hz / kRate, fall = std::exp(-(30 + hz / 12) / kRate);
            double amp = level * 0.05;
            for (size_t t = 0; t < std::min<size_t>(count, 8000); ++t, amp *= fall) left[t] += float(amp * std::sin(turn * double(t)));
        }
        const double pan = std::clamp(0.5 + (k.midi - 62) / 130.0, 0.12, 0.88), gl = std::cos(pan * M_PI / 2) * 1.2, gr = std::sin(pan * M_PI / 2) * 1.2;
        const double quiet = (release - k.on) * kRate, struck = (struckAgain - k.on) * kRate;
        for (size_t t = 0; t < count; ++t) {
            double g = 1 - std::exp(-double(t) / kRate / rise);
            if (double(t) > quiet) g *= std::exp(-damp * (double(t) - quiet) / kRate);
            if (double(t) > struck) g *= std::exp(-(double(t) - struck) / kRate / 0.012);
            g *= std::min(1.0, double(count - t) / 220);
            out.stereo[2 * (from + t)] += float(gl * g * left[t]);
            out.stereo[2 * (from + t) + 1] += float(gr * g * (voice.wide ? right[t] : left[t]));
        }
    }
    if (voice.room > 0) addRoom(&out, voice.room, voice.echo);
    return out;
}

class WindowsSounds {
public:
    WindowsSounds() {
        QFile f(QStringLiteral("C:/Windows/System32/drivers/gm.dls"));
        if (f.open(QIODevice::ReadOnly)) read(f.readAll());
    }
    bool available() const { return !m_instruments.isEmpty() && !m_waves.isEmpty(); }

    Sound play(const Piece& piece, int program, bool drums = false) const {
        Sound out(piece.seconds);
        const Instrument* in = nullptr;
        for (const Instrument& i : m_instruments) if (int(i.program) == program && (i.bank & 0x7F7F) == 0 && bool(i.bank & 0x80000000u) == drums) in = &i;
        if (!in) return out;
        QHash<int, double> next;
        std::vector<double> again(size_t(piece.keys.size()), 1e9);
        for (int i = int(piece.keys.size()) - 1; i >= 0; --i) {
            again[size_t(i)] = next.value(piece.keys[i].midi, 1e9);
            next.insert(piece.keys[i].midi, piece.keys[i].on);
        }
        for (int i = 0; i < piece.keys.size(); ++i) {
            const Key& k = piece.keys[i];
            const auto r = std::find_if(in->regions.cbegin(), in->regions.cend(), [&](const Region& x) { return k.midi >= x.low && k.midi <= x.high; });
            if (r == in->regions.cend() || !m_waves.contains(r->wave)) continue;
            const Wave& w = m_waves[r->wave];
            const Tune& t = r->tuned ? r->tune : w.tune;
            const double step = std::pow(2.0, (k.midi - t.unity + (drums ? 0 : t.fine / 100.0)) / 12.0) * w.rate / kRate, gain = 0.3 * std::pow(k.velocity / 127.0, 2) * std::pow(10.0, t.level / 20);
            const double decay = std::max(0.02, in->decay * std::pow(2.0, in->keyDecay * k.midi / 128 / 1200)), pan = std::clamp(0.5 + (k.midi - 62) / 150.0, 0.15, 0.85);
            const size_t from = size_t(k.on * kRate);
            double at = 0, level = 0, letAt = -1, letLevel = 0;
            for (size_t n = 0; from + n < out.frames(); ++n, at += step) {
                if (t.loop > 0) while (at >= t.from + t.loop) at -= t.loop;
                const size_t place = size_t(at);
                if (place + 1 >= w.x.size()) break;
                const double s = double(n) / kRate, now = k.on + s;
                if (letAt < 0 && !drums && (now >= k.sounds || now >= again[size_t(i)])) { letAt = s; letLevel = level; }
                if (letAt < 0) level = s < in->attack ? s / in->attack : std::max(in->sustain, std::pow(10.0, -4.8 * (s - in->attack) / decay));
                else {
                    level = letLevel * std::pow(10.0, -4.8 * (s - letAt) / std::max(0.03, now >= again[size_t(i)] ? 0.08 : in->release));
                    if (level < 1e-4) break;
                }
                const double frac = at - double(place), v = (w.x[place] * (1 - frac) + w.x[place + 1] * frac) * gain * level;
                out.stereo[2 * (from + n)] += float(v * std::cos(pan * M_PI / 2) * 1.3);
                out.stereo[2 * (from + n) + 1] += float(v * std::sin(pan * M_PI / 2) * 1.3);
            }
        }
        return out;
    }

private:
    struct Tune { int unity = 60, fine = 0; double level = 0, from = 0, loop = 0; };
    struct Region { int low = 0, high = 127, wave = -1; bool tuned = false; Tune tune; };
    struct Instrument { quint32 bank = 0, program = 0; QVector<Region> regions; double attack = 0, decay = 0, sustain = 1, release = 0.1, keyDecay = 0; };
    struct Wave { int rate = 22050; std::vector<float> x; Tune tune; };

    static quint32 u32(const uchar* p) { return quint32(p[0]) | quint32(p[1]) << 8 | quint32(p[2]) << 16 | quint32(p[3]) << 24; }
    static quint16 u16(const uchar* p) { return quint16(p[0] | p[1] << 8); }
    using Part = std::function<void(const QByteArray& id, const uchar* from, const uchar* to)>;
    static void each(const uchar* p, const uchar* end, const Part& f) {
        while (p + 8 <= end) {
            const quint32 n = u32(p + 4);
            const uchar *body = p + 8, *stop = std::min(end, body + n);
            const QByteArray id(reinterpret_cast<const char*>(p), 4);
            const bool list = id == "LIST" || id == "RIFF";
            f(list ? QByteArray(reinterpret_cast<const char*>(body), 4) : id, list ? body + 4 : body, stop);
            p = body + n + (n & 1);
        }
    }
    static Tune tuneOf(const uchar* p) {
        Tune t;
        t.unity = u16(p + 4);
        t.fine = qint16(u16(p + 6));
        t.level = qint32(u32(p + 8)) / 655360.0;
        if (u32(p + 16)) { const uchar* loop = p + u32(p); t.from = u32(loop + 8); t.loop = u32(loop + 12); }
        return t;
    }
    void read(const QByteArray& data) {
        QVector<quint32> cues;
        QHash<quint32, int> places;
        const auto* d = reinterpret_cast<const uchar*>(data.constData());
        each(d, d + data.size(), [&](const QByteArray&, const uchar* a, const uchar* b) {
            each(a, b, [&](const QByteArray& id, const uchar* p, const uchar* q) {
                if (id == "ptbl") for (quint32 i = 0; i < u32(p + 4); ++i) cues << u32(p + u32(p) + 4 * i);
                if (id == "wvpl")
                    for (const uchar* at = p; at + 8 <= q; at += 8 + u32(at + 4) + (u32(at + 4) & 1)) {
                        Wave w;
                        each(at + 12, at + 8 + u32(at + 4), [&](const QByteArray& k, const uchar* s, const uchar* t) {
                            if (k == "fmt ") w.rate = int(u32(s + 4));
                            if (k == "wsmp") w.tune = tuneOf(s);
                            if (k == "data") for (const uchar* v = s; v + 1 < t; v += 2) w.x.push_back(float(qint16(u16(v)) / 32768.0));
                        });
                        const int n = int(m_waves.size());
                        places.insert(quint32(at - p), n);
                        m_waves.insert(n, std::move(w));
                    }
                if (id == "lins") each(p, q, [&](const QByteArray&, const uchar* s, const uchar* t) {
                    Instrument in;
                    each(s, t, [&](const QByteArray& k, const uchar* u, const uchar* v) {
                        if (k == "insh") { in.bank = u32(u + 4); in.program = u32(u + 8); }
                        if (k == "lart") each(u, v, [&](const QByteArray& z, const uchar* e, const uchar* g) { if (z == "art1") shape(&in, e, g); });
                        if (k == "lrgn") each(u, v, [&](const QByteArray&, const uchar* e, const uchar* g) {
                            Region r;
                            each(e, g, [&](const QByteArray& z, const uchar* y, const uchar*) {
                                if (z == "rgnh") { r.low = u16(y); r.high = u16(y + 2); }
                                if (z == "wsmp") { r.tune = tuneOf(y); r.tuned = true; }
                                if (z == "wlnk") r.wave = int(u32(y + 8));
                            });
                            in.regions << r;
                        });
                    });
                    m_instruments << in;
                });
            });
        });
        for (Instrument& in : m_instruments) for (Region& r : in.regions) r.wave = places.value(cues.value(r.wave, 0xFFFFFFFFu), -1);
    }
    static void shape(Instrument* in, const uchar* p, const uchar* end) {
        const uchar* c = p + u32(p);
        for (quint32 i = 0; i < u32(p + 4) && c + 12 <= end; ++i, c += 12) {
            const int source = u16(c), to = u16(c + 4);
            const double scale = qint32(u32(c + 8)) / 65536.0, time = scale <= -32000 ? 0.0 : std::pow(2.0, scale / 1200);
            if (source == 0 && to == 0x206) in->attack = time;
            if (source == 0 && to == 0x207) in->decay = time;
            if (source == 0 && to == 0x209) in->release = time;
            if (source == 0 && to == 0x20A) in->sustain = std::clamp(scale / 1000, 0.0, 1.0);
            if (source == 3 && to == 0x207) in->keyDecay = scale;
        }
    }
    QVector<Instrument> m_instruments;
    QMap<int, Wave> m_waves;
};

struct Hand {
    std::mt19937 dice;
    explicit Hand(unsigned seed) : dice(seed) {}
    double even(double a, double b) { return std::uniform_real_distribution<double>(a, b)(dice); }
    int pick(int a, int b) { return std::uniform_int_distribution<int>(a, b)(dice); }
    double about(double x, double by) { return std::max(0.0, x + std::normal_distribution<double>(0, by)(dice)); }
};

inline int scale(int degree, int root = 60) {
    static const int steps[] = {0, 2, 4, 5, 7, 9, 11};
    const int octave = degree >= 0 ? degree / 7 : -((6 - degree) / 7);
    return root + 12 * octave + steps[degree - 7 * octave];
}

inline QVector<Piece> exercises() {
    QVector<Piece> out;
    const auto add = [&out](const char* name, unsigned seed, const std::function<void(Piece&, Hand&)>& fill) {
        Piece p;
        p.name = QString::fromLatin1(name);
        Hand h(seed);
        fill(p, h);
        p.settle();
        out << p;
    };
    const auto singles = [](Piece& p, Hand& h, int low, int high, int soft, int loud, double least, double most) {
        for (double t = 0.6; t < 15;) {
            const double l = h.even(least, most);
            p.keys << Key{t, t + l * 0.92, h.pick(low, high), h.pick(soft, loud)};
            t += l;
        }
    };
    add("quiet single notes", 11, [&](Piece& p, Hand& h) { singles(p, h, 38, 92, 8, 26, 0.35, 0.8); });
    add("loud single notes", 12, [&](Piece& p, Hand& h) { singles(p, h, 34, 92, 100, 127, 0.3, 0.7); });
    add("low register", 13, [](Piece& p, Hand& h) {
        int d = -14;
        for (double t = 0.6; t < 15;) {
            const double l = h.pick(0, 2) ? 0.5 : 0.25;
            d = std::clamp(d + h.pick(-3, 3), -25, -8);
            const int m = std::max(21, scale(d));
            p.keys << Key{h.about(t, 0.006), t + l * 0.95, m, h.pick(50, 95)};
            if (!h.pick(0, 4)) p.keys << Key{h.about(t, 0.006), t + l * 0.95, m + 12, h.pick(45, 85)};
            t += l;
        }
    });
    add("high register", 14, [](Piece& p, Hand& h) {
        int d = 18;
        for (double t = 0.6; t < 15;) {
            const double l = h.pick(0, 1) ? 0.3 : 0.18;
            d = std::clamp(d + h.pick(-4, 4), 14, 27);
            p.keys << Key{h.about(t, 0.005), t + l * 0.9, scale(d), h.pick(40, 95)};
            t += l;
        }
    });
    add("short staccato", 26, [](Piece& p, Hand& h) {
        int d = 4, i = 0;
        for (double t = 0.6; t < 15; ++i) {
            const double held = h.even(0.05, 0.1);
            d = std::clamp(d + h.pick(-3, 3), -6, 15);
            p.keys << Key{h.about(t, 0.004), t + held, scale(d), h.pick(45, 110)};
            if (i % 3 == 0) p.keys << Key{h.about(t, 0.004), t + held, scale(d - 5), h.pick(45, 90)};
            t += h.pick(0, 2) ? 0.22 : 0.16;
        }
    });
    add("faint melody over loud chords", 28, [](Piece& p, Hand& h) {
        for (double t = 0.6; t < 15; t += 0.85) {
            const int root = h.pick(43, 55);
            for (int x : {0, 7, 12}) p.keys << Key{h.about(t, 0.005), t + 0.75, root + x, h.pick(95, 115)};
            for (int k = 1; k < 4; ++k) p.keys << Key{h.about(t + 0.2 * k, 0.004), t + 0.2 * k + 0.17, scale(h.pick(5, 14)), h.pick(14, 34)};
        }
    });
    add("fast passages", 15, [](Piece& p, Hand& h) {
        int d = 0, way = 1, i = 0;
        for (double t = 0.6; t < 15; ++i) {
            const double l = i < 80 ? 0.094 : 0.075;
            p.keys << Key{h.about(t, 0.004), t + l * 1.02, scale(d + 7), h.pick(55, 90)};
            if (i % 4 == 0) p.keys << Key{h.about(t, 0.005), t + l * 3.7, scale(d % 5 - 9), h.pick(50, 80)};
            way = d >= 14 ? -1 : d <= -3 ? 1 : way;
            d += h.pick(0, 7) ? way : 2 * way;
            t += l;
        }
    });
    add("slow passages", 16, [](Piece& p, Hand& h) {
        for (double t = 0.6; t < 15;) {
            const double l = h.even(1.2, 2.2);
            p.keys << Key{h.about(t, 0.008), t + l * 0.95, scale(h.pick(-9, -3)), h.pick(35, 70)} << Key{h.about(t, 0.008), t + l * 0.95, scale(h.pick(0, 9)), h.pick(45, 85)}
                   << Key{h.about(t + l / 2, 0.008), t + l * 0.95, scale(h.pick(10, 14)), h.pick(35, 75)};
            t += l;
        }
    });
    add("repeated notes", 17, [](Piece& p, Hand& h) {
        static const int keys[] = {60, 67, 72, 76, 55, 79, 64, 84, 48, 69};
        double t = 0.6;
        for (int k = 0; t < 15; ++k) {
            const double l = std::max(0.105, 0.24 - 0.0135 * k);
            for (int i = 0; i < 7 + k % 10; ++i, t += l) {
                p.keys << Key{h.about(t, 0.003), t + l * 0.72, keys[k % 10], h.pick(55, 95)};
                if (k % 3 == 2) p.keys << Key{h.about(t, 0.004), t + l * 0.72, keys[k % 10] - 5, h.pick(50, 85)};
            }
            t += 0.35;
        }
    });
    add("chords", 19, [](Piece& p, Hand& h) {
        static const QVector<QVector<int>> shapes = {{0, 4, 7}, {0, 3, 7, 12}, {0, 7, 12, 16}, {0, 12, 16, 19, 24}, {0, 4, 7, 10, 14}, {0, 5, 7, 12, 17}, {-12, 0, 4, 7, 12}, {-24, -12, 0, 7, 12, 16, 19}, {0, 3, 6, 9}, {0, 2, 7, 11}};
        for (double t = 0.6; t < 15;) {
            const auto& s = shapes[h.pick(0, int(shapes.size()) - 1)];
            const int root = h.pick(48, 67), v = h.pick(45, 100);
            const double l = h.pick(0, 1) ? 0.7 : 0.42;
            for (const int x : s) p.keys << Key{h.about(t, 0.006), h.about(t + l * 0.9, 0.012), root + x, std::clamp(v + h.pick(-10, 10), 20, 120)};
            t += l;
        }
    });
    add("arpeggios with pedal", 20, [](Piece& p, Hand& h) {
        static const int roots[] = {45, 41, 48, 43, 50, 45, 40}, shape[] = {0, 7, 12, 15, 19, 24, 27, 24, 19, 15, 12, 7};
        double t = 0.6;
        for (int bar = 0; bar < 7; ++bar, t += 12 * 0.17) {
            p.pedals << Pedal{t + 0.06, t + 12 * 0.17 - 0.03};
            for (int i = 0; i < 12; ++i) p.keys << Key{h.about(t + i * 0.17, 0.005), t + i * 0.17 + 0.2, roots[bar] + shape[i] + (shape[i] % 12 == 3 && bar % 2 ? 1 : 0), h.pick(38, 80)};
        }
    });
    add("sustained notes", 21, [](Piece& p, Hand& h) {
        for (double t = 0.6; t < 15;) {
            const double l = h.even(3.0, 4.2);
            p.pedals << Pedal{t + 0.08, t + l - 0.08};
            const int root = scale(h.pick(-12, -7));
            for (const int x : {0, 7, 12}) p.keys << Key{h.about(t, 0.008), t + l * 0.5, root + x, h.pick(45, 80)};
            for (int k = 0; k < 3; ++k) p.keys << Key{h.about(t + 0.8 * k, 0.01), t + 0.8 * k + 0.7, scale(h.pick(0, 13)), h.pick(40, 90)};
            t += l;
        }
    });
    add("overlapping voices", 22, [](Piece& p, Hand& h) {
        double at[3] = {0.6, 0.9, 0.75};
        int d[3] = {9, 2, -6};
        for (int v = 0; v < 3; ++v)
            while (at[v] < 15) {
                const double l = v == 0 ? h.even(0.28, 0.6) : v == 1 ? h.even(0.45, 1.0) : h.even(0.7, 1.5);
                d[v] = std::clamp(d[v] + h.pick(-2, 2), v == 0 ? 5 : v == 1 ? -2 : -12, v == 0 ? 15 : v == 1 ? 4 : -3);
                p.keys << Key{h.about(at[v], 0.006), at[v] + l * h.even(0.98, 1.12), scale(d[v]), v == 0 ? h.pick(55, 95) : h.pick(38, 75)};
                at[v] += l;
            }
    });
    add("loud and quiet together", 23, [](Piece& p, Hand& h) {
        static const QVector<QVector<int>> shapes = {{0, 7, 16, 24}, {0, 12, 15, 19}, {0, 4, 7, 12}, {0, 9, 16, 21}, {0, 5, 14, 17}, {0, 10, 15, 22}};
        int i = 0;
        for (double t = 0.6; t < 15; t += 0.68, ++i) {
            const int root = h.pick(45, 60);
            const auto& s = shapes[h.pick(0, 5)];
            for (int k = 0; k < s.size(); ++k) p.keys << Key{h.about(t, 0.005), t + 0.61, root + s[k], k == (i % 2 ? int(s.size()) - 1 : 0) ? h.pick(98, 118) : h.pick(34, 56)};
        }
    });
    return out;
}

inline Piece song(double seconds, unsigned seed = 24) {
    Piece p;
    p.name = QStringLiteral("a longer song");
    Hand h(seed);
    static const int roots[] = {-7, -3, -5, -9}, up[] = {0, 4, 7, 9, 7, 4, 7, 4};
    int d = 9, bar = 0;
    for (double t = 0.6; t < seconds; t += 2, ++bar) {
        p.pedals << Pedal{t + 0.05, t + 1.95};
        for (int i = 0; i < 8; ++i) p.keys << Key{h.about(t + i * 0.25, 0.007), t + i * 0.25 + 0.24, scale(roots[bar % 4] + up[i]), h.pick(28, 58)};
        for (int i = 0; i < 4; ++i) {
            if (!h.pick(0, 5)) continue;
            d = std::clamp(d + h.pick(-3, 3), 5, 17);
            const int v = h.pick(62, 100);
            p.keys << Key{h.about(t + i * 0.5, 0.008), t + i * 0.5 + 0.47, scale(d), v};
            if (i % 2 == 0) p.keys << Key{h.about(t + i * 0.5, 0.008), t + i * 0.5 + 0.45, scale(d - 2), v - 18};
        }
    }
    p.settle();
    return p;
}

struct Heard { double on = 0, off = 0; int midi = 60; };

struct Marks {
    int played = 0, found = 0, heard = 0, together = 0, togetherFound = 0, chords = 0, wholeChords = 0, ends = 0;
    int longer = 0, shorter = 0, repeats = 0, repeatsFound = 0, merged = 0, twice = 0, faint = 0, faintFound = 0, loud = 0, loudFound = 0;
    double late = 0, lateLeast = 1e9, lateMost = -1e9, off = 0;
    double missed() const { return played ? 100.0 * (played - found) / played : 0; }
    double wrong() const { return heard ? 100.0 * (heard - found) / heard : 0; }
    double score() const { return played + heard ? 200.0 * found / (played + heard) : 100; }
    double chordNotes() const { return together ? 100.0 * togetherFound / together : 100; }
    double endsRight() const { return found ? 100.0 * ends / found : 100; }
    double tooLong() const { return found ? 100.0 * longer / found : 0; }
    double tooShort() const { return found ? 100.0 * shorter / found : 0; }
    double again() const { return repeats ? 100.0 * repeatsFound / repeats : 100; }
    double faintOnes() const { return faint ? 100.0 * faintFound / faint : 100; }
    double loudOnes() const { return loud ? 100.0 * loudFound / loud : 100; }
    double average() const { return found ? 1000 * late / found : 0; }
    double unsteady() const { return found ? 1000 * off / found : 0; }
    void add(const Marks& m) {
        played += m.played; found += m.found; heard += m.heard; together += m.together; togetherFound += m.togetherFound;
        chords += m.chords; wholeChords += m.wholeChords; ends += m.ends; late += m.late; off += m.off;
        longer += m.longer; shorter += m.shorter; repeats += m.repeats; repeatsFound += m.repeatsFound; merged += m.merged; twice += m.twice;
        faint += m.faint; faintFound += m.faintFound; loud += m.loud; loudFound += m.loudFound;
    }
};

inline Marks compare(const QVector<Key>& played, QVector<Heard> heard, double within = 0.05) {
    Marks m;
    m.played = int(played.size());
    m.heard = int(heard.size());
    std::stable_sort(heard.begin(), heard.end(), [](const Heard& a, const Heard& b) { return a.on < b.on; });
    std::vector<char> used(size_t(heard.size()), 0);
    QVector<int> to(played.size(), -1);
    QHash<int, int> from;
    for (int i = 0; i < played.size(); ++i)
        for (int k = from.value(played[i].midi, 0); k < heard.size() && heard[k].on <= played[i].on + within; ++k)
            if (!used[size_t(k)] && heard[k].midi == played[i].midi && heard[k].on >= played[i].on - within) {
                used[size_t(k)] = 1;
                to[i] = k;
                from.insert(played[i].midi, k + 1);
                break;
            }
    QHash<int, int> last;
    for (int i = 0; i < played.size(); ++i) {
        const Key& k = played[i];
        const int before = last.value(k.midi, -1);
        last.insert(k.midi, i);
        if (before >= 0 && k.on - played[before].on < 0.6) {
            ++m.repeats;
            m.repeatsFound += to[i] >= 0;
            m.merged += to[i] < 0 && to[before] >= 0 && heard[to[before]].off > k.on + 0.03;
        }
        if (k.velocity <= 40) { ++m.faint; m.faintFound += to[i] >= 0; }
        if (k.velocity >= 100) { ++m.loud; m.loudFound += to[i] >= 0; }
        if (to[i] < 0) continue;
        ++m.found;
        const double late = heard[to[i]].on - k.on, end = heard[to[i]].off - k.off, length = k.off - k.on;
        m.late += late;
        m.off += std::abs(late);
        m.ends += std::abs(end) <= std::max(0.05, 0.2 * length);
        m.longer += end > std::max(0.1, 0.25 * length);
        m.shorter += end < -std::max(0.1, 0.25 * length);
    }
    for (int k = 0; k < heard.size(); ++k) {
        if (used[size_t(k)]) continue;
        for (int i = 0; i < played.size(); ++i)
            if (to[i] >= 0 && played[i].midi == heard[k].midi && heard[k].on > played[i].on - 0.1 && heard[k].on < played[i].off) { ++m.twice; break; }
    }
    for (int i = 0; i < played.size();) {
        int j = i + 1;
        while (j < played.size() && played[j].on - played[i].on < 0.035) ++j;
        if (j - i > 1) {
            int found = 0;
            for (int k = i; k < j; ++k) found += to[k] >= 0;
            m.together += j - i;
            m.togetherFound += found;
            ++m.chords;
            m.wholeChords += found == j - i;
        }
        i = j;
    }
    return m;
}

}
