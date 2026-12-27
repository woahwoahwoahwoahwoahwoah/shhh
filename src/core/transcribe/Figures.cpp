#include "RawScore.h"

#include <algorithm>
#include <cmath>

namespace Transcribe {

namespace {
constexpr int kGrid = 96;
constexpr double kGraceMs = 65, kRollMs = 62, kQuickMs = 50, kSlowMs = 125, kStrokeMs = 45;

struct Sound {
    Note note;
    Frac start, end;
    int group = -1;
};

Frac onGrid(const Frac& f) { return Frac(std::max<qint64>(1, qint64(std::floor(f.value() * kGrid + 1e-9))), kGrid); }

class Player {
public:
    Player(Score* score, const RawScore& raw, const QHash<int, int>& groupOf) : m_score(score), m_raw(raw), m_groups(raw.groups) {
        m_starts.resize(score->measures.size() + 1);
        for (int i = 0; i < score->measures.size(); ++i) m_starts[i + 1] = m_starts[i] + score->measures[i].length;
        m_members.resize(m_groups.size());
        m_before.resize(m_groups.size());
        m_after.resize(m_groups.size());
        for (const Note& n : score->notes) {
            const Frac start = m_starts.value(n.measure) + n.offset;
            const int group = groupOf.value(n.id, -1);
            if (group >= 0) m_members[group] << int(m_sounds.size());
            m_sounds << Sound{n, start, start + n.duration, group};
        }
        for (int g = 0; g < m_groups.size(); ++g)
            if (m_groups[g].grace != Grace::None && m_groups[g].main >= 0)
                (m_groups[g].grace == Grace::After ? m_after : m_before)[m_groups[g].main] << g;
    }

    void play() {
        for (const Tempo& t : m_score->tempos) m_tempos << Beat{m_starts.value(t.measure) + t.offset, t.bpm, t.source};
        for (const RawRange& r : m_raw.ramps) bend(r);
        QVector<RawRange> holds;
        for (const RawRange& r : m_raw.holds) {
            const auto same = std::find_if(holds.begin(), holds.end(), [&](const RawRange& o) { return o.fromMeasure == r.fromMeasure && o.from == r.from; });
            if (same == holds.end()) holds << r;
            else same->factor = std::max(same->factor, r.factor);
        }
        std::stable_sort(holds.begin(), holds.end(), [](const RawRange& a, const RawRange& b) {
            return a.fromMeasure != b.fromMeasure ? a.fromMeasure < b.fromMeasure : a.from < b.from;
        });
        for (const RawRange& r : std::as_const(holds)) hold(r);
        for (const RawPause& r : m_raw.pauses) breathe(r);
        swing();
        for (const RawRange& r : m_raw.trills) {
            const Frac from = m_starts.value(r.fromMeasure) + r.from, to = m_starts.value(r.toMeasure) + r.to;
            for (RawGroup& g : m_groups) {
                const Frac at = whereOf(g);
                if (g.grace != Grace::None || g.staff != r.staff || (r.voice && g.voice != r.voice) || at < from || !(at < to) || g.figure != Figure::None) continue;
                g.figure = r.figure;
                g.above = r.above;
                g.below = r.below;
                g.aboveSize = r.aboveSize;
                g.belowSize = r.belowSize;
            }
        }
        for (int g = 0; g < m_groups.size(); ++g)
            if (m_groups[g].grace == Grace::None) play(g);
        write();
    }

private:
    struct Beat { Frac at; double bpm; QString source; };
    Score* m_score;
    const RawScore& m_raw;
    QVector<RawGroup> m_groups;
    QVector<Frac> m_starts;
    QVector<Sound> m_sounds, m_more;
    QVector<QVector<int>> m_members, m_before, m_after;
    QVector<Beat> m_tempos;
    QVector<Frac> m_gaps;

    Frac whereOf(const RawGroup& g) const { return m_starts.value(g.measure) + g.offset; }
    int measureOf(const Frac& t) const {
        const auto it = std::upper_bound(m_starts.begin(), m_starts.end() - 1, t);
        return std::max(0, int(it - m_starts.begin()) - 1);
    }
    double bpmAt(const Frac& t) const {
        double bpm = 120;
        for (const Beat& b : m_tempos) {
            if (t < b.at) break;
            bpm = b.bpm;
        }
        return std::max(1.0, bpm);
    }
    double msOf(const Frac& length, const Frac& at) const { return length.value() * 60000.0 / bpmAt(at); }
    Frac lasting(double ms, const Frac& at) const { return onGrid(Frac(qint64(std::llround(ms * bpmAt(at) / 60000.0 * kGrid)), kGrid)); }
    bool tempoAt(const Frac& t) const { return std::any_of(m_tempos.begin(), m_tempos.end(), [&](const Beat& b) { return b.at == t; }); }
    void addTempo(const Frac& at, double bpm) {
        const auto it = std::upper_bound(m_tempos.begin(), m_tempos.end(), at, [](const Frac& t, const Beat& b) { return t < b.at; });
        m_tempos.insert(it, Beat{at, std::clamp(bpm, 4.0, 400.0), QStringLiteral("score")});
    }

    void bend(const RawRange& r) {
        const Frac from = m_starts.value(r.fromMeasure) + r.from, to = m_starts.value(r.toMeasure) + r.to;
        const Frac length = to - from;
        if (length.num <= 0 || r.factor <= 0) return;
        const double base = bpmAt(from);
        const int pieces = std::clamp(int(std::ceil(length.value() * 2)), 2, 48);
        const bool followed = tempoAt(to);
        for (int k = 0; k < pieces; ++k) addTempo(from + length * Frac(k, pieces), base * (1 + (r.factor - 1) * (k + 0.5) / pieces));
        if (!followed) addTempo(to, base * r.factor);
    }

    void hold(const RawRange& r) {
        if (r.factor <= 0 || std::abs(r.factor - 1) < 0.01) return;
        const Frac from = m_starts.value(r.fromMeasure) + r.from;
        Frac to = m_starts.value(r.fromMeasure + 1);
        for (const Sound& s : std::as_const(m_sounds)) if (from < s.start && s.start < to) to = s.start;
        for (const Rest& s : std::as_const(m_score->rests)) {
            const Frac at = m_starts.value(s.measure) + s.offset;
            if (from < at && at < to) to = at;
        }
        if (!(from < to)) return;
        const double base = bpmAt(from);
        const bool followed = tempoAt(to);
        addTempo(from, base / r.factor);
        if (!followed) addTempo(to, base);
    }

    void breathe(const RawPause& r) {
        const Frac at = m_starts.value(r.measure) + r.offset, gap = r.seconds > 1.5 ? Frac(1, 4) : Frac(1, 8);
        if (std::any_of(m_gaps.begin(), m_gaps.end(), [&](const Frac& g) { return g == at; }) || at < gap) return;
        m_gaps << at;
        const Frac from = at - gap;
        const double base = bpmAt(from);
        const bool followed = tempoAt(at);
        addTempo(from, gap.value() * 60 / (gap.value() * 60 / base + std::min(r.seconds, 10.0)));
        if (!followed) addTempo(at, base);
        for (Sound& s : m_sounds) if (s.start < from && s.end == at) s.end = from;
    }

    void swing() {
        if (m_raw.swings.isEmpty()) return;
        QVector<RawSwing> marks = m_raw.swings;
        auto at = [&](const RawSwing& s) { return m_starts.value(s.measure) + s.offset; };
        std::stable_sort(marks.begin(), marks.end(), [&](const RawSwing& a, const RawSwing& b) { return at(a) < at(b); });
        auto later = [&](const Frac& t) {
            const RawSwing* now = nullptr;
            for (const RawSwing& s : std::as_const(marks)) if (at(s) <= t) now = &s;
            if (!now || now->percent <= 50 || now->percent >= 100 || now->unit.num <= 0) return Frac();
            const Frac pair = now->unit * Frac(2), in = t - m_starts[measureOf(t)], turns = in / pair;
            if (in - pair * Frac(turns.num / turns.den) != now->unit) return Frac();
            return onGrid(pair * Frac(now->percent, 100) - now->unit);
        };
        for (Sound& s : m_sounds) {
            if (s.note.grace) continue;
            s.start += later(s.start);
            s.end += later(s.end);
        }
    }

    Note neighbour(const Note& of, int way, const RawGroup& g) const {
        static const QString steps = QStringLiteral("CDEFGAB");
        Note n = of;
        int k = int(steps.indexOf(of.step)) + way;
        if (k < 0) { k += 7; --n.octave; }
        else if (k > 6) { k -= 7; ++n.octave; }
        n.step = steps.at(k);
        n.accidental = kNoAccidental;
        const int size = way > 0 ? g.aboveSize : g.belowSize, sign = way > 0 ? g.above : g.below;
        if (size > 0) {
            n.midi = of.midi + way * size;
            n.alter = n.midi - midiOf(n.step, 0, n.octave);
            if (std::abs(n.alter) > 2) spell(n.midi, m_score->measures.value(of.measure).fifths, &n.step, &n.alter, &n.octave);
            return n;
        }
        n.alter = keyAlter(n.step, m_score->measures.value(of.measure).fifths);
        Frac latest(-1);
        for (const Note& other : m_score->notes) {
            if (other.measure > of.measure) break;
            if (other.measure != of.measure || other.staff != of.staff || other.step != n.step || other.octave != n.octave) continue;
            if (of.offset < other.offset || other.offset < latest) continue;
            latest = other.offset;
            n.alter = other.alter;
        }
        if (sign != kNoAccidental) n.alter = sign;
        n.midi = midiOf(n.step, n.alter, n.octave);
        return n;
    }

    void piece(const Sound& from, const Note& pitch, const Frac& start, const Frac& end) {
        Sound s = from;
        s.note.step = pitch.step;
        s.note.alter = pitch.alter;
        s.note.octave = pitch.octave;
        s.note.midi = pitch.midi;
        s.note.accidental = kNoAccidental;
        s.note.id = m_score->nextId++;
        s.note.tieParts = 1;
        s.start = start;
        s.end = end;
        m_more << s;
    }

    void ornament(int index, const RawGroup& g) {
        const Sound s = m_sounds[index];
        const Frac total = s.end - s.start;
        Frac unit(1, 8);
        while (msOf(unit, s.start) > kSlowMs) unit = unit * Frac(1, 2);
        while (msOf(unit, s.start) < kQuickMs) unit = unit * Frac(2);
        const Note up = neighbour(s.note, 1, g), down = neighbour(s.note, -1, g);
        QVector<Note> line;
        switch (g.figure) {
        case Figure::Trill: {
            const Frac turns = total / unit;
            qint64 count = std::clamp<qint64>(turns.num / turns.den, 3, 2001);
            if (count % 2 == 0) --count;
            for (qint64 k = 0; k < count; ++k) line << (k % 2 ? up : s.note);
            break;
        }
        case Figure::UpperMordent: line = {s.note, up, s.note}; break;
        case Figure::LowerMordent: line = {s.note, down, s.note}; break;
        case Figure::LongMordent: line = {s.note, up, s.note, up, s.note}; break;
        case Figure::Turn: line = {up, s.note, down, s.note}; break;
        case Figure::InvertedTurn: line = {down, s.note, up, s.note}; break;
        case Figure::None: return;
        }
        const int count = int(line.size());
        if (total < unit * Frac(count)) unit = onGrid(total * Frac(1, count));
        if (msOf(unit, s.start) < 20 || total < unit * Frac(count)) return;
        for (int k = 0; k < count; ++k) {
            const Frac from = s.start + unit * Frac(k), to = k == count - 1 ? s.end : from + unit;
            if (k) { piece(s, line[k], from, to); continue; }
            m_sounds[index].end = to;
            Note& first = m_sounds[index].note;
            first.step = line[0].step;
            first.alter = line[0].alter;
            first.octave = line[0].octave;
            first.midi = line[0].midi;
        }
    }

    void tremolo(int g) {
        const RawGroup& c = m_groups[g];
        const bool two = c.partner >= 0 && c.partner < m_groups.size();
        const QVector<int> first = m_members[g], second = two ? m_members[c.partner] : QVector<int>();
        if (first.isEmpty() || (two && second.isEmpty()) || c.written.num <= 0 || c.duration.num <= 0) return;
        const Frac stroke(1, qint64(1) << std::clamp(c.strokes + c.hooks, 1, 8));
        const Frac start = m_sounds[first.first()].start;
        Frac end = m_sounds[(two ? second : first).first()].end;
        for (int i : two ? second : first) end = std::max(end, m_sounds[i].end);
        const Frac each = stroke * c.duration / c.written;
        qint64 count = std::llround(((end - start) / each).value());
        while (count > 1 && msOf((end - start) * Frac(1, count), start) < kStrokeMs) count = (count + 1) / 2;
        if (two && count % 2) ++count;
        if (count < 2 || count > 4096) return;
        const Frac step = (end - start) * Frac(1, count);
        for (const bool other : {false, true}) {
            for (int i : other ? second : first) {
                const Sound s = m_sounds[i];
                for (qint64 k = other ? 1 : 0; k < count; k += two ? 2 : 1) {
                    const Frac from = start + step * Frac(k);
                    if (!two && !(from < s.end)) break;
                    if (k > (other ? 1 : 0)) { piece(s, s.note, from, from + step); continue; }
                    m_sounds[i].start = from;
                    m_sounds[i].end = from + step;
                }
            }
        }
    }

    void play(int g) {
        const RawGroup c = m_groups[g];
        const QVector<int> own = m_members[g];
        const Frac at = own.isEmpty() ? whereOf(c) : m_sounds[own.first()].start;
        if (const QVector<int> before = m_before[g]; !before.isEmpty()) {
            QVector<Frac> lengths;
            Frac all;
            const Frac half = c.duration * Frac(1, 2);
            const bool leaning = before.size() == 1 && m_groups[before.first()].grace == Grace::Long && c.figure == Figure::None;
            const int dots = own.isEmpty() ? 0 : m_sounds[own.first()].note.dots;
            for (int k : before) {
                Q_UNUSED(k);
                lengths << (leaning ? c.duration * (dots == 1 ? Frac(2, 3) : dots == 2 ? Frac(4, 7) : Frac(1, 2)) : lasting(kGraceMs, at));
                all += lengths.last();
            }
            if (!leaning && half < all) {
                for (Frac& length : lengths) length = onGrid(half * Frac(1, lengths.size()));
                all = lengths.first() * Frac(lengths.size());
            }
            Frac t = at;
            for (int k = 0; k < before.size(); ++k) {
                for (int i : m_members[before[k]]) {
                    m_sounds[i].start = t;
                    if (m_sounds[i].note.tieParts < 2 || m_sounds[i].end < t + lengths[k]) m_sounds[i].end = t + lengths[k];
                }
                t += lengths[k];
            }
            for (int i : own) if (t < m_sounds[i].end) m_sounds[i].start = t;
        }
        if (own.isEmpty()) return;
        if (const QVector<int> after = m_after[g]; !after.isEmpty()) {
            const Frac end = m_sounds[own.first()].end, room = (end - m_sounds[own.first()].start) * Frac(1, 2);
            Frac each = Frac(1, 4);
            for (int k : after) each = std::min(each, m_groups[k].duration);
            if (room < each * Frac(after.size())) each = onGrid(room * Frac(1, after.size()));
            Frac t = end - each * Frac(after.size());
            for (int i : own) m_sounds[i].end = std::min(m_sounds[i].end, t);
            for (int k : after) {
                for (int i : m_members[k]) {
                    m_sounds[i].start = t;
                    m_sounds[i].end = t + each;
                }
                t += each;
            }
        }
        if (c.roll) roll(g, c);
        if (c.strokes > 0) tremolo(g);
        else if (c.figure != Figure::None)
            ornament(*std::max_element(own.begin(), own.end(), [&](int a, int b) { return m_sounds[a].note.midi < m_sounds[b].note.midi; }), c);
        else if (c.gate < 1)
            for (int i : own)
                if (Sound& s = m_sounds[i]; s.note.tieParts == 1) s.end = s.start + onGrid((s.end - s.start) * Frac(qint64(std::lround(c.gate * 100)), 100));
    }

    void roll(int g, const RawGroup& c) {
        QVector<int> all = m_members[g];
        for (int k = 0; k < m_groups.size() && c.rollStaves > 1; ++k) {
            const RawGroup& o = m_groups[k];
            if (k == g || o.grace != Grace::None || o.measure != c.measure || o.offset != c.offset || o.staff < c.staff || o.staff >= c.staff + c.rollStaves) continue;
            all += m_members[k];
        }
        if (all.size() < 2) return;
        std::stable_sort(all.begin(), all.end(), [&](int a, int b) {
            return c.roll > 0 ? m_sounds[a].note.midi < m_sounds[b].note.midi : m_sounds[a].note.midi > m_sounds[b].note.midi;
        });
        Frac shortest = m_sounds[all.first()].end - m_sounds[all.first()].start;
        for (int i : all) shortest = std::min(shortest, m_sounds[i].end - m_sounds[i].start);
        const Frac gap = std::min(lasting(kRollMs, m_sounds[all.first()].start), onGrid(shortest * Frac(1, 2 * (all.size() - 1))));
        for (int k = 1; k < all.size(); ++k)
            if (Sound& s = m_sounds[all[k]]; s.start + gap * Frac(k) < s.end) s.start += gap * Frac(k);
    }

    void write() {
        m_score->notes.clear();
        for (const QVector<Sound>* list : {&m_sounds, &m_more})
            for (const Sound& s : *list) {
                Note n = s.note;
                n.measure = measureOf(s.start);
                n.offset = s.start - m_starts[n.measure];
                const Frac length = s.start < s.end ? s.end - s.start : Frac(1, kGrid);
                if (length != n.duration) {
                    n.duration = length;
                    if (!noteValue(length, &n.type, &n.dots)) { n.type.clear(); n.dots = 0; }
                }
                m_score->notes << n;
            }
        m_score->sort();
        m_score->tempos.clear();
        for (const Beat& b : std::as_const(m_tempos)) {
            const int m = measureOf(b.at);
            const Tempo t{m, b.at - m_starts[m], b.bpm, b.source};
            if (!m_score->tempos.isEmpty() && m_score->tempos.last().measure == t.measure && m_score->tempos.last().offset == t.offset) m_score->tempos.last() = t;
            else m_score->tempos << t;
        }
    }
};
}

void playFigures(Score* score, const RawScore& raw, const QHash<int, int>& groupOf) {
    if (!score->measures.isEmpty()) Player(score, raw, groupOf).play();
}

}
