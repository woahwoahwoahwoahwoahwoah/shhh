#include "MidiScore.h"
#include "RawScore.h"

#include <algorithm>

namespace Transcribe {

namespace {
constexpr int kMostMeasures = 20000;

struct Bars {
    QVector<qint64> starts;
    QVector<Measure> measures;
};

Bars barsOf(const Midi::File& file, qint64 end) {
    const qint64 quarter = std::max(1, file.division);
    QVector<Midi::Meter> meters = file.smpte ? QVector<Midi::Meter>() : file.meters;
    if (meters.isEmpty() || meters.first().tick > 0) meters.prepend(Midi::Meter{});
    const qint64 shortest = end / kMostMeasures + 1;
    Bars b;
    int at = 0;
    for (qint64 tick = 0; tick < end || b.starts.isEmpty();) {
        while (at + 1 < meters.size() && meters[at + 1].tick <= tick) ++at;
        const Midi::Meter& meter = meters[at];
        const qint64 whole = std::max(shortest, quarter * 4 * meter.beats / meter.beatType);
        qint64 next = tick + whole;
        if (at + 1 < meters.size() && meters[at + 1].tick < next) next = std::max(tick + std::min(shortest, whole), meters[at + 1].tick);
        Measure m;
        m.length = Frac(next - tick, quarter);
        m.expected = Frac(whole, quarter);
        m.beats = meter.beats;
        m.beatType = meter.beatType;
        b.starts << tick;
        b.measures << m;
        tick = next;
    }
    const bool pickup = b.measures.size() > 1 && b.measures[0].length < b.measures[1].length;
    b.measures[0].implicit = pickup;
    for (int i = 0; i < b.measures.size(); ++i) b.measures[i].number = QString::number(pickup ? i : i + 1);
    return b;
}
}

MidiScore scoreFromMidi(const Midi::File& file, const QList<int>& parts) {
    MidiScore out;
    out.facts.format = QStringLiteral("MIDI");
    out.facts.composer = file.author;

    QVector<QVector<int>> tracksOf;
    const Midi::Track* before = nullptr;
    for (const Midi::Track& t : file.tracks) {
        if (!t.notes) continue;
        if (before && before->name == t.name && before->channels == t.channels) {
            tracksOf.last() << t.index;
            ScorePart& p = out.facts.parts.last();
            ++p.staves;
            p.notes += t.notes;
        } else {
            tracksOf << QVector<int>{t.index};
            ScorePart p;
            p.name = t.name;
            p.notes = t.notes;
            p.program = t.program;
            p.drums = t.percussionOnly();
            out.facts.parts << p;
        }
        before = &t;
    }
    QVector<ScorePart>& found = out.facts.parts;
    for (ScorePart& p : found) p.keyboard = isKeyboard(p);
    if (found.size() == 2 && found[0].staves == 1 && found[1].staves == 1 && found[0].name.contains(QLatin1String("right"), Qt::CaseInsensitive)
        && found[1].name.contains(QLatin1String("left"), Qt::CaseInsensitive)) {
        ScorePart both = found[0];
        both.name = QStringLiteral("Piano");
        both.keyboard = true;
        both.staves = 2;
        both.notes += found[1].notes;
        found = {both};
        tracksOf = {tracksOf[0] + tracksOf[1]};
    }

    QSet<int> chosen;
    for (int p : parts) if (p >= 0 && p < found.size() && !found[p].drums) chosen.insert(p);
    if (chosen.isEmpty()) {
        const bool keyboards = std::any_of(found.begin(), found.end(), [](const ScorePart& p) { return p.keyboard; });
        for (int p = 0; p < found.size(); ++p) if (!found[p].drums && (found[p].keyboard || !keyboards)) chosen.insert(p);
    }

    struct Place { int staff; Hand hand; };
    QHash<int, Place> placeOf;
    int staves = 0;
    for (int p = 0; p < found.size(); ++p) {
        found[p].chosen = chosen.contains(p);
        if (!found[p].chosen) continue;
        const QVector<int>& of = tracksOf[p];
        for (int s = 0; s < of.size(); ++s) {
            const Hand hand = of.size() != 2 ? Hand::Unknown : s ? Hand::Left : Hand::Right;
            placeOf.insert(of[s], {++staves, hand});
            out.tracks.insert(of[s]);
        }
    }

    qint64 end = 1;
    for (const Midi::Note& n : file.notes) end = std::max(end, n.endTick);
    const Bars bars = barsOf(file, end);
    out.score.measures = bars.measures;
    out.barTicks = bars.starts;
    const qint64 quarter = std::max(1, file.division);
    auto measureAt = [&](qint64 tick) {
        return int(std::upper_bound(bars.starts.begin(), bars.starts.end(), tick) - bars.starts.begin()) - 1;
    };
    for (const Midi::Note& n : file.notes) {
        const auto place = placeOf.constFind(n.track);
        if (place == placeOf.constEnd() || n.channel == 9) continue;
        Note note;
        note.id = out.score.nextId++;
        note.midi = n.pitch;
        spell(n.pitch, 0, &note.step, &note.alter, &note.octave);
        note.measure = measureAt(n.tick);
        note.offset = Frac(n.tick - bars.starts[note.measure], quarter);
        note.duration = Frac(n.endTick - n.tick, quarter);
        note.velocity = n.velocity;
        note.staff = place->staff;
        note.hand = place->hand;
        out.score.notes << note;
    }

    auto tempo = [&](qint64 tick, double bpm) {
        const int m = measureAt(tick);
        out.score.tempos << Tempo{m, Frac(tick - bars.starts[m], quarter), bpm, {}};
    };
    if (file.smpte) tempo(0, 60);
    else {
        if (file.tempos.isEmpty() || file.tempos.first().first > 0) tempo(0, 120);
        for (const auto& [tick, us] : file.tempos) if (tick < end) tempo(tick, 60e6 / us);
    }
    return out;
}

}
