#include "RawScore.h"

#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QXmlStreamReader>
#include <QtCore/private/qzipreader_p.h>
#include <algorithm>
#include <cmath>

namespace Transcribe {

int keyAlter(QChar step, int fifths) {
    static const QString sharpOrder = QStringLiteral("FCGDAEB");
    static const QString flatOrder = QStringLiteral("BEADGCF");
    const QChar s = step.toUpper();
    if (fifths > 0) return sharpOrder.indexOf(s) >= 0 && sharpOrder.indexOf(s) < fifths ? 1 : 0;
    if (fifths < 0) return flatOrder.indexOf(s) >= 0 && flatOrder.indexOf(s) < -fifths ? -1 : 0;
    return 0;
}

void resolveAccidentals(Score* score, int measure, int staff, bool lastMeasure) {
    if (!score || measure < 0 || measure >= score->measures.size()) return;
    const int fifths = score->measures[measure].fifths;
    QVector<int> idx;
    for (int i = 0; i < score->notes.size(); ++i)
        if (score->notes[i].measure == measure && score->notes[i].staff == staff) idx << i;
    std::stable_sort(idx.begin(), idx.end(), [score](int a, int b) { return score->notes[a].offset < score->notes[b].offset; });
    QHash<QString, int> active;
    for (int i : idx) {
        Note& n = score->notes[i];
        const QString key = QString(n.step) + QString::number(n.octave);
        if (n.accidental != kNoAccidental) {
            n.alter = n.accidental;
            if (lastMeasure) active.insert(key, n.accidental);
        } else if (lastMeasure && active.contains(key)) {
            n.alter = active.value(key);
        } else {
            n.alter = keyAlter(n.step, fifths);
        }
        n.midi = midiOf(n.step, n.alter, n.octave);
    }
}

double tempoFromWords(const QString& words) {
    static const QList<QPair<const char*, double>> terms = {
        {"andante moderato", 92}, {"allegro moderato", 116}, {"vivacissimo", 172}, {"larghissimo", 24}, {"prestissimo", 200},
        {"allegretto", 112}, {"adagietto", 75}, {"larghetto", 63}, {"andantino", 90}, {"moderato", 108}, {"andante", 84},
        {"allegro", 132}, {"vivace", 160}, {"adagio", 70}, {"presto", 180}, {"grave", 35}, {"lento", 50}, {"largo", 50}};
    const QString w = words.toLower().simplified();
    for (const auto& [term, bpm] : terms)
        if (w.contains(QLatin1String(term))) return bpm;
    return 0;
}

namespace {
struct NoteExtra {
    bool slash = false, afterward = false, pairStart = false, pairStop = false, trillOpens = false, trillCloses = false;
    Figure figure = Figure::None;
    int above = kNoAccidental, below = kNoAccidental;
    int strokes = 0, roll = 0;
    double gate = 1, hold = 0;
};

int keyShiftOf(int semitones) { return ((semitones * 7 % 12 + 18) % 12) - 6; }

struct Parser : RawScore {
    struct Turn { int measure = 0; bool toSegno = false; QString until; };

    QXmlStreamReader x;
    int partCount = 0;
    QList<int> openEnding;
    int endingFrom = -1;
    QHash<QString, ScorePart> listed;
    QHash<int, int> lastGroup, waitingPair;
    QHash<int, QVector<int>> graces;
    QHash<int, RawRange> openTrills;
    int lastChord = -1, shift = 0;
    QVector<Turn> turns;
    QList<int> codaSigns;
    QVector<QPair<int, RoadMark>> marks;

    QString text() { return x.readElementText(QXmlStreamReader::IncludeChildElements).trimmed(); }

    RawMeasure& measureAt(int i, int fifths, int beats, int beatType) {
        while (measures.size() <= i) {
            RawMeasure mi;
            mi.m.fifths = fifths;
            mi.m.beats = beats;
            mi.m.beatType = beatType;
            mi.m.number = QString::number(measures.size() + 1);
            mi.m.page = page;
            mi.m.system = system;
            measures << mi;
        }
        return measures[i];
    }

    bool parse() {
        while (!x.atEnd()) {
            x.readNext();
            if (!x.isStartElement()) continue;
            const auto n = x.name();
            if (n == QLatin1String("score-timewise")) { error = QStringLiteral("This MusicXML is time-wise. Only part-wise MusicXML is read."); return false; }
            if (n == QLatin1String("work-title")) workTitle = text();
            else if (n == QLatin1String("movement-title")) movementTitle = text();
            else if (n == QLatin1String("creator") && x.attributes().value(QLatin1String("type")) == QLatin1String("composer")) composer = text().simplified();
            else if (n == QLatin1String("score-part")) parseScorePart();
            else if (n == QLatin1String("credit")) parseCredit();
            else if (n == QLatin1String("part") && x.attributes().hasAttribute(QLatin1String("id"))) parsePart();
        }
        if (x.hasError()) { error = QStringLiteral("The MusicXML couldn't be read: %1 (line %2)").arg(x.errorString()).arg(x.lineNumber()); return false; }
        if (partCount == 0) { error = QStringLiteral("The MusicXML has no parts"); return false; }
        if (opt.asPlayed) {
            finishRoad();
            spreadWedges();
            applyLoudness(this);
        }
        return true;
    }

    void parseScorePart() {
        ScorePart p;
        const QString id = x.attributes().value(QLatin1String("id")).toString();
        while (x.readNextStartElement()) {
            const auto n = x.name();
            if (n == QLatin1String("part-name")) p.name = text().simplified();
            else if (n == QLatin1String("score-instrument")) {
                while (x.readNextStartElement()) {
                    if (x.name() == QLatin1String("instrument-sound")) p.instrument = text();
                    else x.skipCurrentElement();
                }
            } else if (n == QLatin1String("midi-instrument")) {
                while (x.readNextStartElement()) {
                    if (x.name() == QLatin1String("midi-program") && p.program < 0) p.program = text().toInt() - 1;
                    else if (x.name() == QLatin1String("midi-channel")) p.drums = text().toInt() == 10;
                    else x.skipCurrentElement();
                }
            } else x.skipCurrentElement();
        }
        listed.insert(id, p);
    }

    void finishRoad() {
        const int n = int(measures.size());
        road.measures.resize(n);
        for (int i = 0; i < n; ++i) {
            road.measures[i].repeatStart = measures[i].m.repeatStart;
            road.measures[i].repeatEnd = measures[i].m.repeatEnd;
        }
        auto firstAt = [&](const char* label) {
            for (const auto& m : std::as_const(marks)) if (m.second.label == QLatin1String(label)) return m.first;
            return -1;
        };
        if (firstAt("coda") < 0 && codaSigns.size() > 1) marks << qMakePair(codaSigns.takeFirst(), RoadMark{QStringLiteral("coda"), true});
        for (int m : std::as_const(codaSigns)) if (firstAt("codab") < 0) marks << qMakePair(m, RoadMark{QStringLiteral("codab"), false});
        const int away = firstAt("coda"), coda = firstAt("codab");
        for (const auto& m : std::as_const(marks)) if (m.first >= 0 && m.first < n) road.measures[m.first].marks << m.second;
        for (const Turn& t : std::as_const(turns)) {
            RoadJump jump{t.toSegno ? QStringLiteral("segno") : QStringLiteral("start"), t.until, {}, false};
            if (jump.until.isEmpty()) jump.until = away >= 0 && coda > away ? QStringLiteral("coda") : firstAt("fine") >= 0 ? QStringLiteral("fine") : QStringLiteral("end");
            if (jump.until == QLatin1String("coda")) {
                if (away >= 0) jump.then = QStringLiteral("codab");
                else jump.until = QStringLiteral("end");
            }
            if (t.toSegno && firstAt("segno") < 0) continue;
            road.measures[t.measure].jumps << jump;
        }
    }

    void spreadWedges() {
        const QVector<Frac> begins = starts();
        struct Pair { Marking from, to; Frac start, end; };
        QHash<int, QVector<Pair>> pairs;
        QHash<int, Marking> open;
        QVector<Marking> all;
        for (const Marking& m : std::as_const(markings)) if (m.kind == QLatin1String("wedge")) all << m;
        auto at = [&](const Marking& m) { return begins.value(m.measure) + m.offset; };
        std::stable_sort(all.begin(), all.end(), [&](const Marking& a, const Marking& b) { return at(a) < at(b); });
        for (const Marking& m : std::as_const(all)) {
            if (m.text != QLatin1String("stop")) { open.insert(m.staff, m); continue; }
            if (!open.contains(m.staff)) continue;
            const Marking from = open.take(m.staff);
            pairs[m.staff] << Pair{from, m, at(from), at(m)};
        }
        const QHash<int, QVector<Pair>> own = pairs;
        for (auto it = own.begin(); it != own.end(); ++it)
            for (const Pair& p : it.value())
                for (int s : stavesWith(it.key())) {
                    const QVector<Pair> there = own.value(s);
                    if (s == it.key() || std::any_of(there.begin(), there.end(), [&](const Pair& o) { return o.start < p.end && p.start < o.end; })) continue;
                    Marking from = p.from, to = p.to;
                    from.staff = to.staff = s;
                    markings << from << to;
                }
    }

    void giveGraces(int voice, int measure) {
        const QVector<int> waiting = graces.take(voice);
        const int main = lastGroup.value(voice, -1);
        if (main < 0 || groups[main].measure != measure) return;
        for (int g : waiting) {
            groups[g].grace = Grace::After;
            groups[g].main = main;
        }
    }

    int groupFor(const RawNote& n, const NoteExtra& e) {
        const bool fresh = !n.chord || lastChord < 0 || (groups[lastChord].grace != Grace::None) != n.grace;
        if (fresh) {
            RawGroup g;
            g.staff = n.staff;
            g.voice = n.voice;
            g.measure = n.measure;
            g.offset = n.offset;
            g.duration = n.duration;
            g.written = durationOf(n.type, n.dots);
            static const QStringList flags = {"eighth", "16th", "32nd", "64th", "128th", "256th"};
            g.hooks = int(flags.indexOf(n.type)) + 1;
            lastChord = int(groups.size());
            if (n.grace) {
                g.grace = e.slash ? Grace::Short : e.afterward ? Grace::After : Grace::Long;
                if (g.grace == Grace::After) g.main = lastGroup.value(n.voice, -1);
                else graces[n.voice] << lastChord;
            } else {
                for (int k : graces.take(n.voice)) groups[k].main = lastChord;
                lastGroup.insert(n.voice, lastChord);
            }
            groups << g;
        }
        RawGroup& g = groups[lastChord];
        if (e.figure != Figure::None) g.figure = e.figure;
        if (e.above != kNoAccidental) g.above = e.above;
        if (e.below != kNoAccidental) g.below = e.below;
        if (e.roll) g.roll = e.roll;
        g.gate = std::min(g.gate, e.gate);
        if (e.pairStop && waitingPair.contains(n.voice)) groups[waitingPair.take(n.voice)].partner = lastChord;
        else if (e.strokes > 0 && !e.pairStop) {
            g.strokes = e.strokes;
            if (e.pairStart && !waitingPair.contains(n.voice)) {
                g.written = g.written * Frac(1, 2);
                waitingPair.insert(n.voice, lastChord);
            }
        }
        return lastChord;
    }

    void keepHold(const RawNote& n, const NoteExtra& e) {
        if (e.hold <= 0) return;
        RawRange r;
        r.fromMeasure = n.measure;
        r.from = n.offset;
        r.factor = e.hold;
        holds << r;
    }

    void spanTrill(const RawNote& n, const NoteExtra& e) {
        const int key = n.staff * 64 + n.voice;
        if (e.trillCloses && openTrills.contains(key)) {
            RawRange r = openTrills.take(key);
            r.toMeasure = n.measure;
            r.to = n.offset + n.duration;
            trills << r;
        }
        if (!e.trillOpens || e.trillCloses) return;
        RawRange r;
        r.staff = n.staff;
        r.voice = n.voice;
        r.fromMeasure = n.measure;
        r.from = n.offset;
        r.figure = Figure::Trill;
        r.above = e.above;
        openTrills.insert(key, r);
    }

    double parseSound(int part, int measure, const Frac& at, bool* said) {
        const auto a = x.attributes();
        const double tempo = a.value(QLatin1String("tempo")).toDouble();
        if (part == 0 && opt.asPlayed) {
            auto mark = [&](const char* name, const char* label, bool atEnd) {
                if (!a.hasAttribute(QLatin1String(name)) || a.value(QLatin1String(name)) == QLatin1String("no")) return;
                marks << qMakePair(measure, RoadMark{QString::fromLatin1(label), atEnd});
                if (said) *said = true;
            };
            mark("segno", "segno", false);
            mark("coda", "codab", false);
            mark("tocoda", "coda", true);
            mark("fine", "fine", true);
            const bool capo = a.value(QLatin1String("dacapo")) == QLatin1String("yes"), segno = a.hasAttribute(QLatin1String("dalsegno"));
            if (capo || segno) {
                turns << Turn{measure, segno, {}};
                if (said) *said = true;
            }
        }
        while (x.readNextStartElement()) {
            if (x.name() != QLatin1String("swing") || part != 0) { x.skipCurrentElement(); continue; }
            int first = 1, second = 1;
            QString type = QStringLiteral("eighth");
            while (x.readNextStartElement()) {
                if (x.name() == QLatin1String("first")) first = std::clamp(text().toInt(), 1, 99);
                else if (x.name() == QLatin1String("second")) second = std::clamp(text().toInt(), 1, 99);
                else if (x.name() == QLatin1String("swing-type")) type = text();
                else x.skipCurrentElement();
            }
            swings << RawSwing{measure, at, first * 100 / (first + second), type == QLatin1String("16th") ? Frac(1, 4) : Frac(1, 2)};
        }
        return tempo;
    }

    void readTurns(int measure, const QString& words, bool segno, bool coda, bool said) {
        static const QRegularExpression capo(QStringLiteral("(^|\\W)(d\\.\\s*c\\.?|da\\s+capo)(\\W|$)"), QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression dal(QStringLiteral("(^|\\W)(d\\.\\s*s\\.?|dal\\s+segno)(\\W|$)"), QRegularExpression::CaseInsensitiveOption);
        const bool back = words.contains(capo), sign = words.contains(dal);
        const QString until = words.contains(QLatin1String("fine"), Qt::CaseInsensitive) ? QStringLiteral("fine")
                              : words.contains(QLatin1String("coda"), Qt::CaseInsensitive) ? QStringLiteral("coda") : QString();
        if (back || sign) {
            if (!said) turns << Turn{measure, sign, until};
            else if (!turns.isEmpty() && turns.last().measure == measure && turns.last().until.isEmpty()) turns.last().until = until;
            return;
        }
        if (said) return;
        const QString plain = words.toLower().simplified().remove(QLatin1Char('.'));
        if (segno) marks << qMakePair(measure, RoadMark{QStringLiteral("segno"), false});
        if (plain == QLatin1String("fine")) marks << qMakePair(measure, RoadMark{QStringLiteral("fine"), true});
        else if (plain.startsWith(QLatin1String("to coda"))) marks << qMakePair(measure, RoadMark{QStringLiteral("coda"), true});
        else if (coda || plain == QLatin1String("coda")) codaSigns << measure;
    }

    void parseCredit() {
        bool isTitle = false;
        QString words;
        while (x.readNextStartElement()) {
            if (x.name() == QLatin1String("credit-type")) isTitle = text() == QLatin1String("title");
            else if (x.name() == QLatin1String("credit-words")) words += text() + QLatin1Char(' ');
            else x.skipCurrentElement();
        }
        if (isTitle && creditTitle.isEmpty()) creditTitle = words.simplified();
    }

    void parsePart() {
        const int part = partCount++;
        const int staffBase = totalStaves;
        ScorePart facts = listed.value(x.attributes().value(QLatin1String("id")).toString());
        lastGroup.clear();
        waitingPair.clear();
        graces.clear();
        openTrills.clear();
        lastChord = -1;
        shift = 0;
        int staves = 1;
        qint64 divisions = 1;
        int fifths = 0, beats = 4, beatType = 4;
        auto concert = [&] { return shift ? std::clamp(fifths + keyShiftOf(shift), -7, 7) : fifths; };
        int index = 0;
        QHash<int, int> velocity;
        while (x.readNextStartElement()) {
            if (x.name() != QLatin1String("measure")) { x.skipCurrentElement(); continue; }
            RawMeasure& mi = measureAt(index, concert(), beats, beatType);
            if (part == 0) {
                const QString num = x.attributes().value(QLatin1String("number")).toString();
                if (!num.isEmpty()) mi.m.number = num;
                mi.m.implicit = x.attributes().value(QLatin1String("implicit")) == QLatin1String("yes");
                mi.m.page = page;
                mi.m.system = system;
            }
            qint64 pos = 0, maxPos = 0, lastOnset = 0;
            while (x.readNextStartElement()) {
                const auto n = x.name();
                if (n == QLatin1String("print")) {
                    if (part == 0 && index > 0) {
                        const auto a = x.attributes();
                        if (a.value(QLatin1String("new-page")) == QLatin1String("yes")) { ++page; ++system; }
                        else if (a.value(QLatin1String("new-system")) == QLatin1String("yes")) ++system;
                        mi.m.page = page;
                        mi.m.system = system;
                    }
                    x.skipCurrentElement();
                } else if (n == QLatin1String("attributes")) {
                    while (x.readNextStartElement()) {
                        const auto an = x.name();
                        if (an == QLatin1String("divisions")) divisions = std::max<qint64>(1, text().toLongLong());
                        else if (an == QLatin1String("key")) {
                            while (x.readNextStartElement()) {
                                if (x.name() == QLatin1String("fifths")) fifths = std::clamp(text().toInt(), -7, 7);
                                else x.skipCurrentElement();
                            }
                        } else if (an == QLatin1String("time")) {
                            int b = 0, t = 0;
                            while (x.readNextStartElement()) {
                                if (x.name() == QLatin1String("beats")) {
                                    for (const QString& part2 : text().split(QLatin1Char('+'))) b += part2.trimmed().toInt();
                                } else if (x.name() == QLatin1String("beat-type")) t = text().toInt();
                                else x.skipCurrentElement();
                            }
                            if (b > 0 && t > 0) { beats = b; beatType = t; }
                        } else if (an == QLatin1String("staves")) staves = std::max(1, text().toInt());
                        else if (an == QLatin1String("clef")) {
                            const int num = std::max(1, x.attributes().value(QLatin1String("number")).toInt());
                            QChar sign = QLatin1Char('G');
                            while (x.readNextStartElement()) {
                                if (x.name() == QLatin1String("sign")) { const QString s = text(); if (!s.isEmpty()) sign = s.at(0).toUpper(); }
                                else x.skipCurrentElement();
                            }
                            if (!clefOf.contains(staffBase + num)) clefOf.insert(staffBase + num, sign);
                        } else if (an == QLatin1String("transpose") && opt.asPlayed) {
                            int semitones = 0;
                            while (x.readNextStartElement()) {
                                if (x.name() == QLatin1String("chromatic")) semitones += int(std::lround(text().toDouble()));
                                else if (x.name() == QLatin1String("octave-change")) semitones += 12 * text().toInt();
                                else x.skipCurrentElement();
                            }
                            shift = std::clamp(semitones, -48, 48);
                        } else x.skipCurrentElement();
                    }
                    if (part == 0 && pos == 0) { mi.m.fifths = concert(); mi.m.beats = beats; mi.m.beatType = beatType; }
                } else if (n == QLatin1String("note")) {
                    parseNote(part, index, staffBase, divisions, &pos, &lastOnset, velocity, mi.m.fifths);
                } else if (n == QLatin1String("backup") || n == QLatin1String("forward")) {
                    const bool back = n == QLatin1String("backup");
                    qint64 d = 0;
                    while (x.readNextStartElement()) {
                        if (x.name() == QLatin1String("duration")) d = text().toLongLong();
                        else x.skipCurrentElement();
                    }
                    pos = back ? std::max<qint64>(0, pos - d) : pos + d;
                } else if (n == QLatin1String("direction")) {
                    parseDirection(part, index, staffBase, divisions, pos, velocity);
                } else if (n == QLatin1String("barline")) {
                    parseBarline(part, mi, index);
                } else if (n == QLatin1String("sound")) {
                    const double t = parseSound(part, index, Frac(pos, divisions), nullptr);
                    if (t > 0 && part == 0) tempos << Tempo{index, Frac(pos, divisions), t, QStringLiteral("score")};
                } else {
                    x.skipCurrentElement();
                }
                maxPos = std::max(maxPos, pos);
            }
            const Frac len(maxPos, divisions);
            if (!mi.lengthSet || mi.m.length < len) { mi.m.length = len; mi.lengthSet = true; }
            if (part == 0 && !openEnding.isEmpty() && mi.m.endings.isEmpty()) mi.m.endings = openEnding;
            for (int v : graces.keys()) giveGraces(v, index);
            ++index;
        }
        totalStaves = staffBase + staves;
        facts.staves = staves;
        facts.keyboard = isKeyboard(facts);
        if (facts.name.isEmpty()) facts.name = facts.keyboard ? QStringLiteral("Piano") : QStringLiteral("Part %1").arg(part + 1);
        parts << facts;
        for (int s = 0; s < staves; ++s) partOfStaff << part;
    }

    void parseNote(int part, int measure, int staffBase, qint64 divisions, qint64* pos, qint64* lastOnset, QHash<int, int>& velocity, int fifths) {
        RawNote n;
        NoteExtra extra;
        n.part = part;
        n.measure = measure;
        n.invisible = x.attributes().value(QLatin1String("print-object")) == QLatin1String("no");
        qint64 duration = 0;
        int localStaff = 1;
        while (x.readNextStartElement()) {
            const auto e = x.name();
            if (e == QLatin1String("chord")) { n.chord = true; x.skipCurrentElement(); }
            else if (e == QLatin1String("grace")) {
                n.grace = true;
                extra.slash = x.attributes().value(QLatin1String("slash")) == QLatin1String("yes");
                extra.afterward = x.attributes().hasAttribute(QLatin1String("steal-time-previous"));
                x.skipCurrentElement();
            }
            else if (e == QLatin1String("cue")) { n.cue = true; x.skipCurrentElement(); }
            else if (e == QLatin1String("pitch")) {
                while (x.readNextStartElement()) {
                    if (x.name() == QLatin1String("step")) { const QString s = text(); if (!s.isEmpty()) n.step = s.at(0).toUpper(); }
                    else if (x.name() == QLatin1String("alter")) n.alter = int(std::lround(text().toDouble()));
                    else if (x.name() == QLatin1String("octave")) n.octave = text().toInt();
                    else x.skipCurrentElement();
                }
            } else if (e == QLatin1String("unpitched")) { n.unpitched = true; x.skipCurrentElement(); }
            else if (e == QLatin1String("rest")) {
                n.rest = true;
                n.measureRest = x.attributes().value(QLatin1String("measure")) == QLatin1String("yes");
                x.skipCurrentElement();
            } else if (e == QLatin1String("duration")) duration = text().toLongLong();
            else if (e == QLatin1String("tie")) {
                n.hasTie = true;
                const auto t = x.attributes().value(QLatin1String("type"));
                if (t == QLatin1String("start")) n.tieStart = true; else if (t == QLatin1String("stop")) n.tieStop = true;
                x.skipCurrentElement();
            } else if (e == QLatin1String("voice")) n.voice = std::max(1, text().toInt());
            else if (e == QLatin1String("type")) n.type = text();
            else if (e == QLatin1String("dot")) { ++n.dots; x.skipCurrentElement(); }
            else if (e == QLatin1String("accidental")) n.accidental = accidentalFrom(text());
            else if (e == QLatin1String("staff")) localStaff = std::max(1, text().toInt());
            else if (e == QLatin1String("notations")) parseNotations(&n, measure, &extra);
            else x.skipCurrentElement();
        }
        n.staff = staffBase + localStaff;
        n.velocity = velocity.value(localStaff, 80);
        const qint64 onset = n.chord ? *lastOnset : *pos;
        if (!n.chord) *lastOnset = *pos;
        if (!n.chord && !n.grace) *pos += duration;
        n.offset = Frac(onset, divisions);
        n.duration = Frac(duration, divisions);
        if (n.grace) n.duration = opt.keepGrace ? Frac(1, 8) : Frac();
        for (Marking& k : pendingArticulations) { k.offset = n.offset; k.staff = n.staff; markings << k; }
        pendingArticulations.clear();
        if (n.cue || n.unpitched) return;
        if (opt.asPlayed) {
            if (n.rest) {
                giveGraces(n.voice, measure);
                keepHold(n, extra);
            } else {
                if (n.grace) n.duration = std::max(Frac(1, 16), durationOf(n.type, n.dots));
                n.group = groupFor(n, extra);
                spanTrill(n, extra);
                keepHold(n, extra);
                if (shift) spell(midiOf(n.step, n.alter, n.octave) + shift, fifths, &n.step, &n.alter, &n.octave);
            }
        } else if (n.grace && !opt.keepGrace) return;
        if (n.rest && n.invisible) return;
        raw << n;
    }

    QVector<Marking> pendingArticulations;

    void readOrnament(QStringView name, NoteExtra* e) {
        const auto a = x.attributes();
        if (name == QLatin1String("trill-mark")) e->figure = Figure::Trill;
        else if (name == QLatin1String("shake")) e->figure = Figure::LongMordent;
        else if (name == QLatin1String("mordent")) e->figure = a.value(QLatin1String("long")) == QLatin1String("yes") ? Figure::LongMordent : Figure::LowerMordent;
        else if (name == QLatin1String("inverted-mordent")) e->figure = a.value(QLatin1String("long")) == QLatin1String("yes") ? Figure::LongMordent : Figure::UpperMordent;
        else if (name == QLatin1String("turn") || name == QLatin1String("delayed-turn") || name == QLatin1String("vertical-turn")) e->figure = Figure::Turn;
        else if (name == QLatin1String("inverted-turn") || name == QLatin1String("delayed-inverted-turn")) e->figure = Figure::InvertedTurn;
        else if (name == QLatin1String("wavy-line")) {
            e->trillOpens |= a.value(QLatin1String("type")) == QLatin1String("start");
            e->trillCloses |= a.value(QLatin1String("type")) == QLatin1String("stop");
        } else if (name == QLatin1String("staccato") || name == QLatin1String("staccatissimo") || name == QLatin1String("spiccato"))
            e->gate = std::min(e->gate, name == QLatin1String("staccato") ? 0.5 : 0.33);
        else if (name == QLatin1String("detached-legato") || name == QLatin1String("strong-accent")) e->gate = std::min(e->gate, 0.67);
    }

    void parseNotations(RawNote* n, int measure, NoteExtra* extra) {
        while (x.readNextStartElement()) {
            const auto e = x.name();
            if (e == QLatin1String("tied")) {
                const auto t = x.attributes().value(QLatin1String("type"));
                if (t == QLatin1String("start")) n->tiedStart = true; else if (t == QLatin1String("stop")) n->tiedStop = true;
                x.skipCurrentElement();
            } else if (e == QLatin1String("articulations") || e == QLatin1String("ornaments")) {
                while (x.readNextStartElement()) {
                    const QString name = x.name().toString();
                    pendingArticulations << Marking{measure, Frac(), 1, QStringLiteral("articulation"), name};
                    readOrnament(name, extra);
                    if (name == QLatin1String("tremolo")) {
                        const auto type = x.attributes().value(QLatin1String("type"));
                        extra->pairStart |= type == QLatin1String("start");
                        extra->pairStop |= type == QLatin1String("stop");
                        extra->strokes = std::clamp(text().toInt(), 0, 8);
                    } else if (name == QLatin1String("accidental-mark")) {
                        const bool under = x.attributes().value(QLatin1String("placement")) == QLatin1String("below");
                        (under ? extra->below : extra->above) = accidentalFrom(text());
                    } else x.skipCurrentElement();
                }
            } else if (e == QLatin1String("fermata") || e == QLatin1String("arpeggiate")) {
                pendingArticulations << Marking{measure, Frac(), 1, QStringLiteral("articulation"), e.toString()};
                if (e == QLatin1String("arpeggiate")) {
                    extra->roll = x.attributes().value(QLatin1String("direction")) == QLatin1String("down") ? -1 : 1;
                    x.skipCurrentElement();
                } else {
                    const QString shape = text();
                    extra->hold = shape.contains(QLatin1String("angled")) ? 1.5 : shape.contains(QLatin1String("square")) ? 3 : 2;
                }
            } else x.skipCurrentElement();
        }
    }

    void parseDirection(int part, int measure, int staffBase, qint64 divisions, qint64 pos, QHash<int, int>& velocity) {
        QString words, dynamics, pedal, wedge, beatUnit;
        double perMinute = 0, soundTempo = 0, wordsSize = 0;
        int beatDots = 0, localStaff = 0;
        qint64 offset = 0;
        bool segno = false, coda = false, said = false;
        while (x.readNextStartElement()) {
            const auto e = x.name();
            if (e == QLatin1String("direction-type")) {
                while (x.readNextStartElement()) {
                    const auto t = x.name();
                    if (t == QLatin1String("words")) {
                        wordsSize = std::max(wordsSize, x.attributes().value(QLatin1String("font-size")).toDouble());
                        words += text() + QLatin1Char(' ');
                    } else if (t == QLatin1String("metronome")) {
                        while (x.readNextStartElement()) {
                            if (x.name() == QLatin1String("beat-unit")) beatUnit = text();
                            else if (x.name() == QLatin1String("beat-unit-dot")) { ++beatDots; x.skipCurrentElement(); }
                            else if (x.name() == QLatin1String("per-minute")) {
                                const QRegularExpressionMatch m = QRegularExpression(QStringLiteral("(\\d+(?:\\.\\d+)?)")).match(text());
                                if (m.hasMatch()) perMinute = m.captured(1).toDouble();
                            } else x.skipCurrentElement();
                        }
                    } else if (t == QLatin1String("dynamics")) {
                        while (x.readNextStartElement()) {
                            if (dynamics.isEmpty()) dynamics = x.name().toString();
                            x.skipCurrentElement();
                        }
                    } else if (t == QLatin1String("pedal")) {
                        pedal = x.attributes().value(QLatin1String("type")).toString();
                        x.skipCurrentElement();
                    } else if (t == QLatin1String("wedge")) {
                        wedge = x.attributes().value(QLatin1String("type")).toString();
                        x.skipCurrentElement();
                    } else {
                        segno |= t == QLatin1String("segno");
                        coda |= t == QLatin1String("coda");
                        x.skipCurrentElement();
                    }
                }
            } else if (e == QLatin1String("staff")) localStaff = text().toInt();
            else if (e == QLatin1String("offset")) offset = text().toLongLong();
            else if (e == QLatin1String("sound")) soundTempo = parseSound(part, measure, Frac(pos, divisions), &said);
            else x.skipCurrentElement();
        }
        const Frac at(std::max<qint64>(0, pos + offset), divisions);
        const int staff = localStaff > 0 ? staffBase + localStaff : staffBase + 1;
        words = words.simplified();
        if (opt.asPlayed && part == 0) readTurns(measure, words, segno, coda, said);
        double bpm = 0;
        QString source = QStringLiteral("score");
        if (soundTempo > 0) bpm = soundTempo;
        else if (perMinute > 0) bpm = perMinute * (beatUnit.isEmpty() ? 1.0 : durationOf(beatUnit, beatDots).value());
        else if (!words.isEmpty()) {
            const QRegularExpressionMatch m = QRegularExpression(QStringLiteral("=\\s*(\\d{2,3})")).match(words);
            if (m.hasMatch()) { bpm = m.captured(1).toDouble(); source = QStringLiteral("text"); }
            else if ((bpm = tempoFromWords(words)) > 0) source = QStringLiteral("words");
        }
        if (bpm >= 10 && bpm <= 400 && part == 0) tempos << Tempo{measure, at, bpm, source};
        if (opt.asPlayed && !dynamics.isEmpty()) {
            if (const int v = velocityOf(dynamics); v > 0) {
                RawLoud l;
                l.measure = measure;
                l.staff = staff;
                l.velocity = v;
                l.at = at;
                l.once = isAccentOnly(dynamics);
                l.name = dynamics;
                loud << l;
            }
        } else if (!dynamics.isEmpty()) {
            markings << Marking{measure, at, staff, QStringLiteral("dynamics"), dynamics};
            const int v = velocityOf(dynamics);
            if (v > 0) {
                if (localStaff > 0) velocity.insert(localStaff, v);
                else for (int s = 1; s <= 4; ++s) velocity.insert(s, v);
            }
        }
        if (!pedal.isEmpty()) markings << Marking{measure, at, staff, QStringLiteral("pedal"), pedal};
        if (!wedge.isEmpty()) markings << Marking{measure, at, staff, QStringLiteral("wedge"), wedge};
        if (!words.isEmpty()) {
            markings << Marking{measure, at, staff, QStringLiteral("words"), words};
            if (measure == 0 && part == 0 && wordsSize >= 16 && wordsSize > wordsTitleSize && bpm <= 0) {
                wordsTitle = words;
                wordsTitleSize = wordsSize;
            }
        }
    }

    void parseBarline(int part, RawMeasure& mi, int index) {
        while (x.readNextStartElement()) {
            const auto e = x.name();
            if (e == QLatin1String("repeat") && part == 0) {
                const auto dir = x.attributes().value(QLatin1String("direction"));
                if (dir == QLatin1String("forward")) mi.m.repeatStart = true;
                else if (dir == QLatin1String("backward")) {
                    const int times = x.attributes().value(QLatin1String("times")).toInt();
                    mi.m.repeatEnd = times >= 2 ? times : 2;
                }
                x.skipCurrentElement();
            } else if (e == QLatin1String("ending") && part == 0) {
                const auto type = x.attributes().value(QLatin1String("type"));
                QList<int> numbers;
                for (const QString& s : x.attributes().value(QLatin1String("number")).toString().split(QRegularExpression(QStringLiteral("[,\\s]+")), Qt::SkipEmptyParts))
                    if (s.toInt() > 0) numbers << s.toInt();
                if (type == QLatin1String("start")) { openEnding = numbers; mi.m.endings = numbers; endingFrom = index; }
                else {
                    if (mi.m.endings.isEmpty()) mi.m.endings = openEnding.isEmpty() ? numbers : openEnding;
                    if (!mi.m.endings.isEmpty()) road.endings << RoadEnding{endingFrom < 0 ? index : endingFrom, index, mi.m.endings, type == QLatin1String("stop")};
                    endingFrom = -1;
                    openEnding.clear();
                }
                x.skipCurrentElement();
            } else x.skipCurrentElement();
        }
    }
};

QByteArray mxlRoot(const QString& path, QString* error) {
    QZipReader zip(path);
    if (!zip.isReadable()) { if (error) *error = QStringLiteral("The .mxl file couldn't be opened"); return {}; }
    QString root;
    const QByteArray container = zip.fileData(QStringLiteral("META-INF/container.xml"));
    if (!container.isEmpty()) {
        QXmlStreamReader x(container);
        while (!x.atEnd()) {
            x.readNext();
            if (x.isStartElement() && x.name() == QLatin1String("rootfile")) {
                const QString full = x.attributes().value(QLatin1String("full-path")).toString();
                const QString media = x.attributes().value(QLatin1String("media-type")).toString();
                if (!full.isEmpty() && (media.isEmpty() || media.contains(QLatin1String("musicxml")))) { root = full; break; }
            }
        }
    }
    if (root.isEmpty())
        for (const QZipReader::FileInfo& f : zip.fileInfoList())
            if (!f.filePath.startsWith(QLatin1String("META-INF")) && (f.filePath.endsWith(QLatin1String(".xml")) || f.filePath.endsWith(QLatin1String(".musicxml")))) {
                root = f.filePath;
                break;
            }
    const QByteArray data = root.isEmpty() ? QByteArray() : zip.fileData(root);
    if (data.isEmpty() && error) *error = QStringLiteral("The .mxl file has no MusicXML inside");
    return data;
}
}

bool readMusicXml(const QByteArray& xml, const ReadOptions& options, Score* out, QString* error, ScoreFacts* facts) {
    Parser p;
    p.opt = options;
    p.x.addData(xml);
    if (!p.parse()) { if (error) *error = p.error; return false; }
    const bool ok = assemble(p, out);
    if (facts) *facts = ScoreFacts{p.composer, QStringLiteral("MusicXML"), p.parts};
    return ok;
}

bool readMusicXmlFile(const QString& path, const ReadOptions& options, Score* out, QString* error) {
    QByteArray data;
    if (path.endsWith(QLatin1String(".mxl"), Qt::CaseInsensitive)) {
        data = mxlRoot(path, error);
        if (data.isEmpty()) return false;
    } else {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) { if (error) *error = QStringLiteral("%1 couldn't be opened").arg(QFileInfo(path).fileName()); return false; }
        data = f.readAll();
    }
    return readMusicXml(data, options, out, error);
}

bool readMusicXmlFiles(const QStringList& paths, const ReadOptions& options, Score* out, QString* error) {
    if (paths.isEmpty()) { if (error) *error = QStringLiteral("No MusicXML to read"); return false; }
    Score total;
    for (int k = 0; k < paths.size(); ++k) {
        Score part;
        if (!readMusicXmlFile(paths[k], options, &part, error)) return false;
        if (k == 0) { total = part; continue; }
        const int base = int(total.measures.size());
        const int pageBase = total.measures.isEmpty() ? 0 : total.measures.last().page + 1;
        const int systemBase = total.measures.isEmpty() ? 0 : total.measures.last().system + 1;
        for (Measure m : part.measures) { m.page += pageBase; m.system += systemBase; total.measures << m; }
        for (Note n : part.notes) { n.id = total.nextId++; n.measure += base; total.notes << n; }
        for (Rest r : part.rests) { r.measure += base; total.rests << r; }
        for (Tempo t : part.tempos) {
            if (t.source == QLatin1String("setting") && t.measure == 0 && t.offset.num == 0) continue;
            t.measure += base;
            total.tempos << t;
        }
        for (Marking m : part.markings) { m.measure += base; total.markings << m; }
        total.pages = pageBase + part.pages;
    }
    *out = total;
    return true;
}

}
