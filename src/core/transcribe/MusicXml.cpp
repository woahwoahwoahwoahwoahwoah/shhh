#include "MusicXml.h"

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
int accidentalFrom(const QString& text) {
    const QString t = text.trimmed();
    if (t == QLatin1String("sharp")) return 1;
    if (t == QLatin1String("flat")) return -1;
    if (t == QLatin1String("natural")) return 0;
    if (t == QLatin1String("double-sharp") || t == QLatin1String("sharp-sharp")) return 2;
    if (t == QLatin1String("flat-flat") || t == QLatin1String("double-flat")) return -2;
    if (t == QLatin1String("natural-sharp")) return 1;
    if (t == QLatin1String("natural-flat")) return -1;
    return kNoAccidental;
}

int velocityOf(const QString& dyn) {
    static const QHash<QString, int> v = {{"pppp", 10}, {"ppp", 20}, {"pp", 33}, {"p", 49}, {"mp", 64}, {"mf", 80}, {"f", 96},
                                          {"ff", 112}, {"fff", 120}, {"ffff", 127}, {"sf", 100}, {"sfz", 104}, {"sffz", 112},
                                          {"fz", 100}, {"rf", 96}, {"rfz", 100}, {"fp", 96}, {"sfp", 100}};
    return v.value(dyn, -1);
}

struct RawNote {
    int part = 0, measure = 0;
    Frac offset, duration;
    bool rest = false, chord = false, grace = false, cue = false, invisible = false, measureRest = false, unpitched = false;
    QChar step = QLatin1Char('C');
    int alter = 0, octave = 4, accidental = kNoAccidental;
    bool tieStart = false, tieStop = false, tiedStart = false, tiedStop = false, hasTie = false;
    int staff = 1, voice = 1, dots = 0, velocity = 80;
    QString type;
};

struct MeasureInfo {
    Measure m;
    bool lengthSet = false;
};

struct Parser {
    QXmlStreamReader x;
    ReadOptions opt;
    QVector<MeasureInfo> measures;
    QVector<RawNote> raw;
    QVector<Tempo> tempos;
    QVector<Marking> markings;
    QHash<int, QChar> clefOf;
    int partCount = 0, totalStaves = 0;
    int page = 0, system = 0;
    QList<int> openEnding;
    QString workTitle, movementTitle, creditTitle, wordsTitle;
    double wordsTitleSize = 0;
    QString error;

    QString text() { return x.readElementText(QXmlStreamReader::IncludeChildElements).trimmed(); }

    MeasureInfo& measureAt(int i, int fifths, int beats, int beatType) {
        while (measures.size() <= i) {
            MeasureInfo mi;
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
            if (n == QLatin1String("score-timewise")) { error = QStringLiteral("This MusicXML is time-wise; only part-wise MusicXML is read"); return false; }
            if (n == QLatin1String("work-title")) workTitle = text();
            else if (n == QLatin1String("movement-title")) movementTitle = text();
            else if (n == QLatin1String("credit")) parseCredit();
            else if (n == QLatin1String("part") && x.attributes().hasAttribute(QLatin1String("id"))) parsePart();
        }
        if (x.hasError()) { error = QStringLiteral("The MusicXML couldn't be read: %1 (line %2)").arg(x.errorString()).arg(x.lineNumber()); return false; }
        if (partCount == 0) { error = QStringLiteral("The MusicXML has no parts"); return false; }
        return true;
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
        int staves = 1;
        qint64 divisions = 1;
        int fifths = 0, beats = 4, beatType = 4;
        int index = 0;
        QHash<int, int> velocity;
        while (x.readNextStartElement()) {
            if (x.name() != QLatin1String("measure")) { x.skipCurrentElement(); continue; }
            MeasureInfo& mi = measureAt(index, fifths, beats, beatType);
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
                        } else x.skipCurrentElement();
                    }
                    if (part == 0 && pos == 0) { mi.m.fifths = fifths; mi.m.beats = beats; mi.m.beatType = beatType; }
                } else if (n == QLatin1String("note")) {
                    parseNote(part, index, staffBase, divisions, &pos, &lastOnset, velocity);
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
                    parseBarline(part, mi);
                } else if (n == QLatin1String("sound")) {
                    const double t = x.attributes().value(QLatin1String("tempo")).toDouble();
                    if (t > 0 && part == 0) tempos << Tempo{index, Frac(pos, divisions), t, QStringLiteral("score")};
                    x.skipCurrentElement();
                } else {
                    x.skipCurrentElement();
                }
                maxPos = std::max(maxPos, pos);
            }
            const Frac len(maxPos, divisions);
            if (!mi.lengthSet || mi.m.length < len) { mi.m.length = len; mi.lengthSet = true; }
            if (part == 0 && !openEnding.isEmpty() && mi.m.endings.isEmpty()) mi.m.endings = openEnding;
            ++index;
        }
        totalStaves = staffBase + staves;
    }

    void parseNote(int part, int measure, int staffBase, qint64 divisions, qint64* pos, qint64* lastOnset, QHash<int, int>& velocity) {
        RawNote n;
        n.part = part;
        n.measure = measure;
        n.invisible = x.attributes().value(QLatin1String("print-object")) == QLatin1String("no");
        qint64 duration = 0;
        int localStaff = 1;
        while (x.readNextStartElement()) {
            const auto e = x.name();
            if (e == QLatin1String("chord")) { n.chord = true; x.skipCurrentElement(); }
            else if (e == QLatin1String("grace")) { n.grace = true; x.skipCurrentElement(); }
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
            else if (e == QLatin1String("notations")) parseNotations(&n, measure);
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
        if (n.grace && !opt.keepGrace) return;
        if (n.rest && n.invisible) return;
        raw << n;
    }

    QVector<Marking> pendingArticulations;

    void parseNotations(RawNote* n, int measure) {
        while (x.readNextStartElement()) {
            const auto e = x.name();
            if (e == QLatin1String("tied")) {
                const auto t = x.attributes().value(QLatin1String("type"));
                if (t == QLatin1String("start")) n->tiedStart = true; else if (t == QLatin1String("stop")) n->tiedStop = true;
                x.skipCurrentElement();
            } else if (e == QLatin1String("articulations") || e == QLatin1String("ornaments")) {
                while (x.readNextStartElement()) {
                    pendingArticulations << Marking{measure, Frac(), 1, QStringLiteral("articulation"), x.name().toString()};
                    x.skipCurrentElement();
                }
            } else if (e == QLatin1String("fermata") || e == QLatin1String("arpeggiate")) {
                pendingArticulations << Marking{measure, Frac(), 1, QStringLiteral("articulation"), e.toString()};
                x.skipCurrentElement();
            } else x.skipCurrentElement();
        }
    }

    void parseDirection(int part, int measure, int staffBase, qint64 divisions, qint64 pos, QHash<int, int>& velocity) {
        QString words, dynamics, pedal, wedge, beatUnit;
        double perMinute = 0, soundTempo = 0, wordsSize = 0;
        int beatDots = 0, localStaff = 0;
        qint64 offset = 0;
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
                    } else x.skipCurrentElement();
                }
            } else if (e == QLatin1String("staff")) localStaff = text().toInt();
            else if (e == QLatin1String("offset")) offset = text().toLongLong();
            else if (e == QLatin1String("sound")) {
                soundTempo = x.attributes().value(QLatin1String("tempo")).toDouble();
                x.skipCurrentElement();
            } else x.skipCurrentElement();
        }
        const Frac at(std::max<qint64>(0, pos + offset), divisions);
        const int staff = localStaff > 0 ? staffBase + localStaff : staffBase + 1;
        words = words.simplified();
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
        if (!dynamics.isEmpty()) {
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

    void parseBarline(int part, MeasureInfo& mi) {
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
                if (type == QLatin1String("start")) { openEnding = numbers; mi.m.endings = numbers; }
                else { if (mi.m.endings.isEmpty()) mi.m.endings = openEnding.isEmpty() ? numbers : openEnding; openEnding.clear(); }
                x.skipCurrentElement();
            } else x.skipCurrentElement();
        }
    }
};

Hand handOf(int staff, int midi, const ReadOptions& o, int totalStaves, const QHash<int, QChar>& clefs) {
    if (!o.grandStaff) return Hand::Unknown;
    if (o.handsBySplit) return midi >= o.splitMidi ? Hand::Right : Hand::Left;
    if (totalStaves == 2) return staff == 1 ? Hand::Right : Hand::Left;
    const QChar c = clefs.value(staff, QLatin1Char('G'));
    if (c == QLatin1Char('F')) return Hand::Left;
    if (c == QLatin1Char('G')) return Hand::Right;
    return midi >= o.splitMidi ? Hand::Right : Hand::Left;
}

void shapeDynamics(Score* s, const QVector<Frac>& starts) {
    auto at = [&](int measure, const Frac& offset) { return (starts.value(measure) + offset).value(); };
    QHash<QString, int> boost;
    struct Mark { double t; int staff; bool wedge; QString text; };
    QVector<Mark> marks;
    for (const Marking& m : s->markings) {
        if (m.kind == QLatin1String("articulation")) {
            const int extra = m.text == QLatin1String("strong-accent") ? 20 : m.text == QLatin1String("accent") ? 12 : 0;
            if (extra) {
                const QString key = QStringLiteral("%1|%2|%3").arg(m.measure).arg(m.offset.toString()).arg(m.staff);
                boost[key] = std::max(boost.value(key), extra);
            }
        } else if (m.kind == QLatin1String("wedge") || m.kind == QLatin1String("dynamics")) {
            marks.push_back({at(m.measure, m.offset), m.staff, m.kind == QLatin1String("wedge"), m.text});
        }
    }
    std::stable_sort(marks.begin(), marks.end(), [](const Mark& a, const Mark& b) { return a.t < b.t; });
    QVector<double> onset(s->notes.size());
    for (int i = 0; i < s->notes.size(); ++i) onset[i] = at(s->notes[i].measure, s->notes[i].offset);
    for (int w = 0; w < marks.size(); ++w) {
        const Mark& start = marks[w];
        const bool up = start.text == QLatin1String("crescendo");
        if (!start.wedge || (!up && start.text != QLatin1String("diminuendo"))) continue;
        double t1 = start.t + 4.0;
        for (int j = w + 1; j < marks.size(); ++j)
            if (marks[j].wedge && marks[j].staff == start.staff && marks[j].text == QLatin1String("stop")) { t1 = marks[j].t; break; }
        if (t1 <= start.t) continue;
        int target = -1;
        double nextDynamic = 1e18;
        for (int j = w + 1; j < marks.size(); ++j) {
            if (marks[j].wedge || marks[j].staff != start.staff) continue;
            if (marks[j].t >= t1 - 1e-6 && marks[j].t <= t1 + 4.0 && target < 0) target = velocityOf(marks[j].text);
            if (marks[j].t >= t1 - 1e-6) { nextDynamic = marks[j].t; break; }
        }
        int base = -1;
        for (int i = 0; i < s->notes.size(); ++i)
            if (s->notes[i].staff == start.staff && onset[i] >= start.t - 1e-6 && (base < 0 || onset[i] < onset[base])) base = i;
        if (base < 0) continue;
        const int from = s->notes[base].velocity;
        const int delta = target > 0 ? target - from : (up ? 22 : -22);
        if ((up && delta <= 0) || (!up && delta >= 0)) continue;
        for (int i = 0; i < s->notes.size(); ++i) {
            Note& n = s->notes[i];
            if (n.staff != start.staff || onset[i] < start.t - 1e-6) continue;
            if (onset[i] < t1) n.velocity = std::clamp(int(std::lround(n.velocity + delta * (onset[i] - start.t) / (t1 - start.t))), 1, 127);
            else if (target < 0 && onset[i] < nextDynamic) n.velocity = std::clamp(n.velocity + delta, 1, 127);
        }
    }
    for (Note& n : s->notes) {
        const int extra = boost.value(QStringLiteral("%1|%2|%3").arg(n.measure).arg(n.offset.toString()).arg(n.staff));
        if (extra) n.velocity = std::clamp(n.velocity + extra, 1, 127);
    }
}

bool finish(Parser& p, Score* out) {
    Score s;
    const ReadOptions& o = p.opt;
    for (MeasureInfo& mi : p.measures) {
        Measure m = mi.m;
        m.expected = o.useTimeSignatures ? Frac(qint64(m.beats) * 4, std::max(1, m.beatType)) : Frac(4);
        if (m.length.num <= 0) m.length = m.expected;
        s.measures << m;
    }
    QVector<Frac> starts(s.measures.size() + 1);
    for (int i = 0; i < s.measures.size(); ++i) starts[i + 1] = starts[i] + s.measures[i].length;
    QVector<RawNote> notes;
    for (const RawNote& r : p.raw) {
        if (r.rest) {
            Rest rest;
            rest.measure = r.measure;
            rest.offset = r.offset;
            rest.duration = r.measureRest ? s.measures.value(r.measure).length : r.duration;
            rest.staff = r.staff;
            s.rests << rest;
            continue;
        }
        notes << r;
    }
    auto absStart = [&](const RawNote& n) { return starts.value(n.measure) + n.offset; };
    std::stable_sort(notes.begin(), notes.end(), [&](const RawNote& a, const RawNote& b) {
        const Frac sa = absStart(a), sb = absStart(b);
        if (sa != sb) return sa < sb;
        return a.staff < b.staff;
    });
    struct Built { RawNote first; Frac start, end; int parts = 1; bool open = false; bool orphanTie = false; };
    QVector<Built> built;
    for (const RawNote& n : notes) {
        const int midi = midiOf(n.step, n.alter, n.octave);
        const bool stop = n.hasTie ? n.tieStop : n.tiedStop;
        const bool start = n.hasTie ? n.tieStart : n.tiedStart;
        const Frac st = absStart(n);
        int into = -1;
        if (stop) {
            for (int pass = 0; pass < 2 && into < 0; ++pass)
                for (int i = int(built.size()) - 1; i >= 0; --i) {
                    const Built& b = built[i];
                    if (!b.open || midiOf(b.first.step, b.first.alter, b.first.octave) != midi) continue;
                    if (pass == 0 && (b.first.staff != n.staff || b.end != st)) continue;
                    into = i;
                    break;
                }
        }
        if (into >= 0) {
            Built& b = built[into];
            b.end = std::max(b.end, st + n.duration);
            ++b.parts;
            b.open = start;
            continue;
        }
        Built b;
        b.first = n;
        b.start = st;
        b.end = st + n.duration;
        b.open = start;
        b.orphanTie = stop;
        built << b;
    }
    for (const Built& b : built) {
        Note n;
        n.id = s.nextId++;
        n.step = b.first.step;
        n.octave = b.first.octave;
        n.alter = b.first.alter;
        n.accidental = b.first.accidental;
        n.midi = midiOf(n.step, n.alter, n.octave);
        n.measure = b.first.measure;
        n.offset = b.first.offset;
        n.duration = b.end - b.start;
        n.type = b.first.type;
        n.dots = b.first.dots;
        n.tieParts = b.parts;
        n.grace = b.first.grace;
        n.staff = b.first.staff;
        n.voice = b.first.voice;
        n.velocity = b.first.velocity;
        n.hand = handOf(n.staff, n.midi, o, p.totalStaves, p.clefOf);
        if (b.orphanTie) n.readDoubts << QStringLiteral("A tie ends on this note, but no note before it starts one");
        if (b.open) n.readDoubts << QStringLiteral("A tie starts on this note, but no note after it continues it");
        s.notes << n;
    }
    if (o.topNoteOnly) {
        QHash<QString, int> top;
        for (int i = 0; i < s.notes.size(); ++i) {
            const Note& n = s.notes[i];
            const QString key = QStringLiteral("%1|%2|%3|%4").arg(n.measure).arg(n.offset.toString()).arg(n.staff).arg(n.grace);
            if (!top.contains(key) || s.notes[top.value(key)].midi < n.midi) top.insert(key, i);
        }
        QVector<Note> kept;
        for (int i = 0; i < s.notes.size(); ++i) {
            const Note& n = s.notes[i];
            if (top.value(QStringLiteral("%1|%2|%3|%4").arg(n.measure).arg(n.offset.toString()).arg(n.staff).arg(n.grace)) == i) kept << n;
        }
        s.notes = kept;
    }
    if (!o.accidentalsLastMeasure)
        for (int m = 0; m < s.measures.size(); ++m)
            for (int st = 1; st <= std::max(1, p.totalStaves); ++st) resolveAccidentals(&s, m, st, false);
    s.sort();
    QVector<Tempo> tempos = o.useScoreTempo ? p.tempos : QVector<Tempo>();
    std::stable_sort(tempos.begin(), tempos.end(), [&](const Tempo& a, const Tempo& b) {
        return starts.value(a.measure) + a.offset < starts.value(b.measure) + b.offset;
    });
    if (tempos.isEmpty() || tempos.first().measure != 0 || tempos.first().offset.num != 0)
        tempos.prepend(Tempo{0, Frac(), std::clamp(o.defaultBpm, 10.0, 400.0), QStringLiteral("setting")});
    QVector<Tempo> clean;
    for (const Tempo& t : tempos) {
        if (!clean.isEmpty() && clean.last().measure == t.measure && clean.last().offset == t.offset) clean.last() = t;
        else clean << t;
    }
    s.tempos = clean;
    s.markings = p.markings;
    shapeDynamics(&s, starts);
    s.title = !p.workTitle.isEmpty() ? p.workTitle : !p.movementTitle.isEmpty() ? p.movementTitle
            : !p.creditTitle.isEmpty() ? p.creditTitle : p.wordsTitle;
    s.pages = p.page + 1;
    *out = s;
    return true;
}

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

bool readMusicXml(const QByteArray& xml, const ReadOptions& options, Score* out, QString* error) {
    Parser p;
    p.opt = options;
    p.x.addData(xml);
    if (!p.parse()) { if (error) *error = p.error; return false; }
    return finish(p, out);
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
