#include "Validate.h"
#include "MusicXml.h"

#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <cmath>

namespace Transcribe {

namespace {
QString beatsText(const Frac& quarters, int beatType) {
    // In the measure's own beats: 3/4 has quarter beats, 6/8 eighth beats.
    const Frac beats = quarters * Frac(beatType, 4);
    if (beats.den == 1) return QString::number(beats.num);
    return QString::number(beats.value(), 'f', 2).remove(QRegularExpression(QStringLiteral("0+$"))).remove(QRegularExpression(QStringLiteral("\\.$")));
}

void worsen(Note& n, Confidence c, const QString& why) {
    if (int(c) > int(n.confidence)) n.confidence = c;
    if (!why.isEmpty() && !n.doubts.contains(why)) n.doubts << why;
}

QString staffWord(int staff) { return staff == 1 ? QStringLiteral("upper staff") : staff == 2 ? QStringLiteral("lower staff") : QStringLiteral("staff %1").arg(staff); }
} // namespace

ValidationSummary validate(Score* score, const ValidateOptions& o) {
    ValidationSummary sum;
    if (!score) return sum;
    Score& s = *score;
    s.issues.clear();

    // Duplicates: the same note read twice (same moment, staff and pitch) — the longer stays.
    {
        QHash<QString, int> seen;
        QVector<Note> kept;
        for (const Note& n : s.notes) {
            const QString key = QStringLiteral("%1|%2|%3|%4").arg(n.measure).arg(n.offset.toString()).arg(n.staff).arg(n.midi);
            if (seen.contains(key)) {
                Note& k = kept[seen.value(key)];
                if (k.duration < n.duration) { const int id = k.id; k = n; k.id = id; }
                ++sum.duplicatesRemoved;
                continue;
            }
            seen.insert(key, int(kept.size()));
            kept << n;
        }
        s.notes = kept;
    }
    if (sum.duplicatesRemoved)
        s.issues << Issue{-1, 0, Confidence::Medium, QStringLiteral("%1 note%2 read twice in the same place — each kept once")
                                                         .arg(sum.duplicatesRemoved).arg(sum.duplicatesRemoved == 1 ? "" : "s")};

    for (Note& n : s.notes) {
        n.doubts = n.readDoubts;
        n.confidence = n.readDoubts.isEmpty() ? Confidence::High : Confidence::Medium;
        if (n.edited || n.added) { n.confidence = Confidence::High; n.doubts.clear(); continue; }   // checked by you
        // The engine's own grade for the head.
        if (n.engineScore >= 0) {
            const int pct = int(std::lround(n.engineScore * 100));
            if (n.engineScore < o.lowBelow) worsen(n, Confidence::Low, QStringLiteral("The note head was hard to read (%1% sure)").arg(pct));
            else if (n.engineScore < o.highAt) worsen(n, Confidence::Medium, QStringLiteral("The note head wasn't clear (%1% sure)").arg(pct));
        }
        if (n.midi < 21 || n.midi > 108) worsen(n, Confidence::Low, QStringLiteral("%1 is outside the piano's keys").arg(n.name()));
        else if (n.staff == 1 && n.midi < 43) worsen(n, Confidence::Medium, QStringLiteral("Unusually low for the upper staff — check the clef or an octave sign"));
        else if (n.staff == 2 && n.midi > 77) worsen(n, Confidence::Medium, QStringLiteral("Unusually high for the lower staff — check the clef or an octave sign"));
        if (!n.grace && n.duration < Frac(1, 16)) worsen(n, Confidence::Medium, QStringLiteral("Shorter than a 64th note"));
    }

    // Measures: as long as their time signature says, on every staff.
    QSet<int> staves;
    for (const Note& n : s.notes) staves.insert(n.staff);
    for (const Rest& r : s.rests) staves.insert(r.staff);
    const int last = int(s.measures.size()) - 1;
    QVector<Frac> starts;
    for (int m = 0; m <= last; ++m) starts << s.measureStart(m);
    for (int m = 0; m <= last; ++m) {
        const Measure& meas = s.measures[m];
        // Heads the recognizer saw here but left out of the music: notes are missing.
        if (meas.unplacedHeads > 0)
            s.issues << Issue{m, 0, Confidence::Low, QStringLiteral("Measure %1: %2 note head%3 seen on the page couldn't be fitted into its rhythm, so they're missing — add them here")
                                                         .arg(meas.number).arg(meas.unplacedHeads).arg(meas.unplacedHeads == 1 ? "" : "s")};
        const bool pickup = meas.implicit || m == 0 || m == last;   // a pickup or a closing part-measure is normal
        if (meas.expected < meas.length) {
            ++sum.measuresLong;
            const QString why = QStringLiteral("Measure %1 holds %2 beats where %3/%4 has %5 — a duration may be misread")
                                    .arg(meas.number, beatsText(meas.length, meas.beatType)).arg(meas.beats).arg(meas.beatType).arg(meas.beats);
            s.issues << Issue{m, 0, Confidence::Low, why};
            for (Note& n : s.notes) if (n.measure == m) worsen(n, Confidence::Low, why);
            continue;
        }
        for (int st : staves) {
            Frac fill;
            bool any = false;
            for (const Note& n : s.notes) if (n.measure == m && n.staff == st) { any = true; fill = std::max(fill, std::min(meas.length, n.offset + n.duration)); }
            for (const Rest& r : s.rests) if (r.measure == m && r.staff == st) { any = true; fill = std::max(fill, std::min(meas.length, r.offset + r.duration)); }
            if (!any) continue;
            // A stretch of the staff with neither a note nor a rest: something there wasn't read.
            {
                QVector<QPair<Frac, Frac>> spans;
                for (const Note& n : s.notes) {
                    if (n.staff != st || n.measure > m || n.measure < 0) continue;
                    if (n.measure == m) { spans << qMakePair(n.offset, std::min(meas.length, n.offset + n.duration)); continue; }
                    // Tied over the bar line from an earlier measure: it sounds here too.
                    const Frac end = starts[n.measure] + n.offset + n.duration - starts[m];
                    if (Frac() < end) spans << qMakePair(Frac(), std::min(meas.length, end));
                }
                for (const Rest& r : s.rests) if (r.measure == m && r.staff == st) spans << qMakePair(r.offset, std::min(meas.length, r.offset + r.duration));
                std::sort(spans.begin(), spans.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
                Frac covered;
                Frac gapAt(-1), gapLen;
                for (const auto& sp : spans) {
                    if (covered + Frac(1, 16) <= sp.first && gapAt.num < 0) { gapAt = covered; gapLen = sp.first - covered; }
                    covered = std::max(covered, sp.second);
                }
                if (gapAt.num >= 0 && !(meas.implicit || (m == 0 && gapAt.num == 0))) {
                    const QString why = QStringLiteral("Measure %1: the %2 has nothing for %3 beat%4 from beat %5 — a note, chord or rest may be missing")
                                            .arg(meas.number, staffWord(st), beatsText(gapLen, meas.beatType))
                                            .arg(gapLen * Frac(meas.beatType, 4) == Frac(1) ? "" : "s")
                                            .arg(beatsText(gapAt + Frac(4, meas.beatType), meas.beatType));
                    s.issues << Issue{m, st, Confidence::Medium, why};
                    for (Note& n : s.notes) if (n.measure == m && n.staff == st) worsen(n, Confidence::Medium, why);
                    continue;
                }
            }
            if (pickup || !(fill < meas.expected)) continue;
            ++sum.measuresShort;
            const QString why = QStringLiteral("Measure %1: the %2 has %3 of %4 beats — a note or rest may be missing")
                                    .arg(meas.number, staffWord(st), beatsText(fill, meas.beatType)).arg(meas.beats);
            s.issues << Issue{m, st, Confidence::Medium, why};
            for (Note& n : s.notes) if (n.measure == m && n.staff == st) worsen(n, Confidence::Medium, why);
        }
    }

    // Alterations: the key signature and the accidentals before it in the measure.
    {
        Score probe = s;
        for (int m = 0; m <= last; ++m)
            for (int st : staves) resolveAccidentals(&probe, m, st, true);
        for (int i = 0; i < s.notes.size(); ++i) {
            Note& n = s.notes[i];
            if (n.edited || n.added || n.accidental != kNoAccidental) continue;
            if (probe.notes[i].alter != n.alter)
                worsen(n, Confidence::Medium, QStringLiteral("Its ♯/♭ doesn't follow the key signature and the measure's accidentals — one may be misread"));
        }
    }

    for (const Note& n : s.notes) {
        if (n.confidence == Confidence::High) ++sum.high;
        else if (n.confidence == Confidence::Medium) ++sum.medium;
        else ++sum.low;
    }
    std::stable_sort(s.issues.begin(), s.issues.end(), [](const Issue& a, const Issue& b) { return a.measure < b.measure; });
    return sum;
}

} // namespace Transcribe
