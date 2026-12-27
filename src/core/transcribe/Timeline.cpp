#include "Timeline.h"

#include <QHash>
#include <algorithm>
#include <cmath>
#include <numeric>

namespace Transcribe {

QVector<int> playingOrder(const Score& s, bool repeats) {
    const int n = int(s.measures.size());
    QVector<int> order;
    if (repeats && !s.playOrder.isEmpty()) {
        for (int m : s.playOrder) if (m >= 0 && m < n) order << m;
        return order;
    }
    if (!repeats) {
        for (int i = 0; i < n; ++i) order << i;
        return order;
    }
    int i = 0, sectionStart = 0, pass = 1;
    bool jumped = false, inEndings = false;
    QHash<int, int> played;
    int guard = 0;
    while (i < n && guard++ < n * 16 + 64) {
        const Measure& m = s.measures[i];
        const bool arrivedByJump = jumped;
        jumped = false;
        if (m.repeatStart && !arrivedByJump) { sectionStart = i; pass = 1; }
        if (m.endings.isEmpty() && inEndings && !arrivedByJump) { inEndings = false; pass = 1; sectionStart = i; }
        if (!m.endings.isEmpty()) {
            inEndings = true;
            if (!m.endings.contains(pass)) { ++i; continue; }
        }
        order << i;
        if (m.repeatEnd > 0) {
            int& times = played[i];
            if (times + 1 < m.repeatEnd) {
                ++times;
                ++pass;
                i = sectionStart;
                jumped = true;
                inEndings = false;
                continue;
            }
            times = 0;
            if (!inEndings) { pass = 1; sectionStart = i + 1; }
        }
        ++i;
    }
    return order;
}

Performance perform(const Score& s, bool repeats) {
    Performance p;
    p.order = playingOrder(s, repeats);
    QHash<int, QVector<int>> notesIn, tempoIn, pedalIn;
    for (int k = 0; k < s.notes.size(); ++k) notesIn[s.notes[k].measure] << k;
    for (int k = 0; k < s.tempos.size(); ++k) tempoIn[s.tempos[k].measure] << k;
    for (int k = 0; k < s.markings.size(); ++k)
        if (s.markings[k].kind == QLatin1String("pedal")) pedalIn[s.markings[k].measure] << k;
    Frac t;
    int lastBeats = -1, lastType = -1, lastFifths = 99, came = -1;
    const bool jumps = !s.playOrder.isEmpty();
    QVector<double> bpmBefore;
    QVector<bool> pedalBefore;
    if (jumps) {
        double bpm = s.tempos.isEmpty() ? 100.0 : s.tempos.first().bpm;
        bool down = false;
        for (int m = 0; m < s.measures.size(); ++m) {
            bpmBefore << bpm;
            pedalBefore << down;
            for (int k : tempoIn.value(m)) bpm = s.tempos[k].bpm;
            for (int k : pedalIn.value(m)) down = s.markings[k].text != QLatin1String("stop");
        }
    }
    for (int m : p.order) {
        const Measure& meas = s.measures[m];
        p.orderStart << t;
        if (jumps && came >= 0 && m != came + 1) {
            p.tempos << qMakePair(t, bpmBefore[m]);
            const bool held = came + 1 < pedalBefore.size() ? pedalBefore[came + 1] : !p.pedals.isEmpty() && p.pedals.last().down;
            if (held != pedalBefore[m]) p.pedals << Performance::Pedal{t, pedalBefore[m]};
        }
        came = m;
        if (meas.beats != lastBeats || meas.beatType != lastType) {
            p.times << Performance::Sig{t, meas.beats, meas.beatType};
            lastBeats = meas.beats;
            lastType = meas.beatType;
        }
        if (meas.fifths != lastFifths) { p.keys << Performance::Key{t, meas.fifths}; lastFifths = meas.fifths; }
        for (int k : tempoIn.value(m)) p.tempos << qMakePair(t + s.tempos[k].offset, s.tempos[k].bpm);
        for (int k : notesIn.value(m)) {
            const Note& n = s.notes[k];
            if (n.duration.num <= 0) continue;
            p.notes << PerformedNote{n.id, t + n.offset, n.duration, n.midi, n.velocity, n.staff, n.hand};
        }
        for (int k : pedalIn.value(m)) {
            const Marking& mk = s.markings[k];
            const Frac at = t + mk.offset;
            if (mk.text == QLatin1String("start")) p.pedals << Performance::Pedal{at, true};
            else if (mk.text == QLatin1String("stop")) p.pedals << Performance::Pedal{at, false};
            else if (mk.text == QLatin1String("change")) { p.pedals << Performance::Pedal{at, false} << Performance::Pedal{at, true}; }
        }
        t += meas.length;
    }
    p.end = t;
    std::stable_sort(p.notes.begin(), p.notes.end(), [](const PerformedNote& a, const PerformedNote& b) {
        return a.start != b.start ? a.start < b.start : a.midi < b.midi;
    });
    std::stable_sort(p.tempos.begin(), p.tempos.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    if (p.tempos.isEmpty() || p.tempos.first().first.num != 0) p.tempos.prepend(qMakePair(Frac(), s.tempos.isEmpty() ? 100.0 : s.tempos.first().bpm));
    for (const PerformedNote& n : p.notes) p.end = std::max(p.end, n.start + n.duration);
    return p;
}

double Performance::seconds(const Frac& t) const {
    double secs = 0;
    for (int i = 0; i < tempos.size(); ++i) {
        const Frac from = tempos[i].first;
        if (!(from < t)) break;
        const Frac to = i + 1 < tempos.size() && tempos[i + 1].first < t ? tempos[i + 1].first : t;
        secs += (to - from).value() * 60.0 / std::max(1.0, tempos[i].second);
    }
    return secs;
}

Frac Performance::at(double secs) const {
    double left = std::max(0.0, secs);
    for (int i = 0; i < tempos.size(); ++i) {
        const double bpm = std::max(1.0, tempos[i].second);
        const bool last = i + 1 >= tempos.size();
        const double span = last ? 1e18 : (tempos[i + 1].first - tempos[i].first).value() * 60.0 / bpm;
        if (left <= span) return tempos[i].first + Frac(qint64(std::llround(left * bpm / 60.0 * 3840)), 3840);
        left -= span;
    }
    return end;
}

int Performance::occurrenceAt(const Frac& t) const {
    int k = -1;
    for (int i = 0; i < orderStart.size(); ++i) {
        if (t < orderStart[i]) break;
        k = i;
    }
    return k;
}

namespace {
void putVarLen(QByteArray& b, quint32 v) {
    quint8 bytes[5];
    int n = 0;
    bytes[n++] = quint8(v & 0x7F);
    while ((v >>= 7)) bytes[n++] = quint8((v & 0x7F) | 0x80);
    while (n--) b.append(char(bytes[n]));
}
void put32(QByteArray& b, quint32 v) { for (int s = 24; s >= 0; s -= 8) b.append(char((v >> s) & 0xFF)); }
void put16(QByteArray& b, quint16 v) { b.append(char(v >> 8)); b.append(char(v & 0xFF)); }

struct Event {
    qint64 tick = 0;
    int order = 0;
    QByteArray bytes;
    int pitch = -1;
    int noteIndex = -1;
    bool on = false;
};

QByteArray meta(quint8 type, const QByteArray& data) {
    QByteArray b;
    b.append(char(0xFF));
    b.append(char(type));
    putVarLen(b, quint32(data.size()));
    b.append(data);
    return b;
}

QByteArray chunk(const QVector<Event>& events, qint64 end) {
    QByteArray body;
    qint64 last = 0;
    for (const Event& e : events) {
        putVarLen(body, quint32(std::max<qint64>(0, e.tick - last)));
        body.append(e.bytes);
        last = e.tick;
    }
    putVarLen(body, quint32(std::max<qint64>(0, end - last)));
    body.append(meta(0x2F, {}));
    QByteArray out("MTrk");
    put32(out, quint32(body.size()));
    out.append(body);
    return out;
}

void sortEvents(QVector<Event>& v) {
    std::stable_sort(v.begin(), v.end(), [](const Event& a, const Event& b) { return a.tick != b.tick ? a.tick < b.tick : a.order < b.order; });
}
}

double writtenQuarters(const Score& score, const Performance& played, double seconds) {
    const Frac q = played.at(seconds);
    const int k = played.occurrenceAt(q);
    if (k < 0 || k >= played.order.size()) return -1;
    return (score.measureStart(played.order[k]) + (q - played.orderStart[k])).value();
}

QByteArray toMidi(const Score& score, const Performance& p, const MidiOptions& o, int* ppqOut) {
    qint64 ppq = 480;
    auto need = [&](const Frac& f) { ppq = std::lcm(ppq, f.den); };
    for (const PerformedNote& n : p.notes) { need(n.start); need(n.duration); }
    for (const auto& t : p.tempos) need(t.first);
    const bool exact = ppq <= 32767;
    if (!exact) ppq = 960;
    if (ppqOut) *ppqOut = int(ppq);
    auto tick = [&](const Frac& f) { return qint64(std::llround(f.value() * double(ppq))); };

    QVector<Event> conductor;
    const QString title = o.title.isEmpty() ? score.title : o.title;
    if (!title.isEmpty()) conductor << Event{0, 0, meta(0x03, title.toUtf8())};
    for (const auto& t : p.tempos) {
        const quint32 us = quint32(std::clamp(std::llround(60000000.0 / std::max(1.0, t.second)), 1LL, 16777215LL));
        QByteArray d;
        d.append(char((us >> 16) & 0xFF));
        d.append(char((us >> 8) & 0xFF));
        d.append(char(us & 0xFF));
        conductor << Event{tick(t.first), 1, meta(0x51, d)};
    }
    for (const auto& sig : p.times) {
        int pow2 = 0;
        while ((1 << pow2) < sig.beatType && pow2 < 7) ++pow2;
        QByteArray d;
        d.append(char(std::clamp(sig.beats, 1, 255)));
        d.append(char(pow2));
        d.append(char(24));
        d.append(char(8));
        conductor << Event{tick(sig.at), 2, meta(0x58, d)};
    }
    for (const auto& k : p.keys) {
        QByteArray d;
        d.append(char(qint8(std::clamp(k.fifths, -7, 7))));
        d.append(char(0));
        conductor << Event{tick(k.at), 3, meta(0x59, d)};
    }
    sortEvents(conductor);

    struct TrackSpec { QString name; int channel; };
    QVector<TrackSpec> specs;
    auto trackOf = [&](const PerformedNote& n) -> int {
        if (!o.trackPerHand) return 0;
        if (n.hand == Hand::Right) return 0;
        if (n.hand == Hand::Left) return 1;
        return n.staff <= 1 ? 0 : 1;
    };
    if (o.trackPerHand) specs = {{QStringLiteral("Right hand"), 0}, {QStringLiteral("Left hand"), 1}};
    else specs = {{QStringLiteral("Piano"), 0}};
    QVector<QVector<Event>> tracks(specs.size());
    for (int t = 0; t < specs.size(); ++t) {
        tracks[t] << Event{0, 0, meta(0x03, specs[t].name.toUtf8())};
        QByteArray prog;
        prog.append(char(0xC0 | specs[t].channel));
        prog.append(char(0));
        tracks[t] << Event{0, 1, prog};
    }
    QHash<QString, int> seen;
    QVector<bool> keep(p.notes.size(), true);
    for (int i = 0; i < p.notes.size(); ++i) {
        const PerformedNote& n = p.notes[i];
        const QString key = QStringLiteral("%1|%2|%3").arg(tick(n.start)).arg(n.midi).arg(trackOf(n));
        if (seen.contains(key)) {
            const int j = seen.value(key);
            if (p.notes[j].duration < n.duration) { keep[j] = false; seen.insert(key, i); }
            else keep[i] = false;
        } else seen.insert(key, i);
    }
    QVector<QVector<Event>> raw(specs.size());
    for (int i = 0; i < p.notes.size(); ++i) {
        if (!keep[i]) continue;
        const PerformedNote& n = p.notes[i];
        const int t = trackOf(n);
        const int ch = specs[t].channel;
        const int pitch = std::clamp(n.midi, 0, 127);
        const qint64 on = tick(n.start), off = std::max(on + 1, tick(n.start + n.duration));
        QByteArray onB, offB;
        onB.append(char(0x90 | ch)); onB.append(char(pitch)); onB.append(char(std::clamp(n.velocity, 1, 127)));
        offB.append(char(0x80 | ch)); offB.append(char(pitch)); offB.append(char(0));
        raw[t] << Event{off, 2, offB, pitch, i, false} << Event{on, 4, onB, pitch, i, true};
    }
    if (o.pedal && !p.pedals.isEmpty()) {
        const int t = specs.size() > 1 ? 1 : 0;
        for (const auto& pd : p.pedals) {
            QByteArray cc;
            cc.append(char(0xB0 | specs[t].channel));
            cc.append(char(64));
            cc.append(char(pd.down ? 127 : 0));
            raw[t] << Event{tick(pd.at), pd.down ? 3 : 2, cc};
        }
    }
    for (int t = 0; t < specs.size(); ++t) {
        sortEvents(raw[t]);
        QHash<int, int> sounding;
        QVector<Event> out = tracks[t];
        for (const Event& e : raw[t]) {
            if (e.pitch < 0) { out << e; continue; }
            if (e.on) {
                if (sounding.contains(e.pitch)) {
                    QByteArray offB;
                    offB.append(char((e.bytes.at(0) & 0x0F) | 0x80));
                    offB.append(char(e.pitch));
                    offB.append(char(0));
                    out << Event{e.tick, 2, offB};
                }
                sounding.insert(e.pitch, e.noteIndex);
                out << e;
            } else {
                if (sounding.value(e.pitch, -1) != e.noteIndex) continue;
                sounding.remove(e.pitch);
                out << e;
            }
        }
        tracks[t] = out;
    }
    QByteArray file("MThd");
    put32(file, 6);
    put16(file, 1);
    put16(file, quint16(1 + specs.size()));
    put16(file, quint16(ppq));
    file.append(chunk(conductor, tick(p.end)));
    for (const auto& t : tracks) file.append(chunk(t, tick(p.end)));
    return file;
}

}
