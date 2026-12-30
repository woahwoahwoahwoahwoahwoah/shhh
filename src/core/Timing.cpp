#include "Timing.h"

#include <QSet>
#include <cmath>

#include <QCryptographicHash>
#include <QHash>
#include <QJsonArray>
#include <QRegularExpression>
#include <algorithm>
#include <limits>

namespace Timing {

QString textHash(const QString& text) {
    return QString::fromLatin1(QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha1).toHex());
}

QVector<qint64> pedalOf(const QJsonObject& timing) {
    QVector<qint64> changes;
    qint64 last = 0;
    for (const QJsonValue& v : timing.value("pedal").toArray()) {
        const double at = v.toDouble(-1);
        if (!(at >= 0) || at > 9e15) return {};
        last = std::max(last, qint64(at));
        changes << last;
    }
    return changes;
}

QJsonObject withPedal(const QJsonObject& timing, const QVector<qint64>& changes) {
    QJsonObject t = timing;
    if (changes.isEmpty()) { t.remove("pedal"); return t; }
    QJsonArray a;
    for (const qint64 at : changes) a.append(double(at));
    t["pedal"] = a;
    return t;
}

SourceTiming sourceFor(const QJsonObject& timing, const QString& text, int eventCount) {
    SourceTiming s;
    if (timing.isEmpty() || timing.value("textHash").toString() != textHash(text)) return s;
    const QJsonArray events = timing.value("events").toArray();
    if (events.size() != eventCount) return s;
    s.keyLengths = timing.value("version").toInt() >= kKeyLengths;
    for (const QJsonValue& v : events) {
        const QJsonObject e = v.toObject();
        s.onsetUs << qint64(e.value("t").toDouble());
        s.durationUs << qint64(e.value("d").toDouble());
        s.velocity << e.value("v").toInt(-1);
        QVector<qint64> offsets;
        for (const QJsonValue& o : e.value("o").toArray()) offsets << qint64(o.toDouble());
        s.keyOffsetUs << offsets;
        s.heldUs << qint64(e.value("h").toDouble());
        QVector<qint64> lengths;
        for (const QJsonValue& l : e.value("l").toArray()) lengths << qint64(l.toDouble());
        s.keyHeldUs << lengths;
        auto ints = [&](const char* key) {
            QVector<int> out;
            for (const QJsonValue& x : e.value(QLatin1String(key)).toArray()) out << x.toInt();
            return out;
        };
        s.keyVelocity << ints("kv");
        s.keyTrack << ints("k");
        s.keyFold << ints("f");
    }
    for (const QJsonValue& t : timing.value("trackList").toArray())
        s.tracks << SourceTiming::Track{t.toObject().value("i").toInt(), t.toObject().value("n").toString()};
    s.source = timing.value("source").toString("midi");
    s.pedalUs = pedalOf(timing);
    s.valid = true;
    return s;
}

QStringList noteIds(const QString& text, const Notation::Sheet& sheet) {
    QStringList ids;
    ids.reserve(sheet.events.size());
    QHash<QString, int> seen;
    seen.reserve(int(sheet.events.size()));
    for (const auto& e : sheet.events) {
        QString key;
        key.reserve(e.length);
        const qsizetype from = std::clamp<qsizetype>(e.start, 0, text.size());
        const qsizetype to = std::clamp<qsizetype>(qsizetype(e.start) + e.length, from, text.size());
        for (qsizetype i = from; i < to; ++i) {
            const char16_t c = text.at(i).unicode();
            if (c == u' ' || (c >= 0x09 && c <= 0x0D)) continue;
            key += QChar(c);
        }
        if (key.isEmpty()) key = e.display();
        const int n = ++seen[key];
        ids << key + QLatin1Char('#') + QString::number(n);
    }
    return ids;
}

int Perf::lengthMs() const {
    int m = 0;
    for (int s = 0; s < stepOffsetMs.size(); ++s) {
        const int base = stepOffsetMs[s];
        m = std::max(m, base);
        for (int k : keyOffsetMs.value(s)) m = std::max(m, base + k);
    }
    return m;
}

int Perf::holdOf(int step, int key) const {
    return step < keyHoldMs.size() && key < keyHoldMs[step].size() ? keyHoldMs[step][key] : holdMs;
}

int Perf::endMs() const {
    if (keyHoldMs.isEmpty()) return lengthMs() + holdMs;
    int end = 0;
    for (int s = 0; s < keyHoldMs.size(); ++s)
        for (int k = 0; k < keyHoldMs[s].size(); ++k)
            end = std::max(end, stepOffsetMs.value(s) + keyOffsetMs.value(s).value(k) + keyHoldMs[s][k]);
    return end;
}

namespace {
struct Context {
    bool chord = false, run = false, single = false, afterBar = false, afterDash = false, lineStart = false;
    bool repeated = false, first = false;
    int index = 0, maxPitch = -1, minPitch = 99;
    int originalGapMs = 0;
};

bool matches(const HumanizerRule& r, const Context& c) {
    using W = HumanizerRule::When;
    switch (r.when) {
    case W::Chord: return c.chord;
    case W::Run: return c.run;
    case W::SingleNote: return c.single;
    case W::AfterBar: return c.afterBar;
    case W::AfterDash: return c.afterDash;
    case W::LineStart: return c.lineStart;
    case W::Repeated: return c.repeated;
    case W::EveryNth: return r.param > 0 && (c.index + 1) % r.param == 0;
    case W::Above: return c.maxPitch >= r.param;
    case W::Below: return c.minPitch <= r.param;
    case W::FirstNote: return c.first;
    case W::LongGap: return !c.first && c.originalGapMs >= r.param;
    }
    return false;
}

int applyRules(int value, const QVector<HumanizerRule>& rules, HumanizerRule::Target target, const Context& c, QStringList* why) {
    for (const auto& r : rules) {
        if (!r.enabled || r.target != target || !matches(r, c)) continue;
        const int before = value;
        if (r.action == HumanizerRule::Do::Add) value += r.value;
        else if (r.action == HumanizerRule::Do::Scale) value = int(qint64(value) * r.value / 100);
        else value = r.value;
        if (why && value != before) why->append(QStringLiteral("rule %1 → %2").arg(r.describe().section(',', 0, 0).toLower(), QString::number(value)));
    }
    return value;
}

int vary(int value, int ms, int percent, quint64 seed, QStringList* why, int intensity = 100) {
    int delta = 0;
    if (ms > 0) delta += seededRange(seed, -ms, ms);
    if (percent > 0) delta += int(qint64(value) * seededRange(mixSeed(seed + 7), -percent, percent) / 100);
    delta = int(qint64(delta) * std::clamp(intensity, 0, 200) / 100);
    if (delta != 0 && why) why->append(QStringLiteral("variation %1%2").arg(delta > 0 ? "+" : "").arg(delta));
    return value + delta;
}

void performance(const Notation::Event& e, int eventIndex, const DelayPattern& run, const DelayPattern& roll,
                 const QVector<HumanizerRule>& rules, const NoteOverride& ov, int variationMs, quint64 seed,
                 const Context& ctx, Perf* out, int intensity, int chordVariationMs = 0) {
    out->stepOffsetMs.clear();
    out->keyOffsetMs.clear();
    int at = 0;
    const int stepVar = ov.variationMs >= 0 ? ov.variationMs : variationMs;
    for (int s = 0; s < e.steps.size(); ++s) {
        if (s > 0) {
            int g = ov.runMs >= 0 ? ov.runMs : run.at(s - 1, mixSeed(seed ^ 0xA11CEull ^ quint64(eventIndex) << 20));
            if (ov.runMs < 0) g = applyRules(g, rules, HumanizerRule::Target::Run, ctx, nullptr);
            g = vary(g, stepVar, 0, mixSeed(seed ^ 0x5EEDull ^ (quint64(eventIndex) << 16) ^ quint64(s)), nullptr, intensity);
            at += std::max(0, g);
        }
        out->stepOffsetMs << at;
        QVector<int> keys;
        int k0 = 0;
        const QString& keyStr = e.steps[s].keys;
        for (int k = 0; k < keyStr.size(); ++k) {
            if (k > 0) {
                int g = ov.rollMs >= 0 ? ov.rollMs : roll.at(k - 1, mixSeed(seed ^ 0xB0BBull ^ (quint64(eventIndex) << 24) ^ quint64(s) << 8));
                if (ov.rollMs < 0) g = applyRules(g, rules, HumanizerRule::Target::Roll, ctx, nullptr);
                if (g > 0) g = vary(g, stepVar / 4, 0, mixSeed(seed ^ 0xC0DEull ^ (quint64(eventIndex) << 12) ^ quint64(k)), nullptr, intensity);
                if (chordVariationMs > 0 && ov.rollMs < 0)
                    g = std::max(0, g) + int(qint64(seededRange(mixSeed(seed ^ 0xC40Dull ^ (quint64(eventIndex) << 14) ^ quint64(s) << 6 ^ quint64(k)),
                                                                0, chordVariationMs)) * std::clamp(intensity, 0, 200) / 100);
                k0 += std::max(0, g);
            }
            keys << k0;
        }
        out->keyOffsetMs << keys;
    }
    if (e.run) out->why << QStringLiteral("run notes %1 ms apart on average").arg(e.steps.size() > 1 ? at / (int(e.steps.size()) - 1) : 0);
    if (out->keyOffsetMs.value(0).size() > 1 && out->keyOffsetMs.value(0).last() > 0)
        out->why << QStringLiteral("chord spread over %1 ms").arg(out->keyOffsetMs.value(0).last());
}

}

QVector<double> difficulty(const Plan& plan, const QVector<Notation::Event>& events) {
    const int count = int(plan.notes.size());
    QVector<double> out(count, 0.0);
    constexpr int kReach = 6;
    for (int i = 0; i < count; ++i) {
        const int lo = std::max(0, i - kReach), hi = std::min(count - 1, i + kReach);
        double keys = 0;
        for (int j = lo; j <= hi; ++j) {
            int k = 0;
            for (const auto& st : events.value(j).steps) k += int(st.keys.size());
            keys += std::max(1, k);
        }
        keys /= hi - lo + 1;
        double density = 0, uneven = 0;
        if (hi > lo) {
            const double span = std::max<qint64>(1, plan.notes[hi].startMs - plan.notes[lo].startMs);
            const double perSecond = (hi - lo) * 1000.0 / span;
            density = std::clamp((perSecond - 2.5) / 7.5, 0.0, 1.0);
            double sum = 0, sq = 0;
            for (int j = lo + 1; j <= hi; ++j) {
                const double g = double(plan.notes[j].startMs - plan.notes[j - 1].startMs);
                sum += g;
                sq += g * g;
            }
            const int n = hi - lo;
            const double mean = sum / n;
            if (mean > 0) uneven = std::clamp(std::sqrt(std::max(0.0, sq / n - mean * mean)) / mean, 0.0, 1.0);
        }
        const double chords = std::clamp((keys - 1.0) / 3.0, 0.0, 1.0);
        out[i] = std::clamp(0.55 * density + 0.25 * chords + 0.2 * uneven, 0.0, 1.0);
    }
    return out;
}

namespace {
void scalePerf(Perf* p, int speed) {
    if (speed == 100) return;
    auto sc = [speed](int v) { return int(qint64(v) * 100 / speed); };
    p->pressMs = sc(p->pressMs);
    for (int& v : p->stepOffsetMs) v = sc(v);
    for (auto& keys : p->keyOffsetMs)
        for (int& v : keys) v = sc(v);
}

bool isChord(const Notation::Event& e) { return !e.run && !e.steps.isEmpty() && e.steps.first().keys.size() > 1; }

void holdEach(Perf* p, QVector<QVector<int>> lengths, int most) {
    int longest = 0;
    bool differ = false;
    for (auto& keys : lengths)
        for (int& l : keys) {
            l = std::clamp(l, 10, most);
            differ |= longest > 0 && l != longest;
            longest = std::max(longest, l);
        }
    p->holdMs = longest;
    p->keyHoldMs = differ ? lengths : QVector<QVector<int>>();
}

QString spanText(const Perf& p) {
    int least = p.holdMs;
    for (const auto& keys : p.keyHoldMs) for (int l : keys) least = std::min(least, l);
    return least == p.holdMs ? QStringLiteral("%1 ms").arg(p.holdMs) : QStringLiteral("%1 to %2 ms").arg(least).arg(p.holdMs);
}

qint64 pressOf(const NotePlan& n, const Notation::Event& e, QChar key) {
    for (int s = 0; s < e.steps.size(); ++s)
        for (int k = 0; k < e.steps[s].keys.size(); ++k)
            if (e.steps[s].keys[k] == key) return n.startMs + n.automatic.stepOffsetMs.value(s) + n.automatic.keyOffsetMs.value(s).value(k);
    return -1;
}
}

namespace {
void layPedal(Plan* plan, const Input& in, int speed) {
    const QVector<qint64>& changes = in.source.pedalUs;
    const int count = int(plan->notes.size());
    if (!in.source.valid || changes.isEmpty() || count == 0) return;
    const auto onset = [&](int i) { const int si = in.sourceIndex.value(i, -1); return si >= 0 ? in.source.onsetUs.value(si, -1) : -1; };
    qsizetype k = 0;
    qint64 lifted = std::numeric_limits<qint64>::min() / 2;
    for (int i = 0; i < count; ++i) {
        NotePlan& n = plan->notes[i];
        const qint64 from = onset(i);
        if (from < 0) { n.pedalDown = k & 1; continue; }
        while (k < changes.size() && changes[k] < from) ++k;
        n.pedalDown = k & 1;
        int next = i + 1;
        while (next < count && onset(next) < 0) ++next;
        const qint64 to = next < count ? onset(next) : std::numeric_limits<qint64>::max();
        const double scale = next < count && to > from ? (plan->notes[next].startMs - n.startMs) * 1000.0 / double(to - from) : 100.0 / speed;
        for (; k < changes.size() && changes[k] < to; ++k) {
            PedalMove m;
            m.down = !(k & 1);
            qint64 at = n.startMs + std::llround(double(changes[k] - from) / 1000.0 * scale);
            if (m.down) at = std::max(at, lifted + kLeastLiftMs);
            else lifted = at;
            m.atMs = int(std::min<qint64>(at - n.startMs, 3600000));
            m.late = next < count && (changes[k] - from) * 2 >= to - from;
            plan->pedals += m.down;
            n.pedal << m;
        }
    }
    if (plan->notes.first().pedalDown) ++plan->pedals;
}
}

QVector<Pattern> findPatterns(const QStringList& notes, int minLength, int maxLength) {
    QVector<Pattern> out;
    const int n = int(notes.size());
    QVector<bool> covered(n, false);
    for (int len = std::min(maxLength, n / 2); len >= std::max(2, minLength); --len) {
        QHash<QString, QVector<int>> starts;
        QStringList order;
        for (int i = 0; i + len <= n; ++i) {
            bool free = true;
            for (int k = 0; k < len && free; ++k) free = !covered[i + k];
            if (!free) continue;
            const QString key = notes.mid(i, len).join(QChar(0x1F));
            auto& v = starts[key];
            if (!v.isEmpty() && i < v.last() + len) continue;
            if (v.isEmpty()) order << key;
            v << i;
        }
        for (const QString& key : order) {
            const QVector<int>& v = starts[key];
            if (v.size() < 2) continue;
            bool free = true;
            for (int s0 : v) for (int k = 0; k < len && free; ++k) free = !covered[s0 + k];
            if (!free) continue;
            Pattern p;
            p.notes = notes.mid(v.first(), len);
            p.starts = v;
            for (int s0 : v) for (int k = 0; k < len; ++k) covered[s0 + k] = true;
            out << p;
        }
    }
    std::sort(out.begin(), out.end(), [](const Pattern& a, const Pattern& b) {
        const qsizetype ca = a.notes.size() * a.starts.size(), cb = b.notes.size() * b.starts.size();
        return ca != cb ? ca > cb : a.starts.first() < b.starts.first();
    });
    return out;
}

QVector<int> patternSources(const QVector<Pattern>& patterns, int count) {
    QVector<int> src(count);
    for (int i = 0; i < count; ++i) src[i] = i;
    for (const Pattern& p : patterns)
        for (int k = 1; k < p.starts.size(); ++k)
            for (int j = 0; j < p.notes.size(); ++j)
                if (p.starts[k] + j < count) src[p.starts[k] + j] = p.starts.first() + j;
    return src;
}

Plan resolve(const Input& in) {
    Plan plan;
    plan.seed = in.seed;
    plan.original = in.original;
    if (!in.sheet) return plan;
    const auto& events = in.sheet->events;
    const QStringList ids = noteIds(in.text, *in.sheet);
    const bool useSource = in.source.valid && (in.original || in.automatic.useSourceTiming);
    const int speed = std::clamp(in.speedPercent, 10, 1000);
    plan.sourceTiming = useSource;
    auto autoFor = [&](int i) -> const AutoProfile& {
        for (const Section& s : in.sections) if (s.hasAuto && i >= s.first && i <= s.last) return s.automatic;
        return in.automatic;
    };
    auto manualFor = [&](int i) -> const ManualProfile& {
        for (const Section& s : in.sections) if (s.hasManual && i >= s.first && i <= s.last) return s.manual;
        return in.manual;
    };
    bool anyConsistent = in.automatic.consistentPatterns || in.manual.consistentPatterns;
    for (const Section& s : in.sections) anyConsistent |= (s.hasAuto && s.automatic.consistentPatterns) || (s.hasManual && s.manual.consistentPatterns);
    QVector<int> source;
    if (anyConsistent) {
        QStringList displays;
        for (const auto& e : events) displays << e.display();
        source = patternSources(findPatterns(displays), int(events.size()));
    }
    static const AutoProfile plainAuto = [] { AutoProfile p; p.minDelayMs = 0; p.maxDelayMs = 600000; return p; }();
    static const ManualProfile plainManual;
    const int last = std::max(1, int(events.size()) - 1);
    struct LengthRule { int mode = 0; int releaseGapMs = 0; int lastMs = 0; bool active = false; bool manualWritten = false; };
    QVector<LengthRule> lengthRules(events.size());
    const NaturalPlaying& nat = in.natural;
    auto roll = [&](quint64 salt, int i) { return seededRange(mixSeed(in.seed ^ salt ^ quint64(i) * 0x9E3779B97F4A7C15ull), 0, 9999); };
    auto applyMiss = [&](Perf* perf, NaturalPlaying::Miss kind, const Notation::Event& e, int i, const QString& note) {
        const bool wrong = kind == NaturalPlaying::WrongKey
                        || (kind == NaturalPlaying::Either && seededRange(mixSeed(in.seed ^ 0x4D16ull ^ quint64(i)), 0, 1) == 1);
        QChar from, to;
        if (wrong && !e.steps.isEmpty() && !e.steps.first().keys.isEmpty()) {
            from = e.steps.first().keys.at(seededRange(mixSeed(in.seed ^ 0x4D17ull ^ quint64(i)), 0, int(e.steps.first().keys.size()) - 1));
            const int dir = seededRange(mixSeed(in.seed ^ 0x4D18ull ^ quint64(i)), 0, 1) ? 1 : -1;
            const int p = Notation::pitchOf(from);
            to = Notation::keyAt(p + dir);
            if (to.isNull()) to = Notation::keyAt(p - dir);
        }
        perf->miss = wrong && !to.isNull() ? 2 : 1;
        perf->wrongFrom = from;
        perf->wrongTo = to;
        perf->why << (perf->miss == 2 ? QStringLiteral("slip: %1 instead of %2").arg(to).arg(from) : QStringLiteral("missed (humanization)")) + note;
    };
    QVector<int> missRolls(events.size(), -1);
    qint64 start = 0, originalStart = 0;
    double tempoCarry = 0, speedCarry = 0;
    QString previousDisplay;
    int previousEnd = 0;
    for (int i = 0; i < events.size(); ++i) {
        const Notation::Event& e = events[i];
        NotePlan n;
        n.index = i;
        n.id = ids.value(i);
        n.display = e.display();

        Context ctx;
        ctx.index = i;
        ctx.first = i == 0;
        ctx.run = e.run;
        ctx.chord = !e.run && !e.steps.isEmpty() && e.steps.first().keys.size() > 1;
        ctx.single = !ctx.run && !ctx.chord;
        const QString between = i > 0 ? in.text.mid(previousEnd, std::max(0, e.start - previousEnd)) : QString();
        const int dashes = int(between.count(u'-')), bars = int(between.count(u'|')), lines = int(between.count(u'\n'));
        ctx.afterDash = dashes > 0;
        ctx.afterBar = bars > 0;
        ctx.lineStart = i == 0 || lines > 0;
        ctx.repeated = i > 0 && n.display == previousDisplay;
        for (const auto& st : e.steps)
            for (QChar c : st.keys) {
                const int p = Notation::pitchOf(c);
                if (p >= 0) { ctx.maxPitch = std::max(ctx.maxPitch, p); ctx.minPitch = std::min(ctx.minPitch, p); }
            }
        const int si = in.sourceIndex.value(i, -1);
        const int prevSi = i > 0 ? in.sourceIndex.value(i - 1, -1) : -1;

        const AutoProfile& sheetAuto = in.original ? plainAuto : autoFor(i);
        const AutoProfile& a = sheetAuto;
        const int vi = a.consistentPatterns && !source.isEmpty() ? source[i] : i;
        bool fromGroup = false;
        const NoteOverride autoOv = in.original ? NoteOverride{} : in.autoDelays.effective(n.id, &fromGroup);
        int base = 0;
        if (i > 0) {
            if (useSource && si >= 0 && prevSi >= 0) {
                base = int(std::max<qint64>(0, std::llround(in.source.onsetUs[si] / 1000.0) - std::llround(in.source.onsetUs[prevSi] / 1000.0)));
                n.gapWhy << QStringLiteral("%1 ms in the MIDI file").arg(base);
            } else {
                base = sheetAuto.sequence.isEmpty() ? sheetAuto.baseDelayMs : sheetAuto.sequence.at(i - 1, mixSeed(in.seed ^ 0x5E9ull));
                n.gapWhy << (sheetAuto.sequence.isEmpty() ? QStringLiteral("%1 ms base").arg(base) : QStringLiteral("%1 ms from the sequence").arg(base));
                const int pauses = dashes * sheetAuto.dashPauseMs + bars * sheetAuto.barPauseMs + lines * sheetAuto.linePauseMs;
                if (pauses) {
                    base += pauses;
                    QStringList what;
                    if (dashes) what << QStringLiteral("%1 dash%2").arg(dashes).arg(dashes == 1 ? "" : "es");
                    if (bars) what << QStringLiteral("%1 bar line%2").arg(bars).arg(bars == 1 ? "" : "s");
                    if (lines) what << QStringLiteral("%1 line break%2").arg(lines).arg(lines == 1 ? "" : "s");
                    n.gapWhy << QStringLiteral("+%1 for %2").arg(pauses).arg(what.join(", "));
                }
            }
        }
        n.baseGapMs = base;
        ctx.originalGapMs = base;
        int gap = base;
        if (i > 0) {
            if (in.original) n.gapWhy << QStringLiteral("original timing (Note Configuration off)");
            if (a.tempoPercent != 100) {
                const double exact = gap * 100.0 / a.tempoPercent + tempoCarry;
                gap = int(std::lround(exact));
                tempoCarry = exact - gap;
                n.gapWhy << QStringLiteral("tempo %1% → %2").arg(a.tempoPercent).arg(gap);
            }
            if (!a.curve.isEmpty()) {
                const double c = a.curveAt(double(i) / last);
                if (std::abs(c - 100.0) > 0.5) {
                    gap = int(std::lround(gap * 100.0 / c));
                    n.gapWhy << QStringLiteral("curve %1% → %2").arg(qRound(c)).arg(gap);
                }
            }
            if (ctx.chord && a.chordExtraMs) { gap += a.chordExtraMs; n.gapWhy << QStringLiteral("chord %1%2").arg(a.chordExtraMs > 0 ? "+" : "").arg(a.chordExtraMs); }
            if (ctx.run && a.runExtraMs) { gap += a.runExtraMs; n.gapWhy << QStringLiteral("run %1%2").arg(a.runExtraMs > 0 ? "+" : "").arg(a.runExtraMs); }
            gap = applyRules(gap, a.rules, HumanizerRule::Target::Gap, ctx, &n.gapWhy);
            if (autoOv.gapMode == NoteOverride::Gap::Fixed) {
                gap = autoOv.gapMs;
                n.gapWhy << QStringLiteral("%1 set to %2").arg(fromGroup ? "group" : "note").arg(gap);
            } else if (autoOv.gapMode == NoteOverride::Gap::Offset) {
                gap += autoOv.gapMs;
                n.gapWhy << QStringLiteral("%1 %2%3").arg(fromGroup ? "group" : "note").arg(autoOv.gapMs >= 0 ? "+" : "").arg(autoOv.gapMs);
            }
            if (autoOv.variationMs != 0)
                gap = vary(gap, autoOv.variationMs > 0 ? autoOv.variationMs : a.variationMs, autoOv.variationMs > 0 ? 0 : a.variationPercent,
                           mixSeed(in.seed ^ 0x6A9ull ^ quint64(vi) * 0x9E37ull), &n.gapWhy, a.intensity);
            const int lo = autoOv.minMs >= 0 ? autoOv.minMs : a.minDelayMs;
            const int hi = std::max(lo, autoOv.maxMs >= 0 ? autoOv.maxMs : a.maxDelayMs);
            const int clamped = std::clamp(gap, lo, hi);
            if (clamped != gap) n.gapWhy << QStringLiteral("limited to %1").arg(clamped);
            gap = clamped;
            if (autoOv.speedPercent > 0 && autoOv.speedPercent != 100) {
                gap = int(qint64(gap) * 100 / autoOv.speedPercent);
                n.gapWhy << QStringLiteral("%1 speed %2% → %3").arg(fromGroup ? "group" : "note").arg(autoOv.speedPercent).arg(gap);
            }
            if (speed != 100) {
                const double exact = gap * 100.0 / speed + speedCarry;
                gap = int(std::lround(exact));
                speedCarry = exact - gap;
                n.gapWhy << QStringLiteral("speed %1% → %2").arg(speed).arg(gap);
            }
        }
        const bool natural = nat.enabled && !in.original;
        const bool manualNatural = nat.manual.enabled && !in.original;
        auto chance = [&](quint64 salt, int percent) {
            return percent > 0 && seededRange(mixSeed(in.seed ^ salt ^ quint64(i) * 0x9E3779B97F4A7C15ull), 0, 9999) < percent * 100;
        };
        int hesitation = 0;
        if (natural && i > 0) {
            if (nat.driftPercent > 0) {
                const double ph = double(in.seed % 1000) / 1000.0 * 6.2831853;
                const double wave = 0.6 * std::sin(6.2831853 * i / 23.0 + ph) + 0.4 * std::sin(6.2831853 * i / 57.0 + ph * 1.7);
                const int drifted = int(std::lround(gap * (1.0 + nat.driftPercent / 100.0 * wave)));
                if (drifted != gap) n.gapWhy << QStringLiteral("tempo drift %1%2").arg(drifted > gap ? "+" : "").arg(drifted - gap);
                gap = std::max(0, drifted);
            }
            if (chance(0x4E5Aull, nat.hesitatePercent)) {
                hesitation = seededRange(mixSeed(in.seed ^ 0x4E5Bull ^ quint64(i)), nat.hesitateMs / 3, nat.hesitateMs) * 100 / std::max(1, speed);
                gap += hesitation;
                n.gapWhy << QStringLiteral("hesitation +%1").arg(hesitation);
            }
        }
        n.gapMs = gap;
        start += gap;
        originalStart += base;
        n.startMs = start;
        n.originalStartMs = useSource && si >= 0 ? in.source.onsetUs[si] / 1000 : originalStart;
        performance(e, vi, a.run, a.roll, a.rules, autoOv, a.variationMs, in.seed, ctx, &n.automatic, a.intensity, a.chordVariationMs);
        if (autoOv.speedPercent > 0) scalePerf(&n.automatic, autoOv.speedPercent);
        scalePerf(&n.automatic, speed);
        int keyCount = 0;
        for (const auto& st : e.steps) keyCount += int(st.keys.size());
        if (useSource && si >= 0 && si < in.source.keyOffsetUs.size() && keyCount > 0
            && in.source.keyOffsetUs[si].size() == keyCount && !(e.run && autoOv.runMs >= 0)) {
            const QVector<qint64>& offsets = in.source.keyOffsetUs[si];
            const double scale = 100.0 / speed / (autoOv.speedPercent > 0 ? autoOv.speedPercent / 100.0 : 1.0);
            auto ms = [&](int key) { return int(std::llround(offsets[key] / 1000.0 * scale)); };
            n.automatic.stepOffsetMs.resize(e.steps.size());
            n.automatic.keyOffsetMs.resize(e.steps.size());
            int at = 0;
            for (int s = 0; s < e.steps.size(); ++s) {
                const int count = int(e.steps[s].keys.size());
                int from = e.run ? std::numeric_limits<int>::max() : 0;
                for (int k = 0; k < count && e.run; ++k) from = std::min(from, ms(at + k));
                QVector<int>& keys = n.automatic.keyOffsetMs[s];
                keys.resize(count);
                for (int k = 0; k < count; ++k) keys[k] = ms(at + k) - from;
                n.automatic.stepOffsetMs[s] = from;
                at += count;
            }
            n.automatic.why << (e.run ? QStringLiteral("grouped keys at their times in the MIDI file") : QStringLiteral("chord keys at their times in the MIDI file"));
        }
        n.automatic.holdMs = autoOv.holdMs >= 0 ? autoOv.holdMs : in.holdMs;
        n.customHold = autoOv.holdMs >= 0;
        if (autoOv.strikes >= 1) {
            n.automatic.strikes = autoOv.strikes;
            n.automatic.why << QStringLiteral("%1 struck %2×").arg(fromGroup ? "group" : "note").arg(autoOv.strikes);
        }
        if (autoOv.holdMs >= 0) n.automatic.why << QStringLiteral("%1 key hold %2 ms").arg(fromGroup ? "group" : "note").arg(autoOv.holdMs);
        if (autoOv.holdMs < 0 && !in.original) {
            const NoteLength mode = NoteLength(sheetAuto.lengthMode);
            if (mode == NoteLength::Fixed) {
                n.automatic.holdMs = sheetAuto.lengthMs;
                n.automatic.why << QStringLiteral("length %1 ms").arg(sheetAuto.lengthMs);
            }
            if (mode != NoteLength::UntilNext && mode != NoteLength::AsWritten && sheetAuto.lengthVariationMs > 0) {
                const int varied = std::max(10, vary(n.automatic.holdMs, sheetAuto.lengthVariationMs, 0,
                                                     mixSeed(in.seed ^ 0x1E7ull ^ quint64(vi) * 0x9E37ull), nullptr, sheetAuto.intensity));
                if (varied != n.automatic.holdMs)
                    n.automatic.why << QStringLiteral("length variation %1%2").arg(varied > n.automatic.holdMs ? "+" : "").arg(varied - n.automatic.holdMs);
                n.automatic.holdMs = varied;
            }
            LengthRule& lr = lengthRules[i];
            lr.mode = sheetAuto.lengthMode;
            lr.releaseGapMs = sheetAuto.releaseGapMs;
            lr.lastMs = sheetAuto.lengthMs;
            lr.active = mode != NoteLength::Profile || sheetAuto.lengthVariationMs > 0;
            n.automatic.ownLength = lr.active;
        } else if (autoOv.holdMs < 0) {
            lengthRules[i].mode = int(NoteLength::AsWritten);
            lengthRules[i].active = true;
            n.automatic.ownLength = true;
        }
        lengthRules[i].releaseGapMs = sheetAuto.releaseGapMs;
        lengthRules[i].lastMs = sheetAuto.lengthMs;

        const ManualProfile& m = in.original ? plainManual : manualFor(i);
        const int mvi = m.consistentPatterns && !source.isEmpty() ? source[i] : i;
        bool manualFromGroup = false;
        const NoteOverride manOv = in.original ? NoteOverride{} : in.manualDelays.effective(n.id, &manualFromGroup);
        int press = m.press.at(mvi, mixSeed(in.seed ^ 0x9E55ull));
        if (!m.press.isEmpty()) n.manual.why << QStringLiteral("press delay %1 ms").arg(press);
        press = applyRules(press, m.rules, HumanizerRule::Target::Press, ctx, &n.manual.why);
        if (manOv.pressMs >= 0) {
            press = manOv.pressMs;
            n.manual.why << QStringLiteral("%1 press delay %2").arg(manualFromGroup ? "group" : "note").arg(press);
        } else if (manOv.variationMs != 0 && (manOv.variationMs > 0 || m.variationMs > 0)) {
            press = vary(press, manOv.variationMs > 0 ? manOv.variationMs : m.variationMs, 0, mixSeed(in.seed ^ 0x7A1ull ^ quint64(mvi)), &n.manual.why,
                         m.intensity);
        }
        n.manual.pressMs = std::clamp(press, 0, m.maxPressMs);
        performance(e, mvi, m.run, m.roll, m.rules, manOv, m.variationMs, mixSeed(in.seed ^ 0x3A7ull), ctx, &n.manual, m.intensity, m.chordVariationMs);
        if (const int sp = manOv.speedPercent > 0 ? manOv.speedPercent : autoOv.speedPercent; sp > 0) scalePerf(&n.manual, sp);
        scalePerf(&n.manual, speed);
        if (speed != 100 && n.manual.pressMs > 0) n.manual.why << QStringLiteral("speed %1%").arg(speed);
        n.manual.ownLength = manOv.holdMs >= 0 || autoOv.holdMs >= 0;
        if (manOv.holdMs >= 0) {
            n.manual.holdMs = manOv.holdMs;
            n.manual.why << QStringLiteral("%1 key hold %2 ms").arg(manualFromGroup ? "group" : "note").arg(manOv.holdMs);
        } else if (autoOv.holdMs >= 0) {
            n.manual.holdMs = autoOv.holdMs;
            n.manual.why << QStringLiteral("%1 length %2 ms").arg(fromGroup ? "group" : "note").arg(autoOv.holdMs);
        } else {
            n.manual.holdMs = in.holdMs;
            if (!in.original) {
                if (NoteLength(m.lengthMode) == NoteLength::Fixed) {
                    n.manual.holdMs = m.lengthMs;
                    n.manual.why << QStringLiteral("length %1 ms").arg(m.lengthMs);
                    n.manual.ownLength = true;
                }
                if (NoteLength(m.lengthMode) == NoteLength::AsWritten) {
                    lengthRules[i].manualWritten = true;
                    n.manual.ownLength = true;
                }
                if (m.lengthVariationMs > 0 && NoteLength(m.lengthMode) != NoteLength::AsWritten) {
                    n.manual.ownLength = true;
                    const int varied = std::max(10, vary(n.manual.holdMs, m.lengthVariationMs, 0,
                                                         mixSeed(in.seed ^ 0x2E9ull ^ quint64(mvi) * 0x9E37ull), nullptr, m.intensity));
                    if (varied != n.manual.holdMs)
                        n.manual.why << QStringLiteral("length variation %1%2").arg(varied > n.manual.holdMs ? "+" : "").arg(varied - n.manual.holdMs);
                    n.manual.holdMs = varied;
                }
            }
        }
        if (manOv.strikes >= 1) n.manual.strikes = manOv.strikes;
        else if (autoOv.strikes >= 1) n.manual.strikes = autoOv.strikes;
        if (n.manual.strikes) n.manual.why << QStringLiteral("struck %1×").arg(n.manual.strikes);
        {
            const NoteOverride a = in.original ? in.autoDelays.effective(n.id) : autoOv;
            const NoteOverride m = in.original ? in.manualDelays.effective(n.id) : manOv;
            n.automatic.velocity = std::max(0, a.velocity);
            n.manual.velocity = m.velocity >= 1 ? m.velocity : std::max(0, a.velocity);
            if (n.automatic.velocity) n.automatic.why << QStringLiteral("velocity %1").arg(n.automatic.velocity);
            if (n.manual.velocity) n.manual.why << QStringLiteral("velocity %1").arg(n.manual.velocity);
        }
        n.hasOverride = !autoOv.isEmpty() || !manOv.isEmpty();
        if (natural || manualNatural) {
            const int r = roll(0x4D15ull, i);
            if (nat.difficultyMisses || nat.manual.difficultyMisses) missRolls[i] = r;
            if (natural && !nat.difficultyMisses && r < nat.missPercent * 100) applyMiss(&n.automatic, nat.miss, e, i, QString());
            if (manualNatural && !nat.manual.difficultyMisses && r < nat.manual.missPercent * 100) applyMiss(&n.manual, nat.manual.miss, e, i, QString());
            const int d = roll(0x2B2Bull, i);
            if (natural && d < nat.doublePercent * 100 && n.automatic.strikes <= 1) {
                n.automatic.strikes = 2;
                n.automatic.why << QStringLiteral("struck twice (humanization)");
            }
            if (manualNatural && d < nat.manual.doublePercent * 100 && n.manual.strikes <= 1) {
                n.manual.strikes = 2;
                n.manual.why << QStringLiteral("struck twice (humanization)");
            }
        }
        if (manualNatural && i > 0 && roll(0x4E5Aull, i) < nat.manual.hesitatePercent * 100) {
            const int wait = seededRange(mixSeed(in.seed ^ 0x4E5Bull ^ quint64(i)), nat.manual.hesitateMs / 3, nat.manual.hesitateMs) * 100 / std::max(1, speed);
            n.manual.pressMs += wait;
            n.manual.why << QStringLiteral("hesitation +%1").arg(wait);
        }

        if (useSource && si >= 0) n.velocity = in.source.velocity.value(si, -1);
        if (autoOv.holdMs < 0 && useSource && si >= 0) {
            n.durationMs = int(std::max<qint64>(1, in.source.durationUs.value(si) / 1000 * 100 / speed));
            const QVector<qint64>& own = in.source.keyHeldUs.value(si);
            if (in.keyLengths && keyCount > 1 && own.size() == keyCount) {
                int at = 0;
                for (const auto& st : e.steps) {
                    QVector<int> keys;
                    for (int k = 0; k < st.keys.size(); ++k, ++at) keys << int(std::max<qint64>(1, std::llround(own[at] / 1000.0 * 100.0 / speed)));
                    n.keyDurationMs << keys;
                }
            }
        } else
            n.durationMs = n.automatic.lengthMs() + n.automatic.holdMs;
        plan.notes << n;
        previousDisplay = n.display;
        previousEnd = e.start + e.length;
    }
    for (int i = 0; i < plan.notes.size(); ++i) {
        const LengthRule& lr = lengthRules[i];
        NotePlan& n = plan.notes[i];
        const qint64 lastPress = n.startMs + n.automatic.lengthMs();
        const bool hasNext = i + 1 < plan.notes.size();
        const qint64 room = hasNext ? plan.notes[i + 1].startMs - lr.releaseGapMs - lastPress : 0;
        const int si = in.sourceIndex.value(i, -1);
        const bool midi = useSource && si >= 0;
        const qint64 heldUs = midi && in.source.heldUs.value(si) > 0 ? in.source.heldUs.value(si) : in.source.durationUs.value(si);
        const int written = midi ? int(std::clamp<qint64>(heldUs / 1000 * 100 / speed, 10, 60000))
                          : hasNext ? int(std::clamp<qint64>(room, 10, 60000)) : lr.lastMs;
        const bool ownKeys = midi && !n.keyDurationMs.isEmpty();
        if (lr.manualWritten && ownKeys) {
            holdEach(&n.manual, n.keyDurationMs, 10000);
            n.manual.why << QStringLiteral("held for its written length (%1)").arg(spanText(n.manual));
        } else if (lr.manualWritten) {
            n.manual.holdMs = std::clamp(written, 10, 10000);
            n.manual.why << QStringLiteral("held for its written length (%1 ms)").arg(n.manual.holdMs);
        }
        if (!lr.active) continue;
        if (NoteLength(lr.mode) == NoteLength::AsWritten && midi && (ownKeys || (in.keyLengths && in.source.keyLengths && isChord(events[i])))) {
            QVector<QVector<int>> lengths = n.keyDurationMs;
            if (!ownKeys) for (const auto& st : events[i].steps) lengths << QVector<int>(st.keys.size(), written);
            holdEach(&n.automatic, lengths, 60000);
            n.automatic.why << QStringLiteral("held for its written length (%1, from the MIDI file)").arg(spanText(n.automatic));
            if (!hasNext) continue;
            const NotePlan& next = plan.notes[i + 1];
            bool changed = false;
            lengths = n.automatic.keyHoldMs;
            if (lengths.isEmpty()) for (const auto& st : events[i].steps) lengths << QVector<int>(st.keys.size(), n.automatic.holdMs);
            for (int s = 0; s < events[i].steps.size(); ++s)
                for (int k = 0; k < events[i].steps[s].keys.size(); ++k) {
                    const qint64 again = pressOf(next, events[i + 1], events[i].steps[s].keys[k]);
                    if (again < 0) continue;
                    const qint64 own = n.startMs + n.automatic.stepOffsetMs.value(s) + n.automatic.keyOffsetMs.value(s).value(k);
                    const int until = int(std::clamp<qint64>(again - lr.releaseGapMs - own, 10, 60000));
                    if (lengths[s][k] > until) { lengths[s][k] = until; changed = true; }
                }
            if (changed) holdEach(&n.automatic, lengths, 60000);
        } else if (NoteLength(lr.mode) == NoteLength::AsWritten) {
            n.automatic.holdMs = written;
            n.automatic.why << QStringLiteral("held for its written length (%1 ms%2)").arg(written).arg(midi ? ", from the MIDI file" : "");
            if (midi && hasNext && written > room) {
                QSet<QChar> mine;
                for (const auto& st : events[i].steps) for (QChar c : st.keys) mine.insert(c);
                bool shared = false;
                for (const auto& st : events[i + 1].steps) for (QChar c : st.keys) shared |= mine.contains(c);
                if (shared) n.automatic.holdMs = int(std::max<qint64>(10, room));
            }
        } else if (NoteLength(lr.mode) == NoteLength::UntilNext) {
            n.automatic.holdMs = hasNext ? int(std::clamp<qint64>(room, 10, 60000)) : lr.lastMs;
            n.automatic.why << (hasNext ? QStringLiteral("held until the next note (%1 ms)").arg(n.automatic.holdMs)
                                        : QStringLiteral("last note: length %1 ms").arg(n.automatic.holdMs));
        } else if (hasNext && n.automatic.holdMs > room) {
            QSet<QChar> mine;
            for (const auto& st : events[i].steps) for (QChar c : st.keys) mine.insert(c);
            bool shared = false;
            for (const auto& st : events[i + 1].steps) for (QChar c : st.keys) shared |= mine.contains(c);
            if (shared) {
                n.automatic.holdMs = int(std::max<qint64>(10, room));
                n.automatic.why << QStringLiteral("released %1 ms before the same key plays again").arg(lr.releaseGapMs);
            }
        }
        if (!midi) n.durationMs = n.automatic.lengthMs() + n.automatic.holdMs;
    }
    const bool autoHard = nat.enabled && nat.difficultyMisses && nat.missPercent > 0;
    const bool manualHard = nat.manual.enabled && nat.manual.difficultyMisses && nat.manual.missPercent > 0;
    if (!in.original && (autoHard || manualHard)) {
        const QVector<double> hard = difficulty(plan, events);
        auto decide = [&](Perf* perf, int i, int percent, int strength, NaturalPlaying::Miss kind) {
            const double over = std::max(0.0, (hard.value(i) - 0.15) / 0.85);
            const double factor = 1.0 + strength / 100.0 * 2.0 * over;
            const int limit = std::min(percent * 300, 2500);
            const int threshold = std::min(int(std::lround(percent * 100 * factor)), limit);
            if (missRolls[i] >= threshold) return;
            applyMiss(perf, kind, events[i], i, factor >= 1.05 ? QStringLiteral(", a harder passage, ×%1").arg(factor, 0, 'f', 1) : QString());
        };
        for (int i = 0; i < plan.notes.size(); ++i) {
            if (missRolls.value(i, -1) < 0) continue;
            if (autoHard) decide(&plan.notes[i].automatic, i, nat.missPercent, nat.difficultyStrength, nat.miss);
            if (manualHard) decide(&plan.notes[i].manual, i, nat.manual.missPercent, nat.manual.difficultyStrength, nat.manual.miss);
        }
    }
    layPedal(&plan, in, speed);
    if (!plan.notes.isEmpty()) {
        const NotePlan& last = plan.notes.last();
        plan.totalMs = last.startMs + last.durationMs;
        plan.originalTotalMs = last.originalStartMs + last.durationMs;
    }
    return plan;
}

}
