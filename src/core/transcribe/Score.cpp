#include "Score.h"

#include <QJsonArray>
#include <algorithm>
#include <cmath>
#include <numeric>

namespace Transcribe {

// ------------------------------------------------------------------ Frac
Frac::Frac(qint64 n, qint64 d) {
    if (d == 0) { num = 0; den = 1; return; }
    if (d < 0) { n = -n; d = -d; }
    const qint64 g = std::gcd(n < 0 ? -n : n, d);
    num = g ? n / g : 0;
    den = g ? d / g : 1;
}

Frac Frac::operator+(const Frac& o) const {
    const qint64 g = std::gcd(den, o.den);
    return Frac(num * (o.den / g) + o.num * (den / g), den / g * o.den);
}
Frac Frac::operator-(const Frac& o) const { return *this + Frac(-o.num, o.den); }
Frac Frac::operator*(const Frac& o) const {
    const qint64 g1 = std::gcd(num < 0 ? -num : num, o.den), g2 = std::gcd(o.num < 0 ? -o.num : o.num, den);
    return Frac((g1 ? num / g1 : 0) * (g2 ? o.num / g2 : 0), (g1 ? o.den / g1 : o.den) * (g2 ? den / g2 : den));
}
Frac Frac::operator/(const Frac& o) const { return o.num == 0 ? Frac() : *this * Frac(o.den, o.num); }
bool Frac::operator<(const Frac& o) const {
    // Cross-multiplied in 128 bits: no overflow for any reduced pair of 64-bit values.
    return static_cast<__int128>(num) * o.den < static_cast<__int128>(o.num) * den;
}
QString Frac::toString() const { return den == 1 ? QString::number(num) : QStringLiteral("%1/%2").arg(num).arg(den); }
Frac Frac::fromString(const QString& s) {
    const int slash = int(s.indexOf(QLatin1Char('/')));
    if (slash > 0) return Frac(s.left(slash).toLongLong(), s.mid(slash + 1).toLongLong());
    if (s.contains(QLatin1Char('.'))) return Frac(qint64(std::llround(s.toDouble() * 1920)), 1920);
    return Frac(s.toLongLong(), 1);
}

QString handName(Hand h) {
    switch (h) {
    case Hand::Right: return QStringLiteral("right hand");
    case Hand::Left: return QStringLiteral("left hand");
    case Hand::Unknown: break;
    }
    return QStringLiteral("either hand");
}

QString confidenceName(Confidence c) {
    switch (c) {
    case Confidence::High: return QStringLiteral("high");
    case Confidence::Medium: return QStringLiteral("medium");
    case Confidence::Low: return QStringLiteral("low");
    }
    return {};
}

// ---------------------------------------------------------------- pitch
namespace {
int stepSemitone(QChar step) {
    switch (step.toUpper().unicode()) {
    case 'C': return 0;
    case 'D': return 2;
    case 'E': return 4;
    case 'F': return 5;
    case 'G': return 7;
    case 'A': return 9;
    case 'B': return 11;
    default: return 0;
    }
}
} // namespace

int midiOf(QChar step, int alter, int octave) { return (octave + 1) * 12 + stepSemitone(step) + alter; }

void spell(int midi, int fifths, QChar* step, int* alter, int* octave) {
    static const char sharps[12] = {'C', 'C', 'D', 'D', 'E', 'F', 'F', 'G', 'G', 'A', 'A', 'B'};
    static const int sharpAlter[12] = {0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0};
    static const char flats[12] = {'C', 'D', 'D', 'E', 'E', 'F', 'G', 'G', 'A', 'A', 'B', 'B'};
    static const int flatAlter[12] = {0, -1, 0, -1, 0, 0, -1, 0, -1, 0, -1, 0};
    const int pc = ((midi % 12) + 12) % 12;
    const bool useFlats = fifths < 0;
    *step = QLatin1Char(useFlats ? flats[pc] : sharps[pc]);
    *alter = useFlats ? flatAlter[pc] : sharpAlter[pc];
    *octave = (midi - stepSemitone(*step) - *alter) / 12 - 1;
}

QString accidentalSign(int a) {
    switch (a) {
    case -2: return QStringLiteral("𝄫");
    case -1: return QStringLiteral("♭");
    case 0: return QStringLiteral("♮");
    case 1: return QStringLiteral("♯");
    case 2: return QStringLiteral("𝄪");
    default: return {};
    }
}

QString Note::name() const {
    QString n(step);
    if (alter == 1) n += QStringLiteral("♯");
    else if (alter == -1) n += QStringLiteral("♭");
    else if (alter == 2) n += QStringLiteral("𝄪");
    else if (alter == -2) n += QStringLiteral("𝄫");
    return n + QString::number(octave);
}

// -------------------------------------------------------------- durations
namespace {
struct Value { const char* type; Frac quarters; };
const Value kValues[] = {{"breve", Frac(8)}, {"whole", Frac(4)}, {"half", Frac(2)}, {"quarter", Frac(1)}, {"eighth", Frac(1, 2)},
                         {"16th", Frac(1, 4)}, {"32nd", Frac(1, 8)}, {"64th", Frac(1, 16)}};
} // namespace

Frac durationOf(const QString& type, int dots) {
    for (const Value& v : kValues) {
        if (type != QLatin1String(v.type)) continue;
        Frac total = v.quarters, part = v.quarters;
        for (int d = 0; d < dots; ++d) { part = part * Frac(1, 2); total += part; }
        return total;
    }
    return {};
}

bool noteValue(const Frac& quarters, QString* type, int* dots) {
    for (const Value& v : kValues)
        for (int d = 0; d <= 2; ++d)
            if (durationOf(QString::fromLatin1(v.type), d) == quarters) {
                if (type) *type = QString::fromLatin1(v.type);
                if (dots) *dots = d;
                return true;
            }
    return false;
}

// ------------------------------------------------------------------ Score
int Score::indexOf(int noteId) const {
    for (int i = 0; i < notes.size(); ++i) if (notes[i].id == noteId) return i;
    return -1;
}
const Note* Score::find(int noteId) const { const int i = indexOf(noteId); return i < 0 ? nullptr : &notes[i]; }
Note* Score::find(int noteId) { const int i = indexOf(noteId); return i < 0 ? nullptr : &notes[i]; }

void Score::sort() {
    std::stable_sort(notes.begin(), notes.end(), [](const Note& a, const Note& b) {
        if (a.measure != b.measure) return a.measure < b.measure;
        if (a.offset != b.offset) return a.offset < b.offset;
        if (a.staff != b.staff) return a.staff < b.staff;
        return a.midi > b.midi;
    });
}

Frac Score::measureStart(int measure) const {
    Frac t;
    for (int i = 0; i < measure && i < measures.size(); ++i) t += measures[i].length;
    return t;
}

namespace {
QJsonArray rectJson(const QRectF& r) { return QJsonArray{r.x(), r.y(), r.width(), r.height()}; }
QRectF rectFrom(const QJsonValue& v) {
    const QJsonArray a = v.toArray();
    return a.size() == 4 ? QRectF(a[0].toDouble(), a[1].toDouble(), a[2].toDouble(), a[3].toDouble()) : QRectF();
}
Confidence confidenceFrom(const QString& s) {
    return s == QLatin1String("low") ? Confidence::Low : s == QLatin1String("medium") ? Confidence::Medium : Confidence::High;
}
Hand handFrom(const QString& s) { return s == QLatin1String("right") ? Hand::Right : s == QLatin1String("left") ? Hand::Left : Hand::Unknown; }
QString handKey(Hand h) { return h == Hand::Right ? QStringLiteral("right") : h == Hand::Left ? QStringLiteral("left") : QString(); }
} // namespace

QJsonObject Score::toJson() const {
    QJsonArray ms, ns, rs, ts, ks, is;
    for (const Measure& m : measures) {
        QJsonObject o{{"number", m.number}, {"length", m.length.toString()}, {"expected", m.expected.toString()}, {"beats", m.beats},
                      {"beatType", m.beatType}, {"fifths", m.fifths}, {"page", m.page}, {"system", m.system}};
        if (m.implicit) o["implicit"] = true;
        if (m.repeatStart) o["repeatStart"] = true;
        if (m.repeatEnd) o["repeatEnd"] = m.repeatEnd;
        if (!m.endings.isEmpty()) { QJsonArray e; for (int x : m.endings) e.append(x); o["endings"] = e; }
        if (!m.box.isNull()) o["box"] = rectJson(m.box);
        if (m.unplacedHeads) o["unplacedHeads"] = m.unplacedHeads;
        if (!m.loose.isEmpty()) {
            QJsonArray heads;
            for (const LooseHead& h : m.loose) {
                QJsonObject j{{"staff", h.staff}, {"octave", h.octave}, {"kind", h.kind}, {"grade", h.grade}, {"page", h.page}, {"box", rectJson(h.box)}};
                if (!h.step.isNull()) j["step"] = QString(h.step);
                if (!h.sureStaff) j["sureStaff"] = false;
                if (h.accidental != kNoAccidental) j["sign"] = h.accidental;
                heads.append(j);
            }
            o["loose"] = heads;
        }
        ms.append(o);
    }
    for (const Note& n : notes) {
        QJsonObject o{{"id", n.id}, {"step", QString(n.step)}, {"octave", n.octave}, {"alter", n.alter}, {"midi", n.midi},
                      {"measure", n.measure}, {"offset", n.offset.toString()}, {"duration", n.duration.toString()},
                      {"staff", n.staff}, {"voice", n.voice}, {"velocity", n.velocity}, {"confidence", confidenceName(n.confidence)}};
        if (n.accidental != kNoAccidental) o["accidental"] = n.accidental;
        if (!n.type.isEmpty()) o["type"] = n.type;
        if (n.dots) o["dots"] = n.dots;
        if (n.tieParts > 1) o["tieParts"] = n.tieParts;
        if (n.grace) o["grace"] = true;
        if (n.hand != Hand::Unknown) o["hand"] = handKey(n.hand);
        if (n.engineScore >= 0) o["engineScore"] = n.engineScore;
        if (!n.doubts.isEmpty()) o["doubts"] = QJsonArray::fromStringList(n.doubts);
        if (!n.readDoubts.isEmpty()) o["readDoubts"] = QJsonArray::fromStringList(n.readDoubts);
        if (n.page >= 0) { o["page"] = n.page; o["box"] = rectJson(n.box); }
        if (n.edited) o["edited"] = true;
        if (n.added) o["added"] = true;
        ns.append(o);
    }
    for (const Rest& r : rests) {
        QJsonObject o{{"measure", r.measure}, {"offset", r.offset.toString()}, {"duration", r.duration.toString()}, {"staff", r.staff}};
        if (r.page >= 0) { o["page"] = r.page; o["box"] = rectJson(r.box); }
        rs.append(o);
    }
    for (const Tempo& t : tempos)
        ts.append(QJsonObject{{"measure", t.measure}, {"offset", t.offset.toString()}, {"bpm", t.bpm}, {"source", t.source}});
    for (const Marking& k : markings)
        ks.append(QJsonObject{{"measure", k.measure}, {"offset", k.offset.toString()}, {"staff", k.staff}, {"kind", k.kind}, {"text", k.text}});
    for (const Issue& i : issues)
        is.append(QJsonObject{{"measure", i.measure}, {"staff", i.staff}, {"level", confidenceName(i.level)}, {"text", i.text}});
    return {{"format", "shhh-transcription-score"}, {"version", kFormat}, {"title", title}, {"engine", engine}, {"pages", pages},
            {"nextId", nextId}, {"measures", ms}, {"notes", ns}, {"rests", rs}, {"tempos", ts}, {"markings", ks}, {"issues", is}};
}

Score Score::fromJson(const QJsonObject& o) {
    Score s;
    s.title = o.value("title").toString();
    s.engine = o.value("engine").toString();
    s.pages = o.value("pages").toInt();
    for (const QJsonValue& v : o.value("measures").toArray()) {
        const QJsonObject m = v.toObject();
        Measure x;
        x.number = m.value("number").toString();
        x.length = Frac::fromString(m.value("length").toString("4"));
        x.expected = Frac::fromString(m.value("expected").toString("4"));
        x.beats = m.value("beats").toInt(4);
        x.beatType = m.value("beatType").toInt(4);
        x.fifths = m.value("fifths").toInt();
        x.page = m.value("page").toInt(-1);
        x.system = m.value("system").toInt(-1);
        x.implicit = m.value("implicit").toBool();
        x.repeatStart = m.value("repeatStart").toBool();
        x.repeatEnd = m.value("repeatEnd").toInt();
        for (const QJsonValue& e : m.value("endings").toArray()) x.endings << e.toInt();
        x.box = rectFrom(m.value("box"));
        x.unplacedHeads = m.value("unplacedHeads").toInt();
        for (const QJsonValue& h : m.value("loose").toArray()) {
            const QJsonObject j = h.toObject();
            LooseHead l;
            l.staff = j.value("staff").toInt(1);
            const QString step = j.value("step").toString();
            if (!step.isEmpty()) l.step = step.at(0);
            l.octave = j.value("octave").toInt(4);
            l.kind = j.value("kind").toInt();
            l.grade = j.value("grade").toDouble(-1);
            l.sureStaff = j.value("sureStaff").toBool(true);
            l.accidental = std::clamp(j.value("sign").toInt(kNoAccidental), -2, kNoAccidental);
            l.page = j.value("page").toInt(-1);
            l.box = rectFrom(j.value("box"));
            x.loose << l;
        }
        s.measures << x;
    }
    int maxId = 0;
    for (const QJsonValue& v : o.value("notes").toArray()) {
        const QJsonObject n = v.toObject();
        Note x;
        x.id = n.value("id").toInt();
        maxId = std::max(maxId, x.id);
        const QString step = n.value("step").toString("C");
        x.step = step.isEmpty() ? QLatin1Char('C') : step.at(0);
        x.octave = n.value("octave").toInt(4);
        x.alter = n.value("alter").toInt();
        x.midi = n.value("midi").toInt(midiOf(x.step, x.alter, x.octave));
        x.accidental = n.value("accidental").toInt(kNoAccidental);
        x.measure = n.value("measure").toInt();
        x.offset = Frac::fromString(n.value("offset").toString("0"));
        x.duration = Frac::fromString(n.value("duration").toString("1"));
        x.type = n.value("type").toString();
        x.dots = n.value("dots").toInt();
        x.tieParts = n.value("tieParts").toInt(1);
        x.grace = n.value("grace").toBool();
        x.staff = n.value("staff").toInt(1);
        x.voice = n.value("voice").toInt(1);
        x.hand = handFrom(n.value("hand").toString());
        x.velocity = n.value("velocity").toInt(80);
        x.engineScore = n.value("engineScore").toDouble(-1);
        x.confidence = confidenceFrom(n.value("confidence").toString());
        for (const QJsonValue& d : n.value("doubts").toArray()) x.doubts << d.toString();
        for (const QJsonValue& d : n.value("readDoubts").toArray()) x.readDoubts << d.toString();
        x.page = n.value("page").toInt(-1);
        x.box = rectFrom(n.value("box"));
        x.edited = n.value("edited").toBool();
        x.added = n.value("added").toBool();
        s.notes << x;
    }
    for (const QJsonValue& v : o.value("rests").toArray()) {
        const QJsonObject r = v.toObject();
        Rest x;
        x.measure = r.value("measure").toInt();
        x.offset = Frac::fromString(r.value("offset").toString("0"));
        x.duration = Frac::fromString(r.value("duration").toString("1"));
        x.staff = r.value("staff").toInt(1);
        x.page = r.value("page").toInt(-1);
        x.box = rectFrom(r.value("box"));
        s.rests << x;
    }
    for (const QJsonValue& v : o.value("tempos").toArray()) {
        const QJsonObject t = v.toObject();
        s.tempos << Tempo{t.value("measure").toInt(), Frac::fromString(t.value("offset").toString("0")),
                          std::clamp(t.value("bpm").toDouble(100), 10.0, 400.0), t.value("source").toString()};
    }
    for (const QJsonValue& v : o.value("markings").toArray()) {
        const QJsonObject k = v.toObject();
        s.markings << Marking{k.value("measure").toInt(), Frac::fromString(k.value("offset").toString("0")), k.value("staff").toInt(1),
                              k.value("kind").toString(), k.value("text").toString()};
    }
    for (const QJsonValue& v : o.value("issues").toArray()) {
        const QJsonObject i = v.toObject();
        s.issues << Issue{i.value("measure").toInt(-1), i.value("staff").toInt(), confidenceFrom(i.value("level").toString()), i.value("text").toString()};
    }
    s.nextId = std::max(o.value("nextId").toInt(1), maxId + 1);
    return s;
}

} // namespace Transcribe
