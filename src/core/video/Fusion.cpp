#include "Fusion.h"
#include "core/audio/Analysis.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace Video {

using Audio::Note;

namespace {
constexpr double kReach = 1.5;                       // how far apart picture and sound may be
constexpr double kBin = 0.01;

// How many of what was seen was heard, for every shift in time (sound later than picture), the keys
// moved by some semitones.
struct Fit { double later = 0, share = 0, chance = 0; };
Fit fit(const QVector<Note>& seen, const QHash<int, QVector<double>>& heard, int semitones, int heardCount) {
    constexpr int kBins = int(2 * kReach / kBin) + 1;
    std::vector<double> hist(kBins, 0.0);
    for (const Note& v : seen) {
        const auto it = heard.constFind(v.midi + semitones);
        if (it == heard.constEnd()) continue;
        for (auto a = std::lower_bound(it->begin(), it->end(), v.start - kReach); a != it->end() && *a <= v.start + kReach; ++a)
            hist[size_t(std::clamp(int(std::lround((*a - v.start + kReach) / kBin)), 0, kBins - 1))] += 1;
    }
    // (A picture lasts 17–40 ms: starts fall that much apart.)
    std::vector<double> smooth(kBins, 0.0);
    for (int i = 0; i < kBins; ++i) for (int o = -4; o <= 4; ++o) if (i + o >= 0 && i + o < kBins) smooth[size_t(i)] += hist[size_t(i + o)];
    int best = kBins / 2;
    for (int i = 0; i < kBins; ++i) {
        const double a = smooth[size_t(i)] * (1 - 0.1 * std::abs(i - kBins / 2) / (kBins / 2.0)), b = smooth[size_t(best)] * (1 - 0.1 * std::abs(best - kBins / 2) / (kBins / 2.0));
        if (a > b) best = i;
    }
    double at = 0, n = 0;
    for (int o = -4; o <= 4; ++o) if (best + o >= 0 && best + o < kBins) { at += hist[size_t(best + o)] * (best + o); n += hist[size_t(best + o)]; }
    Fit f;
    f.later = n > 0 ? (at / n) * kBin - kReach : 0;
    f.share = n / std::max<double>(1, std::min<double>(seen.size(), heardCount));
    std::vector<double> sorted = smooth;
    std::nth_element(sorted.begin(), sorted.begin() + kBins / 2, sorted.end());
    f.chance = sorted[kBins / 2] / std::max<double>(1, std::min<double>(seen.size(), heardCount));
    return f;
}

double middleVelocity(const QVector<QPair<double, int>>& struck, double at) {
    // As hard as what was struck around it.
    QVector<int> near;
    auto it = std::lower_bound(struck.begin(), struck.end(), qMakePair(at - 1.5, 0));
    for (; it != struck.end() && it->first < at + 1.5; ++it) near << it->second;
    if (near.isEmpty()) for (const auto& p : struck) near << p.second;
    if (near.isEmpty()) return 80;
    std::nth_element(near.begin(), near.begin() + near.size() / 2, near.end());
    return near[near.size() / 2];
}

void byTime(QVector<Note>* notes) {
    std::stable_sort(notes->begin(), notes->end(), [](const Note& a, const Note& b) { return a.start != b.start ? a.start < b.start : a.midi < b.midi; });
    for (int i = 0; i < notes->size(); ++i) (*notes)[i].id = i + 1;
}
} // namespace

Blend blend(const Watched& seen, const Strip& strip, const QVector<Note>& heard, bool advanced) {
    Blend out;
    out.notes = seen.notes;
    byTime(&out.notes);
    out.seenOnly = int(out.notes.size());
    if (seen.notes.size() < 4 || heard.size() < 4) return out;

    // ---- Lined up: the shift in time, and in octaves, at which most of what was seen was heard.
    QHash<int, QVector<double>> starts;
    for (const Note& n : heard) starts[n.midi] << n.start;
    for (auto& v : starts) std::sort(v.begin(), v.end());
    const int count = int(heard.size());
    Fit best = fit(seen.notes, starts, 0, count);
    int octaves = 0;
    for (int o : {-1, 1, -2, 2, -3, 3}) {
        const Fit f = fit(seen.notes, starts, 12 * o, count);
        // (Octaves are heard above a note that wasn't played: it has to fit a good deal better.)
        if (f.share > 0.35 && f.share > 1.5 * best.share + 0.05) { best = f; octaves = o; }
    }
    out.agreement = std::min(1.0, best.share);
    if (best.share < 0.35 || best.share < best.chance + 0.2) return out;   // another performance, other music, or a talking voice
    out.together = true;
    out.later = best.later;
    out.octaves = octaves;
    out.seenOnly = 0;

    QVector<Note> v = seen.notes, a = heard;
    for (Note& n : v) { n.midi += 12 * octaves; n.start += best.later; n.end += best.later; }
    std::sort(a.begin(), a.end(), [](const Note& x, const Note& y) { return x.start < y.start; });

    // ---- Each note seen with the one heard nearest to it, nearest pairs first.
    const double picture = strip.pictureSeconds(), apartAtMost = 0.1 + picture;
    struct Pair { double d; int v, a; };
    QVector<Pair> pairs;
    for (int i = 0; i < v.size(); ++i)
        for (auto it = std::lower_bound(a.begin(), a.end(), v[i].start - apartAtMost, [](const Note& n, double t) { return n.start < t; }); it != a.end() && it->start <= v[i].start + apartAtMost; ++it)
            if (it->midi == v[i].midi) pairs << Pair{std::abs(it->start - v[i].start), i, int(it - a.begin())};
    std::sort(pairs.begin(), pairs.end(), [](const Pair& x, const Pair& y) { return x.d < y.d; });
    QVector<int> heardOf(v.size(), -1), seenOf(a.size(), -1);
    for (const Pair& p : pairs) if (heardOf[p.v] < 0 && seenOf[p.a] < 0) { heardOf[p.v] = p.a; seenOf[p.a] = p.v; }
    QVector<QPair<double, int>> struck;
    for (int i = 0; i < a.size(); ++i) if (seenOf[i] >= 0) struck << qMakePair(a[i].start, a[i].velocity);

    QVector<Note> notes;
    QHash<int, QVector<int>> onKey;                  // midi → its notes, by start
    for (int i = 0; i < v.size(); ++i) {
        Note n = v[i];
        const double seenStart = n.start;
        if (heardOf[i] >= 0) {
            const Note& h = a[heardOf[i]];
            // Struck: the sound knows to the millisecond — unless it's further off than a picture can be.
            if (std::abs(h.start - n.start) < picture + 0.03) n.start = h.start;
            n.velocity = h.velocity;
            n.attack = h.attack;
            n.strength = h.strength;
            n.second = h.second;
            // Let go: the picture knows, to a picture; the sound can say where within it.
            if (advanced && std::abs(h.end - n.end) < 1.6 * picture) n.end = h.end;
            ++out.both;
        } else {
            n.velocity = int(middleVelocity(struck, n.start));
            n.attack = 0;
            ++out.seenOnly;
        }
        n.end = std::max(n.end, std::max(n.start + 0.5 * picture, seenStart + 0.5 * picture));
        notes << n;
    }
    for (int i = 0; i < notes.size(); ++i) onKey[notes[i].midi] << i;
    for (auto& list : onKey) {
        std::sort(list.begin(), list.end(), [&](int x, int y) { return notes[x].start < notes[y].start; });
        // (Starts moved by the sound: the note before on the same key still ends first.)
        for (int i = 1; i < list.size(); ++i) {
            Note& before = notes[list[i - 1]];
            const Note& after = notes[list[i]];
            if (before.end > after.start) before.end = std::max(before.start + 0.25 * picture, after.start);
        }
    }

    // ---- Heard, but no key lit up just then.
    QVector<Note> more;
    // Whether this video shows where one note ends and the next begins on the same key: gaps between falling
    // notes, or the key dark for a moment. Where it does, a held note without one is one note, whatever is heard.
    int told = seen.bars ? seen.splitByBars : 0;
    if (seen.bars) {
        QHash<int, double> ended;
        for (const Note& n : seen.notes) {
            if (const auto it = ended.constFind(n.midi); it != ended.constEnd() && n.start - *it > 0.5 * picture && n.start - *it < 3.5 * picture) ++told;
            ended.insert(n.midi, n.end);
        }
    }
    for (int i = 0; i < a.size(); ++i) {
        if (seenOf[i] >= 0) continue;
        Note h = a[i];
        const int was = h.midi - 12 * octaves;        // the key as the picture has it
        const double t = h.start - best.later;
        const bool visible = was >= strip.first && was <= strip.last;
        const double lit = visible ? seen.litAround(strip, was, t - 0.04, t + 0.12) : -1;
        // While that key stayed lit: the same key played again, or a sound swelling.
        int holding = -1;
        for (int j : onKey.value(h.midi)) if (notes[j].start + 0.08 < h.start && notes[j].end > h.start + 0.04) holding = j;
        if (holding >= 0 && notes[holding].attack <= 0 && h.start - notes[holding].start < 0.35) {
            // That note itself, heard late: its own start wasn't.
            Note& n = notes[holding];
            n.velocity = h.velocity;
            n.attack = h.attack;
            n.strength = h.strength;
            n.second = h.second;
            --out.seenOnly;
            ++out.both;
            continue;
        }
        if (holding >= 0) {
            const double sure = advanced ? h.attack : h.attack - 0.15;
            const bool perhaps = std::any_of(seen.perhaps.cbegin(), seen.perhaps.cend(), [&](const QPair<int, double>& p) { return p.first == was && std::abs(p.second - t) < 0.05 + 2 * picture; });
            if (!perhaps && told >= 2) continue;
            if (sure >= (perhaps ? 0.6 : seen.bars ? 0.93 : 0.8) && h.start - notes[holding].start > 2.5 * picture) {
                Note next = notes[holding];
                next.start = h.start;
                next.velocity = h.velocity;
                next.attack = h.attack;
                next.strength = h.strength;
                next.second = h.second;
                notes[holding].end = h.start;
                notes[holding].again.removeIf([&](double x) { return x >= h.start - 0.01; });
                onKey[h.midi] << int(notes.size());
                notes << next;
                ++out.restruck;
            } else if (sure >= 0.5) notes[holding].again << h.start;
            continue;
        }
        if (lit >= 0.2 && h.attack >= (advanced ? 0.7 : 0.8)) {
            // Heard well, and its key did change, just not enough to count alone: kept, for you to check.
            h.seen = lit;
            h.hand = -1;
            h.again.clear();
            more << h;
            ++out.heardOnly;
            continue;
        }
        if (lit >= 0) { ++out.unseen; continue; }     // its key was in the picture, and not lit: not played
        // Outside the keyboard in the picture, or while that wasn't shown: only the sound knows. (A keyboard
        // that ends within the picture has no keys beyond that.)
        if ((was < strip.first && !strip.cutLow) || (was > strip.last && !strip.cutHigh) || h.attack < (advanced ? 0.6 : 0.8)) { ++out.unseen; continue; }
        // An octave, a twelfth… above a key struck with it: its overtone, unless it's heard as clearly as can be.
        if (h.attack < 0.97 && was > strip.last
            && std::any_of(notes.cbegin(), notes.cend(), [&](const Note& n) { const int up = h.midi - n.midi; return (up == 12 || up == 19 || up == 24 || up == 28 || up == 31 || up == 36) && std::abs(n.start - h.start) < 0.08; })) { ++out.unseen; continue; }
        h.seen = -1;
        h.hand = -1;
        h.again.clear();
        more << h;
        ++out.heardOnly;
    }
    notes += more;
    byTime(&notes);
    out.notes = notes;
    return out;
}

QVector<Note> keep(const QVector<Note>& notes, const Audio::Settings& s, int* leftShort) {
    QVector<Note> out;
    int shortOnes = 0;
    for (const Note& n : notes) {
        if (n.midi < std::max(0, s.lowest) || n.midi > s.highest) continue;
        if (n.length() < s.shortestSureMs / 1000.0) { ++shortOnes; continue; }
        out << n;
    }
    byTime(&out);
    if (leftShort) *leftShort = shortOnes;
    return out;
}

Audio::Transcription refine(const Audio::Heard& all, const Audio::Transcription& before, const Audio::Waveform& w, const Audio::Settings& s) {
    Audio::Transcription t;
    const double duration = before.duration;
    t.source = before.source;
    t.remarks = before.remarks;
    t.leftUnseen = before.leftUnseen;
    t.notes = keep(all.notes, s, &t.leftShort);
    t.pedals = all.pedals;
    t.duration = duration;
    t.nextId = int(t.notes.size()) + 1;
    t.beats = Audio::findBeats(Audio::synthesize(t.notes, duration), t.notes, s, duration);
    Audio::assess(&t, s);
    t.limits = Audio::limitations(t, w, s);
    return t;
}

} // namespace Video
