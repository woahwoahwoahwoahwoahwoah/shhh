#include "Midi.h"
#include "Paths.h"

#include <QFile>
#include <QSettings>
#include <QHash>
#include <QJsonArray>
#include <algorithm>

namespace Midi {

namespace {
constexpr qint64 kMaxFileBytes = 16 * 1024 * 1024;
constexpr int kMaxNotes = 200000;
constexpr int kMaxPedals = 200000;
constexpr int kSustain = 64, kAllReset = 121;
constexpr qint64 kMaxTicks = qint64(1) << 36;

struct Reader {
    const QByteArray& d;
    qsizetype pos = 0, end = 0;
    bool ok = true;
    quint8 byte() {
        if (pos >= end) { ok = false; return 0; }
        return quint8(d[pos++]);
    }
    quint32 be(int n) {
        quint32 v = 0;
        for (int i = 0; i < n; ++i) v = (v << 8) | byte();
        return v;
    }
    quint32 varLen() {
        quint32 v = 0;
        for (int i = 0; i < 4; ++i) {
            const quint8 b = byte();
            v = (v << 7) | (b & 0x7F);
            if (!(b & 0x80)) return v;
        }
        ok = false;
        return v;
    }
};
}

qint64 File::tickToUs(qint64 tick) const {
    if (smpte) return division > 0 ? tick * 1000000 / division : 0;
    qint64 us = 0, lastTickAt = 0;
    int tempo = 500000;
    for (const auto& [t, uspq] : tempos) {
        if (t >= tick) break;
        us += (t - lastTickAt) * tempo / division;
        lastTickAt = t;
        tempo = uspq;
    }
    return us + (tick - lastTickAt) * tempo / division;
}

bool parse(const QByteArray& data, File* out, QString* error) {
    auto fail = [&](const QString& m) { if (error) *error = m; return false; };
    if (data.size() > kMaxFileBytes) return fail(QStringLiteral("The file is too large to be a MIDI file (over 16 MB)"));
    if (data.size() < 14 || !data.startsWith("MThd")) return fail(QStringLiteral("This isn't a MIDI file (no MThd header)"));
    File f;
    Reader r{data, 4, data.size()};
    const quint32 headerLen = r.be(4);
    if (headerLen < 6) return fail(QStringLiteral("The MIDI header is damaged"));
    f.format = int(r.be(2));
    const int trackCount = int(r.be(2));
    const quint16 division = quint16(r.be(2));
    r.pos = 8 + headerLen;
    if (division & 0x8000) {
        const int fps = -qint8(division >> 8);
        const int perFrame = division & 0xFF;
        f.smpte = true;
        f.division = std::max(1, (fps == 29 ? 30 : fps) * perFrame);
        f.warnings << QStringLiteral("Timed in SMPTE frames, converted to real time");
    } else {
        f.division = std::max(1, int(division));
    }
    if (f.format > 2) return fail(QStringLiteral("Unknown MIDI format %1").arg(f.format));
    if (f.format == 2) f.warnings << QStringLiteral("Format 2 (independent patterns): tracks are read as if played together");
    int sysex = 0, controllers = 0, bends = 0, unclosed = 0, unknownChunks = 0;
    for (int t = 0; t < trackCount && r.pos + 8 <= data.size(); ++t) {
        const QByteArray id = data.mid(r.pos, 4);
        r.pos += 4;
        const quint32 len = r.be(4);
        if (!r.ok || r.pos + qsizetype(len) > data.size()) return fail(QStringLiteral("Track %1 is cut short").arg(t + 1));
        if (id != "MTrk") { ++unknownChunks; r.pos += len; --t; continue; }
        Reader tr{data, r.pos, r.pos + qsizetype(len)};
        r.pos += len;
        Track track;
        track.index = int(f.tracks.size());
        qint64 tick = 0;
        quint8 status = 0;
        QHash<int, QVector<QPair<qint64, int>>> open;
        while (tr.ok && tr.pos < tr.end) {
            tick += tr.varLen();
            if (tick > kMaxTicks) return fail(QStringLiteral("Track %1's timing is damaged (events days into the music)").arg(t + 1));
            quint8 b = tr.byte();
            if (b < 0x80) {
                if (!status) return fail(QStringLiteral("Track %1 has data without a status byte").arg(t + 1));
                --tr.pos;
                b = status;
            } else if (b < 0xF0) {
                status = b;
            }
            if (b == 0xFF) {
                const quint8 type = tr.byte();
                const quint32 n = tr.varLen();
                if (!tr.ok || qsizetype(n) > tr.end - tr.pos) return fail(QStringLiteral("Track %1 is cut short").arg(t + 1));
                const QByteArray payload = data.mid(tr.pos, n);
                tr.pos += n;
                if ((type == 0x01 || type == 0x02) && n <= 2048) {
                    const QString text = (payload.isValidUtf8() ? QString::fromUtf8(payload) : QString::fromLatin1(payload)).simplified();
                    if (type == 0x02 && f.credit.isEmpty()) f.credit = text;
                    if (f.author.isEmpty() && (text.startsWith("Composer:", Qt::CaseInsensitive) || text.startsWith("Author:", Qt::CaseInsensitive)))
                        f.author = text.section(':', 1).trimmed();
                } else if (type == 0x03 && track.name.isEmpty()) track.name = QString::fromLatin1(payload).simplified();
                else if (type == 0x51 && n == 3)
                    f.tempos.push_back({tick, (quint8(payload[0]) << 16) | (quint8(payload[1]) << 8) | quint8(payload[2])});
                else if (type == 0x58 && n >= 2) {
                    const Meter meter{tick, std::max(1, int(quint8(payload[0]))), 1 << std::min(6, int(quint8(payload[1])))};
                    f.meters << meter;
                    if (tick == 0 && f.timeSigNumerator == 4 && f.timeSigDenominator == 4) {
                        f.timeSigNumerator = meter.beats;
                        f.timeSigDenominator = meter.beatType;
                    }
                } else if (type == 0x2F) break;
                continue;
            }
            if (b == 0xF0 || b == 0xF7) {
                ++sysex;
                const quint32 n = tr.varLen();
                if (!tr.ok || qsizetype(n) > tr.end - tr.pos) return fail(QStringLiteral("Track %1 is cut short").arg(t + 1));
                tr.pos += n;
                continue;
            }
            if (b >= 0xF0) return fail(QStringLiteral("Track %1 has an unexpected system event").arg(t + 1));
            const int kind = b & 0xF0, channel = b & 0x0F;
            const int a = tr.byte();
            const int bb = (kind == 0xC0 || kind == 0xD0) ? 0 : tr.byte();
            const int key = channel * 128 + (a & 0x7F);
            if (kind == 0x90 && bb > 0) {
                open[key].push_back({tick, bb});
            } else if (kind == 0x80 || (kind == 0x90 && bb == 0)) {
                auto& starts = open[key];
                if (starts.isEmpty()) continue;
                const auto [start, vel] = starts.takeFirst();
                if (f.notes.size() < kMaxNotes)
                    f.notes.push_back({start, std::max(tick, start + 1), a & 0x7F, vel, channel, track.index});
                ++track.notes;
                track.channels.insert(channel);
                track.minPitch = std::min(track.minPitch, a & 0x7F);
                track.maxPitch = std::max(track.maxPitch, a & 0x7F);
            } else if (kind == 0xB0 && (a == kSustain || a == kAllReset)) {
                if (f.pedals.size() < kMaxPedals) f.pedals.push_back({tick, a == kSustain && bb >= 64, channel, track.index});
            } else if (kind == 0xB0) ++controllers;
            else if (kind == 0xE0) ++bends;
            else if (kind == 0xC0 && track.program < 0) track.program = a & 0x7F;
        }
        if (!tr.ok) return fail(QStringLiteral("Track %1 is damaged").arg(t + 1));
        for (auto it = open.begin(); it != open.end(); ++it)
            for (const auto& [start, vel] : it.value()) {
                ++unclosed;
                if (f.notes.size() < kMaxNotes)
                    f.notes.push_back({start, std::max(tick, start + 1), it.key() % 128, vel, it.key() / 128, track.index});
                ++track.notes;
                track.channels.insert(it.key() / 128);
            }
        if (track.name.isEmpty()) track.name = QStringLiteral("Track %1").arg(track.index + 1);
        f.lastTick = std::max(f.lastTick, tick);
        f.tracks << track;
    }
    if (f.tracks.isEmpty()) return fail(QStringLiteral("The file has no tracks"));
    if (f.notes.isEmpty()) return fail(QStringLiteral("The file has no notes"));
    std::stable_sort(f.tempos.begin(), f.tempos.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::stable_sort(f.meters.begin(), f.meters.end(), [](const Meter& a, const Meter& b) { return a.tick < b.tick; });
    for (auto& tempo : f.tempos) tempo.second = std::max(1, tempo.second);
    if (f.seconds() > 12 * 3600 || f.seconds() < 0)
        return fail(QStringLiteral("The file's timing is damaged: its notes run %1 hours long").arg(int(f.seconds() / 3600)));
    if (f.notes.size() >= kMaxNotes) f.warnings << QStringLiteral("Only the first %1 notes were read").arg(kMaxNotes);
    std::stable_sort(f.pedals.begin(), f.pedals.end(), [](const Pedal& a, const Pedal& b) { return a.tick < b.tick; });
    std::stable_sort(f.notes.begin(), f.notes.end(), [](const Note& a, const Note& b) {
        return a.tick != b.tick ? a.tick < b.tick : a.pitch < b.pitch;
    });
    if (f.tempos.size() > 1) f.warnings << QStringLiteral("%1 tempo changes, followed exactly").arg(f.tempos.size() - 1);
    if (unclosed) f.warnings << QStringLiteral("%1 note%2 never ended. They last until the end of their track").arg(unclosed).arg(unclosed == 1 ? "" : "s");
    if (controllers || bends) f.warnings << QStringLiteral("Controller and pitch-bend events other than the sustain pedal are ignored (a piano game can't play them)");
    if (sysex) f.warnings << QStringLiteral("%1 system-exclusive message%2 ignored").arg(sysex).arg(sysex == 1 ? "" : "s");
    if (unknownChunks) f.warnings << QStringLiteral("%1 unknown chunk%2 skipped").arg(unknownChunks).arg(unknownChunks == 1 ? "" : "s");
    *out = f;
    return true;
}

bool parseFile(const QString& path, File* out, QString* error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) { if (error) *error = QStringLiteral("The file couldn't be opened"); return false; }
    if (file.size() > kMaxFileBytes) { if (error) *error = QStringLiteral("The file is too large to be a MIDI file (over 16 MB)"); return false; }
    return parse(file.readAll(), out, error);
}

Brackets Brackets::load(const QString& prefix) {
    QSettings& s = Paths::settings();
    Brackets b;
    b.chords = s.value(prefix + QStringLiteral("/bracketChords"), b.chords).toBool();
    b.runs = s.value(prefix + QStringLiteral("/bracketRuns"), b.runs).toBool();
    b.runGapMs = std::clamp(s.value(prefix + QStringLiteral("/bracketRunGapMs"), b.runGapMs).toInt(), kRunGapMin, kRunGapMax);
    return b;
}

void Brackets::save(const QString& prefix) const {
    QSettings& s = Paths::settings();
    s.setValue(prefix + QStringLiteral("/bracketChords"), chords);
    s.setValue(prefix + QStringLiteral("/bracketRuns"), runs);
    s.setValue(prefix + QStringLiteral("/bracketRunGapMs"), runGapMs);
}

QPair<int, int> Options::keyRange(int keys) {
    switch (keys) {
    case 49: return {36, 84};
    case 76: return {28, 103};
    case 88: return {Notation::kPianoLowest, Notation::kPianoHighest};
    default: return {Notation::kMidiOffset, Notation::kMidiOffset + Notation::keyCount() - 1};
    }
}

QString Options::keyRangeText(int keys) {
    const auto r = keyRange(keys);
    const int count = keyChoices().contains(keys) ? keys : 61;
    return QStringLiteral("%1 keys, %2 to %3").arg(count).arg(Notation::midiName(r.first), Notation::midiName(r.second));
}

namespace {
QVector<qint64> sustain(const File& file, const Options& o, const QSet<int>& channels) {
    QSet<int> silent;
    for (const Track& t : file.tracks) if (t.notes == 0) silent.insert(t.index);
    QSet<int> sounding;
    for (const Note& n : file.notes) sounding.insert(n.channel);
    QVector<qint64> changes;
    QSet<int> held;
    for (const Pedal& p : file.pedals) {
        if ((sounding.contains(p.channel) && !channels.contains(p.channel)) || (!o.tracks.isEmpty() && !o.tracks.contains(p.track) && !silent.contains(p.track))) continue;
        const bool was = !held.isEmpty();
        if (p.down) held.insert(p.channel);
        else held.remove(p.channel);
        if (was != !held.isEmpty()) changes << file.tickToUs(p.tick);
    }
    return changes;
}
}

Conversion convert(const File& file, const Options& o, const QString& sourceName) {
    Conversion c;
    c.warnings = file.warnings;
    struct Picked { qint64 us, endUs, tick; int key; int velocity; int sound; int track; };
    QVector<Picked> picked;
    const auto [lowest, highest] = Options::keyRange(o.keys);
    int beyond = 0;
    QSet<int> tracksUsed, channelsUsed;
    for (const Note& n : file.notes) {
        if (!o.tracks.isEmpty() && !o.tracks.contains(n.track)) continue;
        if (o.skipPercussion && n.channel == 9) continue;
        int sound = n.pitch + o.transpose;
        if (sound < lowest || sound > highest) {
            if (!o.foldOutOfRange) { ++c.dropped; continue; }
            sound = Notation::foldMidi(sound, lowest, highest);
            ++c.folded;
        }
        int key = sound - Notation::kMidiOffset;
        if (key < 0 || key >= Notation::keyCount()) {
            key = Notation::foldIntoRange(key);
            ++beyond;
        }
        picked.push_back({file.tickToUs(n.tick), file.tickToUs(n.endTick), n.tick, key, n.velocity, sound, n.track});
        tracksUsed.insert(n.track);
        channelsUsed.insert(n.channel);
    }
    c.notes = int(picked.size());
    if (picked.isEmpty()) {
        c.warnings << QStringLiteral("No notes in the chosen tracks");
        return c;
    }
    const qint64 tolerance = qint64(std::max(0, o.chordToleranceMs)) * 1000;
    const qint64 ticksPerBar = file.smpte ? 0 : qint64(file.division) * 4 * file.timeSigNumerator / std::max(1, file.timeSigDenominator);
    struct Moment {
        qint64 us = 0, endUs = 0, tick = 0;
        qint64 longestUs = 0;
        int velocity = 0;
        QVector<int> keys;
        QVector<qint64> offsets;
        QVector<qint64> lengths;
        QVector<int> velocities, sounds, tracks;
    };
    QVector<Moment> moments;
    for (int i = 0; i < picked.size();) {
        const qint64 onset = picked[i].us;
        struct Key { int key; qint64 offset, endUs; int velocity; int sound; int track; };
        QVector<Key> keys;
        const qint64 tick = picked[i].tick;
        int j = i;
        while (j < picked.size() && picked[j].us - onset <= (o.brackets.chords ? tolerance : 0)) {
            const Picked& p = picked[j];
            const auto at = std::find_if(keys.begin(), keys.end(), [&](const Key& k) { return k.key == p.key; });
            if (at != keys.end()) {
                if (p.us - onset == at->offset) { at->endUs = std::max(at->endUs, p.endUs); ++j; continue; }
                break;
            }
            keys.push_back({p.key, p.us - onset, p.endUs, p.velocity, p.sound, p.track});
            ++j;
        }
        i = j;
        auto moment = [&](const QVector<Key>& of) {
            Moment m;
            m.us = onset;
            m.tick = tick;
            for (const Key& k : of) {
                m.endUs = std::max(m.endUs, k.endUs);
                m.longestUs = std::max(m.longestUs, k.endUs - onset - k.offset);
                m.velocity = std::max(m.velocity, k.velocity);
                m.keys << k.key;
                m.offsets << k.offset;
                m.lengths << std::max<qint64>(1000, k.endUs - onset - k.offset);
                m.velocities << k.velocity;
                m.sounds << k.sound;
                m.tracks << k.track;
            }
            return m;
        };
        if (o.brackets.chords) {
            std::stable_sort(keys.begin(), keys.end(), [](const Key& a, const Key& b) { return a.key < b.key; });
            moments << moment(keys);
        } else {
            for (const Key& k : keys) moments << moment({k});
        }
    }
    const qint64 runGap = qint64(std::clamp(o.brackets.runGapMs, Brackets::kRunGapMin, Brackets::kRunGapMax)) * 1000;
    auto runEnd = [&](int from) {
        if (!o.brackets.runs) return from + 1;
        int to = from + 1;
        qint64 widest = 0;
        while (to < moments.size() && moments[to].us - moments[to - 1].us <= runGap) {
            widest = std::max(widest, moments[to].us - moments[to - 1].us);
            ++to;
        }
        if (to - from < 2 || to - from > Brackets::kRunMoments || widest == 0) return from + 1;
        QSet<int> seen;
        for (int m = from; m < to; ++m)
            for (int key : moments[m].keys) {
                if (seen.contains(key)) return from + 1;
                seen.insert(key);
            }
        if (from > 0 && moments[from].us - moments[from - 1].us < 2 * widest) return from + 1;
        if (to < moments.size() && moments[to].us - moments[to - 1].us < 2 * widest) return from + 1;
        return to;
    };
    QJsonArray events;
    QString text;
    qint64 previousBar = -1;
    const bool bars = o.lineBreakPerBar && (ticksPerBar > 0 || !o.barTicks.isEmpty());
    auto barOf = [&](qint64 tick) -> qint64 {
        if (!o.barTicks.isEmpty()) return std::upper_bound(o.barTicks.begin(), o.barTicks.end(), tick) - o.barTicks.begin();
        return ticksPerBar > 0 ? tick / ticksPerBar : 0;
    };
    for (int i = 0; i < moments.size();) {
        int to = i + 1;
        if (i == 0 || moments[i].us - moments[i - 1].us > runGap) to = runEnd(i);
        const Moment& first = moments[i];
        const bool run = to - i > 1;
        QString token;
        QJsonArray keyOffsets;
        QVector<qint64> keyLengths;
        QJsonArray keyVelocities, keyTracks, keyFolds;
        bool ownVelocity = false, folds = false;
        bool spread = run;
        qint64 end = 0, longest = 0;
        int velocity = 0;
        for (int m = i; m < to; ++m) {
            const Moment& x = moments[m];
            QString step;
            for (int k = 0; k < x.keys.size(); ++k) {
                const qint64 offset = x.us - first.us + x.offsets[k];
                step += Notation::keyAt(x.keys[k]);
                keyOffsets.append(double(offset));
                keyLengths << x.lengths[k];
                spread |= offset != 0;
                keyVelocities.append(x.velocities[k]);
                keyTracks.append(x.tracks[k]);
                const int fold = (x.sounds[k] - Notation::kMidiOffset - x.keys[k]) / 12;
                keyFolds.append(fold);
                folds |= fold != 0;
            }
            if (x.keys.size() > 1) { step = QLatin1Char('[') + step + QLatin1Char(']'); ++c.chords; }
            token += step;
            end = std::max(end, x.endUs);
            longest = std::max(longest, x.longestUs);
            velocity = std::max(velocity, x.velocity);
        }
        for (const QJsonValue& v : keyVelocities) ownVelocity |= v.toInt() != velocity;
        if (run) { token = QLatin1Char('{') + token + QLatin1Char('}'); ++c.runs; }
        const qint64 bar = barOf(first.tick);
        if (!text.isEmpty()) text += bars && bar != previousBar ? QStringLiteral("\n") : QStringLiteral(" ");
        previousBar = bar;
        text += token;
        QJsonObject ev{{"t", double(first.us)}, {"d", double(std::max<qint64>(1000, end - first.us))}, {"v", velocity}, {"tick", double(first.tick)}};
        if (spread) ev["o"] = keyOffsets;
        if (run) ev["h"] = double(std::max<qint64>(1000, longest));
        const qint64 whole = std::max<qint64>(1000, end - first.us);
        if (run || std::any_of(keyLengths.cbegin(), keyLengths.cend(), [whole](qint64 l) { return l != whole; })) {
            QJsonArray lengths;
            for (const qint64 l : keyLengths) lengths.append(double(l));
            ev["l"] = lengths;
        }
        if (ownVelocity) ev["kv"] = keyVelocities;
        if (tracksUsed.size() > 1) ev["k"] = keyTracks;
        if (folds) ev["f"] = keyFolds;
        events.append(ev);
        ++c.events;
        i = to;
    }
    c.text = text;
    c.seconds = file.seconds();
    QJsonArray trackNames, trackList;
    for (const Track& t : file.tracks) if (o.tracks.isEmpty() || o.tracks.contains(t.index)) trackNames.append(t.name);
    for (const Track& t : file.tracks)
        if (tracksUsed.contains(t.index)) trackList.append(QJsonObject{{"i", t.index}, {"n", t.name}});
    c.timing = QJsonObject{{"source", "midi"}, {"version", Timing::kKeyLengths}, {"file", sourceName}, {"division", file.division},
                           {"textHash", Timing::textHash(text)}, {"tracks", trackNames}, {"trackList", trackList}, {"events", events}};
    if (o.keys != 61) c.timing["keys"] = o.keys;
    const QVector<qint64> pedal = sustain(file, o, channelsUsed);
    c.pedals = int((pedal.size() + 1) / 2);
    c.timing = Timing::withPedal(c.timing, pedal);
    const QString range = Options::keyRangeText(o.keys).section(QLatin1String(", "), 1);
    if (c.folded) c.warnings << QStringLiteral("%1 note%2 outside %3 moved by octaves to fit").arg(c.folded).arg(c.folded == 1 ? "" : "s").arg(range);
    if (c.dropped) c.warnings << QStringLiteral("%1 note%2 outside %3 left out").arg(c.dropped).arg(c.dropped == 1 ? "" : "s").arg(range);
    if (beyond)
        c.warnings << QStringLiteral("%1 note%2 beyond the game's 61 keys shown an octave in. MIDI output with 88 Keys on plays %3 where %4")
                          .arg(beyond).arg(beyond == 1 ? "" : "s").arg(beyond == 1 ? "it" : "them").arg(beyond == 1 ? "it is" : "they are");
    return c;
}

QByteArray write(const Notation::Sheet& sheet, const Timing::Plan& plan, const QString& name, int holdMs, const QVector<QVector<int>>& velocities) {
    constexpr int ppq = 480, tempo = 500000;
    enum Kind { Lift, Off, On, Press };
    struct Ev { qint64 tick; Kind kind; int pitch; int velocity; };
    QVector<Ev> evs;
    auto ticks = [](qint64 ms) { return ms * ppq * 1000 / tempo; };
    if (!plan.notes.isEmpty() && plan.notes.first().pedalDown) evs.push_back({ticks(plan.notes.first().startMs), Press, 0, 0});
    for (int i = 0; i < sheet.events.size() && i < plan.notes.size(); ++i) {
        const auto& e = sheet.events[i];
        const auto& n = plan.notes[i];
        const int velocity = n.velocity > 0 ? n.velocity : 90;
        const QVector<int> each = velocities.value(i);
        int flat = 0;
        for (const Timing::PedalMove& m : n.pedal) evs.push_back({ticks(n.startMs + m.atMs), m.down ? Press : Lift, 0, 0});
        for (int s = 0; s < e.steps.size(); ++s)
            for (int k = 0; k < e.steps[s].keys.size(); ++k, ++flat) {
                const int key = Notation::pitchOf(e.steps[s].keys[k]);
                if (key < 0) continue;
                const qint64 at = n.startMs + n.automatic.stepOffsetMs.value(s) + n.automatic.keyOffsetMs.value(s).value(k);
                const int own = n.keyDurationMs.value(s).value(k, -1);
                const qint64 len = own >= 0 ? std::max(holdMs, own) : e.steps.size() == 1 ? std::max(holdMs, n.durationMs) : holdMs;
                evs.push_back({ticks(at), On, key + 36, each.value(flat, -1) > 0 ? each[flat] : velocity});
                evs.push_back({ticks(at + std::max<qint64>(1, len)), Off, key + 36, 0});
            }
    }
    std::stable_sort(evs.begin(), evs.end(), [](const Ev& a, const Ev& b) {
        return a.tick != b.tick ? a.tick < b.tick : a.kind < b.kind;
    });
    QByteArray track;
    auto varLen = [&](quint32 v) {
        quint8 buf[5];
        int n = 0;
        buf[n++] = v & 0x7F;
        while ((v >>= 7)) buf[n++] = quint8(0x80 | (v & 0x7F));
        while (n) track.append(char(buf[--n]));
    };
    const QByteArray title = name.toUtf8().left(120);
    varLen(0); track.append("\xFF\x03", 2); varLen(quint32(title.size())); track.append(title);
    varLen(0); track.append("\xFF\x51\x03", 3);
    track.append(char((tempo >> 16) & 0xFF)); track.append(char((tempo >> 8) & 0xFF)); track.append(char(tempo & 0xFF));
    qint64 last = 0;
    for (const Ev& e : evs) {
        varLen(quint32(std::max<qint64>(0, e.tick - last)));
        last = e.tick;
        if (e.kind == Lift || e.kind == Press) {
            track.append(char(0xB0));
            track.append(char(kSustain));
            track.append(char(e.kind == Press ? 127 : 0));
            continue;
        }
        track.append(char(e.kind == On ? 0x90 : 0x80));
        track.append(char(e.pitch & 0x7F));
        track.append(char(e.kind == On ? std::clamp(e.velocity, 1, 127) : 0));
    }
    varLen(0); track.append("\xFF\x2F\x00", 3);
    QByteArray out("MThd\x00\x00\x00\x06\x00\x00\x00\x01", 12);
    out.append(char(ppq >> 8)); out.append(char(ppq & 0xFF));
    out.append("MTrk", 4);
    const quint32 len = quint32(track.size());
    out.append(char(len >> 24)); out.append(char((len >> 16) & 0xFF)); out.append(char((len >> 8) & 0xFF)); out.append(char(len & 0xFF));
    out.append(track);
    return out;
}

}
