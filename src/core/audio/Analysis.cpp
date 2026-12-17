#include "Analysis.h"

#include <QHash>

#include <algorithm>
#include <cmath>
#include <numeric>

namespace Audio {

namespace {
constexpr int kEnergyTolerance = 11;   // frames a note may dip below the sound threshold and go on (128 ms)

inline qsizetype at(int f, int k) { return qsizetype(f) * kKeys + k; }

double median(QVector<double> v) {
    if (v.isEmpty()) return 0;
    std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
    return v[v.size() / 2];
}

QString percent(double v) { return QStringLiteral("%1%").arg(int(std::lround(std::clamp(v, 0.0, 1.0) * 100))); }

// "an octave", "an octave and a fifth"… for the intervals overtones fall on.
QString intervalWords(int semitones) {
    switch (semitones) {
    case 12: return QStringLiteral("an octave");
    case 19: return QStringLiteral("an octave and a fifth");
    case 24: return QStringLiteral("two octaves");
    case 28: return QStringLiteral("two octaves and a third");
    case 31: return QStringLiteral("two octaves and a fifth");
    case 36: return QStringLiteral("three octaves");
    }
    return QStringLiteral("%1 semitones").arg(semitones);
}
} // namespace

// ================================================================== notes
Found findNotes(const Activations& a, const Settings& s) {
    Found out;
    const int n = a.frames;
    if (n < 3 || a.note.size() != qsizetype(n) * kKeys || a.onset.size() != qsizetype(n) * kKeys) return out;
    const int lo = std::clamp(s.lowest, kLowestMidi, kHighestMidi) - kLowestMidi;
    const int hi = std::clamp(s.highest, s.lowest, kHighestMidi) - kLowestMidi;
    const double startThreshold = s.onsetThreshold() * 255.0;
    const double soundThreshold = s.frameThreshold() * 255.0;
    const int shortest = s.shortestFrames();
    const auto* note = reinterpret_cast<const quint8*>(a.note.constData());
    const auto* onset = reinterpret_cast<const quint8*>(a.onset.constData());

    // Where notes start: the model's starts, or where a key's sound rises over two frames
    // (scaled to the same peak) — whichever is stronger. A repeated key the model hears only
    // as louder still gets its start.
    QByteArray startBytes(qsizetype(n) * kKeys, char(0));
    auto* starts = reinterpret_cast<quint8*>(startBytes.data());
    QByteArray riseBytes(qsizetype(n) * kKeys, char(0));
    auto* rise = reinterpret_cast<quint8*>(riseBytes.data());
    int maxOnset = 0, maxRise = 0;
    for (int f = 0; f < n; ++f)
        for (int k = lo; k <= hi; ++k) {
            maxOnset = std::max(maxOnset, int(onset[at(f, k)]));
            if (f < 2) continue;
            const int x = note[at(f, k)];
            const int d = std::min(x - int(note[at(f - 1, k)]), x - int(note[at(f - 2, k)]));
            if (d > 0) { rise[at(f, k)] = quint8(d); maxRise = std::max(maxRise, d); }
        }
    const double scale = maxRise > 0 ? double(maxOnset) / maxRise : 0.0;
    for (int f = 0; f < n; ++f)
        for (int k = lo; k <= hi; ++k)
            starts[at(f, k)] = quint8(std::min(255.0, std::max(double(onset[at(f, k)]), std::round(rise[at(f, k)] * scale))));
    riseBytes.clear();

    // Peaks of the start strength over the threshold; the latest first, so each note ends where
    // the next one on its key begins.
    struct Start { int f, k; };
    QVector<Start> peaks;
    for (int f = 1; f < n - 1; ++f)
        for (int k = lo; k <= hi; ++k) {
            const int v = starts[at(f, k)];
            if (v >= startThreshold && v > starts[at(f - 1, k)] && v >= starts[at(f + 1, k)]) peaks.push_back({f, k});
        }
    std::sort(peaks.begin(), peaks.end(), [](const Start& x, const Start& y) { return x.f != y.f ? x.f > y.f : x.k > y.k; });

    QByteArray remaining = a.note;                 // the sound not yet part of a note
    auto* rem = reinterpret_cast<quint8*>(remaining.data());
    auto clearAround = [&](int f, int k) {
        rem[at(f, k)] = 0;
        if (k + 1 < kKeys) rem[at(f, k + 1)] = 0;
        if (k > 0) rem[at(f, k - 1)] = 0;
    };
    auto strengthOf = [&](int from, int to, int k) {
        double sum = 0;
        for (int f = from; f < to; ++f) sum += note[at(f, k)];
        return to > from ? sum / (to - from) / 255.0 : 0.0;
    };
    auto add = [&](int from, int to, int k, double attack) {
        Note x;
        x.midi = k + kLowestMidi;
        x.start = frameTime(from);
        x.end = frameTime(to);
        x.attack = attack;
        x.strength = strengthOf(from, to, k);
        x.velocity = std::clamp(int(std::lround(127 * x.strength)), 20, 127);
        out.notes.push_back(x);
    };
    for (const Start& p : peaks) {
        const int f0 = p.f, k = p.k;
        if (f0 >= n - 1) continue;
        int i = f0 + 1, below = 0;
        while (i < n - 1 && below < kEnergyTolerance) {
            below = rem[at(i, k)] < soundThreshold ? below + 1 : 0;
            ++i;
        }
        i -= below;
        if (i - f0 <= shortest) { ++out.leftShort; continue; }
        for (int f = f0; f < i; ++f) clearAround(f, k);
        add(f0, i, k, starts[at(f0, k)] / 255.0);
    }

    // What still sounds with no start: from its loudest point both ways while it keeps sounding.
    // A note without an attack only when you ask for them; otherwise counted, so it's said.
    struct Seed { int v, f, k; };
    QVector<Seed> seeds;
    for (int k = lo; k <= hi; ++k)
        for (int f = 0; f < n; ++f) {
            const int v = rem[at(f, k)];
            if (v > soundThreshold && (f == 0 || v >= rem[at(f - 1, k)]) && (f == n - 1 || v > rem[at(f + 1, k)])) seeds.push_back({v, f, k});
        }
    std::sort(seeds.begin(), seeds.end(), [](const Seed& x, const Seed& y) {
        return x.v != y.v ? x.v > y.v : (x.f != y.f ? x.f < y.f : x.k < y.k);
    });
    for (const Seed& sd : seeds) {
        if (rem[at(sd.f, sd.k)] != sd.v) continue;   // taken by a sound found before
        const int k = sd.k;
        rem[at(sd.f, k)] = 0;
        int i = sd.f + 1, below = 0;
        while (i < n - 1 && below < kEnergyTolerance) {
            below = rem[at(i, k)] < soundThreshold ? below + 1 : 0;
            clearAround(i, k);
            ++i;
        }
        const int end = i - 1 - below;
        i = sd.f - 1;
        below = 0;
        while (i > 0 && below < kEnergyTolerance) {
            below = rem[at(i, k)] < soundThreshold ? below + 1 : 0;
            clearAround(i, k);
            --i;
        }
        const int begin = i + 1 + below;
        if (end - begin <= shortest) continue;
        if (!s.attackless) { ++out.leftAttackless; continue; }
        add(begin, end, k, 0.0);
    }

    // A note starting where the one before it on its key ends, faintly (the model barely heard
    // a start) and without the key's sound dipping before it, is that note held on: a pedalled or
    // long note's sound swells a little, and a new start is read into it. A key played again
    // either starts clearly or is heard to fall away first. Merged, with the moment kept.
    std::stable_sort(out.notes.begin(), out.notes.end(), [](const Note& x, const Note& y) {
        return x.midi != y.midi ? x.midi < y.midi : x.start < y.start;
    });
    const double faint = std::min(0.95, s.onsetThreshold() + 0.15) * 255.0;
    QVector<Note> kept;
    kept.reserve(out.notes.size());
    for (const Note& x : out.notes) {
        Note* previous = !kept.isEmpty() && kept.last().midi == x.midi && !(x.attack <= 0) ? &kept.last() : nullptr;
        if (previous && previous->attack > 0 && x.start - previous->end <= 1.5 / kFrameRate) {
            const int k = x.midi - kLowestMidi, f0 = int(std::lround(x.start * kFrameRate));
            int head = 0, before = 255, after = 0;
            for (int f = f0 - 1; f <= f0 + 1; ++f) if (f >= 0 && f < n) head = std::max(head, int(onset[at(f, k)]));
            for (int f = f0 - 3; f <= f0 - 1; ++f) if (f >= 0 && f < n) before = std::min(before, int(note[at(f, k)]));
            for (int f = f0; f <= f0 + 2; ++f) if (f >= 0 && f < n) after = std::max(after, int(note[at(f, k)]));
            const bool dipped = after > 0 && before < 0.8 * after;
            if (head < faint && !dipped) {
                const double a = previous->length(), b = x.length();
                previous->strength = (previous->strength * a + x.strength * b) / std::max(1e-9, a + b);
                previous->end = std::max(previous->end, x.end);
                previous->again << x.start << x.again;
                ++out.heldAsOne;
                continue;
            }
        }
        kept << x;
    }
    out.notes = std::move(kept);
    std::stable_sort(out.notes.begin(), out.notes.end(), [](const Note& x, const Note& y) {
        return x.start != y.start ? x.start < y.start : x.midi < y.midi;
    });
    for (int i = 0; i < out.notes.size(); ++i) out.notes[i].id = i + 1;
    return out;
}

// ============================================================= confidence
namespace {
// Notes of the Shhh Audio Engine: it says itself how likely each was struck there; what the Legacy
// engine heard there is a second opinion where it isn't sure.
void assessAdvanced(Note& x, double r) {
    QStringList doubts;
    Confidence c = Confidence::High;
    const bool agrees = x.second >= 0.4;
    if (x.attack <= 0) {
        doubts << QStringLiteral("Only the Legacy engine heard it (%1 clear): the Shhh Audio Engine didn't").arg(percent(std::max(0.0, x.second)));
        c = Confidence::Low;
    } else if (x.attack < 0.5 * r) {
        doubts << QStringLiteral("The engine wasn't sure it was played (%1 sure)").arg(percent(x.attack));
        c = agrees ? Confidence::Medium : Confidence::Low;
    } else if (x.attack < 1 - 0.2 * r && !agrees) {
        doubts << QStringLiteral("The engine was %1 sure it was played").arg(percent(x.attack));
        c = Confidence::Medium;
    }
    if (c != Confidence::High && agrees) doubts << QStringLiteral("The Legacy engine heard it too");
    x.confidence = c;
    x.doubts = doubts;
}

// Notes of a video: its key was seen lit (the picture doesn't lie about which), heard, or both.
void assessVideo(Note& x, double r) {
    QStringList doubts;
    Confidence c = Confidence::High;
    const double heard = std::max(x.attack, x.second);
    if (x.seen < 0) {
        doubts << (x.hand == -2 ? QStringLiteral("Heard, but its key wasn't seen lit") : QStringLiteral("Heard only: its key is outside the keyboard in the picture"));
        c = x.attack >= 1 - 0.2 * r ? Confidence::Medium : Confidence::Low;
    } else if (x.seen < 0.35 * r) {
        doubts << QStringLiteral("Its key barely changed color (%1 clear)").arg(percent(x.seen));
        c = heard >= 0.5 ? Confidence::Medium : Confidence::Low;
    } else if (x.seen < 0.55 * r && heard < 0.4) {
        doubts << QStringLiteral("Its key changed color only a little (%1 clear)").arg(percent(x.seen));
        c = Confidence::Medium;
    }
    if (x.seen >= 0 && c != Confidence::High && heard >= 0.5) doubts << QStringLiteral("It was heard too");
    if (!x.again.isEmpty()) doubts << QStringLiteral("It may have been played again while its key stayed lit (Split at the playhead makes it two)");
    x.confidence = c;
    x.doubts = doubts;
}
} // namespace

void assess(Transcription* t, const Settings& s) {
    if (!t->source.isEmpty()) {
        const double r = s.review == 0 ? 0.7 : s.review == 2 ? 1.35 : 1.0;
        for (Note& x : t->notes) {
            if (x.edited || x.added) { x.confidence = Confidence::High; x.doubts.clear(); }
            else if (t->fromVideo()) assessVideo(x, r);
            else assessAdvanced(x, r);
        }
        return;
    }
    const double startThreshold = s.onsetThreshold(), soundThreshold = s.frameThreshold();
    const double r = s.review == 0 ? 0.7 : s.review == 2 ? 1.35 : 1.0;   // how wide the "unsure" margins are
    QVector<Note>& notes = t->notes;
    QHash<int, int> lastOnKey;                     // midi → the latest note on it so far (by start)
    int window = 0;
    for (int i = 0; i < notes.size(); ++i) {
        Note& x = notes[i];
        const int previous = lastOnKey.value(x.midi, -1);
        lastOnKey.insert(x.midi, i);
        if (x.edited || x.added) {
            x.confidence = Confidence::High;
            x.doubts.clear();
            continue;
        }
        QStringList doubts;
        int low = 0, medium = 0;
        if (x.attack <= 0) {
            doubts << QStringLiteral("No attack was heard: it may be another note ringing on, or not a piano");
            ++low;
        } else if (x.attack < startThreshold + 0.06 * r) {
            doubts << QStringLiteral("Its start was barely heard (%1 clear)").arg(percent(x.attack));
            ++low;
        } else if (x.attack < std::min(0.9, startThreshold + 0.2 * r)) {
            doubts << QStringLiteral("Its start was faint (%1 clear)").arg(percent(x.attack));
            ++medium;
        }
        if (x.strength < soundThreshold + 0.05 * r) {
            doubts << QStringLiteral("It was barely heard (%1 clear)").arg(percent(x.strength));
            ++low;
        } else if (x.strength < soundThreshold + 0.14 * r) {
            doubts << QStringLiteral("It sounded faintly (%1 clear)").arg(percent(x.strength));
            ++medium;
        }
        // An overtone: a louder note starting with it an octave, a twelfth… below.
        while (window < notes.size() && notes[window].start < x.start - 0.05) ++window;
        for (int j = window; j < notes.size() && notes[j].start <= x.start + 0.05; ++j) {
            const Note& m = notes[j];
            const int d = x.midi - m.midi;
            if (j == i || !(d == 12 || d == 19 || d == 24 || d == 28 || d == 31 || d == 36)) continue;
            const double ratio = m.strength / std::max(0.01, x.strength);
            if (ratio >= 1.25 && x.attack < 0.85 + 0.08 * (r - 1)) {
                doubts << QStringLiteral("It may be an overtone of %1, %2 below, which started with it and sounded louder")
                              .arg(m.name(), intervalWords(d));
                if (ratio >= 1.8) ++low; else ++medium;
                break;
            }
        }
        if (x.length() < std::max(0.15, 1.6 * s.shortestMs / 1000.0) && x.strength < 0.45) {
            doubts << QStringLiteral("It's very short and faint");
            ++medium;
        }
        if (!x.again.isEmpty()) {
            QStringList when;
            for (double t : x.again.mid(0, 3))
                when << QStringLiteral("%1:%2").arg(int(t) / 60).arg(QString::number(t - int(t) / 60 * 60, 'f', 1).rightJustified(4, QLatin1Char('0')));
            // Said, not counted against it: the note itself is there either way.
            doubts << QStringLiteral("It may have been played again at %1: a faint new start was heard there, with no break in its sound (Split at the playhead makes it two)")
                          .arg(when.join(QStringLiteral(", ")) + (x.again.size() > 3 ? QStringLiteral("…") : QString()));
        }
        if (previous >= 0) {
            const Note& p = notes[previous];
            const double gap = x.start - p.end;
            if (gap >= -0.005 && gap <= 0.04 && x.attack < 0.7) {
                doubts << QStringLiteral("It may be the %1 before it, held on").arg(p.name());
                ++medium;
            }
        }
        x.confidence = low || (medium >= 2 && s.review >= 1) ? Confidence::Low : medium ? Confidence::Medium : Confidence::High;
        x.doubts = doubts;
    }
}

// =================================================================== beat
Beats findBeats(const Activations& a, const QVector<Note>& notes, const Settings& s, double duration) {
    Beats b;
    b.beatsPerBar = s.beatsPerBar ? s.beatsPerBar : 4;
    b.source = QStringLiteral("none");
    const int n = a.frames;
    double firstStart = notes.isEmpty() ? 0.0 : notes.first().start, lastEnd = 0;
    for (const Note& x : notes) { firstStart = std::min(firstStart, x.start); lastEnd = std::max(lastEnd, x.end); }
    if (notes.isEmpty()) lastEnd = duration;

    auto evenBeats = [&](double bpm) {
        // A tempo you set and too little to place beats by: evenly from the first note.
        const double step = 60.0 / bpm;
        for (double t = firstStart; t <= std::max(lastEnd, firstStart + step) + 1e-9 && b.times.size() < 100000; t += step) b.times << t;
        b.bpm = bpm;
        b.confidence = 1;
        b.source = QStringLiteral("you");
    };
    if (n < int(kFrameRate * 4) || notes.size() < 4) {
        if (s.bpm > 0) evenBeats(s.bpm);
        return b;
    }

    // How strongly notes start, frame by frame: the model's starts over every key (and over
    // the low keys alone, for where bars begin).
    QVector<double> strength(n, 0.0), low(n, 0.0);
    const int lo = std::clamp(s.lowest, kLowestMidi, kHighestMidi) - kLowestMidi;
    const int hi = std::clamp(s.highest, s.lowest, kHighestMidi) - kLowestMidi;
    for (int f = 0; f < n; ++f) {
        const quint8* row = a.onsetRow(f);
        double sum = 0, bass = 0;
        for (int k = lo; k <= hi; ++k) {
            sum += row[k];
            if (k + kLowestMidi < 52) bass += row[k];
        }
        strength[f] = sum / 255.0;
        low[f] = bass / 255.0;
    }
    // What stands out from its surroundings (about a second around), never below nothing,
    // smoothed a little so slightly uneven playing still lines up.
    auto novelty = [n](const QVector<double>& in) {
        QVector<double> prefix(n + 1, 0.0), out(n, 0.0);
        for (int f = 0; f < n; ++f) prefix[f + 1] = prefix[f] + in[f];
        const int half = int(kFrameRate / 2);
        for (int f = 0; f < n; ++f) {
            const int a0 = std::max(0, f - half), a1 = std::min(n, f + half + 1);
            out[f] = std::max(0.0, in[f] - (prefix[a1] - prefix[a0]) / (a1 - a0));
        }
        QVector<double> smooth(n, 0.0);
        const double w[] = {0.06, 0.24, 0.4, 0.24, 0.06};
        for (int f = 0; f < n; ++f)
            for (int d = -2; d <= 2; ++d)
                if (f + d >= 0 && f + d < n) smooth[f] += w[d + 2] * out[f + d];
        double sq = 0;
        for (double v : smooth) sq += v * v;
        const double rms = std::sqrt(sq / n);
        if (rms > 0) for (double& v : smooth) v /= rms;
        return smooth;
    };
    const QVector<double> env = novelty(strength);
    const QVector<double> bassEnv = novelty(low);

    // The tempo: the beat length (in frames) the starts repeat at most, leaning toward
    // moderate tempos (an octave either side of 120 bpm) so it isn't taken at double or half.
    double period = 0;
    double contrast = 0;
    if (s.bpm > 0) {
        period = kFrameRate * 60.0 / s.bpm;
        b.source = QStringLiteral("you");
    } else {
        const int minLag = int(std::floor(kFrameRate * 60.0 / 240.0));
        const int maxLag = std::min(int(std::ceil(kFrameRate * 60.0 / 40.0)), n / 3);
        if (maxLag <= minLag + 2) return b;
        QVector<double> ac(maxLag + 2, 0.0);
        for (int lag = 0; lag <= maxLag + 1; ++lag) {
            if (lag > 0 && lag < minLag - 1) continue;
            double sum = 0;
            for (int f = 0; f + lag < n; ++f) sum += env[f] * env[f + lag];
            ac[lag] = sum / (n - lag);
        }
        int best = -1;
        double bestScore = -1;
        for (int lag = minLag; lag <= maxLag; ++lag) {
            const double bpm = kFrameRate * 60.0 / lag;
            const double prior = std::exp(-0.5 * std::pow(std::log2(bpm / 120.0), 2));
            const double score = ac[lag] * prior;
            if (score > bestScore) { bestScore = score; best = lag; }
        }
        if (best < 0 || ac[best] <= 0) return b;
        period = best;
        const double y0 = ac[best - 1], y1 = ac[best], y2 = ac[best + 1];
        const double denom = y0 - 2 * y1 + y2;
        if (denom < 0) period = best + std::clamp(0.5 * (y0 - y2) / denom, -0.5, 0.5);
        QVector<double> range;
        for (int lag = minLag; lag <= maxLag; ++lag) range << ac[lag];
        const double med = median(range);
        contrast = ac[0] > med ? std::clamp((ac[best] - med) / (ac[0] - med), 0.0, 1.0) : 0.0;
        b.source = QStringLiteral("found");
    }

    // Each beat, placed by dynamic programming: beats fall where starts are strong and stay
    // about a beat apart (Ellis, "Beat tracking by dynamic programming", 2007).
    QVector<double> local(n, 0.0);
    {
        const int half = int(std::ceil(period));
        QVector<double> w(2 * half + 1);
        for (int d = -half; d <= half; ++d) w[d + half] = std::exp(-0.5 * std::pow(d * 32.0 / period, 2));
        for (int f = 0; f < n; ++f) {
            double sum = 0;
            for (int d = -half; d <= half; ++d)
                if (f + d >= 0 && f + d < n) sum += w[d + half] * env[f + d];
            local[f] = sum;
        }
    }
    constexpr double kTightness = 100;
    QVector<double> cum(n, 0.0);
    QVector<int> back(n, -1);
    const int far = int(std::round(2 * period)), near = std::max(1, int(std::round(period / 2)));
    for (int f = 0; f < n; ++f) {
        double best = -1e300;
        int arg = -1;
        for (int p = std::max(0, f - far); p <= f - near; ++p) {
            const double gap = std::log(double(f - p) / period);
            const double score = cum[p] - kTightness * gap * gap;
            if (score > best) { best = score; arg = p; }
        }
        cum[f] = local[f] + (arg >= 0 ? best : 0.0);
        back[f] = arg;
    }
    QVector<double> maxima;
    for (int f = 1; f < n - 1; ++f)
        if (cum[f] > cum[f - 1] && cum[f] >= cum[f + 1]) maxima << cum[f];
    const double med = median(maxima);
    int last = -1;
    for (int f = n - 2; f >= 1 && last < 0; --f)
        if (cum[f] > cum[f - 1] && cum[f] >= cum[f + 1] && 2 * cum[f] > med) last = f;
    if (last < 0) {
        if (s.bpm > 0) evenBeats(s.bpm);
        return b;
    }
    QVector<int> frames;
    for (int f = last; f >= 0; f = back[f]) frames.prepend(f);
    // Only where the music is (a beat of slack either side).
    const double slack = period / kFrameRate;
    for (int f : frames) {
        const double t = frameTime(f);
        if (t >= firstStart - slack && t <= lastEnd + slack) b.times << t;
    }
    if (b.times.size() < 2) {
        b.times.clear();
        if (s.bpm > 0) evenBeats(s.bpm);
        return b;
    }
    // Each beat onto what's played on it: the earliest clear start within 50 ms (the frames
    // are 12 ms apart, and a chord's notes rarely start at once). A note played on the beat is
    // then exactly on it, and in the bar it begins.
    for (int i = 0; i < b.times.size(); ++i) {
        const double at = b.times[i];
        auto it = std::lower_bound(notes.begin(), notes.end(), at - 0.05, [](const Note& n, double t) { return n.start < t; });
        double earliest = -1;
        for (; it != notes.end() && it->start <= at + 0.05; ++it)
            if (it->attack >= 0.5 && (earliest < 0 || it->start < earliest)) earliest = it->start;
        const double previous = i > 0 ? b.times[i - 1] : -1e9;
        if (earliest >= 0 && earliest > previous + 0.05) b.times[i] = earliest;
    }

    QVector<double> gaps;
    for (int i = 1; i < b.times.size(); ++i) gaps << b.times[i] - b.times[i - 1];
    const double typical = median(gaps);
    b.bpm = s.bpm > 0 ? double(s.bpm) : 60.0 / typical;
    if (s.bpm > 0) {
        b.confidence = 1;
    } else {
        // Steady: the starts repeat clearly at that tempo, and the beats placed keep to it.
        double spread = 0;
        for (double g : gaps) spread += (g - typical) * (g - typical);
        const double variation = std::sqrt(spread / gaps.size()) / typical;
        b.confidence = std::clamp(contrast * 2.2, 0.0, 1.0) * std::clamp(1.0 - (variation - 0.04) / 0.16, 0.0, 1.0);
    }

    // Bars: how many beats (3 or 4), and the beat they start on — where low notes fall.
    QVector<double> onBeat(b.times.size(), 0.0);
    double mean = 0;
    for (int i = 0; i < b.times.size(); ++i) {
        const int f = int(std::lround(b.times[i] * kFrameRate));
        double best = 0;
        for (int d = -2; d <= 2; ++d)
            if (f + d >= 0 && f + d < n) best = std::max(best, env[f + d] + 1.5 * bassEnv[f + d]);
        onBeat[i] = best;
        mean += best;
    }
    mean /= std::max<qsizetype>(1, onBeat.size());
    auto bestPhase = [&](int per, double* score) {
        int phase = 0;
        double top = -1;
        for (int ph = 0; ph < per; ++ph) {
            double sum = 0;
            int count = 0;
            for (int i = ph; i < onBeat.size(); i += per) { sum += onBeat[i]; ++count; }
            const double v = count && mean > 0 ? sum / count / mean : 0;
            if (v > top) { top = v; phase = ph; }
        }
        if (score) *score = top;
        return phase;
    };
    if (s.beatsPerBar) {
        b.beatsPerBar = s.beatsPerBar;
    } else {
        double three = 0, four = 0;
        bestPhase(3, &three);
        bestPhase(4, &four);
        b.beatsPerBar = three > four * 1.08 && three > 1.12 ? 3 : 4;
    }
    b.downbeat = std::min(int(b.times.size()) - 1, bestPhase(b.beatsPerBar, nullptr));
    return b;
}

// ============================================================ limitations
QStringList limitations(const Transcription& t, const Waveform& w, const Settings& s) {
    QStringList out = t.remarks;
    const bool video = t.fromVideo();
    if (t.notes.isEmpty()) {
        out << (video ? QStringLiteral("No key was seen lit. Is the keyboard where the points are? Adjust keyboard shows them on the picture.")
                      : QStringLiteral("No notes were found. Is there music in it, and is it loud enough?"));
        return out;
    }
    // Many notes at once: at each start, how many sound.
    {
        QVector<double> ends;
        int dense = 0;
        for (const Note& x : t.notes) {
            ends.erase(std::remove_if(ends.begin(), ends.end(), [&](double e) { return e <= x.start; }), ends.end());
            ends << x.end;
            if (ends.size() >= 8) ++dense;
        }
        if (dense > t.notes.size() * 0.15 && !video)
            out << QStringLiteral("Often 8 or more notes sound at once. The densest passages are the hardest to separate: check them by ear.");
    }
    const int unsure = t.count(Confidence::Medium) + t.count(Confidence::Low);
    if (unsure > t.notes.size() / 4 && t.notes.size() >= 8)
        out << (video ? QStringLiteral("%1 of the notes are unsure: the points may not sit on the keys, or the colors differ little from the keys at rest. Adjust keyboard shows them.")
                      : QStringLiteral("%1 of the notes are unsure, so this recording is hard to read. A clear recording of a piano alone reads best."))
                   .arg(percent(double(unsure) / t.notes.size()));
    int attackless = t.leftAttackless;
    for (const Note& x : t.notes) if (x.attack <= 0 && !x.edited) ++attackless;
    if (t.source.isEmpty() && attackless > std::max(3.0, t.notes.size() * 0.12))
        out << QStringLiteral("Long sounds without a piano's attack were heard (a voice, strings, a synthesizer or heavy reverb). %1")
                   .arg(s.attackless ? QStringLiteral("They're kept as notes and marked doubtful.")
                                     : QStringLiteral("They aren't made into notes: Analysis › Sounds without an attack keeps them."));
    if (video) {
        if (!t.beats.steady() && t.beats.source != QLatin1String("you"))
            out << QStringLiteral("No steady beat was found: timing is kept as played, and bars in the MIDI and the sheet are only "
                                  "approximate. If you know the tempo, set it under Beat.");
        return out;
    }
    if (w.clippedShare() > 0.002)
        out << QStringLiteral("The recording is distorted (clipped), so some pitches may be misheard.");
    if (w.blocks() > 0 && w.loudest() < 0.08)
        out << QStringLiteral("The recording is very quiet, so faint notes may be missed.");
    if (!t.beats.steady() && t.beats.source != QLatin1String("you"))
        out << QStringLiteral("No steady beat was found: timing is kept as played, and bars in the MIDI and the sheet are only "
                              "approximate. If you know the tempo, set it under Analysis.");
    return out;
}

Transcription analyze(const Activations& a, const Waveform& w, const Settings& s) {
    Transcription t;
    Found f = findNotes(a, s);
    t.notes = std::move(f.notes);
    t.leftShort = f.leftShort;
    t.leftAttackless = f.leftAttackless;
    t.heldAsOne = f.heldAsOne;
    t.duration = w.samples > 0 ? w.seconds() : frameTime(a.frames);
    t.nextId = int(t.notes.size()) + 1;
    t.beats = findBeats(a, t.notes, s, t.duration);
    assess(&t, s);
    t.limits = limitations(t, w, s);
    return t;
}

// ======================================================= the Shhh Audio Engine
double startHeard(const Activations& a, int midi, double at, double within) {
    const int key = midi - kLowestMidi;
    if (a.isEmpty() || key < 0 || key >= kKeys) return 0;
    const int from = std::max(0, int(std::floor((at - within) * kFrameRate))), to = std::min(a.frames - 1, int(std::ceil((at + within) * kFrameRate)));
    int best = 0;
    for (int f = from; f <= to; ++f) best = std::max(best, int(a.onsetRow(f)[key]));
    return best / 255.0;
}

Activations synthesize(const QVector<Note>& notes, double duration) {
    Activations a;
    for (const Note& n : notes) duration = std::max(duration, n.end);
    a.frames = int(std::ceil(duration * kFrameRate)) + 1;
    a.note.fill(0, qsizetype(a.frames) * kKeys);
    a.onset.fill(0, qsizetype(a.frames) * kKeys);
    auto* note = reinterpret_cast<quint8*>(a.note.data());
    auto* onset = reinterpret_cast<quint8*>(a.onset.data());
    for (const Note& n : notes) {
        const int key = n.midi - kLowestMidi;
        if (key < 0 || key >= kKeys) continue;
        const int first = std::clamp(int(std::lround(n.start * kFrameRate)), 0, a.frames - 1), last = std::clamp(int(std::lround(n.end * kFrameRate)), first, a.frames - 1);
        const double loud = 0.55 + 0.45 * std::clamp(n.velocity, 1, 127) / 127.0;
        for (int f = first; f <= last; ++f) note[qsizetype(f) * kKeys + key] = quint8(std::lround(255 * loud * std::max(0.55, 1 - 0.3 * (f - first) / kFrameRate)));
        // A start as a note model draws it: a peak three frames wide.
        for (int d = -1; d <= 1; ++d)
            if (const int f = first + d; f >= 0 && f < a.frames) {
                quint8& o = onset[qsizetype(f) * kKeys + key];
                o = std::max(o, quint8(std::lround(255 * loud * (d ? 0.5 : 1.0))));
            }
    }
    return a;
}

Found choose(const Heard& heard, const Activations& second, const Settings& s, int* leftUnsure) {
    Found out;
    int unsure = 0;
    const double atLeast = s.detection < 50 ? 0.9 * (50 - s.detection) / 50.0 : 0.0, shortest = s.shortestSureMs / 1000.0;
    for (Note n : heard.notes) {
        if (n.midi < s.lowest || n.midi > s.highest) continue;
        if (n.length() < shortest) { ++out.leftShort; continue; }
        n.second = second.isEmpty() ? -1 : startHeard(second, n.midi, n.start);
        if (n.attack < atLeast) { ++unsure; continue; }
        out.notes << n;
    }
    if (s.detection > 50 && !second.isEmpty()) {
        // Faint ones too: what only the Legacy engine heard, if clearly enough.
        Settings legacy = s;
        legacy.detection = 50;
        legacy.attackless = false;
        const double clear = 0.95 - 0.45 * (s.detection - 50) / 50.0;
        QHash<int, QVector<QPair<double, double>>> sounding;
        for (const Note& n : heard.notes) sounding[n.midi] << qMakePair(n.start, n.end);
        for (Note n : findNotes(second, legacy).notes) {
            if (n.attack < clear) continue;
            bool known = false;
            for (const auto& [a, b] : sounding.value(n.midi)) known |= n.start > a - 0.1 && n.start < std::max(a + 0.1, b - 0.03);
            if (known) continue;
            n.second = n.attack;
            n.attack = 0;
            n.again.clear();
            out.notes << n;
        }
        std::stable_sort(out.notes.begin(), out.notes.end(), [](const Note& a, const Note& b) { return a.start != b.start ? a.start < b.start : a.midi < b.midi; });
    }
    for (int i = 0; i < out.notes.size(); ++i) out.notes[i].id = i + 1;
    if (leftUnsure) *leftUnsure = unsure;
    return out;
}

Transcription refine(const Heard& heard, const Activations& second, const Waveform& w, const Settings& s, double duration) {
    Transcription t;
    t.source = QStringLiteral("advanced");
    Found f = choose(heard, second, s, &t.leftUnsure);
    t.notes = std::move(f.notes);
    t.leftShort = f.leftShort;
    t.pedals = heard.pedals;
    t.duration = duration;
    t.nextId = int(t.notes.size()) + 1;
    t.beats = findBeats(synthesize(t.notes, duration), t.notes, s, duration);
    assess(&t, s);
    t.limits = limitations(t, w, s);
    return t;
}

} // namespace Audio
