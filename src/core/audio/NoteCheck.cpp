#include "NoteCheck.h"

#include <QHash>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace Audio {

namespace {
constexpr double kPi = 3.14159265358979323846;

double frequency(int midi) { return 440.0 * std::pow(2.0, (midi - 69) / 12.0); }
double decibels(double ratio) { return 20.0 * std::log10(std::max(ratio, 1e-9)); }
// A string's overtones are a little sharper than whole multiples: the more so the higher the
// overtone, and the higher the string.
double partialOf(int midi, int h) {
    const double stretch = std::clamp(0.00012 * std::exp((midi - 45) * 0.05), 0.00008, 0.0007);
    return h * frequency(midi) * std::sqrt(1.0 + stretch * h * h);
}

QString clockText(double s) {
    const int m = int(s) / 60;
    return QStringLiteral("%1:%2").arg(m).arg(QString::number(s - 60 * m, 'f', 1).rightJustified(4, QLatin1Char('0')));
}
QString msText(double s) { return QStringLiteral("%1 ms").arg(int(std::lround(std::abs(s) * 1000))); }

// Magnitude spectra of pieces of the recording, the last few kept: notes of a chord ask for the same ones.
class Spectra {
public:
    explicit Spectra(const QVector<qint16>& x) : m_x(x), m_slots(kSlots) {}

    const std::vector<float>& at(int n, qint64 from) {
        from = qint64(std::floor(double(from) / 64.0)) * 64;
        const qint64 key = from * 16 + qint64(std::lround(std::log2(double(n))));
        if (const auto it = m_index.constFind(key); it != m_index.constEnd()) return m_slots[size_t(*it)].mag;
        const int mine = m_next;
        m_next = (m_next + 1) % kSlots;
        Slot& s = m_slots[size_t(mine)];
        if (s.key != kNone) m_index.remove(s.key);
        s.key = key;
        compute(n, from, s.mag);
        m_index.insert(key, mine);
        return s.mag;
    }

private:
    struct Plan { std::vector<float> cosines, sines, window; std::vector<int> reversed; };
    void compute(int n, qint64 from, std::vector<float>& out) {
        Plan& p = m_plans[n];
        if (p.window.empty()) {
            p.window.resize(size_t(n));
            p.reversed.resize(size_t(n));
            p.cosines.resize(size_t(n / 2));
            p.sines.resize(size_t(n / 2));
            for (int i = 0; i < n; ++i) p.window[size_t(i)] = float(0.5 - 0.5 * std::cos(2 * kPi * i / n));
            for (int i = 0; i < n / 2; ++i) {
                p.cosines[size_t(i)] = float(std::cos(-2 * kPi * i / n));
                p.sines[size_t(i)] = float(std::sin(-2 * kPi * i / n));
            }
            int bits = 0;
            while ((1 << bits) < n) ++bits;
            for (int i = 0; i < n; ++i) {
                int r = 0;
                for (int b = 0; b < bits; ++b) if (i & (1 << b)) r |= 1 << (bits - 1 - b);
                p.reversed[size_t(i)] = r;
            }
        }
        m_re.assign(size_t(n), 0.0f);
        m_im.assign(size_t(n), 0.0f);
        for (int i = 0; i < n; ++i) {
            const qint64 j = from + i;
            if (j >= 0 && j < m_x.size()) m_re[size_t(p.reversed[size_t(i)])] = m_x[j] / 32768.0f * p.window[size_t(i)];
        }
        float *re = m_re.data(), *im = m_im.data();
        for (int len = 2; len <= n; len <<= 1) {
            const int half = len / 2, step = n / len;
            for (int i = 0; i < n; i += len)
                for (int k = 0; k < half; ++k) {
                    const int a = i + k, b = a + half;
                    const float c = p.cosines[size_t(k * step)], s = p.sines[size_t(k * step)];
                    const float tr = re[b] * c - im[b] * s, ti = re[b] * s + im[b] * c;
                    re[b] = re[a] - tr;
                    im[b] = im[a] - ti;
                    re[a] += tr;
                    im[a] += ti;
                }
        }
        out.resize(size_t(n / 2));
        const float scale = 4.0f / float(n);
        for (int i = 0; i < n / 2; ++i) out[size_t(i)] = std::sqrt(re[i] * re[i] + im[i] * im[i]) * scale;
    }
    static constexpr int kSlots = 320;
    static constexpr qint64 kNone = std::numeric_limits<qint64>::min();
    struct Slot { qint64 key = kNone; std::vector<float> mag; };
    const QVector<qint16>& m_x;
    std::vector<Slot> m_slots;
    QHash<qint64, int> m_index;
    int m_next = 0;
    QHash<int, Plan> m_plans;
    std::vector<float> m_re, m_im;
};

// How far off a wrongly heard key usually is: octaves, a semitone, an octave and a fifth.
const QVector<int> kUsualMistakes{12, -12, 1, -1, 24, 19, -19};

struct Peak { double level = 0; double contrast = 0; bool top = false; };   // its strength; over its surroundings (dB); a peak of its own

double levelAt(const std::vector<float>& mag, int n, double f) {
    const double bin = double(kSampleRate) / n;
    const int from = std::max(1, int(std::floor(f * 0.990 / bin))), to = std::min(int(mag.size()) - 2, int(std::ceil(f * 1.012 / bin)));
    double most = 0;
    for (int i = from; i <= to; ++i) most = std::max(most, double(mag[size_t(i)]));
    return most;
}

Peak peakAt(const std::vector<float>& mag, int n, double f) {
    const double bin = double(kSampleRate) / n;
    const int size = int(mag.size());
    Peak p;
    const int from = std::max(1, int(std::floor(f * 0.990 / bin))), to = std::min(size - 2, int(std::ceil(f * 1.012 / bin)));
    if (from > to) return p;
    int best = from;
    for (int i = from; i <= to; ++i) if (mag[size_t(i)] > mag[size_t(best)]) best = i;
    p.level = mag[size_t(best)];
    p.top = mag[size_t(best)] >= mag[size_t(best - 1)] && mag[size_t(best)] >= mag[size_t(best + 1)];
    // What's around it: the middle of the strengths within about a sixth of its frequency either side.
    float around[64];
    int count = 0;
    const int reach = std::clamp(int(0.16 * best), 8, 200), step = std::max(1, reach / 24);
    for (int d = 4; d <= reach && count < 62; d += step) {
        if (best - d > 0) around[count++] = mag[size_t(best - d)];
        if (best + d < size) around[count++] = mag[size_t(best + d)];
    }
    if (count) {
        std::nth_element(around, around + count / 2, around + count);
        p.contrast = decibels(p.level / std::max(1e-7, double(around[count / 2])));
    }
    return p;
}

// Whether one of `others`' overtones falls within `apart` hertz of `f`. How far a string's overtones
// are stretched differs from piano to piano: the higher ones could be anywhere near.
bool explained(double f, double apart, const QVector<int>& others) {
    for (int m : others) {
        const double g0 = frequency(m);
        const int nearest = int(std::lround(f / g0));
        for (int k = std::max(1, nearest - 1); k <= std::min(16, nearest + 1); ++k)
            if (std::abs(partialOf(m, k) - f) < std::max(apart, f * (0.012 + 0.00025 * k * k))) return true;
    }
    return false;
}

struct Support {
    double score = 0;        // 0–1: how much of what its sound should show is there and new
    int own = 0;             // overtones no other note explains
    int present = 0, rising = 0;
    int alone = 0;           // present, and no note sounding could have left them there
    int lowest = 0;          // the lowest of its own overtones (1: its fundamental)
    double rise = 0;         // dB, the own ones on average
    bool known = false;      // there was something to measure
};

class Checker {
public:
    Checker(const Transcription& t, const Activations& a, const QVector<qint16>& x, const Settings& s)
        : m_a(a), m_s(s), m_spectra(x), m_notes(t.notes) {
        std::sort(m_notes.begin(), m_notes.end(), [](const Note& p, const Note& q) { return p.start != q.start ? p.start < q.start : p.midi < q.midi; });
        for (const Note& n : m_notes) m_longest = std::max(m_longest, n.length());
    }

    QVector<Finding> run(const std::atomic_bool* cancel, const std::function<void(double)>& progress);

private:
    using Stopped = std::function<bool()>;
    using Tell = std::function<void(double)>;

    // The other keys around a moment: all that sound, and of those the ones struck at it (or so shortly
    // before that the sound "before" doesn't hold them yet). Only these can be why an overtone rises:
    // a note held on only fades.
    struct Others { QVector<int> all, struck; };
    Others othersAt(double start, int exceptId, double window) const {
        Others o;
        auto add = [](QVector<int>& to, int key) { if (!to.contains(key)) to << key; };
        const auto from = std::lower_bound(m_notes.cbegin(), m_notes.cend(), start - m_longest - 0.1, [](const Note& n, double v) { return n.start < v; });
        for (auto it = from; it != m_notes.cend() && it->start <= start + 0.06; ++it) {
            if (it->id == exceptId) continue;
            const bool struck = it->start > start - 0.8 * window;
            if (it->end <= start - 0.03 && !struck) continue;
            add(o.all, it->midi);
            if (struck) add(o.struck, it->midi);
        }
        for (const auto& x : m_taken) if (std::abs(x.first - start) < 0.06) { add(o.all, x.second); add(o.struck, x.second); }
        return o;
    }

    // The keys struck within a moment's reach: an overtone shared with one of them can't time a note.
    QVector<int> struckAround(double at, int midi, int exceptId) const {
        QVector<int> keys;
        const auto from = std::lower_bound(m_notes.cbegin(), m_notes.cend(), at - 0.15, [](const Note& n, double v) { return n.start < v; });
        for (auto it = from; it != m_notes.cend() && it->start < at + 0.15; ++it) if (it->id != exceptId && it->midi != midi && !keys.contains(it->midi)) keys << it->midi;
        return keys;
    }

    static int windowFor(int midi, double length) {
        if (length < 0.14) return 2048;
        return midi < 55 && length > 0.3 ? 8192 : 4096;
    }

    // How far the sound right after `start`, against the sound right before it, is this key's.
    Support support(int midi, double start, double length, int exceptId) { return support(midi, start, length, othersAt(start, exceptId, windowFor(midi, length) / double(kSampleRate))); }
    // `ringing`: overtones a key held on from before shares may be measured against as well, where they rose
    // here (it only fades, so it isn't what made them). Only when nothing else says anything.
    Support support(int midi, double start, double length, Others others, bool ringing = false) {
        Support out;
        others.all.removeAll(midi);
        others.struck.removeAll(midi);
        const int n = windowFor(midi, length);
        const double bin = double(kSampleRate) / n, f0 = frequency(midi);
        const qint64 moment = qint64(start * kSampleRate);
        const std::vector<float> after = m_spectra.at(n, moment + 128);   // (a copy: the next one may take its place)
        const std::vector<float>& before = m_spectra.at(n, moment - n - 256);
        const double loudest = *std::max_element(after.begin() + 2, after.end());
        if (loudest < 1e-4) return out;
        const double top = kSampleRate / 2.0 * 0.92;
        double sum = 0, weights = 0, rises = 0;
        const int most = f0 < 130 ? 10 : 7;
        for (int h = 1; h <= most; ++h) {
            const double f = partialOf(midi, h);
            if (f > top) break;
            if (f < 3 * bin || explained(f, std::max(2.4 * bin, f * 0.012), others.struck)) continue;
            ++out.own;
            if (!out.lowest) out.lowest = h;
            const double w = 1.0 / std::sqrt(double(h));
            weights += w;
            const Peak now = peakAt(after, n, f);
            if (!now.top || now.contrast <= 10 || decibels(now.level / loudest) <= -52) continue;
            const double rise = decibels(now.level / std::max(levelAt(before, n, f), 1e-6));
            ++out.present;
            if (!explained(f, std::max(2.4 * bin, f * 0.012), others.all)) ++out.alone;
            rises += std::min(rise, 30.0);
            if (rise > 4) { ++out.rising; sum += w * std::clamp((rise - 2) / 8.0, 0.0, 1.0); }
        }
        if (out.own > 0) {
            out.known = true;
            out.rise = out.present ? rises / out.present : 0;
            out.score = weights > 0 ? sum / weights : 0;
            return out;
        }
        // All of its overtones are those of a note struck with it (an octave above it, say). Struck as well,
        // they stand out of that note's row: stronger than the ones between them. Every note that could
        // make them has its say: the least of those is what's left for this key.
        double least = 99;
        for (int m : others.struck) {
            const double g0 = frequency(m);
            const int ratio = int(std::lround(f0 / g0));
            if (ratio < 2 || std::abs(ratio * g0 / f0 - 1) > 0.025) continue;
            double excess = 0;
            int count = 0;
            for (int h = 1; h <= 3; ++h) {
                const int k = h * ratio;
                double beside = 0;
                int known = 0;
                for (int d : {-1, 1}) {
                    const double g = partialOf(m, k + d);
                    if (g > top) continue;
                    QVector<int> rest = ringing ? others.struck : others.all;
                    rest.removeAll(m);
                    if (explained(g, std::max(2.4 * bin, g * 0.012), rest)) continue;   // (another note's as well: it says nothing)
                    if (ringing && decibels(std::max(levelAt(after, n, g), 1e-6) / std::max(levelAt(before, n, g), 1e-6)) < 4) continue;
                    beside += decibels(std::max(levelAt(after, n, g), 1e-5));
                    ++known;
                }
                if (!known) continue;
                excess += std::clamp(decibels(std::max(levelAt(after, n, partialOf(m, k)), 1e-5)) - beside / known, -20.0, 14.0);
                ++count;
            }
            if (count) least = std::min(least, excess / count);
        }
        if (least < 90) {
            out.known = true;
            out.score = std::clamp((least - 2.0) / 9.0, 0.0, 1.0);
        }
        return out;
    }

    // When the key's sound really starts, near `start`: the steepest rise of its own overtones.
    // `strength`: how steep, in dB over 23 ms. False when it can't be told apart from other notes.
    bool onset(int midi, double start, double reach, const QVector<int>& others, double* when, double* strength) {
        constexpr int n = 1024, hop = 64;
        const double bin = double(kSampleRate) / n, f0 = frequency(midi);
        QVector<double> own;
        for (int h = 1; h <= 8 && own.size() < 4; ++h) {
            const double f = partialOf(midi, h);
            if (f > kSampleRate / 2.0 * 0.9) break;
            if (f >= 5 * bin && !explained(f, 2.2 * bin, others)) own << f;
        }
        if (own.isEmpty()) return false;
        const int steps = int(reach * kSampleRate / hop);
        const qint64 center = qint64(start * kSampleRate);
        QVector<double> energy;
        energy.reserve(2 * steps + 17);
        for (int i = -steps - 8; i <= steps + 8; ++i) {
            const std::vector<float>& m = m_spectra.at(n, center + i * hop - n / 2);
            double e = 0;
            for (double f : own) { const double v = levelAt(m, n, f); e += v * v; }
            energy << 10.0 * std::log10(e + 1e-9);
        }
        int best = -1;
        double most = 0;
        for (int i = 4; i + 4 < energy.size(); ++i)
            if (const double d = energy[i + 4] - energy[i - 4]; d > most) { most = d; best = i; }   // over 8 hops: 23 ms
        if (best < 0) return false;
        *when = double(center + qint64(best - steps - 8) * hop) / kSampleRate;
        *strength = most;
        return true;
    }

    static Finding::Change change(const Note& n) {
        Finding::Change c;
        c.id = n.id;
        c.midi = c.wasMidi = n.midi;
        c.velocity = n.velocity;
        c.start = c.wasStart = n.start;
        c.end = c.wasEnd = n.end;
        return c;
    }

    bool concerns(const QVector<Finding>& all, const Finding& f) const {
        const QVector<int> ids = f.notes();
        for (const Finding& o : all) for (int id : o.notes()) if (ids.contains(id)) return true;
        return false;
    }

    void checkPitches(QVector<Finding>& out, const Stopped& stopped, const Tell& tell);
    void findMissing(QVector<Finding>& out, const Stopped& stopped, const Tell& tell);
    void joinPitches(QVector<Finding>& out) const;
    void checkTimes(QVector<Finding>& out, const Stopped& stopped, const Tell& tell);

    const Activations& m_a;
    Settings m_s;
    Spectra m_spectra;
    QVector<Note> m_notes;                      // by start
    double m_longest = 0;
    QHash<int, Support> m_seen;                 // how far each note is in the sound
    QSet<int> m_settled;                        // notes a finding already concerns
    QVector<Finding::Change> m_right;           // marked doubtful, and plainly there
    QVector<QPair<double, int>> m_taken;        // moments and keys findings already speak for
};

// Every note: is it in the sound, and is it that key?
void Checker::checkPitches(QVector<Finding>& out, const Stopped& stopped, const Tell& tell) {
    for (int i = 0; i < m_notes.size() && !stopped(); ++i) {
        if (i % 32 == 0) tell(0.45 * i / double(m_notes.size()));
        const Note& x = m_notes[i];
        const Support s = support(x.midi, x.start, x.length(), x.id);
        m_seen.insert(x.id, s);
        if (x.edited || x.added || !s.known) continue;
        const bool doubted = x.confidence != Confidence::High;
        // Its overtones may be there as every second or third one of a lower key's: then those between
        // them start too, and nothing is left for it to have made.
        int lower = 0;
        Support between;
        const Others around = othersAt(x.start, x.id, windowFor(x.midi, x.length()) / double(kSampleRate));
        for (int d : {-12, -19}) {
            const int k = x.midi + d;
            if (lower || k < kLowestMidi || around.all.contains(k)) continue;
            Others with = around, without = around;
            with.all << x.midi;
            with.struck << x.midi;
            without.all << k;
            without.struck << k;
            const Support c = support(k, x.start, x.length(), with);
            if (c.own < 2 || c.rising < 2 || c.score < 0.6) continue;
            Support left = support(x.midi, x.start, x.length(), without);
            if (!left.known) left = support(x.midi, x.start, x.length(), without, true);
            if (left.known && !left.own && left.score <= 0.12) { lower = k; between = c; }
        }
        if (lower) {
            Finding f;
            f.kind = Finding::Kind::Pitch;
            f.at = x.start;
            f.sure = std::clamp(0.4 + 0.45 * between.score + (doubted ? 0.07 : 0.0) + (between.rising >= 3 ? 0.05 : 0.0), 0.3, 0.97);
            f.title = QStringLiteral("%1 is probably %2").arg(x.name(), noteName(lower));
            f.why = QStringLiteral("%1 overtones that only %2 makes start here too, and what's heard of %3 is no more than %2's overtones.").arg(between.rising).arg(noteName(lower), x.name());
            f.fix = QStringLiteral("Change it to %1").arg(noteName(lower));
            Finding::Change c = change(x);
            c.midi = lower;
            f.changes << c;
            out << f;
            m_settled << x.id;
            m_taken << qMakePair(x.start, lower);
            continue;
        }
        if (s.score >= 0.6 && s.own >= 2 && s.rising >= 2) {
            if (doubted) m_right << change(x);
            continue;
        }
        if (s.score > 0.3) continue;
        // Barely anything of its own. Another key's sound instead? The usual mistakes: an octave, a semitone.
        int better = 0;
        Support best;
        if (s.own >= 2)
            for (int d : kUsualMistakes) {
                const int k = x.midi + d;
                if (k < kLowestMidi || k > kHighestMidi || othersAt(x.start, x.id, 0.1).all.contains(k)) continue;
                const Support c = support(k, x.start, x.length(), x.id);
                if (c.own >= 2 && c.present >= 2 && c.score >= 0.65 && c.score > best.score) { best = c; better = k; }
            }
        if (better && best.score - s.score >= 0.4 && best.rising > s.rising) {
            Finding f;
            f.kind = Finding::Kind::Pitch;
            f.at = x.start;
            f.sure = std::clamp(0.45 + 0.45 * best.score + (doubted ? 0.05 : -0.05) - 0.6 * s.score, 0.3, 0.97);
            f.title = QStringLiteral("%1 is probably %2").arg(x.name(), noteName(better));
            f.why = QStringLiteral("%1 of %2's own overtones start here in the recording, against %3 of %4's.")
                        .arg(best.rising).arg(noteName(better)).arg(s.rising).arg(x.name());
            f.fix = QStringLiteral("Change it to %1").arg(noteName(better));
            Finding::Change c = change(x);
            c.midi = better;
            f.changes << c;
            out << f;
            m_settled << x.id;
            m_taken << qMakePair(x.start, better);
            continue;
        }
        // Or nothing but another note's overtones.
        int under = 0;
        double louder = 0;
        for (const Note& m : m_notes) {
            if (m.start > x.start + 0.06) break;
            if (m.start < x.start - 0.06 || m.strength <= louder) continue;
            if (QVector<int>{12, 19, 24, 28, 31, 36}.contains(x.midi - m.midi)) { under = m.midi; louder = m.strength; }
        }
        if (s.score > 0.12 || x.attack > 0.93) continue;
        if (!under) {
            if (!doubted || s.own < 3) continue;
            // The same key may still ring from before: then its overtones are there, and don't rise much when
            // it's struck again. That says nothing against a note heard well.
            const double window = windowFor(x.midi, x.length()) / double(kSampleRate);
            bool rang = false;
            if (s.alone >= 2 && x.strength >= 0.55) for (int j = i - 1; j >= 0 && m_notes[j].start > x.start - m_longest - window - 0.1; --j) rang |= m_notes[j].midi == x.midi && m_notes[j].end > x.start - window;
            if (rang) continue;
        }
        Finding f;
        f.kind = Finding::Kind::Extra;
        f.at = x.start;
        // Octaves in the left hand are how pianos are played, and can't be told from overtones by their sound.
        const bool bassOctave = under && x.midi == under + 12 && under < 52;
        f.sure = std::clamp((under ? 0.62 : 0.5) + (doubted ? 0.14 : -0.1) + (0.12 - s.score) + 0.25 * (0.8 - x.attack) - 0.9 * std::max(0.0, x.strength - 0.55) - (bassOctave ? 0.2 : 0.0), 0.3, 0.95);
        if (!f.likely()) continue;                               // (not sure enough to doubt a note the model heard)
        f.title = QStringLiteral("%1 probably wasn't played").arg(x.name());
        f.why = under ? QStringLiteral("What's heard of it is no more than %1's own overtones would make, and %1 starts with it.").arg(noteName(under))
                      : QStringLiteral("None of its own overtones start here in the recording.");
        f.fix = QStringLiteral("Remove it");
        Finding::Change c = change(x);
        c.remove = true;
        f.changes << c;
        out << f;
        m_settled << x.id;
    }
}

// What the model half-heard and left out: kept only where the recording itself shows it.
void Checker::findMissing(QVector<Finding>& out, const Stopped& stopped, const Tell& tell) {
    const int frames = m_a.frames;
    if (frames < 3 || m_a.note.size() != qsizetype(frames) * kKeys || m_a.onset.size() != qsizetype(frames) * kKeys) return;
    struct Candidate { int frame, key; double heard; };
    QVector<Candidate> all;
    const double starts = m_s.onsetThreshold() * 255.0, sounds = m_s.frameThreshold() * 255.0;
    const int lo = std::clamp(m_s.lowest, kLowestMidi, kHighestMidi) - kLowestMidi, hi = std::clamp(m_s.highest, kLowestMidi, kHighestMidi) - kLowestMidi;
    for (int f = 1; f + 1 < frames; ++f) {
        const quint8 *was = m_a.onsetRow(f - 1), *now = m_a.onsetRow(f), *next = m_a.onsetRow(f + 1);
        for (int k = lo; k <= hi; ++k) {
            const int v = now[k];
            if (v < 0.28 * starts || v < was[k] || v <= next[k]) continue;
            int most = 0;                                        // how strongly the key then sounds
            for (int g = f; g < std::min(frames, f + 9); ++g) most = std::max(most, int(m_a.noteRow(g)[k]));
            if (most < 0.45 * sounds) continue;
            all << Candidate{f, k, 0.6 * std::min(1.0, v / starts) + 0.4 * std::min(1.0, most / sounds)};
        }
    }
    std::sort(all.begin(), all.end(), [](const Candidate& p, const Candidate& q) { return p.heard != q.heard ? p.heard > q.heard : p.frame != q.frame ? p.frame < q.frame : p.key < q.key; });
    QHash<int, QVector<int>> onKey;                              // the notes on each key
    for (int i = 0; i < m_notes.size(); ++i) onKey[m_notes[i].midi] << i;
    QHash<int, int> perWindow;
    for (int i = 0; i < all.size() && !stopped(); ++i) {
        if (i % 64 == 0) tell(0.45 + 0.35 * i / double(all.size()));
        const Candidate& c = all[i];
        const int midi = c.key + kLowestMidi;
        const double at = frameTime(c.frame);
        const Note *during = nullptr, *next = nullptr;
        bool there = false;
        for (int j : onKey.value(midi)) {
            const Note& n = m_notes[j];
            if (std::abs(n.start - at) < 0.075) { there = true; break; }
            if (n.start < at && n.end > at + 0.02) during = &n;
            if (n.start > at && (!next || n.start < next->start)) next = &n;
        }
        for (const auto& t : m_taken) there |= t.second == midi && std::abs(t.first - at) < 0.075;
        if (there || ++perWindow[int(at * 8)] > 10) continue;    // (a burst of noise isn't music)
        // How long it goes on sounding.
        int end = c.frame + 1, quiet = 0;
        while (end < frames && quiet < 6) { quiet = m_a.noteRow(end)[c.key] < 0.6 * sounds ? quiet + 1 : 0; ++end; }
        double until = std::max(at + m_s.shortestMs / 1000.0, frameTime(end - quiet));
        if (next) until = std::min(until, next->start);
        if (until - at < 0.04) continue;
        const Support s = support(midi, at, until - at, during ? during->id : 0);
        if (!s.known) continue;
        if (during) {
            if (during->edited || during->added || at - during->start < 0.09 || m_settled.contains(during->id)) continue;
            // Struck again while it sounds: its overtones jump up once more.
            double when = at, strength = 0;
            if (!onset(midi, at, 0.05, struckAround(at, midi, during->id), &when, &strength) || strength < 7 || s.rising < 2 || s.rise < 4) continue;
            if (when - during->start < 0.06 || during->end - when < 0.04) continue;
            Finding f;
            f.kind = Finding::Kind::Missing;
            f.at = when;
            f.sure = std::clamp(0.4 + 0.03 * (strength - 7) + 0.25 * s.score, 0.3, 0.95);
            f.title = QStringLiteral("%1 was probably played again at %2").arg(noteName(midi), clockText(when));
            f.why = QStringLiteral("It's written as one held note, but its overtones jump up by %1 dB here, as when a key is struck.").arg(int(std::lround(strength)));
            f.fix = QStringLiteral("Split it into two notes");
            Finding::Change first = change(*during), second = change(*during);
            first.end = when - 0.005;
            second.id = 0;
            second.start = when;
            f.changes << first << second;
            if (concerns(out, f)) continue;
            out << f;
            m_settled << during->id;
            m_taken << qMakePair(at, midi);
            continue;
        }
        // A semitone from a note starting right there is nearly always that note's own spread.
        bool beside = false;
        for (int d : {-1, 1}) for (int j : onKey.value(midi + d)) beside |= std::abs(m_notes[j].start - at) < 0.06;
        // Overtones only it can make, plainly starting here: at least two, or its fundamental alone. Those
        // it shares with a note struck with it say nothing: that one makes them anyway.
        const bool shown = s.own >= 2 ? s.rising >= 2 && s.score >= 0.45 : s.own == 1 && s.lowest == 1 && s.score >= 0.8 && c.heard >= 0.95;
        if (!shown || c.heard < 0.8 || (beside && s.score < 0.85)) continue;
        // Low keys a semitone apart nearly coincide: the one the sound fits best, or none.
        bool nearer = false;
        if (midi < 52) for (int d : {-1, 1}) { const Support o = support(midi + d, at, until - at, 0); nearer |= o.own >= s.own && o.score >= s.score; }
        if (nearer) continue;
        // Its start, measured; with the notes it starts with, if there are any, so a chord stays one.
        double started = at, strength = 0;
        const bool measured = onset(midi, at, 0.07, struckAround(at, midi, 0), &started, &strength) && strength >= 9;
        if (!measured) started = at;
        const double reach = measured ? 0.03 : 0.06;             // (low notes are heard late)
        const Note* with = nullptr;
        for (const Note& n : m_notes) if (std::abs(n.start - started) < reach && (!with || std::abs(n.start - started) < std::abs(with->start - started))) with = &n;
        if (with) started = with->start;
        Finding f;
        f.kind = Finding::Kind::Missing;
        f.at = started;
        f.sure = std::clamp(0.2 + 0.3 * s.score + 0.4 * c.heard + (s.rising >= 3 ? 0.07 : 0.0) - (beside ? 0.12 : 0.0), 0.3, 0.97);
        f.title = QStringLiteral("%1 seems to be missing at %2").arg(noteName(midi), clockText(started));
        f.why = s.own > 1 ? QStringLiteral("%1 overtones that only %2 makes start here in the recording, about %3 dB louder than just before.")
                                .arg(s.rising).arg(noteName(midi)).arg(int(std::lround(s.rise)))
                          : QStringLiteral("Its fundamental, which no other note here makes, starts in the recording, about %1 dB louder than just before.").arg(int(std::lround(s.rise)));
        f.fix = QStringLiteral("Add %1").arg(noteName(midi));
        Finding::Change add;
        add.midi = midi;
        add.start = started;
        add.end = std::max(until, started + 0.04);
        double loud = 0;
        int count = 0;
        for (const Note& n : m_notes) if (std::abs(n.start - at) < 1.0) { loud += n.velocity; ++count; }
        add.velocity = count ? int(loud / count) : 70;
        f.changes << add;
        out << f;
        m_taken << qMakePair(at, midi);
    }
}

// A key that wasn't played where another is missing, the usual mistake apart: one wrong note, not two.
void Checker::joinPitches(QVector<Finding>& out) const {
    for (int i = 0; i < out.size(); ++i) {
        if (out[i].kind != Finding::Kind::Extra) continue;
        const Finding::Change was = out[i].changes.first();
        for (int j = 0; j < out.size(); ++j) {
            if (out[j].kind != Finding::Kind::Missing || out[j].changes.size() != 1) continue;
            const Finding::Change add = out[j].changes.first();
            if (std::abs(add.start - was.wasStart) > 0.06 || !kUsualMistakes.contains(add.midi - was.wasMidi)) continue;
            Finding f;
            f.kind = Finding::Kind::Pitch;
            f.at = was.wasStart;
            f.sure = std::min(out[i].sure, out[j].sure);
            f.title = QStringLiteral("%1 is probably %2").arg(noteName(was.wasMidi), noteName(add.midi));
            f.why = QStringLiteral("%1: %2 %3: %4").arg(noteName(add.midi), out[j].why, noteName(was.wasMidi), out[i].why);
            f.fix = QStringLiteral("Change it to %1").arg(noteName(add.midi));
            Finding::Change c = was;
            c.remove = false;
            c.midi = add.midi;
            f.changes << c;
            out[i] = f;
            out.removeAt(j);
            if (j < i) --i;
            break;
        }
    }
}

// When they start, and which start together.
void Checker::checkTimes(QVector<Finding>& out, const Stopped& stopped, const Tell& tell) {
    struct Measured { bool known = false; double when = 0, strength = 0; };
    QVector<Measured> at(m_notes.size());
    for (int i = 0; i < m_notes.size() && !stopped(); ++i) {
        if (i % 32 == 0) tell(0.8 + 0.2 * i / double(m_notes.size()));
        const Note& x = m_notes[i];
        const Support s = m_seen.value(x.id);
        if (!s.known || s.score < 0.45 || !s.own) continue;
        // Other notes of the same moment: overtones shared with them say nothing of this one.
        const QVector<int> others = struckAround(x.start, x.midi, x.id);
        Measured m;
        m.known = onset(x.midi, x.start, 0.12, others, &m.when, &m.strength) && m.strength >= 9;
        at[i] = m;
    }
    if (stopped()) return;
    // The model's clock and this one's differ by a hair, the same for every note: taken out.
    QVector<double> offsets;
    for (int i = 0; i < m_notes.size(); ++i) if (at[i].known) offsets << at[i].when - m_notes[i].start;
    double usual = 0;
    if (offsets.size() >= 5) {
        std::nth_element(offsets.begin(), offsets.begin() + offsets.size() / 2, offsets.end());
        usual = std::clamp(offsets[offsets.size() / 2], -0.03, 0.03);
    }
    // Notes written close together but not as one moment: one chord, if they sound as one.
    const double tolerance = Midi::Options{}.chordToleranceMs / 1000.0;
    for (int i = 0; i < m_notes.size();) {
        int j = i + 1;
        while (j < m_notes.size() && m_notes[j].start - m_notes[j - 1].start <= 0.03 && m_notes[j].start - m_notes[i].start <= 0.06) ++j;
        const double spread = m_notes[j - 1].start - m_notes[i].start;
        if (j - i >= 2 && spread > tolerance - 0.0005) {
            int known = 0;
            double first = 1e9, last = -1e9;
            bool free = true, repeats = false;
            QSet<int> keys;
            QHash<int, int> votes;                               // the moment most of them have
            int best = i;
            for (int k = i; k < j; ++k) {
                const Note& n = m_notes[k];
                free &= !n.edited && !n.added && !m_settled.contains(n.id);
                repeats |= keys.contains(n.midi);
                keys.insert(n.midi);
                if (at[k].known) { ++known; first = std::min(first, at[k].when); last = std::max(last, at[k].when); }
                const int mine = int(std::lround(n.start * 1000));
                if (++votes[mine] > votes.value(int(std::lround(m_notes[best].start * 1000)))) best = k;
            }
            const bool together = known >= 2 && last - first <= 0.016;
            if (free && !repeats && (together || (known < 2 && spread <= 0.024))) {
                const double start = m_notes[best].start;
                Finding f;
                f.kind = Finding::Kind::Chord;
                f.at = m_notes[i].start;
                f.sure = together ? std::min(0.95, 0.74 + 0.05 * (known - 2) + (spread <= 0.024 ? 0.06 : 0.0)) : 0.5;
                QStringList names;
                for (int k = i; k < j; ++k) {
                    names << m_notes[k].name();
                    Finding::Change c = change(m_notes[k]);
                    c.start = start;
                    c.end = std::max(c.end, start + 0.04);
                    f.changes << c;
                    m_settled << m_notes[k].id;
                }
                f.title = QStringLiteral("%1 are probably one chord").arg(names.join(QStringLiteral(", ")));
                f.why = together ? QStringLiteral("They're written %1 apart, which splits them in the sheet; in the recording they start within %2 of each other.")
                                       .arg(msText(spread), msText(std::max(0.001, last - first)))
                                 : QStringLiteral("They're written %1 apart, which splits them in the sheet: less than can be heard.").arg(msText(spread));
                f.fix = QStringLiteral("Start them together");
                out << f;
            }
        }
        i = j;
    }
    // And notes that start at another moment than written.
    for (int i = 0; i < m_notes.size(); ++i) {
        const Note& x = m_notes[i];
        if (!at[i].known || at[i].strength < 12 || x.edited || x.added || m_settled.contains(x.id)) continue;
        const double off = at[i].when - usual - x.start;
        if (std::abs(off) < 0.045 || x.start + off < 0) continue;
        bool room = x.end - (x.start + off) >= 0.04;             // not past its own end, nor onto the same key's neighbors
        for (int j = std::max(0, i - 40); j < std::min(int(m_notes.size()), i + 40); ++j)
            room &= j == i || m_notes[j].midi != x.midi || std::abs(m_notes[j].start - (x.start + off)) > 0.09;
        if (!room) continue;
        Finding f;
        f.kind = Finding::Kind::Timing;
        f.at = x.start;
        f.sure = std::clamp(0.5 + 0.02 * (at[i].strength - 12) + 1.5 * (std::abs(off) - 0.045), 0.3, 0.92);
        f.title = QStringLiteral("%1 starts %2 %3 than written").arg(x.name(), msText(off), off > 0 ? QStringLiteral("later") : QStringLiteral("earlier"));
        f.why = QStringLiteral("Its own overtones rise at %1 s in the recording, not at %2 s.").arg(QString::number(x.start + off, 'f', 2), QString::number(x.start, 'f', 2));
        f.fix = QStringLiteral("Move its start");
        Finding::Change c = change(x);
        c.start = x.start + off;
        f.changes << c;
        out << f;
    }
}

QVector<Finding> Checker::run(const std::atomic_bool* cancel, const std::function<void(double)>& progress) {
    const Stopped stopped = [cancel] { return cancel && cancel->load(); };
    const Tell tell = [&progress](double v) { if (progress) progress(v); };
    QVector<Finding> out;
    checkPitches(out, stopped, tell);
    findMissing(out, stopped, tell);
    joinPitches(out);
    checkTimes(out, stopped, tell);
    if (stopped()) return {};
    if (!m_right.isEmpty()) {
        Finding f;
        f.kind = Finding::Kind::Right;
        f.at = m_right.first().start;
        f.sure = 0.9;
        // (A note another finding moves or splits isn't "right as it is".)
        for (const Finding::Change& c : m_right) if (!m_settled.contains(c.id)) f.changes << c;
        const int count = int(f.changes.size());
        f.title = count == 1 ? QStringLiteral("%1, marked unsure, is right").arg(noteName(f.changes.first().midi)) : QStringLiteral("%1 notes marked unsure are right").arg(count);
        f.why = QStringLiteral("Their own overtones plainly start in the recording where they're written.");
        f.fix = count == 1 ? QStringLiteral("Mark it as checked") : QStringLiteral("Mark them as checked");
        if (count) out << f;
    }
    std::stable_sort(out.begin(), out.end(), [](const Finding& p, const Finding& q) { return p.at < q.at; });
    for (int i = 0; i < out.size(); ++i) out[i].id = i + 1;
    tell(1.0);
    return out;
}
} // namespace

QVector<int> Finding::notes() const {
    QVector<int> ids;
    for (const Change& c : changes) if (c.id) ids << c.id;
    return ids;
}

QVector<Finding> checkNotes(const Transcription& t, const Activations& a, const QVector<qint16>& sound, const Settings& s,
                            const std::atomic_bool* cancel, const std::function<void(double)>& progress) {
    if (sound.size() < kSampleRate / 4) return {};
    return Checker(t, a, sound, s).run(cancel, progress);
}

bool stillApplies(const Transcription& t, const Finding& f) {
    bool unchecked = false;
    for (const Finding::Change& c : f.changes) {
        if (!c.id) {   // a new note: not when it's there by now
            for (const Note& n : t.notes) if (n.midi == c.midi && std::abs(n.start - c.start) < 0.03) return false;
            continue;
        }
        const Note* n = t.find(c.id);
        if (!n || n->midi != c.wasMidi || std::abs(n->start - c.wasStart) > 0.0005 || std::abs(n->end - c.wasEnd) > 0.0005) return false;
        if (f.kind == Finding::Kind::Right) unchecked |= !n->edited;
        else if (n->edited) return false;   // you've been there since
    }
    return !f.changes.isEmpty() && (f.kind != Finding::Kind::Right || unchecked);
}

bool applyFinding(Transcription* t, const Finding& f) {
    if (!t || !stillApplies(*t, f)) return false;
    for (const Finding::Change& c : f.changes) {
        if (!c.id) {
            Note n;
            n.id = t->nextId++;
            n.midi = c.midi;
            n.start = c.start;
            n.end = std::max(c.end, c.start + 0.03);
            n.velocity = c.velocity;
            n.added = true;
            t->notes << n;
        } else if (c.remove) {
            t->notes.removeAt(t->indexOf(c.id));
        } else {
            Note* n = t->find(c.id);
            n->midi = c.midi;
            n->start = c.start;
            n->end = std::max(c.end, c.start + 0.03);
            n->edited = true;
            n->again.removeIf([n](double v) { return v <= n->start || v >= n->end; });
        }
    }
    t->sort();
    return true;
}

} // namespace Audio
