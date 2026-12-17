#include "ScoreCheck.h"
#include "MusicXml.h"
#include "ScoreEdit.h"

#include <QHash>
#include <QMap>
#include <algorithm>
#include <cmath>

namespace Transcribe {

namespace {
int diatonic(QChar step, int octave) { return QStringLiteral("CDEFGAB").indexOf(step) + 7 * octave; }

QString nameOf(int midi, int fifths) {
    Note n;
    spell(midi, fifths, &n.step, &n.alter, &n.octave);
    return n.name();
}

double medianOf(QVector<double> v) {
    if (v.isEmpty()) return 0;
    std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
    return v[v.size() / 2];
}

// "beat 2", "beat 2.5" — in the measure's own beats.
QString beatText(const Measure& m, const Frac& offset) {
    const double beat = (offset * Frac(m.beatType, 4)).value() + 1;
    QString t = QString::number(beat, 'f', 2);
    while (t.endsWith(QLatin1Char('0'))) t.chop(1);
    if (t.endsWith(QLatin1Char('.'))) t.chop(1);
    return QStringLiteral("beat %1").arg(t);
}

QString staffText(int staff) { return staff == 1 ? QStringLiteral("upper staff") : staff == 2 ? QStringLiteral("lower staff") : QStringLiteral("staff %1").arg(staff); }

// What sounds on the note's letter at its moment: the last sign before it on the staff, else the key.
int contextAlter(const Score& s, int measure, int staff, QChar step, int octave, const Frac& offset) {
    int alter = keyAlter(step, s.measures.value(measure).fifths);
    Frac at(-1);
    for (const Note& o : s.notes) {
        if (o.measure != measure || o.staff != staff || o.accidental == kNoAccidental || o.step != step || o.octave != octave || offset < o.offset) continue;
        if (at <= o.offset) { at = o.offset; alter = o.accidental; }
    }
    return alter;
}

struct Moment { Frac offset; double x = 0; QVector<int> notes; };

class Checker {
public:
    Checker(const Score& score, const Score* read) : s(score), m_read(read && read->measures.size() == score.measures.size() ? read : nullptr) {
        m_byMeasure.resize(s.measures.size());
        for (int i = 0; i < s.notes.size(); ++i)
            if (s.notes[i].measure >= 0 && s.notes[i].measure < s.measures.size() && !s.notes[i].grace) m_byMeasure[s.notes[i].measure] << i;
    }

    QVector<Finding> run() {
        for (int m = 0; m < s.measures.size(); ++m) {
            if (!order(m)) rhythm(m);
            impossibleSeconds(m);
            columns(m);
            missing(m);
            signs(m);
        }
        passages();
        QVector<Finding> out = m_out;
        std::stable_sort(out.begin(), out.end(), [](const Finding& a, const Finding& b) { return a.measure != b.measure ? a.measure < b.measure : a.offset < b.offset; });
        for (int i = 0; i < out.size(); ++i) out[i].id = i + 1;
        return out;
    }

private:
    static bool printed(const Note& n) { return n.page >= 0 && !n.box.isNull(); }
    static double centerX(const Note& n) { return n.box.center().x(); }
    bool free(int i) const { const Note& n = s.notes[i]; return !n.edited && !n.added && !m_settled.contains(n.id); }

    // How wide a note head is in this measure, as a share of the page.
    double headWidth(int m) const {
        QVector<double> w;
        for (int i : m_byMeasure[m]) if (printed(s.notes[i])) w << s.notes[i].box.width();
        return medianOf(w);
    }

    QVector<Moment> moments(int m, int staff = 0) const {
        QMap<double, Moment> by;
        for (int i : m_byMeasure[m]) {
            const Note& n = s.notes[i];
            if (staff && n.staff != staff) continue;
            Moment& x = by[n.offset.value()];
            x.offset = n.offset;
            x.notes << i;
        }
        QVector<Moment> out;
        for (Moment x : by) {
            QVector<double> xs;
            for (int i : x.notes) if (printed(s.notes[i])) xs << centerX(s.notes[i]);
            x.x = xs.isEmpty() ? -1 : medianOf(xs);
            out << x;
        }
        return out;
    }

    Finding at(Finding::Kind kind, int m, const Note& n) const {
        Finding f;
        f.kind = kind;
        f.measure = m;
        f.staff = n.staff;
        f.offset = n.offset;
        f.page = n.page;
        f.box = n.box;
        return f;
    }

    static Finding::Change change(const Note& n, Finding::Change::Do what) {
        Finding::Change c;
        c.what = what;
        c.id = n.id;
        c.midi = c.wasMidi = n.midi;
        c.measure = n.measure;
        c.staff = n.staff;
        c.offset = c.wasOffset = n.offset;
        c.duration = c.wasDuration = n.duration;
        return c;
    }

    void settle(const Finding& f) { for (const Finding::Change& c : f.changes) if (c.id) m_settled.insert(c.id); }
    QString where(int m) const { return QStringLiteral("measure %1").arg(s.measures[m].number); }

    // What a head left out sounds: the sign before it, one before it on the same line, else the context's.
    int soundOf(const LooseHead& h, int m, const Frac& when) const {
        const int alter = h.accidental != kNoAccidental ? h.accidental : contextAlter(s, m, h.staff, h.step, h.octave, when);
        return midiOf(h.step, alter, h.octave);
    }

    // ---- A measure read out of order: its columns of heads, left to right as they're printed, fill it
    // exactly — but a note printed later sounds earlier, or a whole column was left out of the rhythm.
    bool order(int m) {
        const Measure& meas = s.measures[m];
        const double hw = headWidth(m);
        if (hw <= 0 || meas.implicit || m_byMeasure[m].isEmpty()) return false;
        const QVector<LooseHead>& heads = m_read ? m_read->measures[m].loose : meas.loose;
        struct Head { double x; int note; const LooseHead* loose; };
        QVector<Head> all;
        int page = -1;
        for (int i : m_byMeasure[m]) {
            if (!printed(s.notes[i]) || !free(i) || s.notes[i].staff > 2) return false;
            page = s.notes[i].page;
            all << Head{centerX(s.notes[i]), i, nullptr};
        }
        for (const LooseHead& h : heads) {
            if (h.step.isNull() || h.staff < 1 || h.staff > 2 || h.box.isNull()) return false;
            all << Head{h.box.center().x(), -1, &h};
        }
        std::sort(all.begin(), all.end(), [](const Head& a, const Head& b) { return a.x < b.x; });
        QVector<int> sounds;
        // The columns. (A step in a chord puts a head beside the others: up to one head's width.)
        QVector<QVector<Head>> cols;
        for (const Head& h : all) {
            if (cols.isEmpty() || h.x - cols.last().last().x > 1.15 * hw) cols << QVector<Head>{};
            cols.last() << h;
        }
        if (cols.size() < 2) return false;
        // How long each lasts until the next: its shortest note. Where the engine left the whole column
        // out, its heads' kind says (and, for the only one, what the others leave it: dotted, or shorter).
        struct Step { Frac length; bool known = true; };
        auto stepOf = [&](const QVector<Head>& c) {
            Step s1{Frac(1000), false};
            for (const Head& h : c) {
                if (h.note >= 0) { s1.length = std::min(s1.length, s.notes[h.note].duration); s1.known = true; }
                else if (h.loose->kind) s1.length = std::min(s1.length, h.loose->kind == 2 ? Frac(4) : Frac(2));
            }
            if (s1.length == Frac(1000)) s1.length = Frac(1);   // filled heads: a quarter, or shorter
            return s1;
        };
        bool guessed = false;
        auto fill = [&](const QVector<QVector<Head>>& c, QVector<Step>* steps) {
            steps->clear();
            Frac sum;
            int open = -1, opens = 0;
            for (int k = 0; k < c.size(); ++k) {
                steps->append(stepOf(c[k]));
                if (!(Frac() < steps->last().length)) return false;
                if (!steps->last().known) { open = k; ++opens; }
                sum += steps->last().length;
            }
            guessed = false;
            if (sum == meas.expected) {
                for (int k = 0; k < c.size(); ++k) guessed |= !steps->at(k).known && steps->at(k).length == Frac(1);
                return true;
            }
            if (opens != 1) return false;
            Step& o = (*steps)[open];
            const Frac rest = meas.expected - (sum - o.length);
            const bool filled = o.length == Frac(1);
            bool can = rest == o.length * Frac(3, 2);
            if (filled) for (const Frac& v : {Frac(1, 4), Frac(1, 2), Frac(3, 4)}) can |= rest == v;
            if (!can) return false;
            o.length = rest;
            guessed = true;
            return true;
        };
        QVector<Step> steps;
        int dropped = -1;
        if (!fill(cols, &steps)) {
            // Too much in it: a lone head close before a chord, where the chord's sharps, flats and
            // naturals are printed, may be one of those.
            double worst = 2;
            int at = -1;
            for (int k = 0; k + 1 < cols.size(); ++k) {
                if (cols[k].size() != 1 || cols[k].first().note < 0 || cols[k + 1].size() < 2) continue;
                const Note& n = s.notes[cols[k].first().note];
                bool chord = false;
                double clear = 0;
                for (const Head& h : cols[k + 1]) if (h.note >= 0 && s.notes[h.note].staff == n.staff) { chord = true; clear = std::max(clear, s.notes[h.note].engineScore); }
                if (!chord || cols[k + 1].first().x - cols[k].first().x > 2.0 * hw || n.accidental != kNoAccidental || n.engineScore < 0 || n.engineScore >= clear) continue;
                if (n.engineScore < worst) { worst = n.engineScore; at = k; }
            }
            if (at < 0) return false;
            QVector<QVector<Head>> rest = cols;
            rest.removeAt(at);
            if (!fill(rest, &steps)) return false;
            dropped = cols[at].first().note;
            cols = rest;
        }
        bool inverted = false, leftOut = false, sureStaff = true;
        Frac latest(-1);
        for (const auto& c : cols) {
            Frac first(1000), last(-1);
            for (const Head& h : c) if (h.note >= 0) { first = std::min(first, s.notes[h.note].offset); last = std::max(last, s.notes[h.note].offset); }
            if (last < Frac()) { leftOut = true; continue; }
            inverted |= first < latest;
            latest = std::max(latest, last);
        }
        if (!inverted && !leftOut) return false;
        QVector<Frac> starts;
        Frac at;
        QStringList beats;
        for (const Step& x : steps) {
            starts << at;
            at += x.length;
            beats << QString::number((x.length * Frac(meas.beatType, 4)).value(), 'g', 4);
        }
        Finding f;
        double grades = 0;
        int moved = 0, added = 0;
        for (int k = 0; k < cols.size(); ++k) {
            QSet<int> sounding;
            for (const Head& h : cols[k]) {
                if (h.note < 0) continue;
                const Note& n = s.notes[h.note];
                sounding.insert(n.midi);
                if (n.offset == starts[k]) continue;
                if (meas.expected < starts[k] + n.duration) return false;
                Finding::Change c = change(n, Finding::Change::Do::Move);
                c.offset = starts[k];
                f.changes << c;
                f.box = f.box.isNull() ? n.box : f.box.united(n.box);
                ++moved;
            }
            for (const Head& h : cols[k]) {
                if (!h.loose) continue;
                const int midi = soundOf(*h.loose, m, starts[k]);
                if (midi < 21 || midi > 108 || sounding.contains(midi)) continue;
                sounding.insert(midi);
                Finding::Change c;
                c.what = Finding::Change::Do::Add;
                c.midi = midi;
                c.measure = m;
                c.staff = h.loose->staff;
                c.offset = starts[k];
                c.duration = std::min(!steps[k].known || !h.loose->kind ? steps[k].length : h.loose->kind == 2 ? Frac(4) : Frac(2), meas.expected - starts[k]);
                f.changes << c;
                f.box = f.box.isNull() ? h.loose->box : f.box.united(h.loose->box);
                sounds << midi;
                grades += std::max(0.0, h.loose->grade);
                sureStaff &= h.loose->sureStaff;
                ++added;
            }
        }
        if (f.changes.isEmpty()) return false;
        QStringList names;
        std::sort(sounds.begin(), sounds.end());
        for (int midi : sounds) names << nameOf(midi, meas.fifths);
        if (dropped >= 0) {
            const Note& n = s.notes[dropped];
            f.changes.prepend(change(n, Finding::Change::Do::Remove));
            f.box = f.box.united(n.box);
            m_settled.insert(n.id);
        }
        if (meas.length != meas.expected) {
            Finding::Change c;
            c.what = Finding::Change::Do::Length;
            c.measure = m;
            c.duration = meas.expected;
            c.wasDuration = meas.length;
            f.changes << c;
        }
        f.kind = moved ? Finding::Kind::Rhythm : Finding::Kind::Missing;
        f.wholeMeasure = true;
        f.measure = m;
        f.staff = f.changes.first().staff;
        f.offset = f.changes.first().offset;
        f.page = page;
        f.sure = std::clamp(0.84 + (added ? 0.3 * (grades / added - 0.75) : 0.0) - (guessed ? 0.18 : 0.0) - (dropped >= 0 ? 0.08 : 0.0) - (sureStaff ? 0.0 : 0.16), 0.3, 0.94);
        auto count = [](int n) { return n == 1 ? QStringLiteral("1 note") : QStringLiteral("%1 notes").arg(n); };
        f.title = dropped >= 0 || inverted ? QStringLiteral("%1 was misread").arg(where(m))
                  : added ? QStringLiteral("%1 %2 missing in %3").arg(count(added), added == 1 ? QStringLiteral("is") : QStringLiteral("are"), where(m))
                          : QStringLiteral("%1 was read out of order").arg(where(m));
        f.title[0] = f.title[0].toUpper();
        const QString stray = dropped >= 0 ? s.notes[dropped].name() : QString();
        QStringList did;
        if (moved) did << QStringLiteral("has %1 at other beats").arg(count(moved));
        if (added) did << QStringLiteral("left %1 out").arg(count(added));
        f.why = QStringLiteral("As printed, its %1 columns of notes fill the measure exactly (%2 beats), but the recognizer %3.")
                    .arg(cols.size()).arg(beats.join(QStringLiteral(" + ")), did.join(QStringLiteral(" and ")));
        if (dropped >= 0) f.why += QStringLiteral(" The %1 it read before them stands where the chord's sharps, flats and naturals are printed.").arg(stray);
        QStringList todo;
        if (dropped >= 0) todo << QStringLiteral("remove that %1").arg(stray);
        if (moved) todo << QStringLiteral("move %1 to where %2 printed").arg(count(moved), moved == 1 ? QStringLiteral("it's") : QStringLiteral("they're"));
        if (added) todo << QStringLiteral("add %1").arg(names.join(QStringLiteral(", ")));
        f.fix = todo.size() < 3 ? todo.join(QStringLiteral(" and ")) : QStringLiteral("%1, %2, and %3").arg(todo[0], todo[1], todo[2]);
        f.fix[0] = f.fix[0].toUpper();
        m_fixed.insert(m);
        m_out << f;
        return true;
    }

    // ---- Note heads the recognizer saw but left out of the music.
    void missing(int m) {
        if (m_fixed.contains(m) && std::any_of(m_out.cbegin(), m_out.cend(), [m](const Finding& f) { return f.measure == m && f.wholeMeasure; })) return;
        const Measure& meas = s.measures[m];
        const QVector<LooseHead>& heads = m_read ? m_read->measures[m].loose : meas.loose;
        if (heads.isEmpty()) return;
        const double hw = headWidth(m);
        if (hw <= 0) return;
        const Frac length = Frac() < meas.length ? meas.length : meas.expected;
        const QVector<Moment> all = moments(m);
        QVector<QPair<Frac, int>> added;
        for (const LooseHead& h : heads) {
            if (h.step.isNull() || h.staff < 1 || h.staff > 2) continue;
            const double x = h.box.center().x();
            // Its moment: the column it's printed in, else between the two it stands between.
            const Moment *column = nullptr, *before = nullptr, *after = nullptr;
            double off = 1e9;
            for (const Moment& t : all) {
                if (t.x < 0) continue;
                if (std::abs(t.x - x) < off) { off = std::abs(t.x - x); column = &t; }
                if (t.x < x) before = &t;
                else if (!after) after = &t;
            }
            Frac when;
            const bool aligned = column && off <= 0.6 * hw;
            if (aligned) when = column->offset;
            else {
                const Frac from = before ? before->offset : Frac(), to = after ? after->offset : length;
                const double left = before ? before->x : meas.box.left(), right = after ? after->x : meas.box.right();
                if (!(from < to) || right - left < 1e-6) continue;
                const double share = (x - left) / (right - left);
                Frac best(1, 2);
                for (const Frac& c : {Frac(1, 4), Frac(1, 3), Frac(2, 3), Frac(3, 4)}) if (std::abs(c.value() - share) < std::abs(best.value() - share)) best = c;
                when = before ? from + (to - from) * best : Frac();
            }
            if (!(when < length)) continue;
            const int midi = soundOf(h, m, when);
            if (midi < 21 || midi > 108) continue;
            bool there = false;
            for (int i : m_byMeasure[m]) there |= s.notes[i].midi == midi && s.notes[i].offset == when;
            there |= added.contains(qMakePair(when, midi));
            if (there) continue;
            // As long as its head's kind and the next note on its staff allow, or as the chord it joins.
            Frac next = length, chord;
            for (int i : m_byMeasure[m]) {
                const Note& n = s.notes[i];
                if (n.staff != h.staff) continue;
                if (when < n.offset && n.offset < next) next = n.offset;
                if (n.offset == when && (chord == Frac() || n.duration < chord)) chord = n.duration;
            }
            const Frac written = h.kind == 2 ? Frac(4) : h.kind == 1 ? Frac(2) : Frac(1);
            Frac lasts = chord != Frac() ? chord : h.kind ? written : std::min(written, next - when);
            lasts = std::min(lasts, length - when);
            if (!(Frac() < lasts)) continue;
            Finding f;
            f.kind = Finding::Kind::Missing;
            f.measure = m;
            f.staff = h.staff;
            f.offset = when;
            f.page = h.page;
            f.box = h.box;
            f.sure = std::clamp((aligned ? 0.74 : 0.48) + 0.3 * (std::max(0.0, h.grade) - 0.6) + (h.sureStaff ? 0.0 : -0.15), 0.3, 0.96);
            const QString name = nameOf(midi, meas.fifths);
            f.title = QStringLiteral("%1 is missing in %2").arg(name, where(m));
            f.why = QStringLiteral("Its head is printed on the %1, but the recognizer couldn't fit it into the rhythm. %2").arg(staffText(h.staff),
                aligned ? QStringLiteral("It stands in one column with the notes at %1.").arg(beatText(meas, when))
                        : QStringLiteral("It stands between two notes, about %1.").arg(beatText(meas, when)));
            f.fix = QStringLiteral("Add %1 at %2").arg(name, beatText(meas, when));
            Finding::Change c;
            c.what = Finding::Change::Do::Add;
            c.midi = midi;
            c.measure = m;
            c.staff = h.staff;
            c.offset = when;
            c.duration = lasts;
            f.changes << c;
            m_out << f;
            added << qMakePair(when, midi);
        }
    }

    // ---- Two heads a step apart in one column: the stem keeps real ones apart.
    void impossibleSeconds(int m) {
        const double hw = headWidth(m);
        if (hw <= 0) return;
        const QVector<int>& ids = m_byMeasure[m];
        for (int a = 0; a < ids.size(); ++a)
            for (int b = a + 1; b < ids.size(); ++b) {
                const Note &x = s.notes[ids[a]], &y = s.notes[ids[b]];
                if (x.staff != y.staff || x.offset != y.offset || !printed(x) || !printed(y) || !free(ids[a]) || !free(ids[b])) continue;
                if (std::abs(diatonic(x.step, x.octave) - diatonic(y.step, y.octave)) > 1 || x.midi == y.midi) continue;
                if (std::abs(centerX(x) - centerX(y)) > 0.3 * hw || x.engineScore < 0 || y.engineScore < 0) continue;
                const bool first = x.engineScore < y.engineScore;
                const Note &wrong = first ? x : y, &right = first ? y : x;
                const double apart = right.engineScore - wrong.engineScore;
                if (apart < 0.04) continue;
                Finding f = at(Finding::Kind::Extra, m, wrong);
                f.sure = std::clamp(0.62 + 1.2 * apart, 0.4, 0.95);
                f.title = QStringLiteral("%1 in %2 is probably not a note").arg(wrong.name(), where(m));
                f.why = QStringLiteral("It was read in the very same place as %1. Notes a step apart are printed side by side, so only one can be there, and %1 was read more clearly.").arg(right.name());
                f.fix = QStringLiteral("Remove %1").arg(wrong.name());
                f.changes << change(wrong, Finding::Change::Do::Remove);
                settle(f);
                m_out << f;
            }
    }

    // ---- Notes printed in one column, written at different moments.
    void columns(int m) {
        const double hw = headWidth(m);
        if (hw <= 0 || m_fixed.contains(m)) return;
        const Measure& meas = s.measures[m];
        const QVector<Moment> all = moments(m);
        for (int k = 0; k + 1 < all.size(); ++k) {
            const Moment &a = all[k], &b = all[k + 1];
            if (a.x < 0 || b.x < 0 || b.x - a.x > 0.3 * hw || b.x - a.x < -0.6 * hw) continue;
            // The one that moves: the fewer notes; alike, the one out of step with the beat.
            const bool moveB = a.notes.size() != b.notes.size() ? b.notes.size() < a.notes.size() : b.offset.den >= a.offset.den;
            const Moment &from = moveB ? b : a, &to = moveB ? a : b;
            bool can = true, sameStaff = false;
            QStringList names;
            for (int i : from.notes) {
                can &= free(i) && printed(s.notes[i]) && std::abs(centerX(s.notes[i]) - to.x) < 0.6 * hw;
                names << s.notes[i].name();
                for (int j : to.notes) { can &= s.notes[j].midi != s.notes[i].midi; sameStaff |= s.notes[j].staff == s.notes[i].staff; }
            }
            if (!can) continue;
            Finding f = at(Finding::Kind::Timing, m, s.notes[from.notes.first()]);
            f.sure = std::clamp(0.66 + (from.notes.size() < to.notes.size() ? 0.06 : 0.0) + (std::abs(b.x - a.x) < 0.12 * hw ? 0.06 : 0.0) - (sameStaff ? 0.0 : 0.04), 0.3, 0.9);
            f.title = QStringLiteral("%1 in %2 probably belongs to the notes at %3").arg(names.join(QStringLiteral(", ")), where(m), beatText(meas, to.offset));
            f.why = QStringLiteral("They're printed in one column, so they sound together, but this was read at %1.").arg(beatText(meas, from.offset));
            f.fix = QStringLiteral("Move to %1").arg(beatText(meas, to.offset));
            for (int i : from.notes) {
                Finding::Change c = change(s.notes[i], Finding::Change::Do::Move);
                c.offset = to.offset;
                f.changes << c;
            }
            settle(f);
            m_out << f;
        }
    }

    // ---- The dot or triplet that makes a measure add up.
    struct Group { Frac offset, duration; QVector<int> notes; double x = -1; };
    QVector<Group> voice(int m, int staff, int v) const {
        QVector<Group> out;
        for (const Moment& t : moments(m, staff)) {
            Group g;
            g.offset = t.offset;
            QVector<double> xs;
            for (int i : t.notes) {
                const Note& n = s.notes[i];
                if (n.voice != v) continue;
                g.notes << i;
                g.duration = std::max(g.duration, n.duration);
                if (printed(n)) xs << centerX(n);
            }
            if (g.notes.isEmpty()) continue;
            if (!xs.isEmpty()) g.x = medianOf(xs);
            out << g;
        }
        return out;
    }

    // How well a voice, with its groups at `offsets`, lines up with every other note printed in its columns.
    int lineUp(int m, int staff, int v, const QVector<Group>& groups, const QVector<Frac>& offsets, double hw) const {
        int score = 0;
        for (int g = 0; g < groups.size(); ++g) {
            if (groups[g].x < 0) continue;
            for (int i : m_byMeasure[m]) {
                const Note& n = s.notes[i];
                if ((n.staff == staff && n.voice == v) || !printed(n)) continue;
                const bool column = std::abs(centerX(n) - groups[g].x) < 0.4 * hw;
                if (column) score += n.offset == offsets[g] ? 1 : -1;
                else if (n.offset == offsets[g] && std::abs(centerX(n) - groups[g].x) > 1.3 * hw) --score;
            }
        }
        return score;
    }

    void rhythm(int m) {
        const Measure& meas = s.measures[m];
        if (meas.implicit || meas.length == meas.expected || m_byMeasure[m].isEmpty()) return;
        if (meas.length < meas.expected && (m == 0 || m == s.measures.size() - 1)) return;   // a pickup, a closing part-measure
        const bool tooLong = meas.expected < meas.length;
        const Frac off = tooLong ? meas.length - meas.expected : meas.expected - meas.length;
        const double hw = headWidth(m);
        struct Fix { int staff = 1, voice = 1; QVector<Group> groups; QVector<Frac> offsets, durations; QString title, fix; int at = 0; int better = 0; double grade = 1; };
        QVector<Fix> fixes;
        for (int staff = 1; staff <= 2; ++staff) {
            QSet<int> voices;
            for (int i : m_byMeasure[m]) if (s.notes[i].staff == staff) voices.insert(s.notes[i].voice);
            for (int v : voices) {
                const QVector<Group> groups = voice(m, staff, v);
                if (groups.isEmpty()) continue;
                const Frac end = groups.last().offset + groups.last().duration;
                // Only a voice that itself runs past the bar line (or stops as short of it as the measure does).
                if (end != meas.length) continue;
                bool editable = true;
                QVector<Frac> now;
                for (const Group& g : groups) { now << g.offset; for (int i : g.notes) editable &= free(i); }
                if (!editable) continue;
                const int asIs = hw > 0 ? lineUp(m, staff, v, groups, now, hw) : 0;
                auto offer = [&](int from, int count, const QVector<Frac>& lengths, const QString& title, const QString& fix) {
                    Fix x;
                    x.staff = staff;
                    x.voice = v;
                    x.groups = groups;
                    x.at = from;
                    x.title = title;
                    x.fix = fix;
                    Frac shift;
                    for (int g = 0; g < groups.size(); ++g) {
                        x.offsets << (tooLong ? groups[g].offset - shift : groups[g].offset + shift);
                        const bool in = g >= from && g < from + count;
                        x.durations << (in ? lengths[g - from] : groups[g].duration);
                        if (in) {
                            shift += tooLong ? groups[g].duration - lengths[g - from] : lengths[g - from] - groups[g].duration;
                            for (int i : groups[g].notes) if (s.notes[i].engineScore >= 0) x.grade = std::min(x.grade, s.notes[i].engineScore);
                        }
                    }
                    if (shift != off) return;
                    x.better = hw > 0 ? lineUp(m, staff, v, groups, x.offsets, hw) - asIs : 0;
                    fixes << x;
                };
                for (int g = 0; g < groups.size(); ++g) {
                    const Frac d = groups[g].duration;
                    int dots = 0;
                    QString type;
                    const bool plain = noteValue(d, &type, &dots);
                    QStringList names;
                    for (int i : groups[g].notes) names << s.notes[i].name();
                    const QString who = names.join(QStringLiteral(", "));
                    if (tooLong && plain && dots == 1)
                        offer(g, 1, {d * Frac(2, 3)}, QStringLiteral("%1 in %2 probably has no dot").arg(who, where(m)), QStringLiteral("Take its dot away"));
                    if (!tooLong && plain && dots == 0)
                        offer(g, 1, {d * Frac(3, 2)}, QStringLiteral("%1 in %2 probably has a dot").arg(who, where(m)), QStringLiteral("Make it dotted"));
                    // Three alike, read as three full notes where a triplet's 3 is printed: two of them too many.
                    if (tooLong && plain && dots == 0)
                        for (int n : {3, 6}) {
                            bool alike = g + n <= groups.size();
                            for (int k = g; alike && k < g + n; ++k) alike = groups[k].duration == d;
                            if (alike) offer(g, n, QVector<Frac>(n, d * Frac(2, 3)), QStringLiteral("%1 notes in %2 are probably triplets").arg(n).arg(where(m)), QStringLiteral("Make them triplets"));
                        }
                }
            }
        }
        if (fixes.isEmpty()) return;
        // The one that lines up best with what's printed above and below; alone in that, it's likely.
        std::stable_sort(fixes.begin(), fixes.end(), [](const Fix& a, const Fix& b) { return a.better != b.better ? a.better > b.better : a.grade < b.grade; });
        const Fix& x = fixes.first();
        if (x.better < 0 || (!tooLong && x.better < 1)) return;
        const bool alone = fixes.size() == 1 || fixes[1].better < x.better;
        Finding f = at(Finding::Kind::Rhythm, m, s.notes[x.groups[x.at].notes.first()]);
        f.sure = x.better >= 2 && alone ? 0.84 : x.better >= 1 && alone ? 0.74 : fixes.size() == 1 ? 0.62 : 0.45;
        f.title = x.title;
        f.why = QStringLiteral("The measure holds %1 beats where %2/%3 has %2. This makes it add up%4.")
                    .arg(QString::number((meas.length * Frac(meas.beatType, 4)).value(), 'g', 4)).arg(meas.beats).arg(meas.beatType)
                    .arg(x.better > 0 ? QStringLiteral(", and its notes then line up with the ones printed above and below them") : QString());
        f.fix = x.fix;
        for (int g = 0; g < x.groups.size(); ++g) {
            if (x.offsets[g] == x.groups[g].offset && x.durations[g] == x.groups[g].duration) continue;
            for (int i : x.groups[g].notes) {
                Finding::Change c = change(s.notes[i], Finding::Change::Do::Move);
                c.offset = x.offsets[g];
                if (s.notes[i].duration == x.groups[g].duration) c.duration = x.durations[g];
                f.changes << c;
            }
        }
        // The measure itself, when nothing else in it runs as long.
        bool others = false;
        for (int i : m_byMeasure[m]) {
            const Note& n = s.notes[i];
            if (n.staff == x.staff && n.voice == x.voice) continue;
            others |= meas.expected < n.offset + n.duration;
        }
        if (!others) {
            Finding::Change c;
            c.what = Finding::Change::Do::Length;
            c.measure = m;
            c.duration = meas.expected;
            c.wasDuration = meas.length;
            f.changes << c;
        }
        settle(f);
        m_fixed.insert(m);
        m_out << f;
    }

    // ---- ♯ and ♭ against the key signature, the measure's signs, and the rest of the chord.
    void signs(int m) {
        Score probe;
        probe.measures = s.measures;
        QHash<int, int> was;
        for (int i : m_byMeasure[m]) { was.insert(s.notes[i].id, s.notes[i].alter); probe.notes << s.notes[i]; }
        for (int staff : {1, 2}) resolveAccidentals(&probe, m, staff, true);
        for (const Note& p : probe.notes) {
            const int i = s.indexOf(p.id);
            if (i < 0 || !free(i) || s.notes[i].accidental != kNoAccidental || p.alter == s.notes[i].alter) continue;
            const Note& n = s.notes[i];
            const int midi = midiOf(n.step, p.alter, n.octave);
            if (midi < 21 || midi > 108) continue;
            Finding f = at(Finding::Kind::Pitch, m, n);
            f.sure = 0.6;
            f.title = QStringLiteral("%1 in %2 is probably %3").arg(n.name(), where(m), p.name());
            f.why = QStringLiteral("It has no sign of its own, and the key signature and the signs before it in the measure make it %1.").arg(p.name());
            f.fix = QStringLiteral("Change it to %1").arg(p.name());
            Finding::Change c = change(n, Finding::Change::Do::Pitch);
            c.midi = midi;
            f.changes << c;
            settle(f);
            m_out << f;
        }
        // The same letter twice in a chord, altered differently: one of the signs was missed.
        const QVector<int>& ids = m_byMeasure[m];
        for (int a = 0; a < ids.size(); ++a)
            for (int b = 0; b < ids.size(); ++b) {
                const Note &n = s.notes[ids[a]], &o = s.notes[ids[b]];
                if (a == b || n.offset != o.offset || n.step != o.step || n.octave == o.octave || n.alter == o.alter) continue;
                if (o.accidental == kNoAccidental || n.accidental != kNoAccidental || !free(ids[a])) continue;
                const int midi = midiOf(n.step, o.alter, n.octave);
                if (midi < 21 || midi > 108) continue;
                Finding f = at(Finding::Kind::Pitch, m, n);
                f.sure = 0.5;
                const QString name = nameOf(midi, s.measures[m].fifths);
                f.title = QStringLiteral("%1 in %2 may be %3").arg(n.name(), where(m), name);
                f.why = QStringLiteral("It sounds with %1, which has a sign before it; its own may have been missed.").arg(o.name());
                f.fix = QStringLiteral("Change it to %1").arg(name);
                Finding::Change c = change(n, Finding::Change::Do::Pitch);
                c.midi = midi;
                f.changes << c;
                settle(f);
                m_out << f;
                break;
            }
    }

    // ---- The same passage elsewhere: what it says about notes that were hard to read.
    void passages() {
        struct Line { int measure, staff; QVector<int> notes; QString rhythm; };
        QVector<Line> lines;
        QHash<QString, QVector<int>> alike;
        for (int m = 0; m < s.measures.size(); ++m)
            for (int staff : {1, 2}) {
                Line l{m, staff, {}, {}};
                for (int i : m_byMeasure[m]) if (s.notes[i].staff == staff) l.notes << i;
                if (l.notes.size() < 4) continue;
                std::sort(l.notes.begin(), l.notes.end(), [this](int a, int b) {
                    const Note &x = s.notes[a], &y = s.notes[b];
                    return x.offset != y.offset ? x.offset < y.offset : x.midi < y.midi;
                });
                QStringList r;
                for (int i : l.notes) r << s.notes[i].offset.toString() + QLatin1Char(':') + s.notes[i].duration.toString();
                l.rhythm = QStringLiteral("%1|%2|%3").arg(staff).arg(s.measures[m].fifths).arg(r.join(QLatin1Char(' ')));
                alike[l.rhythm] << int(lines.size());
                lines << l;
            }
        QHash<int, Finding::Change> right;
        for (const Line& l : lines) {
            for (int k = 0; k < l.notes.size(); ++k) {
                const Note& n = s.notes[l.notes[k]];
                if (!free(l.notes[k]) || n.engineScore < 0) continue;
                // What the measures that are otherwise the same have here.
                int same = 0, sureSame = 0;
                QHash<int, int> votes;
                double clearest = 0;
                for (int other : alike.value(l.rhythm)) {
                    const Line& o = lines[other];
                    if (o.measure == l.measure) continue;
                    int equal = 0;
                    for (int j = 0; j < l.notes.size(); ++j) if (j != k) equal += s.notes[l.notes[j]].midi == s.notes[o.notes[j]].midi;
                    if (equal < int(l.notes.size()) - 1) continue;
                    const Note& t = s.notes[o.notes[k]];
                    if (t.midi == n.midi) { ++same; sureSame += t.confidence == Confidence::High; }
                    else { ++votes[t.midi]; clearest = std::max(clearest, t.engineScore); }
                }
                if (same && sureSame && n.confidence != Confidence::High && n.readDoubts.isEmpty()) {
                    bool onlyHead = true;   // doubted for its head alone, not for how its measure adds up
                    for (const QString& d : n.doubts) onlyHead &= d.contains(QLatin1String("note head"));
                    if (onlyHead) right.insert(n.id, change(n, Finding::Change::Do::Checked));
                    continue;
                }
                if (same || votes.isEmpty()) continue;
                const auto best = std::max_element(votes.cbegin(), votes.cend());
                const double gap = clearest - n.engineScore;
                // Music varies its repeats on purpose: only where this head was plainly the harder one to read.
                if (best.value() < int(votes.size()) || gap < 0.06 || (n.confidence == Confidence::High && best.value() < 2)) continue;
                Finding f = at(Finding::Kind::Pitch, l.measure, n);
                const QString name = nameOf(best.key(), s.measures[l.measure].fifths);
                f.sure = std::clamp(0.44 + 0.8 * gap + 0.1 * std::min(3, best.value() - 1) + (n.confidence != Confidence::High ? 0.08 : 0.0), 0.3, 0.92);
                f.title = QStringLiteral("%1 in %2 may be %3").arg(n.name(), where(l.measure), name);
                f.why = QStringLiteral("%1 otherwise the same %2 %3 here, read more clearly.")
                            .arg(best.value() == 1 ? QStringLiteral("A measure that is") : QStringLiteral("%1 measures that are").arg(best.value()),
                                 best.value() == 1 ? QStringLiteral("has") : QStringLiteral("have"), name);
                f.fix = QStringLiteral("Change it to %1").arg(name);
                Finding::Change c = change(n, Finding::Change::Do::Pitch);
                c.midi = best.key();
                f.changes << c;
                settle(f);
                m_out << f;
            }
        }
        for (int id : m_settled) right.remove(id);
        if (right.isEmpty()) return;
        Finding f;
        f.kind = Finding::Kind::Right;
        f.sure = 0.85;
        for (const Note& n : s.notes) if (right.contains(n.id)) f.changes << right.value(n.id);
        const Note& first = *s.find(f.changes.first().id);
        f.measure = first.measure;
        f.staff = first.staff;
        f.offset = first.offset;
        f.page = first.page;
        f.box = first.box;
        const int count = int(f.changes.size());
        f.title = count == 1 ? QStringLiteral("%1 in %2, marked unsure, is right").arg(first.name(), where(first.measure)) : QStringLiteral("%1 notes marked unsure are right").arg(count);
        f.why = QStringLiteral("The same passage elsewhere in the piece has the same notes, read clearly.");
        f.fix = count == 1 ? QStringLiteral("Mark it as checked") : QStringLiteral("Mark them as checked");
        m_out << f;
    }

    const Score& s;
    const Score* m_read;
    QVector<QVector<int>> m_byMeasure;   // indexes of the notes (no grace notes)
    QVector<Finding> m_out;
    QSet<int> m_settled;                 // notes a finding already concerns
    QSet<int> m_fixed;                   // measures whose rhythm one does
};
} // namespace

QVector<int> Finding::notes() const {
    QVector<int> ids;
    for (const Change& c : changes) if (c.id) ids << c.id;
    return ids;
}

QVector<Finding> checkScore(const Score& score, const Score* read) { return Checker(score, read).run(); }

bool stillApplies(const Score& s, const Finding& f) {
    using Do = Finding::Change::Do;
    bool unchecked = false;
    QSet<int> leaving;   // what it moves or removes itself isn't in the way of what it adds
    for (const Finding::Change& c : f.changes) if (c.what == Do::Remove || (c.what == Do::Move && c.offset != c.wasOffset)) leaving.insert(c.id);
    for (const Finding::Change& c : f.changes) {
        if (c.what == Do::Length) {
            if (c.measure >= s.measures.size() || s.measures[c.measure].length != c.wasDuration) return false;
            continue;
        }
        if (c.what == Do::Add) {
            if (c.measure >= s.measures.size()) return false;
            for (const Note& n : s.notes) if (n.measure == c.measure && n.offset == c.offset && n.midi == c.midi && !leaving.contains(n.id)) return false;
            continue;
        }
        const Note* n = s.find(c.id);
        if (!n || n->measure != c.measure) return false;
        const bool samePitch = n->midi == c.wasMidi, samePlace = n->offset == c.wasOffset && n->duration == c.wasDuration;
        // A pitch, and where a whole measure's notes are, are suggestions of their own: with one
        // applied, the other still stands.
        if (c.what == Do::Pitch && samePitch && !samePlace) continue;
        if (c.what == Do::Move && f.wholeMeasure && samePlace && !samePitch) continue;
        if (!samePitch || !samePlace) return false;
        if (c.what == Do::Checked) unchecked |= !n->edited;
        else if (n->edited) return false;   // you've been there since
    }
    return !f.changes.isEmpty() && (f.kind != Finding::Kind::Right || unchecked);
}

bool applyFinding(Score* s, const Finding& f) {
    using Do = Finding::Change::Do;
    if (!s || !stillApplies(*s, f)) return false;
    Score t = *s;
    for (const Finding::Change& c : f.changes) {
        bool ok = true;
        switch (c.what) {
        case Do::Add: ok = addNote(&t, c.measure, c.offset, c.midi, c.duration, c.staff) != 0; break;
        case Do::Remove: ok = removeNote(&t, c.id); break;
        case Do::Pitch: ok = setPitch(&t, c.id, c.midi); break;
        case Do::Move:
            ok = (c.offset == c.wasOffset || setStart(&t, c.id, c.measure, c.offset)) && (c.duration == c.wasDuration || setDuration(&t, c.id, c.duration));
            break;
        case Do::Checked: if (Note* n = t.find(c.id)) n->edited = true; else ok = false; break;
        case Do::Length: t.measures[c.measure].length = c.duration; break;
        }
        if (!ok) return false;
    }
    t.sort();
    *s = t;
    return true;
}

} // namespace Transcribe
