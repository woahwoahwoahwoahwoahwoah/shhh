#include "AudioMidi.h"

#include <QFileInfo>
#include <QHash>
#include <algorithm>
#include <cmath>
#include <functional>

namespace Audio {

namespace {
void varLen(QByteArray& out, quint32 v) {
    quint8 buf[5];
    int n = 0;
    buf[n++] = v & 0x7F;
    while ((v >>= 7)) buf[n++] = quint8(0x80 | (v & 0x7F));
    while (n) out.append(char(buf[--n]));
}
void be32(QByteArray& out, quint32 v) { for (int s = 24; s >= 0; s -= 8) out.append(char((v >> s) & 0xFF)); }
void be16(QByteArray& out, quint16 v) { out.append(char(v >> 8)); out.append(char(v & 0xFF)); }
void chunk(QByteArray& file, const char* id, const QByteArray& body) {
    file.append(id, 4);
    be32(file, quint32(body.size()));
    file.append(body);
}
void meta(QByteArray& track, quint32 delta, quint8 type, const QByteArray& data) {
    varLen(track, delta);
    track.append(char(0xFF));
    track.append(char(type));
    varLen(track, quint32(data.size()));
    track.append(data);
}
QByteArray tempoBytes(quint32 us) {
    us = std::clamp<quint32>(us, 1, 0xFFFFFF);
    return QByteArray().append(char((us >> 16) & 0xFF)).append(char((us >> 8) & 0xFF)).append(char(us & 0xFF));
}
} // namespace

QByteArray toMidi(const Transcription& t, const MidiOptions& o, int* ppqOut) {
    constexpr int ppq = 960;
    if (ppqOut) *ppqOut = ppq;
    const Beats& b = t.beats;
    const int per = std::max(1, b.beatsPerBar);
    double first = 0;
    if (!t.notes.isEmpty()) {
        first = t.notes.first().start;
        for (const Note& n : t.notes) first = std::min(first, n.start);
    }
    // Where each moment falls, in beats: through the beats found, or at one steady tempo from
    // the downbeat (from the first note when there's no beat at all).
    const bool follow = o.followBeat && b.steady();
    const double bpm = b.bpm > 0 ? b.bpm : 120.0;
    std::function<double(double)> beatOf;
    double downbeat = 0;
    if (follow) {
        beatOf = [&b](double s) { return b.beatAt(s); };
        downbeat = b.downbeat;
    } else {
        const double anchor = b.isEmpty() ? first : b.times.value(b.downbeat, first);
        beatOf = [anchor, bpm](double s) { return (s - anchor) * bpm / 60.0; };
    }
    // The first bar: the one the first note falls in.
    const double firstBeat = beatOf(first);
    const double origin = downbeat + per * std::floor((firstBeat - downbeat) / per + 1e-9);
    auto tickOf = [&](double s) { return qint64(std::llround((beatOf(s) - origin) * ppq)); };

    // Track 0: the title, the time signature and the tempo map.
    QByteArray conductor;
    meta(conductor, 0, 0x03, o.title.toUtf8().left(120));
    meta(conductor, 0, 0x58, QByteArray().append(char(per)).append(char(2)).append(char(24)).append(char(8)));
    qint64 lastTick = 0;
    double lastEnd = first;
    for (const Note& n : t.notes) lastEnd = std::max(lastEnd, n.end);
    if (follow) {
        const int count = int(b.times.size());
        auto interval = [&](int k) {   // seconds from beat k to beat k+1 (the spacing goes on past the ends)
            if (k < 0) return b.times[1] - b.times[0];
            if (k >= count - 1) return b.times[count - 1] - b.times[count - 2];
            return b.times[k + 1] - b.times[k];
        };
        const int from = int(origin), to = int(std::ceil(beatOf(lastEnd))) + 1;
        quint32 current = 0;
        for (int k = from; k <= to; ++k) {
            const quint32 us = quint32(std::llround(interval(k) * 1e6));
            if (us == current) continue;
            const qint64 tick = qint64(k - from) * ppq;
            meta(conductor, quint32(tick - lastTick), 0x51, tempoBytes(us));
            lastTick = tick;
            current = us;
        }
    } else {
        meta(conductor, 0, 0x51, tempoBytes(quint32(std::llround(60e6 / bpm))));
    }
    meta(conductor, 0, 0x2F, {});

    // Whose note it is, of those there are: a note with no color of its own goes with the nearer hand.
    QVector<int> parts;
    for (const Note& n : t.notes) if (n.hand >= 0 && !parts.contains(n.hand)) parts << n.hand;
    std::sort(parts.begin(), parts.end());
    if (parts.size() > 15) parts.resize(1);
    if (parts.isEmpty()) parts << 0;
    auto partOf = [&parts](const Note& n) { const int i = int(parts.indexOf(n.hand)); return i >= 0 ? i : n.midi < 60 ? 0 : int(parts.size()) - 1; };

    // The piano. One pitch never overlaps itself: a note ends where the next of its
    // pitch starts; the same pitch twice at the same moment sounds once.
    struct Ev { qint64 tick; bool on; int pitch, velocity, part; };   // pitch < 0: the pedal of that number, pressed (velocity 127) or let go (0)
    QVector<Ev> evs;
    QVector<Note> notes = t.notes;
    std::stable_sort(notes.begin(), notes.end(), [](const Note& x, const Note& y) { return x.start != y.start ? x.start < y.start : x.midi < y.midi; });
    QHash<int, int> open;   // pitch → index in evs of its last note-off
    for (const Note& n : notes) {
        const int pitch = std::clamp(n.midi, 0, 127);
        const qint64 on = std::max<qint64>(0, tickOf(n.start));
        const qint64 off = std::max(on + 1, tickOf(n.end));
        if (const auto it = open.constFind(pitch); it != open.constEnd()) {
            Ev& previousOff = evs[*it];
            const qint64 previousOn = evs[*it - 1].tick;
            if (previousOn == on) { previousOff.tick = std::max(previousOff.tick, off); continue; }
            if (previousOff.tick > on) previousOff.tick = on;
        }
        evs.push_back({on, true, pitch, std::clamp(n.velocity, 1, 127), partOf(n)});
        evs.push_back({off, false, pitch, 0, partOf(n)});
        open.insert(pitch, int(evs.size()) - 1);
    }
    if (o.pedals)
        for (const Pedal& p : t.pedals) {
            const qint64 down = std::max<qint64>(0, tickOf(p.start)), up = tickOf(p.end);
            if (up <= down) continue;
            for (int part = 0; part < parts.size(); ++part) {
                evs.push_back({down, true, -p.control, 127, part});
                evs.push_back({up, false, -p.control, 0, part});
            }
        }
    std::stable_sort(evs.begin(), evs.end(), [](const Ev& x, const Ev& y) { return x.tick != y.tick ? x.tick < y.tick : (!x.on && y.on); });
    QByteArray file;
    QByteArray header;
    be16(header, 1);
    be16(header, quint16(1 + parts.size()));
    be16(header, ppq);
    chunk(file, "MThd", header);
    chunk(file, "MTrk", conductor);
    for (int part = 0; part < parts.size(); ++part) {
        const int channel = part < 9 ? part : part + 1;   // (the tenth is the drums')
        QByteArray piano;
        meta(piano, 0, 0x03, parts.size() == 1 ? QByteArrayLiteral("Piano") : parts.size() == 2 ? (part ? QByteArrayLiteral("Right hand") : QByteArrayLiteral("Left hand"))
                                                                                              : QByteArrayLiteral("Part ") + QByteArray::number(part + 1));
        varLen(piano, 0);
        piano.append(char(0xC0 | channel));
        piano.append(char(0));
        qint64 last = 0;
        for (const Ev& e : evs) {
            if (e.part != part) continue;
            varLen(piano, quint32(e.tick - last));
            last = e.tick;
            if (e.pitch < 0) {
                piano.append(char(0xB0 | channel));
                piano.append(char(-e.pitch));
                piano.append(char(e.velocity));
                continue;
            }
            piano.append(char((e.on ? 0x90 : 0x80) | channel));
            piano.append(char(e.pitch));
            piano.append(char(e.on ? e.velocity : 64));
        }
        meta(piano, 0, 0x2F, {});
        chunk(file, "MTrk", piano);
    }
    return file;
}

Transcribe::Performance performance(const Transcription& t) {
    using Transcribe::Frac;
    Transcribe::Performance p;
    p.tempos.push_back({Frac(0), 60.0});
    auto ms = [](double s) { return Frac(std::llround(s * 1000), 1000); };
    double end = t.duration;
    for (const Note& n : t.notes) {
        Transcribe::PerformedNote x;
        x.noteId = n.id;
        x.start = ms(n.start);
        x.duration = Frac(std::max<qint64>(1, std::llround(n.length() * 1000)), 1000);
        x.midi = n.midi;
        x.velocity = n.velocity;
        p.notes.push_back(x);
        end = std::max(end, n.end);
    }
    p.end = ms(end);
    return p;
}

QString nameFor(const Record& r) {
    if (!r.title.trimmed().isEmpty()) return r.title.trimmed();
    const QString base = QFileInfo(r.sourceName).completeBaseName().trimmed();
    return base.isEmpty() ? QStringLiteral("Recording") : base;
}

Transcribe::SheetConversion toSheet(const Transcription& t, const Record& r, const Settings& s, const QString& replaceSheetId) {
    if (t.notes.isEmpty()) {
        Transcribe::SheetConversion c;
        c.error = QStringLiteral("There are no notes to make a sheet of");
        return c;
    }
    MidiOptions o;
    o.followBeat = s.followBeat;
    o.title = nameFor(r);
    return Transcribe::sheetFromMidi(toMidi(t, o), r.sourceName.isEmpty() ? QStringLiteral("recording") : r.sourceName, nameFor(r),
                                     s.foldOutOfRange, s.transpose, replaceSheetId, s.brackets);
}

int quantize(Transcription* t, const QList<int>& ids, int division, double strength) {
    strength = std::clamp(strength, 0.0, 1.0);
    division = std::max(1, division);
    const Beats& b = t->beats;
    int moved = 0;
    for (int id : ids) {
        Note* n = t->find(id);
        if (!n) continue;
        const double start = b.snap(n->start, division);
        double end = b.snap(n->end, division);
        if (end <= start + 1e-6) end = b.timeOfBeat(b.beatAt(start) + 1.0 / division);
        const double s2 = std::max(0.0, n->start + (start - n->start) * strength);
        const double e2 = std::max(s2 + 0.01, n->end + (end - n->end) * strength);
        if (std::abs(s2 - n->start) < 0.0005 && std::abs(e2 - n->end) < 0.0005) continue;
        n->start = s2;
        n->end = e2;
        n->edited = true;
        ++moved;
    }
    t->sort();
    return moved;
}

} // namespace Audio
