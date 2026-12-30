#include "Humanize.h"
#include "core/Humanizer.h"
#include "core/Notation.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <algorithm>
#include <cmath>
#include <functional>

namespace Humanize {

namespace {
constexpr qint64 kLeastLength = 10000;

QJsonArray numbers(const QVector<qint64>& values) {
    QJsonArray a;
    for (const qint64 v : values) a.append(double(v));
    return a;
}

Timing::Plan plainPlan(const QString& text, const Notation::Sheet& sheet, const QJsonObject& pace) {
    Timing::Input in;
    in.text = text;
    in.sheet = &sheet;
    in.sourceIndex.fill(-1, sheet.events.size());
    in.original = pace.isEmpty();
    in.seed = 1;
    if (!in.original) {
        AutoProfile& a = in.automatic = AutoProfile();
        a.baseDelayMs = std::clamp(pace.value("base").toInt(a.baseDelayMs), 1, 60000);
        a.dashPauseMs = std::clamp(pace.value("dash").toInt(), 0, 60000);
        a.barPauseMs = std::clamp(pace.value("bar").toInt(), 0, 60000);
        a.linePauseMs = std::clamp(pace.value("line").toInt(), 0, 60000);
        DelayPattern::parse(pace.value("sequence").toString(), &a.sequence);
        a.minDelayMs = 0;
        a.maxDelayMs = 600000;
    }
    return Timing::resolve(in);
}
}

QJsonObject paceOf(const AutoProfile& a) {
    const AutoProfile plain;
    if (a.sequence.isEmpty() && a.baseDelayMs == plain.baseDelayMs && a.dashPauseMs == plain.dashPauseMs && a.barPauseMs == plain.barPauseMs && a.linePauseMs == plain.linePauseMs) return {};
    return {{"base", a.baseDelayMs}, {"sequence", a.sequence.toString()}, {"dash", a.dashPauseMs}, {"bar", a.barPauseMs}, {"line", a.linePauseMs}};
}

QString stageName(Stage s) {
    switch (s) {
    case Stage::Preparing: return QStringLiteral("Preparing the sheet");
    case Stage::Analyzing: return QStringLiteral("The AI is reading the notes");
    case Stage::Pedal: return QStringLiteral("Placing the pedal");
    case Stage::Velocity: return QStringLiteral("Setting the velocity");
    case Stage::Randomizing: return QStringLiteral("Randomizing the timing");
    case Stage::Validating: return QStringLiteral("Checking the result");
    case Stage::Applying: return QStringLiteral("Replacing the sheet");
    }
    return {};
}

QVector<Stage> stagesFor(const Settings& s) {
    QVector<Stage> all{Stage::Preparing};
    if (s.ai()) all << Stage::Analyzing;
    if (s.pedal.on) all << Stage::Pedal;
    if (s.velocity.on) all << Stage::Velocity;
    if (s.random.any()) all << Stage::Randomizing;
    return all << Stage::Validating << Stage::Applying;
}

qint64 Score::length() const {
    qint64 end = 0;
    for (const Note& n : notes) end = std::max(end, n.end());
    return end;
}

bool Score::read(const QString& text, const QJsonObject& timing, int plainVelocity, Score* out, QString* error, const QJsonObject& pace) {
    const Notation::Sheet sheet = Notation::parse(text);
    if (!sheet.playable()) {
        if (error) *error = QStringLiteral("There are no notes in this sheet");
        return false;
    }
    Score s;
    s.text = text;
    const Timing::SourceTiming src = Timing::sourceFor(timing, text, int(sheet.events.size()));
    s.timed = src.valid;
    if (src.valid) s.timing = timing;
    else s.pace = pace;
    s.pedal = src.pedalUs;
    const Timing::Plan plan = src.valid ? Timing::Plan() : plainPlan(text, sheet, pace);
    s.notes.reserve(sheet.noteCount);
    s.steps.reserve(sheet.events.size());
    for (int i = 0; i < sheet.events.size(); ++i) {
        const Notation::Event& e = sheet.events[i];
        int keys = 0;
        QVector<int> sizes;
        for (const auto& st : e.steps) { sizes << int(st.keys.size()); keys += sizes.last(); }
        s.steps << sizes;
        int flat = 0;
        for (int st = 0; st < e.steps.size(); ++st)
            for (int k = 0; k < e.steps[st].keys.size(); ++k, ++flat) {
                Note n;
                n.event = i;
                n.step = st;
                n.key = flat;
                n.pitch = Notation::kMidiOffset + std::max(0, Notation::pitchOf(e.steps[st].keys[k]));
                if (src.valid) {
                    const auto own = [&](const auto& lists, auto otherwise) {
                        const auto& list = lists.at(i);
                        return list.size() == keys ? decltype(otherwise)(list[flat]) : otherwise;
                    };
                    n.pitch = std::clamp(n.pitch + 12 * own(src.keyFold, 0), 0, 127);
                    n.start = std::max<qint64>(0, src.onsetUs[i] + own(src.keyOffsetUs, qint64(0)));
                    n.length = std::max<qint64>(1000, own(src.keyHeldUs, src.durationUs[i]));
                    n.velocity = own(src.keyVelocity, src.velocity[i]);
                    if (n.velocity < 1) n.velocity = plainVelocity;
                } else {
                    const Timing::NotePlan& p = plan.notes[i];
                    n.start = (p.startMs + p.automatic.stepOffsetMs.value(st) + p.automatic.keyOffsetMs.value(st).value(k)) * 1000LL;
                    n.length = std::max(10, p.automatic.holdOf(st, k)) * 1000LL;
                    n.velocity = plainVelocity;
                }
                n.velocity = std::clamp(n.velocity, 1, 127);
                s.notes << n;
            }
    }
    *out = std::move(s);
    return true;
}

QJsonObject plainTiming(const QJsonObject& timing) {
    QJsonObject t = timing;
    t.remove("before");
    t.remove("humanized");
    return t;
}

QString packed(const QJsonObject& timing) {
    if (timing.isEmpty()) return {};
    return QString::fromLatin1(qCompress(QJsonDocument(plainTiming(timing)).toJson(QJsonDocument::Compact), 9).toBase64());
}

QJsonObject unpacked(const QString& packed) {
    if (packed.isEmpty()) return {};
    return QJsonDocument::fromJson(qUncompress(QByteArray::fromBase64(packed.toLatin1()))).object();
}

Origin Origin::of(const QJsonObject& timing, const QString& text, bool whole) {
    Origin o;
    if (!timing.contains("humanized") || !timing.contains("before") || timing.value("textHash").toString() != Timing::textHash(text)) return o;
    if (whole) {
        const QString before = timing.value("before").toString();
        o.before = unpacked(before);
        if (!before.isEmpty() && o.before.isEmpty()) return o;
    }
    const QJsonObject h = timing.value("humanized").toObject();
    o.humanized = true;
    for (const QJsonValue& p : h.value("parts").toArray()) o.parts << p.toString();
    o.parts = Settings::namesOf(o.parts);
    o.at = QDateTime::fromString(h.value("at").toString(), Qt::ISODate).toLocalTime();
    o.settings = Settings::fromJson(h.value("settings").toObject());
    o.pace = h.value("pace").toObject();
    return o;
}

bool performed(const Score& score) {
    constexpr int kFewestNotes = 20, kFewestChords = 8, kCommonGaps = 8;
    constexpr qint64 kTogetherUs = 1000, kSameGapUs = 5000;
    if (!score.timed || score.notes.size() < kFewestNotes) return false;
    int chords = 0, spread = 0, all = 0;
    QHash<qint64, int> gaps;
    qint64 last = -1;
    for (qsizetype i = 0; i < score.notes.size();) {
        const Note& head = score.notes[i];
        qint64 first = head.start, latest = head.start;
        qsizetype end = i;
        for (; end < score.notes.size() && score.notes[end].event == head.event && score.notes[end].step == head.step; ++end) {
            first = std::min(first, score.notes[end].start);
            latest = std::max(latest, score.notes[end].start);
        }
        if (end - i > 1) {
            ++chords;
            spread += latest - first > kTogetherUs;
        }
        if (last >= 0) {
            ++gaps[(first - last + kSameGapUs / 2) / kSameGapUs];
            ++all;
        }
        last = first;
        i = end;
    }
    QList<int> counts = gaps.values();
    std::sort(counts.begin(), counts.end(), std::greater<int>());
    int common = 0;
    for (qsizetype i = 0; i < std::min<qsizetype>(kCommonGaps, counts.size()); ++i) common += counts[i];
    const double even = all ? double(common) / all : 1;
    return chords < kFewestChords ? even < 0.5 : even < 0.65 && spread * 2 >= chords;
}

void settle(QVector<Note>* notes, const Score& score) {
    std::sort(notes->begin(), notes->end(), [](const Note& a, const Note& b) { return a.event != b.event ? a.event < b.event : a.key < b.key; });
    qint64 floor = 0;
    qsizetype i = 0;
    for (int e = 0; e < score.steps.size(); ++e) {
        qint64 first = -1;
        for (const int size : score.steps[e]) {
            qint64 step = -1;
            for (int k = 0; k < size && i < notes->size(); ++k, ++i) {
                Note& n = (*notes)[i];
                n.start = std::max(n.start, floor);
                step = step < 0 ? n.start : std::min(step, n.start);
            }
            if (step < 0) continue;
            floor = step;
            if (first < 0) first = step;
        }
        if (first >= 0) floor = first;
    }
    QHash<int, qsizetype> before;
    QVector<qsizetype> order(notes->size());
    for (qsizetype k = 0; k < order.size(); ++k) order[k] = k;
    std::stable_sort(order.begin(), order.end(), [&](qsizetype a, qsizetype b) { return (*notes)[a].start < (*notes)[b].start; });
    for (const qsizetype k : order) {
        Note& n = (*notes)[k];
        n.length = std::max(n.length, kLeastLength);
        if (const auto it = before.constFind(n.pitch); it != before.constEnd()) {
            Note& last = (*notes)[*it];
            if (last.end() > n.start && n.start > last.start) last.length = std::max<qint64>(1000, n.start - last.start);
        }
        before[n.pitch] = k;
    }
}

bool sound(const Score& score, const QVector<Note>& notes, const QVector<qint64>& pedal, QString* why) {
    const auto fail = [&](const QString& what) { if (why) *why = what; return false; };
    if (notes.size() != score.notes.size()) return fail(QStringLiteral("notes were lost"));
    qint64 last = 0;
    for (qsizetype i = 0; i < notes.size(); ++i) {
        const Note &n = notes[i], &o = score.notes[i];
        if (n.event != o.event || n.key != o.key || n.pitch != o.pitch) return fail(QStringLiteral("a note changed its place"));
        if (n.start < 0 || n.length < 1000 || n.end() > (qint64(1) << 46)) return fail(QStringLiteral("a note got an impossible time"));
        if (n.velocity < 1 || n.velocity > 127) return fail(QStringLiteral("a note got an impossible velocity"));
        if (i == 0 || n.event != notes[i - 1].event) {
            qint64 first = n.start;
            for (qsizetype k = i; k < notes.size() && notes[k].event == n.event; ++k) first = std::min(first, notes[k].start);
            if (first < last) return fail(QStringLiteral("the notes are out of order"));
            last = first;
        }
    }
    for (qsizetype i = 0; i < pedal.size(); ++i)
        if (pedal[i] < 0 || (i > 0 && pedal[i] < pedal[i - 1])) return fail(QStringLiteral("the pedal is out of order"));
    return true;
}

QJsonObject written(const Score& score, const QVector<Note>& notes, const QVector<qint64>& pedal) {
    QJsonObject t = score.timed ? plainTiming(score.timing) : QJsonObject{{"source", "text"}, {"textHash", Timing::textHash(score.text)}};
    t["version"] = Timing::kKeyLengths;
    const QJsonArray old = score.timing.value("events").toArray();
    QJsonArray events;
    qsizetype i = 0;
    for (int e = 0; e < score.steps.size(); ++e) {
        const qsizetype from = i;
        while (i < notes.size() && notes[i].event == e) ++i;
        QJsonObject ev = old.size() == score.steps.size() ? old[e].toObject() : QJsonObject();
        for (const char* key : {"t", "d", "v", "o", "h", "l", "kv"}) ev.remove(QLatin1String(key));
        qint64 first = from < i ? notes[from].start : 0, end = first, longest = 0;
        int loudest = 1;
        for (qsizetype k = from; k < i; ++k) first = std::min(first, notes[k].start);
        QVector<qint64> offsets, lengths;
        QJsonArray velocities;
        for (qsizetype k = from; k < i; ++k) {
            end = std::max(end, notes[k].end());
            longest = std::max(longest, notes[k].length);
            loudest = std::max(loudest, notes[k].velocity);
            offsets << notes[k].start - first;
            lengths << notes[k].length;
            velocities.append(notes[k].velocity);
        }
        const qint64 whole = std::max<qint64>(1000, end - first);
        const bool run = score.steps[e].size() > 1;
        ev["t"] = double(first);
        ev["d"] = double(whole);
        ev["v"] = loudest;
        if (run || std::any_of(offsets.cbegin(), offsets.cend(), [](qint64 o) { return o != 0; })) ev["o"] = numbers(offsets);
        if (run) ev["h"] = double(std::max<qint64>(1000, longest));
        if (run || std::any_of(lengths.cbegin(), lengths.cend(), [whole](qint64 l) { return l != whole; })) ev["l"] = numbers(lengths);
        if (std::any_of(velocities.cbegin(), velocities.cend(), [loudest](const QJsonValue& v) { return v.toInt() != loudest; })) ev["kv"] = velocities;
        events.append(ev);
    }
    t["events"] = events;
    return Timing::withPedal(t, pedal);
}

Result humanize(Pianist& pianist, const Score& score, const Settings& s, const std::atomic_bool* cancel, const std::function<void(Stage, double)>& tell) {
    Result r;
    const auto say = [&](Stage stage, double part = -1) { if (tell) tell(stage, part); };
    const auto stopped = [&] {
        if (!cancel || !cancel->load()) return false;
        r = {};
        r.cancelled = true;
        return true;
    };
    const auto fail = [&](const QString& why) { r = {}; r.error = why; return r; };
    if (!s.any()) return fail(QStringLiteral("Pedal, velocity and randomization are all off, so there is nothing to change"));
    if (score.empty()) return fail(QStringLiteral("There are no notes in this sheet"));

    QVector<Note> notes = score.notes;
    QVector<qint64> pedal = score.pedal;
    QVector<int> order;
    if (s.ai()) {
        say(Stage::Analyzing, 0);
        Performance p;
        QString why;
        if (!pianist.perform(s.pianist, score.notes, &p, &why, cancel, [&](double part) { say(Stage::Analyzing, part); }))
            return stopped() ? r : fail(why.isEmpty() ? QStringLiteral("The AI pianist couldn't finish this sheet") : why);
        order = p.order;
        if (s.pedal.on) {
            say(Stage::Pedal);
            pedal = Pianist::pedal(p, s.pedal, Pianist::eventTimes(score.notes, order));
        }
        if (s.velocity.on) {
            say(Stage::Velocity);
            const QVector<int> v = Pianist::velocities(p, s.velocity, score.notes);
            if (v.size() != notes.size()) return fail(QStringLiteral("The AI pianist's answer doesn't fit this sheet"));
            for (qsizetype i = 0; i < notes.size(); ++i) notes[i].velocity = v[i];
        }
    }
    if (stopped()) return r;
    if (s.random.any()) {
        say(Stage::Randomizing);
        randomize(&notes, s.random, score.length());
        settle(&notes, score);
        if (!pedal.isEmpty()) {
            if (order.isEmpty()) order = Pianist::eventOrder(score.notes);
            pedal = movedPedal(pedal, Pianist::eventTimes(score.notes, order), Pianist::eventTimes(notes, order));
        }
    }
    if (stopped()) return r;
    say(Stage::Validating);
    QString why;
    if (!sound(score, notes, pedal, &why)) return fail(QStringLiteral("The result didn't pass the check (%1), so the sheet stays as it was").arg(why));
    QJsonObject timing = written(score, notes, pedal);
    Score back;
    if (!Score::read(score.text, timing, 100, &back) || !back.timed || back.notes != notes || back.pedal != pedal)
        return fail(QStringLiteral("The result couldn't be read back, so the sheet stays as it was"));
    say(Stage::Applying);
    QJsonArray parts;
    for (const QString& p : s.parts()) parts.append(p);
    timing["before"] = packed(score.timing);
    QJsonObject how{{"version", 1}, {"at", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}, {"parts", parts}, {"settings", s.toJson()}};
    if (!score.pace.isEmpty()) how["pace"] = score.pace;
    timing["humanized"] = how;
    r.timing = timing;
    r.ok = true;
    stopped();
    return r;
}

Changes Changes::between(const Score& before, const Score& after) {
    Changes c;
    if (before.notes.size() != after.notes.size()) return c;
    c.notes = int(after.notes.size());
    c.softest = 127;
    double sum = 0;
    for (qsizetype i = 0; i < after.notes.size(); ++i) {
        const Note &a = before.notes[i], &b = after.notes[i];
        const double move = std::abs(double(b.start - a.start)) / 1000.0;
        if (move >= 1) { ++c.moved; sum += move; }
        c.largestMoveMs = std::max(c.largestMoveMs, move);
        c.longer += b.length - a.length >= 1000;
        c.shorter += a.length - b.length >= 1000;
        c.louder += b.velocity > a.velocity;
        c.softer += b.velocity < a.velocity;
        c.softest = std::min(c.softest, b.velocity);
        c.loudest = std::max(c.loudest, b.velocity);
    }
    c.averageMoveMs = c.moved ? sum / c.moved : 0;
    c.presses = int((after.pedal.size() + 1) / 2);
    c.pressesBefore = int((before.pedal.size() + 1) / 2);
    return c;
}

}
