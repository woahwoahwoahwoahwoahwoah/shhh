#include "RawScore.h"

#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <cmath>

namespace Transcribe {

int accidentalFrom(const QString& text) {
    const QString t = text.trimmed();
    if (t == QLatin1String("sharp")) return 1;
    if (t == QLatin1String("flat")) return -1;
    if (t == QLatin1String("natural")) return 0;
    if (t == QLatin1String("double-sharp") || t == QLatin1String("sharp-sharp")) return 2;
    if (t == QLatin1String("flat-flat") || t == QLatin1String("double-flat")) return -2;
    if (t == QLatin1String("natural-sharp")) return 1;
    if (t == QLatin1String("natural-flat")) return -1;
    return kNoAccidental;
}

int velocityOf(const QString& dyn) {
    static const QHash<QString, int> v = {{"pppp", 10}, {"ppp", 20}, {"pp", 33}, {"p", 49}, {"mp", 64}, {"mf", 80}, {"f", 96},
                                          {"ff", 112}, {"fff", 120}, {"ffff", 127}, {"sf", 100}, {"sfz", 104}, {"sffz", 112},
                                          {"fz", 100}, {"rf", 96}, {"rfz", 100}, {"fp", 96}, {"sfp", 100}};
    return v.value(dyn, -1);
}

bool isAccentOnly(const QString& dynamic) {
    static const QSet<QString> accents = {"sf", "sfz", "sff", "sffz", "sfff", "sfffz", "rfz", "rf", "fz", "sfp", "sfpp", "fp", "pf"};
    return accents.contains(dynamic);
}

bool isKeyboard(const ScorePart& p) {
    static const QRegularExpression names(QStringLiteral("piano|klavier|clavier|keyboard|cembalo|harpsichord|clavecin|clavichord|celesta|organ|orgel|orgue"),
                                          QRegularExpression::CaseInsensitiveOption);
    if (p.drums) return false;
    if (p.instrument.startsWith(QLatin1String("keyboard")) || p.name.contains(names) || p.instrument.contains(names)) return true;
    if (!p.instrument.isEmpty()) return false;
    if (p.program >= 0) return p.program <= 8 || (p.program >= 16 && p.program <= 20);
    return p.staves == 2;
}

QVector<int> RawScore::stavesWith(int staff) const {
    const int part = partOfStaff.value(staff - 1, -1);
    if (part < 0) return {staff};
    QVector<int> all;
    for (int s = 0; s < partOfStaff.size(); ++s) if (partOfStaff[s] == part) all << s + 1;
    return all;
}

void applyLoudness(RawScore* r) {
    const QVector<Frac> starts = r->starts();
    auto at = [&](const RawLoud& l) { return starts.value(l.measure) + l.at; };
    std::stable_sort(r->loud.begin(), r->loud.end(), [&](const RawLoud& a, const RawLoud& b) { return at(a) < at(b); });
    QHash<int, QVector<const RawLoud*>> reaching;
    for (const RawLoud& l : std::as_const(r->loud))
        for (int s : l.wholePart ? r->stavesWith(l.staff) : QVector<int>{l.staff}) {
            reaching[s] << &l;
            if (!l.once) r->markings << Marking{l.measure, l.at, s, QStringLiteral("dynamics"), l.name};
        }
    for (RawNote& n : r->raw) {
        if (n.rest) continue;
        const Frac now = starts.value(n.measure) + n.offset;
        int velocity = 80;
        const RawLoud* own = nullptr;
        for (const RawLoud* l : reaching.value(n.staff)) {
            const Frac when = at(*l);
            if (now < when) break;
            if ((l->voice && l->voice != n.voice) || (own && l->staff != n.staff && at(*own) == when)) continue;
            if (l->staff == n.staff) own = l;
            if (!l->once) velocity = l->velocity;
            else if (l->name.contains(QLatin1Char('p'))) velocity = when == now ? l->velocity : 49;
            else if (when == now) { velocity = l->velocity; break; }
        }
        if (n.ownVelocity > 0) velocity = n.ownVelocity;
        else if (n.velocityShare) velocity = int(std::lround(velocity * (1 + n.velocityShare / 100.0)));
        n.velocity = std::clamp(velocity, 1, 127);
    }
}

QVector<Frac> RawScore::starts() const {
    QVector<Frac> at(measures.size() + 1);
    for (int i = 0; i < measures.size(); ++i) at[i + 1] = at[i] + measures[i].m.length;
    return at;
}

namespace {
QString realTitle(const QString& words) {
    static const QSet<QString> blanks = {"untitled", "untitled score", "title", "score", "new score", "music21 fragment", "subtitle"};
    const QString w = words.simplified();
    return blanks.contains(w.toLower()) ? QString() : w;
}

QString pieceTitle(const RawScore& p) {
    const QString work = realTitle(p.workTitle), piece = realTitle(p.movementTitle), credit = realTitle(p.creditTitle);
    if (!piece.isEmpty() && !work.isEmpty() && !work.contains(piece, Qt::CaseInsensitive))
        return piece.contains(work, Qt::CaseInsensitive) ? piece : QStringLiteral("%1 (%2)").arg(piece, work);
    for (const QString& t : {credit, work, piece, realTitle(p.wordsTitle)})
        if (!t.isEmpty()) return t;
    return {};
}

Hand handOf(int staff, int midi, const RawScore& r) {
    const ReadOptions& o = r.opt;
    if (!o.grandStaff) return Hand::Unknown;
    if (o.handsBySplit) return midi >= o.splitMidi ? Hand::Right : Hand::Left;
    if (const Hand h = r.handOfStaff.value(staff, Hand::Unknown); h != Hand::Unknown) return h;
    if (r.totalStaves == 2) return staff == 1 ? Hand::Right : Hand::Left;
    const QChar c = r.clefOf.value(staff, QLatin1Char('G'));
    if (c == QLatin1Char('F')) return Hand::Left;
    if (c == QLatin1Char('G')) return Hand::Right;
    return midi >= o.splitMidi ? Hand::Right : Hand::Left;
}

void shapeDynamics(Score* s, const QVector<Frac>& starts) {
    auto at = [&](int measure, const Frac& offset) { return (starts.value(measure) + offset).value(); };
    QHash<QString, int> boost;
    struct Mark { double t; int staff; bool wedge; QString text; };
    QVector<Mark> marks;
    for (const Marking& m : s->markings) {
        if (m.kind == QLatin1String("articulation")) {
            const int extra = m.text == QLatin1String("strong-accent") ? 20 : m.text == QLatin1String("accent") ? 12 : 0;
            if (extra) {
                const QString key = QStringLiteral("%1|%2|%3").arg(m.measure).arg(m.offset.toString()).arg(m.staff);
                boost[key] = std::max(boost.value(key), extra);
            }
        } else if (m.kind == QLatin1String("wedge") || m.kind == QLatin1String("dynamics")) {
            marks.push_back({at(m.measure, m.offset), m.staff, m.kind == QLatin1String("wedge"), m.text});
        }
    }
    std::stable_sort(marks.begin(), marks.end(), [](const Mark& a, const Mark& b) { return a.t < b.t; });
    QVector<double> onset(s->notes.size());
    for (int i = 0; i < s->notes.size(); ++i) onset[i] = at(s->notes[i].measure, s->notes[i].offset);
    for (int w = 0; w < marks.size(); ++w) {
        const Mark& start = marks[w];
        const bool up = start.text == QLatin1String("crescendo");
        if (!start.wedge || (!up && start.text != QLatin1String("diminuendo"))) continue;
        double t1 = start.t + 4.0;
        for (int j = w + 1; j < marks.size(); ++j)
            if (marks[j].wedge && marks[j].staff == start.staff && marks[j].text == QLatin1String("stop")) { t1 = marks[j].t; break; }
        if (t1 <= start.t) continue;
        int target = -1;
        double nextDynamic = 1e18;
        for (int j = w + 1; j < marks.size(); ++j) {
            if (marks[j].wedge || marks[j].staff != start.staff) continue;
            if (marks[j].t >= t1 - 1e-6 && marks[j].t <= t1 + 4.0 && target < 0) target = velocityOf(marks[j].text);
            if (marks[j].t >= t1 - 1e-6) { nextDynamic = marks[j].t; break; }
        }
        int base = -1;
        for (int i = 0; i < s->notes.size(); ++i)
            if (s->notes[i].staff == start.staff && onset[i] >= start.t - 1e-6 && (base < 0 || onset[i] < onset[base])) base = i;
        if (base < 0) continue;
        const int from = s->notes[base].velocity;
        const int delta = target > 0 ? target - from : (up ? 22 : -22);
        if ((up && delta <= 0) || (!up && delta >= 0)) continue;
        for (int i = 0; i < s->notes.size(); ++i) {
            Note& n = s->notes[i];
            if (n.staff != start.staff || onset[i] < start.t - 1e-6) continue;
            if (onset[i] < t1) n.velocity = std::clamp(int(std::lround(n.velocity + delta * (onset[i] - start.t) / (t1 - start.t))), 1, 127);
            else if (target < 0 && onset[i] < nextDynamic) n.velocity = std::clamp(n.velocity + delta, 1, 127);
        }
    }
    for (Note& n : s->notes) {
        const int extra = boost.value(QStringLiteral("%1|%2|%3").arg(n.measure).arg(n.offset.toString()).arg(n.staff));
        if (extra) n.velocity = std::clamp(n.velocity + extra, 1, 127);
    }
}

}

void chooseParts(RawScore* r) {
    if (r->parts.isEmpty()) return;
    const int count = int(r->parts.size());
    for (const RawNote& n : r->raw)
        if (!n.rest && n.part < count && !(n.hasTie ? n.tieStop : n.tiedStop)) ++r->parts[n.part].notes;
    QSet<int> chosen;
    for (int p : r->opt.parts) if (p >= 0 && p < count && !r->parts[p].drums) chosen.insert(p);
    if (chosen.isEmpty()) {
        auto plays = [](const ScorePart& p) { return p.notes && !p.drums; };
        const bool keyboards = std::any_of(r->parts.begin(), r->parts.end(), [&](const ScorePart& p) { return plays(p) && p.keyboard; });
        for (int p = 0; p < count; ++p) if (plays(r->parts[p]) && (r->parts[p].keyboard || !keyboards)) chosen.insert(p);
    }
    QHash<int, int> staffOf;
    QHash<int, QChar> clefs;
    for (int p = 0; p < count; ++p) {
        r->parts[p].chosen = chosen.contains(p);
        if (!chosen.contains(p)) continue;
        QList<int> staves;
        for (int s = 0; s < r->partOfStaff.size(); ++s) {
            if (r->partOfStaff[s] != p) continue;
            const int next = int(staffOf.size()) + 1;
            staffOf.insert(s + 1, next);
            clefs.insert(next, r->clefOf.value(s + 1, QLatin1Char('G')));
            staves << next;
        }
        if (staves.size() != 2) continue;
        r->handOfStaff.insert(staves[0], Hand::Right);
        r->handOfStaff.insert(staves[1], Hand::Left);
    }
    r->clefOf = clefs;
    r->totalStaves = int(staffOf.size());
    r->raw.removeIf([&](const RawNote& n) { return !staffOf.contains(n.staff); });
    for (RawNote& n : r->raw) n.staff = staffOf.value(n.staff);
    r->markings.removeIf([&](const Marking& m) { return !staffOf.contains(m.staff); });
    for (Marking& m : r->markings) m.staff = staffOf.value(m.staff);
    for (RawGroup& g : r->groups) g.staff = staffOf.value(g.staff);
    for (RawRange& t : r->trills) t.staff = staffOf.value(t.staff);
}

bool assemble(RawScore& p, Score* out) {
    if (p.opt.asPlayed) chooseParts(&p);
    Score s;
    const ReadOptions& o = p.opt;
    for (RawMeasure& mi : p.measures) {
        Measure m = mi.m;
        m.expected = o.useTimeSignatures ? Frac(qint64(m.beats) * 4, std::max(1, m.beatType)) : Frac(4);
        if (m.length.num <= 0) m.length = m.expected;
        s.measures << m;
    }
    QVector<Frac> starts(s.measures.size() + 1);
    for (int i = 0; i < s.measures.size(); ++i) starts[i + 1] = starts[i] + s.measures[i].length;
    QVector<RawNote> notes;
    for (const RawNote& r : p.raw) {
        if (r.rest) {
            Rest rest;
            rest.measure = r.measure;
            rest.offset = r.offset;
            rest.duration = r.measureRest ? s.measures.value(r.measure).length : r.duration;
            rest.staff = r.staff;
            s.rests << rest;
            continue;
        }
        notes << r;
    }
    auto absStart = [&](const RawNote& n) { return starts.value(n.measure) + n.offset; };
    std::stable_sort(notes.begin(), notes.end(), [&](const RawNote& a, const RawNote& b) {
        const Frac sa = absStart(a), sb = absStart(b);
        if (sa != sb) return sa < sb;
        return a.staff < b.staff;
    });
    struct Built { RawNote first; Frac start, end; int parts = 1; bool open = false; bool orphanTie = false; };
    QVector<Built> built;
    for (const RawNote& n : notes) {
        const int midi = midiOf(n.step, n.alter, n.octave);
        const bool stop = n.hasTie ? n.tieStop : n.tiedStop;
        const bool start = n.hasTie ? n.tieStart : n.tiedStart;
        const Frac st = absStart(n);
        int into = -1;
        if (stop) {
            for (int pass = 0; pass < 2 && into < 0; ++pass)
                for (int i = int(built.size()) - 1; i >= 0; --i) {
                    const Built& b = built[i];
                    if (!b.open || midiOf(b.first.step, b.first.alter, b.first.octave) != midi) continue;
                    const bool leansOnIt = o.asPlayed && b.first.grace && b.start == st;
                    if (pass == 0 && (b.first.staff != n.staff || (b.end != st && !leansOnIt))) continue;
                    into = i;
                    break;
                }
        }
        if (into >= 0) {
            Built& b = built[into];
            b.end = std::max(b.end, st + n.duration);
            ++b.parts;
            b.open = start;
            continue;
        }
        Built b;
        b.first = n;
        b.start = st;
        b.end = st + n.duration;
        b.open = start;
        b.orphanTie = stop;
        built << b;
    }
    QHash<int, int> groupOf;
    for (const Built& b : built) {
        Note n;
        n.id = s.nextId++;
        n.step = b.first.step;
        n.octave = b.first.octave;
        n.alter = b.first.alter;
        n.accidental = b.first.accidental;
        n.midi = midiOf(n.step, n.alter, n.octave);
        n.measure = b.first.measure;
        n.offset = b.first.offset;
        n.duration = b.end - b.start;
        n.type = b.first.type;
        n.dots = b.first.dots;
        n.tieParts = b.parts;
        n.grace = b.first.grace;
        n.staff = b.first.staff;
        n.voice = b.first.voice;
        n.velocity = b.first.velocity;
        n.hand = handOf(n.staff, n.midi, p);
        if (b.first.group >= 0) groupOf.insert(n.id, b.first.group);
        if (b.orphanTie) n.readDoubts << QStringLiteral("A tie ends on this note, but no note before it starts one");
        if (b.open) n.readDoubts << QStringLiteral("A tie starts on this note, but no note after it continues it");
        s.notes << n;
    }
    if (o.topNoteOnly) {
        QHash<QString, int> top;
        for (int i = 0; i < s.notes.size(); ++i) {
            const Note& n = s.notes[i];
            const QString key = QStringLiteral("%1|%2|%3|%4").arg(n.measure).arg(n.offset.toString()).arg(n.staff).arg(n.grace);
            if (!top.contains(key) || s.notes[top.value(key)].midi < n.midi) top.insert(key, i);
        }
        QVector<Note> kept;
        for (int i = 0; i < s.notes.size(); ++i) {
            const Note& n = s.notes[i];
            if (top.value(QStringLiteral("%1|%2|%3|%4").arg(n.measure).arg(n.offset.toString()).arg(n.staff).arg(n.grace)) == i) kept << n;
        }
        s.notes = kept;
    }
    if (!o.accidentalsLastMeasure)
        for (int m = 0; m < s.measures.size(); ++m)
            for (int st = 1; st <= std::max(1, p.totalStaves); ++st) resolveAccidentals(&s, m, st, false);
    s.sort();
    QVector<Tempo> tempos = o.useScoreTempo ? p.tempos : QVector<Tempo>();
    std::stable_sort(tempos.begin(), tempos.end(), [&](const Tempo& a, const Tempo& b) {
        return starts.value(a.measure) + a.offset < starts.value(b.measure) + b.offset;
    });
    if (tempos.isEmpty() || tempos.first().measure != 0 || tempos.first().offset.num != 0)
        tempos.prepend(Tempo{0, Frac(), std::clamp(o.defaultBpm, 10.0, 400.0), QStringLiteral("setting")});
    QVector<Tempo> clean;
    for (const Tempo& t : tempos) {
        if (!clean.isEmpty() && clean.last().measure == t.measure && clean.last().offset == t.offset) clean.last() = t;
        else clean << t;
    }
    s.tempos = clean;
    s.markings = p.markings;
    shapeDynamics(&s, starts);
    if (o.asPlayed) {
        playFigures(&s, p, groupOf);
        if (!p.road.isPlain()) s.playOrder = p.road.order();
    }
    s.title = o.asPlayed ? pieceTitle(p)
            : !p.workTitle.isEmpty() ? p.workTitle : !p.movementTitle.isEmpty() ? p.movementTitle
            : !p.creditTitle.isEmpty() ? p.creditTitle : p.wordsTitle;
    s.pages = p.page + 1;
    *out = s;
    return true;
}

}
