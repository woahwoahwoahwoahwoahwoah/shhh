#include "MuseScore.h"
#include "RawScore.h"

#include <QRegularExpression>
#include <QSet>
#include <QXmlStreamReader>
#include <algorithm>
#include <cmath>

namespace Transcribe {

namespace {
struct Tag {
    QString name, text;
    QVector<QPair<QString, QString>> attributes;
    QVector<Tag> kids;

    const Tag* kid(const char* n) const {
        for (const Tag& k : kids) if (k.name == QLatin1String(n)) return &k;
        return nullptr;
    }
    bool has(const char* n) const { return kid(n) != nullptr; }
    QString value(const char* n) const { const Tag* k = kid(n); return k ? k->text : QString(); }
    int number(const char* n, int other = 0) const {
        bool ok = false;
        const int v = value(n).toInt(&ok);
        return ok ? v : other;
    }
    QString at(const char* n) const {
        for (const auto& a : attributes) if (a.first == QLatin1String(n)) return a.second;
        return {};
    }
    bool silent() const { return value("play") == QLatin1String("0"); }
};

QString plainText(QXmlStreamReader& x) {
    QString all;
    int depth = 1, symbols = 0;
    while (!x.atEnd() && depth > 0) {
        x.readNext();
        if (x.isStartElement()) {
            ++depth;
            if (symbols || x.name() == QLatin1String("sym")) ++symbols;
        } else if (x.isEndElement()) {
            --depth;
            if (symbols) --symbols;
        } else if (x.isCharacters() && !symbols) all += x.text();
    }
    return all;
}

Tag readTag(QXmlStreamReader& x, int depth = 0) {
    Tag t;
    t.name = x.name().toString();
    for (const QXmlStreamAttribute& a : x.attributes()) t.attributes << qMakePair(a.name().toString(), a.value().toString());
    if (t.name == QLatin1String("text")) { t.text = plainText(x); return t; }
    if (depth > 40) { x.skipCurrentElement(); return t; }
    while (!x.atEnd()) {
        x.readNext();
        if (x.isStartElement()) t.kids << readTag(x, depth + 1);
        else if (x.isEndElement()) break;
        else if (x.isCharacters() && !x.isWhitespace()) t.text += x.text();
    }
    return t;
}

const char* const kLengths[] = {"longa", "breve", "whole", "half", "quarter", "eighth", "16th", "32nd", "64th", "128th", "256th", "512th", "1024th"};

Frac wholes(const QString& text) { return Frac::fromString(text.trimmed()) * Frac(4); }

Figure figureOf(QString name) {
    name = name.toLower();
    if (name.startsWith(QLatin1String("ornament"))) name = name.mid(8);
    if (name == QLatin1String("trill")) return Figure::Trill;
    if (name == QLatin1String("prall") || name == QLatin1String("shorttrill")) return Figure::UpperMordent;
    if (name == QLatin1String("mordent")) return Figure::LowerMordent;
    if (name == QLatin1String("turn") || name == QLatin1String("turnslash")) return Figure::Turn;
    if (name == QLatin1String("reverseturn") || name == QLatin1String("turninverted")) return Figure::InvertedTurn;
    if (name.contains(QLatin1String("prall")) || name.contains(QLatin1String("mordent")) || name == QLatin1String("tremblement")) return Figure::LongMordent;
    return Figure::None;
}

double gateOf(const QString& name) {
    const QString n = name.toLower();
    if (n.contains(QLatin1String("staccatissimo"))) return 0.33;
    if (n.contains(QLatin1String("tenutostaccato")) || n.contains(QLatin1String("portato"))) return 0.67;
    if (n.contains(QLatin1String("staccato"))) return 0.5;
    if (n.contains(QLatin1String("marcato")) && !n.contains(QLatin1String("tenuto"))) return 0.67;
    return 1;
}

int intervalOf(const QString& text) {
    static const int plain[] = {0, 2, 4, 5, 7, 9, 11};
    static const char* const names[] = {"unison", "second", "third", "fourth", "fifth", "sixth", "seventh"};
    const QString step = text.section(QLatin1Char(','), 0, 0).trimmed(), kind = text.section(QLatin1Char(','), 1).trimmed();
    if (kind.isEmpty() || kind == QLatin1String("auto")) return 0;
    for (int i = 0; i < 7; ++i) {
        if (step != QLatin1String(names[i])) continue;
        const bool perfect = i == 0 || i == 3 || i == 4;
        const int shift = kind == QLatin1String("augmented") ? 1 : kind == QLatin1String("minor") ? -1 : kind == QLatin1String("diminished") ? (perfect ? -1 : -2) : 0;
        return std::max(0, plain[i] + shift);
    }
    return 0;
}

int signOf(const Tag* accidental) {
    if (!accidental) return kNoAccidental;
    const QString s = accidental->value("subtype").toLower();
    if (s.contains(QLatin1String("doublesharp")) || s.contains(QLatin1String("double sharp"))) return 2;
    if (s.contains(QLatin1String("doubleflat")) || s.contains(QLatin1String("double flat"))) return -2;
    if (s.contains(QLatin1String("natural"))) return 0;
    if (s.contains(QLatin1String("sharp"))) return 1;
    if (s.contains(QLatin1String("flat"))) return -1;
    return kNoAccidental;
}

double changeOf(const Tag& t) {
    bool ok = false;
    const double own = t.value("tempoChangeFactor").toDouble(&ok);
    if (ok && own > 0) return own;
    static const QHash<QString, double> usual = {{"accelerando", 1.33}, {"stringendo", 1.5}, {"precipitando", 1.15}, {"sostenuto", 0.95},
                                                 {"allargando", 0.75}, {"lentando", 0.75}, {"rallentando", 0.75}, {"ritardando", 0.75},
                                                 {"calando", 0.5}, {"morendo", 0.5}, {"smorzando", 0.5}};
    return usual.value(t.value("tempoChangeType"), 0.75);
}

struct Cursor {
    int staff = 0, measure = 0, voice = 0;
    Frac at;
    QVector<Frac> ratios;
};

struct Line {
    Tag tag;
    int staff = 0, voice = 0;
    int fromMeasure = 0, toMeasure = 0;
    Frac from, to;
};

class Reader : public RawScore {
public:
    bool read(const QByteArray& mscx, const QByteArray& style);
    QString version;

private:
    struct StaffInfo { int part = 0; bool silent = false, used = false; Frac stretch = Frac(1); };
    struct Slice { int notes = 0, notesEnd = 0, groups = 0, groupsEnd = 0; };
    struct Voice { QVector<int> graces; int last = -1, half = -1; };

    double m_format = 4;
    int m_division = 480;
    int m_beats = 4, m_beatType = 4, m_fifths = 0, m_shown = 0;
    int m_keyStaff = -1;
    QVector<StaffInfo> m_staves;
    QVector<int> m_keyShift;
    QVector<Frac> m_starts{Frac()};
    QVector<Voice> m_voices;
    QHash<int, Slice> m_slices;
    QMap<int, int> m_repeats;
    QHash<QString, Line> m_open;
    QHash<QString, Frac> m_tuplets;
    QSet<QString> m_ties;
    QVector<Line> m_lines;
    QHash<QString, int> m_noteById, m_measureById;
    QVector<QPair<QString, QString>> m_tiePairs;
    QHash<int, int> m_signStaff;
    QVector<QPair<int, QString>> m_tempoKinds;

    void score(QXmlStreamReader& x);
    void style(const Tag& t);
    void part(const Tag& t);
    void staff(QXmlStreamReader& x, int index);
    void frame(const Tag& t, int measure);
    void signature(const Tag& t, int staff);
    void measure(const Tag& t, int staff, int index);
    void element(const Tag& t, Cursor& c);
    void chord(const Tag& t, Cursor& c);
    void note(const Tag& t, const Cursor& c, int group, int staffMove, const QString& type, int dots);
    void rest(const Tag& t, Cursor& c);
    void articulation(const Tag& t, RawGroup* g, const Cursor& c, int staff);
    void fermata(const Tag& t, const Cursor& c);
    void swing(const Tag& t, const Cursor& c);
    void copyRepeats();
    void finishLines();
    void line(const Line& l);
    void finishTempos();
    bool silent(int staff) const { return m_staves.value(staff).silent; }
    Frac lengthOf(const Tag& t, int measure, QString* type, int* dots) const;
    Frac ratioOf(const Tag& t, const Cursor& c) const;
    void place(const Frac& t, int* measure, Frac* offset) const;
};

void Reader::place(const Frac& t, int* measure, Frac* offset) const {
    const auto it = std::upper_bound(m_starts.begin(), m_starts.end() - 1, t);
    *measure = std::max(0, int(it - m_starts.begin()) - 1);
    *offset = t - m_starts[*measure];
}

void Reader::style(const Tag& t) {
    const int ratio = t.number("swingRatio", 60);
    const QString unit = t.value("swingUnit");
    if (unit.isEmpty() || unit == QLatin1String("0")) return;
    swings << RawSwing{0, Frac(), ratio, unit == QLatin1String("16th") ? Frac(1, 4) : Frac(1, 2)};
}

void Reader::part(const Tag& t) {
    ScorePart p;
    const int index = int(parts.size());
    const Tag* instrument = t.kid("Instrument");
    p.name = t.value("trackName").simplified();
    if (instrument) {
        if (p.name.isEmpty()) p.name = instrument->value("longName").simplified();
        if (p.name.isEmpty()) p.name = instrument->value("trackName").simplified();
        p.instrument = instrument->value("instrumentId");
        p.drums = instrument->number("useDrumset") == 1;
        if (const Tag* channel = instrument->kid("Channel"))
            if (const Tag* program = channel->kid("program")) p.program = program->at("value").toInt();
        const int shift = instrument->number("transposeChromatic");
        m_keyShift << ((shift * 7 % 12 + 18) % 12) - 6;
    } else m_keyShift << 0;
    p.staves = 0;
    for (const Tag& s : t.kids) {
        if (s.name != QLatin1String("Staff")) continue;
        StaffInfo info;
        info.part = index;
        const int own = int(m_staves.size()) + 1;
        bool copy = false;
        for (const Tag& k : s.kids) copy |= k.name == QLatin1String("linkedTo") && k.text.toInt() > 0 && k.text.toInt() < own;
        const Tag* type = s.kid("StaffType");
        if (type && type->at("group") == QLatin1String("percussion")) p.drums = true;
        info.silent = copy || p.drums;
        if (!copy) ++p.staves;
        QString clef = s.value("defaultClef");
        if (clef.isEmpty()) clef = s.value("defaultConcertClef");
        if (!clef.isEmpty()) clefOf.insert(own, clef.at(0).toUpper());
        partOfStaff << (copy ? -1 : index);
        m_staves << info;
    }
    p.keyboard = isKeyboard(p);
    if (p.name.isEmpty()) p.name = p.keyboard ? QStringLiteral("Piano") : QStringLiteral("Part %1").arg(index + 1);
    parts << p;
}

void Reader::frame(const Tag& t, int measure) {
    for (const Tag& k : t.kids) {
        if (k.name == QLatin1String("Text")) {
            const QString kind = k.value("style").toLower(), words = k.value("text").simplified();
            if (words.isEmpty()) continue;
            if (kind == QLatin1String("title") && creditTitle.isEmpty()) creditTitle = words;
            else if (kind == QLatin1String("composer") && composer.isEmpty()) composer = words;
        } else if (k.name == QLatin1String("LayoutBreak")) {
            if (k.value("subtype") != QLatin1String("section") || measure <= 0 || measure > road.measures.size()) continue;
            road.measures[measure - 1].sectionEnd = true;
            if (k.number("startWithMeasureOne", 1)) m_shown = 0;
        } else if (k.name.endsWith(QLatin1String("Box"))) frame(k, measure);
    }
}

void Reader::staff(QXmlStreamReader& x, int index) {
    if (index >= m_staves.size()) {
        StaffInfo info;
        info.part = int(parts.size());
        ScorePart p;
        p.name = QStringLiteral("Part %1").arg(info.part + 1);
        parts << p;
        m_keyShift << 0;
        partOfStaff << info.part;
        m_staves << info;
    }
    m_staves[index].used = true;
    if (m_keyStaff < 0 && !silent(index)) m_keyStaff = index;
    m_voices = QVector<Voice>(4);
    m_open.clear();
    int measureIndex = 0;
    while (x.readNextStartElement()) {
        const Tag t = readTag(x);
        if (t.name == QLatin1String("Measure")) {
            if (!t.has("multiMeasureRest")) measure(t, index, measureIndex++);
        } else if (t.name.endsWith(QLatin1String("Box")) && index == 0) frame(t, measureIndex);
    }
    copyRepeats();
}

void Reader::signature(const Tag& t, int staff) {
    const int beats = t.number("sigN"), type = t.number("sigD");
    if (beats <= 0 || type <= 0) return;
    const int up = std::max(1, t.number("stretchN", 1)), down = std::max(1, t.number("stretchD", 1));
    const Frac stretch(up, down);
    m_staves[staff].stretch = stretch;
    if (staff) return;
    m_beats = beats;
    m_beatType = type;
    if (stretch == Frac(1)) return;
    const Frac real = Frac(beats, type) / stretch;
    m_beats = int(real.num);
    m_beatType = int(real.den);
    if (m_beatType < 4 && m_beatType > 0) { m_beats *= 4 / m_beatType; m_beatType = 4; }
}

void Reader::measure(const Tag& t, int staff, int index) {
    const bool voices = t.has("voice");
    if (index >= measures.size()) {
        for (const Tag& k : t.kids) {
            if (k.name == QLatin1String("TimeSig")) signature(k, staff);
            else if (k.name == QLatin1String("voice")) for (const Tag& e : k.kids) if (e.name == QLatin1String("TimeSig")) signature(e, staff);
        }
        RawMeasure m;
        m.m.beats = m_beats;
        m.m.beatType = m_beatType;
        const QString length = t.at("len");
        m.m.length = length.isEmpty() ? Frac(qint64(m_beats) * 4, m_beatType) : wholes(length);
        if (m.m.length.num <= 0) m.m.length = Frac(4);
        m.lengthSet = true;
        if (t.number("irregular") != 1 && !(t.has("irregular") && t.value("irregular").isEmpty())) ++m_shown;
        else m.m.implicit = true;
        m.m.number = QString::number(std::max(1, m_shown));
        measures << m;
        road.measures << RoadMeasure{};
        m_starts << m_starts.last() + m.m.length;
        if (const QString id = t.value("eid"); !id.isEmpty()) m_measureById.insert(id, index);
    }
    RoadMeasure& way = road.measures[index];
    Measure& m = measures[index].m;
    if (t.has("startRepeat")) way.repeatStart = m.repeatStart = true;
    if (const Tag* end = t.kid("endRepeat")) {
        way.repeatEnd = std::clamp(end->text.toInt(), 1, 64);
        m.repeatEnd = way.repeatEnd > 1 ? way.repeatEnd : 0;
    }
    const int signs = m_signStaff.value(index, staff);
    for (const Tag& k : t.kids) {
        if (k.name == QLatin1String("LayoutBreak")) {
            if (k.value("subtype") != QLatin1String("section")) continue;
            way.sectionEnd = true;
            if (staff) continue;
            if (k.number("startWithMeasureOne", 1)) m_shown = 0;
            if (const double seconds = k.value("pause").toDouble(); seconds > 0) pauses << RawPause{index, m.length, seconds};
        } else if (k.name == QLatin1String("Marker") && signs == staff) {
            m_signStaff.insert(index, staff);
            QString label = k.value("label");
            const QString kind = k.has("markerType") ? k.value("markerType") : label;
            if (label.isEmpty()) label = kind;
            static const QSet<QString> atEnd = {"fine", "coda", "tocoda", "tocodasym", "dacoda", "dadblcoda"};
            way.marks << RoadMark{label, atEnd.contains(kind.toLower())};
        } else if (k.name == QLatin1String("Jump") && signs == staff) {
            m_signStaff.insert(index, staff);
            way.jumps << RoadJump{k.value("jumpTo"), k.value("playUntil"), k.value("continueAt"), k.number("playRepeats") == 1};
        }
    }
    if (t.number("measureRepeatCount") > 0) m_repeats.insert(index, t.number("measureRepeatCount"));

    Slice slice{int(raw.size()), 0, int(groups.size()), 0};
    Cursor c;
    c.staff = staff;
    c.measure = index;
    if (voices) {
        int voice = 0;
        for (const Tag& v : t.kids) {
            if (v.name != QLatin1String("voice")) continue;
            c.voice = std::min(voice++, 3);
            c.at = Frac();
            c.ratios.clear();
            for (const Tag& e : v.kids) element(e, c);
        }
    } else {
        for (const Tag& e : t.kids) {
            const int track = e.number("track", -1);
            c.voice = track >= 0 ? track % 4 : 0;
            element(e, c);
        }
    }
    slice.notesEnd = int(raw.size());
    slice.groupsEnd = int(groups.size());
    m_slices.insert(index, slice);
    if (staff == m_keyStaff || index == int(measures.size()) - 1) m.fifths = m_fifths;
}

void Reader::element(const Tag& t, Cursor& c) {
    const QString& n = t.name;
    if (n == QLatin1String("Chord")) chord(t, c);
    else if (n == QLatin1String("Rest")) rest(t, c);
    else if (n == QLatin1String("location")) c.at += wholes(t.has("fractions") ? t.value("fractions") : QStringLiteral("0"));
    else if (n == QLatin1String("tick")) c.at = Frac(t.text.toLongLong(), m_division) - m_starts[c.measure];
    else if (n == QLatin1String("Tuplet")) {
        Frac ratio(std::max(1, t.number("normalNotes", 1)), std::max(1, t.number("actualNotes", 1)));
        const QString id = t.at("id");
        if (id.isEmpty()) c.ratios << ratio;
        else {
            if (const Tag* outer = t.kid("Tuplet")) ratio = ratio * m_tuplets.value(outer->text, Frac(1));
            m_tuplets.insert(id, ratio);
        }
    } else if (n == QLatin1String("endTuplet")) {
        if (!c.ratios.isEmpty()) c.ratios.removeLast();
    } else if (n == QLatin1String("Tempo")) {
        const double perSecond = t.value("tempo").toDouble();
        if (perSecond > 0 && !t.silent()) {
            if (const QString kind = t.value("type"); !kind.isEmpty()) m_tempoKinds << qMakePair(int(tempos.size()), kind);
            tempos << Tempo{c.measure, c.at, std::clamp(perSecond * 60, 10.0, 400.0), QStringLiteral("score")};
        }
        swing(t, c);
    } else if (n == QLatin1String("KeySig")) {
        if (c.staff != m_keyStaff) return;
        if (t.has("concertKey")) m_fifths = std::clamp(t.number("concertKey"), -7, 7);
        else m_fifths = std::clamp(t.number("accidental") + m_keyShift.value(m_staves[c.staff].part), -7, 7);
    } else if (n == QLatin1String("TimeSig")) {
        signature(t, c.staff);
    } else if (n == QLatin1String("Dynamic")) {
        RawLoud l;
        l.name = t.value("subtype");
        const int known = velocityOf(l.name), own = t.number("velocity");
        l.velocity = known > 0 ? known : own;
        if (own > 0 && own < 128 && std::abs(own - known) > 8) l.velocity = own;
        if (l.velocity <= 0 || t.silent()) return;
        l.measure = c.measure;
        l.at = c.at;
        l.staff = c.staff + 1;
        const QString reach = t.value("voiceAssignment");
        l.wholePart = t.number("dynType", 1) != 0 && (reach.isEmpty() || reach == QLatin1String("allInInstrument"));
        if (reach == QLatin1String("currentVoiceOnly")) l.voice = c.voice + 1;
        l.once = isAccentOnly(l.name);
        loud << l;
    } else if (n == QLatin1String("Fermata")) {
        fermata(t, c);
    } else if (n == QLatin1String("Spanner")) {
        const Tag* next = t.kid("next");
        const Tag* body = t.kid(t.at("type").toLatin1().constData());
        if (!next || !body) return;
        const Tag* to = next->kid("location");
        Line l;
        l.tag = *body;
        l.staff = c.staff;
        l.voice = c.voice;
        l.fromMeasure = c.measure;
        l.from = c.at;
        l.toMeasure = c.measure + (to ? to->number("measures") : 0);
        l.to = c.at + (to && to->has("fractions") ? wholes(to->value("fractions")) : Frac());
        m_lines << l;
    } else if (n == QLatin1String("endSpanner")) {
        const auto it = m_open.find(t.at("id"));
        if (it == m_open.end()) return;
        Line l = it.value();
        m_open.erase(it);
        l.toMeasure = c.measure;
        l.to = c.at;
        m_lines << l;
    } else if (!t.at("id").isEmpty() && (n == QLatin1String("Volta") || n == QLatin1String("HairPin") || n == QLatin1String("Pedal")
                                         || n == QLatin1String("Ottava") || n == QLatin1String("Trill"))) {
        Line l;
        l.tag = t;
        l.staff = c.staff;
        l.voice = c.voice;
        l.fromMeasure = c.measure;
        l.from = c.at;
        m_open.insert(t.at("id"), l);
    } else if (n == QLatin1String("StaffText") || n == QLatin1String("SystemText")) {
        swing(t, c);
    } else if (n == QLatin1String("Breath")) {
        if (const double seconds = t.value("pause").toDouble(); seconds > 0) pauses << RawPause{c.measure, c.at, seconds};
    } else if (n == QLatin1String("MeasureRepeat") || n == QLatin1String("RepeatMeasure")) {
        if (!m_repeats.contains(c.measure)) m_repeats.insert(c.measure, 1);
        c.at += measures[c.measure].m.length;
    }
}

void Reader::swing(const Tag& t, const Cursor& c) {
    const Tag* s = t.kid("swing");
    if (!s) return;
    const QString unit = s->at("unit");
    const bool sixteenth = unit == QLatin1String("16th") || unit == QLatin1String("120");
    const bool on = sixteenth || unit == QLatin1String("eighth") || unit == QLatin1String("240");
    swings << RawSwing{c.measure, c.at, on ? s->at("ratio").toInt() : 50, sixteenth ? Frac(1, 4) : Frac(1, 2)};
}

Frac Reader::lengthOf(const Tag& t, int measure, QString* type, int* dots) const {
    const QString name = t.value("durationType");
    *dots = std::clamp(t.number("dots"), 0, 4);
    Frac length;
    if (name == QLatin1String("measure")) length = measures[measure].m.length;
    else {
        qint64 wholeUnits = 16;
        Frac base;
        for (const char* n : kLengths) {
            if (name == QLatin1String(n)) { base = wholeUnits >= 1 ? Frac(wholeUnits) : Frac(); *type = name; break; }
            wholeUnits = wholeUnits / 2;
        }
        if (type->isEmpty() == false && base.num == 0) {
            int k = 0;
            for (const char* n : kLengths) { if (name == QLatin1String(n)) break; ++k; }
            base = Frac(16, qint64(1) << k);
        }
        length = base;
        Frac part = base;
        for (int d = 0; d < *dots; ++d) { part = part * Frac(1, 2); length += part; }
    }
    if (const Tag* own = t.kid("duration")) {
        const Frac given = own->text.isEmpty() ? Frac(own->at("z").toLongLong(), std::max(1LL, own->at("n").toLongLong())) * Frac(4) : wholes(own->text);
        if (given.num > 0) length = given;
    }
    return length;
}

Frac Reader::ratioOf(const Tag& t, const Cursor& c) const {
    Frac ratio(1);
    for (const Frac& r : c.ratios) ratio = ratio * r;
    if (const Tag* tuplet = t.kid("Tuplet"); tuplet && tuplet->kids.isEmpty()) ratio = ratio * m_tuplets.value(tuplet->text, Frac(1));
    return ratio / m_staves[c.staff].stretch;
}

void Reader::rest(const Tag& t, Cursor& c) {
    QString type;
    int dots = 0;
    const Frac length = lengthOf(t, c.measure, &type, &dots) * ratioOf(t, c);
    if (!silent(c.staff) && t.value("visible") != QLatin1String("0")) {
        RawNote n;
        n.rest = true;
        n.measureRest = t.value("durationType") == QLatin1String("measure");
        n.part = m_staves[c.staff].part;
        n.measure = c.measure;
        n.offset = c.at;
        n.duration = length;
        n.staff = c.staff + 1;
        n.voice = c.voice + 1;
        raw << n;
    }
    c.at += length;
}

void Reader::chord(const Tag& t, Cursor& c) {
    static const char* const before[] = {"acciaccatura", "appoggiatura", "grace4", "grace16", "grace32"};
    static const char* const after[] = {"grace8after", "grace16after", "grace32after"};
    Grace grace = Grace::None;
    for (const char* n : before) if (t.has(n)) grace = n == before[0] ? Grace::Short : Grace::Long;
    for (const char* n : after) if (t.has(n)) grace = Grace::After;
    QString type;
    int dots = 0;
    const Frac written = lengthOf(t, c.measure, &type, &dots);
    const Frac length = grace == Grace::None ? written * ratioOf(t, c) : written;
    if (silent(c.staff)) {
        if (grace == Grace::None) c.at += length;
        return;
    }
    Voice& voice = m_voices[c.voice];
    const int move = t.has("staffMove") ? t.number("staffMove") : t.number("move");
    const int target = c.staff + move, shown = target >= 0 && target < m_staves.size() && m_staves[target].part == m_staves[c.staff].part ? target : c.staff;
    RawGroup g;
    g.staff = shown + 1;
    g.voice = c.voice + 1;
    g.measure = c.measure;
    g.offset = c.at;
    g.duration = length;
    g.written = written;
    g.grace = grace;
    const int index = int(groups.size());
    for (int k = 5; k < 13; ++k) if (type == QLatin1String(kLengths[k])) g.hooks = k - 4;
    for (const Tag& k : t.kids) {
        if (k.name == QLatin1String("Articulation") || k.name == QLatin1String("Ornament")) articulation(k, &g, c, shown);
        else if (k.name == QLatin1String("Arpeggio")) {
            const int kind = k.number("subtype"), span = std::max(1, k.number("span", 1));
            if (kind == 3 || k.silent()) continue;
            g.roll = kind == 2 || kind == 5 ? -1 : 1;
            g.rollStaves = m_format >= 4.2 ? (span - 1) / 4 + 1 : span;
        } else if (k.name.startsWith(QLatin1String("Tremolo")) && grace == Grace::None && !k.silent()) {
            const QString kind = k.value("subtype");
            const int speed = kind.mid(1).toInt();
            const int strokes = speed == 8 ? 1 : speed == 16 ? 2 : speed == 32 || kind == QLatin1String("buzzroll") ? 3 : speed == 64 ? 4 : 0;
            if (!strokes) continue;
            if (!kind.startsWith(QLatin1Char('c'))) g.strokes = strokes;
            else if (voice.half < 0) {
                g.strokes = strokes;
                voice.half = index;
            }
        }
    }
    if (grace != Grace::None) voice.graces << index;
    else {
        if (voice.half >= 0 && voice.half != index) {
            groups[voice.half].partner = index;
            voice.half = -1;
        }
        for (int k : std::as_const(voice.graces)) groups[k].main = index;
        voice.graces.clear();
        voice.last = index;
    }
    groups << g;
    for (const Tag& k : t.kids) if (k.name == QLatin1String("Note")) note(k, c, index, shown, type, dots);
    if (grace == Grace::None) c.at += length;
}

void Reader::articulation(const Tag& t, RawGroup* g, const Cursor& c, int staff) {
    if (t.silent()) return;
    const QString kind = t.value("subtype");
    if (const Figure f = figureOf(kind); f != Figure::None) {
        g->figure = f;
        g->aboveSize = intervalOf(t.value("intervalAbove"));
        g->belowSize = intervalOf(t.value("intervalBelow"));
        return;
    }
    g->gate = std::min(g->gate, gateOf(kind));
    const QString n = kind.toLower();
    const QString loud = n.contains(QLatin1String("marcato")) ? QStringLiteral("strong-accent")
                         : n.contains(QLatin1String("accent")) || n == QLatin1String("sforzato") ? QStringLiteral("accent") : QString();
    if (!loud.isEmpty()) markings << Marking{c.measure, c.at, staff + 1, QStringLiteral("articulation"), loud};
    if (n.contains(QLatin1String("fermata"))) fermata(t, c);
}

void Reader::fermata(const Tag& t, const Cursor& c) {
    if (t.silent()) return;
    const QString kind = t.value("subtype").toLower();
    const double given = t.value("timeStretch").toDouble();
    RawRange r;
    r.fromMeasure = c.measure;
    r.from = c.at;
    r.factor = given > 0 ? given : kind.contains(QLatin1String("veryshort")) ? 1.25 : kind.contains(QLatin1String("short")) ? 1.5
               : kind.contains(QLatin1String("verylong")) ? 4 : kind.contains(QLatin1String("long")) ? 3 : 2;
    holds << r;
}

void Reader::note(const Tag& t, const Cursor& c, int group, int staff, const QString& type, int dots) {
    const int pitch = t.number("pitch", -1), spelled = t.number("tpc", -100);
    if (pitch < 0 || pitch > 127 || t.silent()) return;
    const RawGroup& g = groups[group];
    RawNote n;
    n.part = m_staves[c.staff].part;
    n.measure = c.measure;
    n.offset = c.at;
    n.duration = g.duration;
    n.grace = g.grace != Grace::None;
    n.staff = staff + 1;
    n.voice = c.voice + 1;
    n.type = type;
    n.dots = dots;
    n.group = group;
    n.hasTie = true;
    n.velocity = 0;
    if (spelled >= -1 && spelled <= 33) {
        n.step = QLatin1Char("FCGDAEB"[(spelled + 1) % 7]);
        n.alter = (spelled + 1) / 7 - 2;
        n.octave = (pitch - n.alter) / 12 - 1;
    }
    if (midiOf(n.step, n.alter, n.octave) != pitch) spell(pitch, m_fifths, &n.step, &n.alter, &n.octave);
    const int index = int(raw.size());
    for (const Tag& k : t.kids) {
        if (k.name == QLatin1String("Tie")) {
            if (const QString id = k.at("id"); !id.isEmpty()) { n.tieStart = true; m_ties.insert(id); }
            else if (k.has("startElement")) m_tiePairs << qMakePair(k.value("startElement"), k.value("endElement"));
        } else if (k.name == QLatin1String("endSpanner")) n.tieStop |= m_ties.contains(k.at("id"));
        else if (k.name == QLatin1String("Spanner") && k.at("type") == QLatin1String("Tie")) {
            n.tieStart |= k.has("next");
            n.tieStop |= k.has("prev");
        } else if (k.name == QLatin1String("eid")) m_noteById.insert(k.text, index);
        else if (k.name == QLatin1String("velocity")) {
            const int v = k.text.toInt();
            if (m_format < 4 && t.value("veloType") != QLatin1String("user")) n.velocityShare = v;
            else if (v > 0) n.ownVelocity = std::min(v, 127);
        }
    }
    raw << n;
}

void Reader::copyRepeats() {
    if (m_repeats.isEmpty()) return;
    const QList<int> all = m_repeats.keys();
    for (int k = 0; k < all.size(); ++k) {
        const int m = all[k];
        int size = m_repeats.value(m), at = m;
        while (m_repeats.value(at + 1) == size + 1) { ++at; ++size; }
        const int from = m - size;
        if (from < 0 || !m_slices.contains(from) || !m_slices.contains(m) || measures[from].m.length != measures[m].m.length) continue;
        const Slice source = m_slices.value(from);
        Slice made{int(raw.size()), 0, int(groups.size()), 0};
        for (int i = source.groups; i < source.groupsEnd; ++i) {
            RawGroup g = groups[i];
            g.measure = m;
            if (g.main >= 0) g.main += made.groups - source.groups;
            if (g.partner >= 0) g.partner += made.groups - source.groups;
            groups << g;
        }
        for (int i = source.notes; i < source.notesEnd; ++i) {
            RawNote n = raw[i];
            n.measure = m;
            if (n.group >= 0) n.group += made.groups - source.groups;
            raw << n;
        }
        made.notesEnd = int(raw.size());
        made.groupsEnd = int(groups.size());
        m_slices.insert(m, made);
    }
    m_repeats.clear();
}

void Reader::line(const Line& l) {
    const Tag& t = l.tag;
    if (t.silent()) return;
    int fromMeasure = 0, toMeasure = 0;
    Frac from, to;
    const Frac start = m_starts.value(l.fromMeasure) + l.from, end = m_starts.value(std::min<int>(l.toMeasure, int(measures.size()))) + l.to;
    place(start, &fromMeasure, &from);
    place(end, &toMeasure, &to);
    if (t.name == QLatin1String("Volta")) {
        RoadEnding e;
        e.first = fromMeasure;
        e.last = std::max(fromMeasure, to.num <= 0 ? toMeasure - 1 : toMeasure);
        for (const QString& s : t.value("endings").split(QRegularExpression(QStringLiteral("[,\\s]+")), Qt::SkipEmptyParts))
            if (s.toInt() > 0) e.passes << s.toInt();
        e.closed = t.number("endHookType") != 0 || t.number("endHook") != 0;
        if (e.passes.isEmpty()) return;
        road.endings << e;
        for (int m = e.first; m <= e.last && m < measures.size(); ++m) measures[m].m.endings = e.passes;
        return;
    }
    if (silent(l.staff)) return;
    if (t.name == QLatin1String("Pedal")) {
        markings << Marking{fromMeasure, from, l.staff + 1, QStringLiteral("pedal"), QStringLiteral("start")};
        markings << Marking{toMeasure, to, l.staff + 1, QStringLiteral("pedal"), QStringLiteral("stop")};
    } else if (t.name == QLatin1String("HairPin")) {
        const int kind = t.number("subtype");
        const QString reach = t.value("voiceAssignment");
        const bool wide = t.number("dynType", 1) != 0 && (reach.isEmpty() || reach == QLatin1String("allInInstrument"));
        for (int s : wide ? stavesWith(l.staff + 1) : QVector<int>{l.staff + 1}) {
            markings << Marking{fromMeasure, from, s, QStringLiteral("wedge"), kind % 2 ? QStringLiteral("diminuendo") : QStringLiteral("crescendo")};
            markings << Marking{toMeasure, to, s, QStringLiteral("wedge"), QStringLiteral("stop")};
        }
    } else if (t.name == QLatin1String("Ottava")) {
        const QString kind = t.value("subtype");
        const int octaves = kind.startsWith(QLatin1String("22")) ? 3 : kind.startsWith(QLatin1String("15")) ? 2 : kind.startsWith(QLatin1Char('8')) ? 1
                            : QVector<int>{1, 1, 2, 2, 3, 3}.value(kind.toInt(), 1);
        const bool down = kind.endsWith(QLatin1Char('b')) || kind == QLatin1String("1") || kind == QLatin1String("3") || kind == QLatin1String("5");
        for (RawNote& n : raw) {
            const Frac at = m_starts[n.measure] + n.offset;
            if (n.staff == l.staff + 1 && !n.rest && start <= at && at < end) n.octave += down ? -octaves : octaves;
        }
    } else if (t.name == QLatin1String("Trill")) {
        RawRange r;
        r.staff = l.staff + 1;
        r.voice = l.voice + 1;
        r.fromMeasure = fromMeasure;
        r.from = from;
        r.toMeasure = toMeasure;
        r.to = to;
        r.figure = Figure::Trill;
        r.above = signOf(t.kid("Accidental"));
        if (const Tag* o = t.kid("Ornament")) r.aboveSize = intervalOf(o->value("intervalAbove"));
        trills << r;
    } else if (t.name == QLatin1String("GradualTempoChange")) {
        RawRange r;
        r.fromMeasure = fromMeasure;
        r.from = from;
        r.toMeasure = toMeasure;
        r.to = to;
        r.factor = changeOf(t);
        ramps << r;
    }
}

void Reader::finishLines() {
    std::stable_sort(m_lines.begin(), m_lines.end(), [&](const Line& a, const Line& b) {
        return m_starts.value(a.fromMeasure) + a.from < m_starts.value(b.fromMeasure) + b.from;
    });
    for (const Line& l : std::as_const(m_lines)) line(l);
    const auto isPedal = [](const Marking& m) { return m.kind == QLatin1String("pedal"); };
    std::stable_sort(markings.begin(), markings.end(), [&](const Marking& a, const Marking& b) {
        if (a.measure != b.measure) return a.measure < b.measure;
        if (a.offset != b.offset) return a.offset < b.offset;
        return isPedal(a) && isPedal(b) && a.text == QLatin1String("stop") && b.text != a.text;
    });
    for (const auto& tie : std::as_const(m_tiePairs)) {
        const int a = m_noteById.value(tie.first, -1), b = m_noteById.value(tie.second, -1);
        if (a < 0 || b < 0 || a >= raw.size() || b >= raw.size()) continue;
        raw[a].tieStart = true;
        raw[b].tieStop = true;
    }
}

void Reader::finishTempos() {
    QHash<int, QString> kinds;
    for (const auto& k : std::as_const(m_tempoKinds)) kinds.insert(k.first, k.second);
    QVector<int> order(tempos.size());
    for (int i = 0; i < order.size(); ++i) order[i] = i;
    auto at = [&](int i) { return m_starts[tempos[i].measure] + tempos[i].offset; };
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return at(a) < at(b); });
    double first = 0, usual = 0;
    for (int i : std::as_const(order)) {
        const QString kind = kinds.value(i);
        if (kind == QLatin1String("aTempo") && usual > 0) tempos[i].bpm = usual;
        else if (kind == QLatin1String("tempoPrimo") && first > 0) tempos[i].bpm = first;
        usual = tempos[i].bpm;
        if (first <= 0) first = usual;
    }
}

void Reader::score(QXmlStreamReader& x) {
    int content = 0;
    while (x.readNextStartElement()) {
        const auto n = x.name();
        if (n == QLatin1String("Staff")) staff(x, content++);
        else if (n == QLatin1String("Part")) part(readTag(x));
        else if (n == QLatin1String("Division")) m_division = std::max(1, readTag(x).text.toInt());
        else if (n == QLatin1String("Style")) style(readTag(x));
        else if (n == QLatin1String("metaTag")) {
            const QString name = x.attributes().value(QLatin1String("name")).toString(), words = readTag(x).text.simplified();
            if (name == QLatin1String("workTitle")) workTitle = words;
            else if (name == QLatin1String("movementTitle")) movementTitle = words;
            else if (name == QLatin1String("composer") && composer.isEmpty()) composer = words;
        } else if (n == QLatin1String("SpannerMap")) {
            for (const Tag& t : readTag(x).kids) {
                Line l;
                l.tag = t;
                const int track = std::max(0, t.number("track"));
                l.staff = track / 4;
                l.voice = track % 4;
                if (t.has("ticks")) {
                    const Frac start = wholes(t.value("startTick"));
                    place(start, &l.fromMeasure, &l.from);
                    place(start + wholes(t.value("ticks")), &l.toMeasure, &l.to);
                } else if (m_measureById.contains(t.value("startElement")) && m_measureById.contains(t.value("endElement"))) {
                    l.fromMeasure = m_measureById.value(t.value("startElement"));
                    l.toMeasure = m_measureById.value(t.value("endElement"));
                    l.to = measures[l.toMeasure].m.length;
                } else continue;
                if (l.staff < m_staves.size()) m_lines << l;
            }
        } else x.skipCurrentElement();
    }
}

bool Reader::read(const QByteArray& mscx, const QByteArray& styleFile) {
    if (!styleFile.isEmpty()) {
        QXmlStreamReader x(styleFile);
        while (x.readNextStartElement()) if (x.name() == QLatin1String("Style")) style(readTag(x));
    }
    QXmlStreamReader x(mscx);
    if (!x.readNextStartElement() || x.name() != QLatin1String("museScore")) {
        error = QStringLiteral("This isn't a MuseScore file");
        return false;
    }
    version = x.attributes().value(QLatin1String("version")).toString();
    m_format = version.toDouble();
    if (m_format < 2) {
        error = QStringLiteral("This score was saved by MuseScore 1. Open it in a newer MuseScore, save it there, and import it again.");
        return false;
    }
    while (x.readNextStartElement()) {
        if (x.name() == QLatin1String("Score")) score(x);
        else x.skipCurrentElement();
    }
    if (x.hasError()) {
        error = QStringLiteral("The score is damaged at line %1: %2").arg(x.lineNumber()).arg(x.errorString());
        return false;
    }
    if (measures.isEmpty()) {
        error = QStringLiteral("The score has no measures");
        return false;
    }
    totalStaves = int(m_staves.size());
    finishTempos();
    finishLines();
    applyLoudness(this);
    return true;
}
}

bool readMuseScore(const QByteArray& mscx, const QByteArray& style, const ReadOptions& options, Score* out, ScoreFacts* facts, QString* error) {
    Reader r;
    r.opt = options;
    r.opt.asPlayed = true;
    if (!r.read(mscx, style)) {
        if (error) *error = r.error;
        return false;
    }
    const bool ok = assemble(r, out);
    if (facts) {
        facts->composer = r.composer;
        facts->format = QStringLiteral("MuseScore %1").arg(r.version.section(QLatin1Char('.'), 0, 0));
        facts->parts = r.parts;
    }
    return ok;
}

}
