#include "core/transcribe/Engine.h"
#include "core/transcribe/Job.h"
#include "core/transcribe/MusicXml.h"
#include "core/transcribe/Ocr.h"
#include "core/transcribe/TempoMarks.h"
#include "core/transcribe/OmrBook.h"
#include "core/transcribe/PagePrep.h"
#include "core/transcribe/Pdf.h"
#include "core/transcribe/Preview.h"
#include "core/transcribe/Score.h"
#include "core/transcribe/ScoreEdit.h"
#include "core/transcribe/Store.h"
#include "core/transcribe/Timeline.h"
#include "core/transcribe/Validate.h"
#include <QDirIterator>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <windows.h>
#include <tlhelp32.h>
#include <QRandomGenerator>
#include <thread>

namespace {
QString corpusDir() {
    QDir d(QCoreApplication::applicationDirPath());
    for (int up = 0; up < 5; ++up) {
        if (QFileInfo::exists(d.filePath(QStringLiteral("tests/data/transcribe/grand-staff-basics.ly"))))
            return d.filePath(QStringLiteral("tests/data/transcribe"));
        if (!d.cdUp()) break;
    }
    return {};
}

struct TruthNote { double start, duration; int pitch; Transcribe::Hand hand; };

QVector<TruthNote> truthOf(const QString& midiPath) {
    QVector<TruthNote> out;
    Midi::File f;
    QString err;
    if (!Midi::parseFile(midiPath, &f, &err)) return out;
    QVector<int> noteTracks;
    for (const Midi::Note& n : f.notes) if (!noteTracks.contains(n.track)) noteTracks << n.track;
    std::sort(noteTracks.begin(), noteTracks.end());
    for (const Midi::Note& n : f.notes) {
        const int k = int(noteTracks.indexOf(n.track));
        out << TruthNote{double(n.tick) / f.division, double(n.endTick - n.tick) / f.division, n.pitch,
                         noteTracks.size() <= 1 || k == 0 ? Transcribe::Hand::Right : Transcribe::Hand::Left};
    }
    return out;
}

struct Accuracy { int truth = 0, read = 0, matched = 0, durations = 0, hands = 0; };

Accuracy compareToTruth(const Transcribe::Performance& p, const QVector<TruthNote>& truth) {
    Accuracy a;
    a.truth = int(truth.size());
    a.read = int(p.notes.size());
    QVector<bool> used(p.notes.size(), false);
    for (const TruthNote& t : truth) {
        int best = -1;
        for (int i = 0; i < p.notes.size(); ++i) {
            if (used[i] || p.notes[i].midi != t.pitch) continue;
            if (std::abs(p.notes[i].start.value() - t.start) <= 1.0 / 96) { best = i; break; }
        }
        if (best < 0) continue;
        used[best] = true;
        ++a.matched;
        a.durations += std::abs(p.notes[best].duration.value() - t.duration) <= 1.0 / 32;
        a.hands += p.notes[best].hand == t.hand;
    }
    return a;
}

double pct(int n, int of) { return of ? 100.0 * n / of : 100.0; }

QImage scannedLook(const QImage& page, double degrees, quint32 seed) {
    QImage g = Transcribe::rotatePage(page.convertToFormat(QImage::Format_Grayscale8), degrees);
    QRandomGenerator rng(seed);
    for (int y = 0; y < g.height(); ++y) {
        uchar* r = g.scanLine(y);
        for (int x = 0; x < g.width(); ++x) {
            int v = 50 + r[x] * 160 / 255;
            v += int(rng.bounded(17)) - 8;
            if (rng.bounded(4000) == 0) v = 20;
            if (x < g.width() / 60) v = 25;
            r[x] = uchar(std::clamp(v, 0, 255));
        }
    }
    return g;
}

bool writeImagePdf(const QString& path, const QVector<QImage>& pages, double dpi, const QSizeF& points) {
    QPdfWriter w(path);
    w.setResolution(int(dpi));
    w.setPageMargins(QMarginsF(0, 0, 0, 0));
    w.setPageSize(QPageSize(points, QPageSize::Point));
    QPainter p;
    for (int i = 0; i < pages.size(); ++i) {
        if (i == 0) { if (!p.begin(&w)) return false; }
        else w.newPage();
        p.drawImage(QRectF(0, 0, w.width(), w.height()), pages[i]);
    }
    p.end();
    return true;
}
}

static void testTranscribeCore(const QString& tmp) {
    using namespace Transcribe;
    section("Transcribe: exact time, pitch, MusicXML, timeline, MIDI, validation");
    {
        const QStringList args = Engine::arguments("C:/in.pdf", "C:/out", EngineOptions{}, false);
        const int limit = int(args.indexOf("org.audiveris.omr.Main.sheetStepTimeOut=3600"));
        CHECK(limit > 0 && args[limit - 1] == "-constant" && args.last().endsWith("in.pdf"));
        CHECK(Engine::problemIn("Timeout 120 seconds for step HEADS").contains("ran out of time") && Engine::problemIn("Timeout 120 seconds for step HEADS").contains("HEADS"));
        CHECK(Engine::problemIn("java.lang.OutOfMemoryError: Java heap space").contains("memory") && Engine::problemIn("Loaded image 1").isEmpty());
    }
    CHECK(Frac(1, 3) + Frac(1, 6) == Frac(1, 2) && Frac(3, 4) * Frac(2, 3) == Frac(1, 2) && Frac(-2, 4) == Frac(-1, 2));
    CHECK(Frac(1, 3) < Frac(1, 2) && Frac(2, 6).toString() == "1/3" && Frac::fromString("3/2") == Frac(3, 2) && Frac::fromString("4") == Frac(4));
    CHECK(durationOf("half", 1) == Frac(3) && durationOf("quarter", 2) == Frac(7, 4) && durationOf("eighth", 0) == Frac(1, 2));
    {
        QString type;
        int dots = -1;
        CHECK(noteValue(Frac(3, 4), &type, &dots) && type == "eighth" && dots == 1);
        CHECK(!noteValue(Frac(1, 3), &type, &dots));
    }
    CHECK(midiOf('C', 0, 4) == 60 && midiOf('A', 0, 0) == 21 && midiOf('C', 0, 8) == 108 && midiOf('B', 1, 3) == 60);
    {
        QChar step;
        int alter = 0, octave = 0;
        spell(61, -2, &step, &alter, &octave);
        CHECK(step == 'D' && alter == -1 && octave == 4);
        spell(61, 3, &step, &alter, &octave);
        CHECK(step == 'C' && alter == 1 && octave == 4);
    }
    CHECK(keyAlter('F', 1) == 1 && keyAlter('C', 1) == 0 && keyAlter('B', -1) == -1 && keyAlter('E', -2) == -1 && keyAlter('A', -2) == 0);
    CHECK(tempoFromWords("Allegro moderato") == 116 && tempoFromWords("Andante") == 84 && tempoFromWords("dolce") == 0);
    {
        QString err;
        CHECK((Settings::parsePages("1-3, 5", 6, &err) == QList<int>{0, 1, 2, 4}));
        CHECK(Settings::parsePages("", 3) == (QList<int>{0, 1, 2}));
        CHECK(Settings::parsePages("2-9", 4, &err).isEmpty() && err.contains("4 pages"));
        CHECK(Settings::parsePages("x", 4, &err).isEmpty() && !err.isEmpty());
    }

    const QByteArray xml = R"(<?xml version="1.0"?>
<score-partwise version="4.0"><work><work-title>Unit Piece</work-title></work>
<part-list><score-part id="P1"><part-name>Piano</part-name></score-part></part-list>
<part id="P1">
 <measure number="1">
  <attributes><divisions>6</divisions><key><fifths>-1</fifths></key><time><beats>3</beats><beat-type>4</beat-type></time>
   <staves>2</staves><clef number="1"><sign>G</sign><line>2</line></clef><clef number="2"><sign>F</sign><line>4</line></clef></attributes>
  <direction><direction-type><metronome><beat-unit>quarter</beat-unit><per-minute>90</per-minute></metronome></direction-type></direction>
  <direction><direction-type><dynamics><p/></dynamics></direction-type><staff>1</staff></direction>
  <direction><direction-type><pedal type="start"/></direction-type><staff>2</staff></direction>
  <barline location="left"><repeat direction="forward"/></barline>
  <note><pitch><step>B</step><octave>4</octave></pitch><duration>9</duration><voice>1</voice><type>quarter</type><dot/><staff>1</staff></note>
  <note><pitch><step>D</step><octave>5</octave></pitch><duration>3</duration><voice>1</voice><type>eighth</type><staff>1</staff></note>
  <note><chord/><pitch><step>F</step><octave>5</octave></pitch><duration>3</duration><voice>1</voice><type>eighth</type><staff>1</staff></note>
  <note><pitch><step>E</step><alter>-1</alter><octave>5</octave></pitch><duration>2</duration><voice>1</voice><type>eighth</type>
   <time-modification><actual-notes>3</actual-notes><normal-notes>2</normal-notes></time-modification><staff>1</staff></note>
  <note><pitch><step>E</step><alter>-1</alter><octave>5</octave></pitch><duration>2</duration><voice>1</voice><type>eighth</type><staff>1</staff></note>
  <note><pitch><step>C</step><octave>5</octave></pitch><duration>2</duration><voice>1</voice><type>eighth</type><staff>1</staff></note>
  <backup><duration>18</duration></backup>
  <note><rest/><duration>6</duration><voice>5</voice><type>quarter</type><staff>2</staff></note>
  <note><pitch><step>F</step><octave>3</octave></pitch><duration>12</duration><tie type="start"/><voice>5</voice><type>half</type><staff>2</staff></note>
 </measure>
 <measure number="2">
  <barline location="left"><ending number="1" type="start"/></barline>
  <note><pitch><step>A</step><octave>4</octave></pitch><duration>18</duration><voice>1</voice><type>half</type><dot/><staff>1</staff></note>
  <backup><duration>18</duration></backup>
  <note><pitch><step>F</step><octave>3</octave></pitch><duration>6</duration><tie type="stop"/><voice>5</voice><type>quarter</type><staff>2</staff></note>
  <note><rest/><duration>12</duration><voice>5</voice><type>half</type><staff>2</staff></note>
  <barline location="right"><ending number="1" type="stop"/><repeat direction="backward"/></barline>
 </measure>
 <measure number="3">
  <barline location="left"><ending number="2" type="start"/></barline>
  <direction><direction-type><words>Allegro</words></direction-type><sound tempo="132"/></direction>
  <note><pitch><step>F</step><octave>4</octave></pitch><duration>18</duration><voice>1</voice><type>half</type><dot/><staff>1</staff></note>
  <backup><duration>18</duration></backup>
  <note><pitch><step>F</step><octave>3</octave></pitch><duration>6</duration><voice>5</voice><type>quarter</type><staff>2</staff></note>
  <note><grace/><pitch><step>G</step><octave>3</octave></pitch><voice>5</voice><type>eighth</type><staff>2</staff></note>
  <note><pitch><step>A</step><octave>3</octave></pitch><duration>12</duration><voice>5</voice><type>half</type><staff>2</staff></note>
  <barline location="right"><ending number="2" type="discontinue"/></barline>
 </measure>
</part></score-partwise>)";
    {
        Score s;
        QString err;
        CHECK(readMusicXml(xml, ReadOptions{}, &s, &err));
        CHECK(s.title == "Unit Piece" && s.measures.size() == 3 && s.notes.size() == 11);
        CHECK(s.measures[0].expected == Frac(3) && s.measures[0].length == Frac(3) && s.measures[0].fifths == -1);
        CHECK(s.measures[0].repeatStart && s.measures[1].repeatEnd == 2 && s.measures[1].endings == QList<int>{1} && s.measures[2].endings == QList<int>{2});
        const Note* dotted = nullptr;
        for (const Note& n : s.notes) if (n.measure == 0 && n.midi == 71) dotted = &n;
        CHECK(dotted && dotted->duration == Frac(3, 2) && dotted->dots == 1 && dotted->hand == Hand::Right && dotted->velocity == 49);
        int chordAt = 0, triplets = 0;
        for (const Note& n : s.notes) {
            if (n.measure == 0 && n.offset == Frac(3, 2)) ++chordAt;
            if (n.measure == 0 && n.duration == Frac(1, 3)) ++triplets;
        }
        CHECK(chordAt == 2 && triplets == 3);
        const Note* tied = nullptr;
        for (const Note& n : s.notes) if (n.midi == 53 && n.measure == 0) tied = &n;
        CHECK(tied && tied->offset == Frac(1) && tied->duration == Frac(3) && tied->tieParts == 2 && tied->hand == Hand::Left);
        bool grace = false;
        for (const Note& n : s.notes) grace |= n.grace;
        CHECK(!grace);
        CHECK(s.tempos.size() == 2 && s.tempos[0].bpm == 90 && s.tempos[0].source == "score" && s.tempos[1].bpm == 132 && s.tempos[1].measure == 2);
        bool pedal = false;
        for (const Marking& m : s.markings) pedal |= m.kind == "pedal" && m.text == "start";
        CHECK(pedal);
        CHECK((playingOrder(s, true) == QVector<int>{0, 1, 0, 2}));
        CHECK((playingOrder(s, false) == QVector<int>{0, 1, 2}));
        const Performance p = perform(s, true);
        CHECK(p.end == Frac(12) && p.orderStart.size() == 4 && p.orderStart[2] == Frac(6));
        CHECK(p.tempos.size() == 3 && p.tempos[0].second == 90 && p.tempos[2].first == Frac(9));
        CHECK(std::abs(p.seconds(Frac(9)) - 9 * 60.0 / 90) < 1e-9 && std::abs(p.totalSeconds() - (6.0 + 3 * 60.0 / 132)) < 1e-9);
        CHECK(std::abs(p.at(p.seconds(Frac(10))).value() - 10) < 1e-3);
        Score acc = s;
        for (Note& n : acc.notes) if (n.midi == 75 && n.offset == Frac(2)) n.accidental = -1;
        for (Note& n : acc.notes) if (n.midi == 75 && n.offset == Frac(7, 3)) n.accidental = kNoAccidental;
        resolveAccidentals(&acc, 0, 1, true);
        int flats = 0;
        for (const Note& n : acc.notes) flats += n.measure == 0 && n.step == 'E' && n.alter == -1;
        CHECK(flats == 2);
        resolveAccidentals(&acc, 0, 1, false);
        flats = 0;
        for (const Note& n : acc.notes) flats += n.measure == 0 && n.step == 'E' && n.alter == -1;
        CHECK(flats == 1);
        ReadOptions o;
        o.handsBySplit = true;
        o.splitMidi = 72;
        o.topNoteOnly = true;
        o.keepGrace = true;
        o.useScoreTempo = false;
        o.defaultBpm = 80;
        Score t;
        CHECK(readMusicXml(xml, o, &t, &err));
        int chordNotes = 0;
        bool graceKept = false;
        for (const Note& n : t.notes) { chordNotes += n.measure == 0 && n.offset == Frac(3, 2); graceKept |= n.grace; }
        CHECK(chordNotes == 1 && graceKept && t.tempos.size() == 1 && t.tempos[0].bpm == 80 && t.tempos[0].source == "setting");
        const Note* low = nullptr;
        for (const Note& n : t.notes) if (n.midi == 71) low = &n;
        CHECK(low && low->hand == Hand::Left);
        const Score back = Score::fromJson(s.toJson());
        CHECK(back.notes.size() == s.notes.size() && back.toJson() == s.toJson());
        int ppq = 0;
        const QByteArray mid = toMidi(s, p, MidiOptions{}, &ppq);
        Midi::File f;
        CHECK(Midi::parse(mid, &f, &err) && f.notes.size() == p.notes.size() && f.tracks.size() == 3 && ppq % 3 == 0);
        CHECK(std::abs(f.seconds() - p.totalSeconds()) < 0.01);
        bool triplet = false;
        for (const Midi::Note& n : f.notes) triplet |= n.pitch == 75 && (n.endTick - n.tick) * 3 == ppq;
        CHECK(triplet);
        MidiOptions one;
        one.trackPerHand = false;
        Midi::File g;
        CHECK(Midi::parse(toMidi(s, p, one), &g, &err) && g.tracks.size() == 2);
        Score v = s;
        Note dup = v.notes.first();
        dup.id = v.nextId++;
        v.notes << dup;
        ValidationSummary sum = validate(&v);
        CHECK(sum.duplicatesRemoved == 1 && v.notes.size() == s.notes.size() && sum.low == 0 && sum.measuresLong == 0);
        v.measures[1].length = Frac(4);
        sum = validate(&v);
        CHECK(sum.measuresLong == 1 && sum.low >= 1 && !v.issues.isEmpty() && v.issues.first().text.contains("Measure 2"));
        v.measures[1].length = Frac(3);
        Note* first = v.find(v.notes.first().id);
        first->engineScore = 0.4;
        sum = validate(&v);
        CHECK(v.notes.first().confidence == Confidence::Low && v.notes.first().doubts.join(" ").contains("40%"));
        first = v.find(v.notes.first().id);
        first->edited = true;
        validate(&v);
        CHECK(v.notes.first().confidence == Confidence::High);
    }

    const QString dir = corpusDir();
    CHECK(!dir.isEmpty());
    if (dir.isEmpty()) return;
    struct Piece { const char* name; double minNotes; };
    QList<Piece> pieces = {{"grand-staff-basics", 98}, {"simple-melody", 98}, {"dense-chords", 80}, {"separate-hands", 98},
                           {"rhythms", 95}, {"meters-tempi", 98}, {"repeats-pages", 98}, {"small-print", 98}, {"tempo-marks", 98}};
    if (qEnvironmentVariableIsSet("SHHH_TEST_PIECES")) {
        pieces.clear();
        static QList<QByteArray> names;
        names = qgetenv("SHHH_TEST_PIECES").split(',');
        for (const QByteArray& n : names) pieces << Piece{n.constData(), 0};
    }
    const QString engineDir = qEnvironmentVariableIsSet("SHHH_TEST_ENGINE_DIR") ? qEnvironmentVariable("SHHH_TEST_ENGINE_DIR") : dir + "/engine";
    for (const Piece& piece : pieces) {
        const QString name = QString::fromLatin1(piece.name);
        Score s;
        QString err;
        CHECK(readMusicXmlFile(engineDir + "/" + name + ".xml", ReadOptions{}, &s, &err));
        OmrBook book;
        CHECK(readOmrBook(engineDir + "/" + name + ".omr", &book, &err) && book.version == "5.11.0");
        const QVector<Measure> before = s.measures;
        const int placed = applyGeometry(&s, book);
        if (qEnvironmentVariableIsSet("SHHH_DEBUG_GEOMETRY") && placed < s.notes.size()) {
            QHash<int, int> counter;
            QHash<int, int> local;
            for (int m = 0; m < before.size(); ++m) local[m] = counter[before[m].page]++;
            for (const Note& n : s.notes) {
                if (n.page >= 0) continue;
                const int bp = before[n.measure].page;
                const OmrMeasure om = book.pages.value(bp).measures.value(local[n.measure]);
                std::printf("    unplaced %s m%d(page %d #%d) at %s staff %d; book keys: %s\n", qPrintable(n.name()), n.measure, bp, local[n.measure],
                            qPrintable(n.offset.toString()), n.staff, qPrintable(QStringList(om.heads.keys()).join(' ')));
            }
            std::printf("    book measures per page:");
            for (const OmrPage& pg : book.pages) std::printf(" %d", int(pg.measures.size()));
            std::printf("; score measures %d\n", int(before.size()));
        }
        validate(&s);
        const Performance p = perform(s, true);
        const QVector<TruthNote> truth = truthOf(dir + "/" + name + ".mid");
        const Accuracy a = compareToTruth(p, truth);
        std::printf("  %-20s %3d notes: %5.1f%% found, %5.1f%% extra, durations %5.1f%%, hands %5.1f%%, %5.1f%% placed on the page\n",
                    piece.name, a.truth, pct(a.matched, a.truth), pct(a.read - a.matched, a.read), pct(a.durations, a.matched),
                    pct(a.hands, a.matched), pct(placed, int(s.notes.size())));
        if (pct(a.matched, a.truth) < 100 || a.read != a.matched) {
            QVector<bool> used(p.notes.size(), false);
            int shown = 0;
            for (const TruthNote& t : truth) {
                int found = -1;
                for (int i = 0; i < p.notes.size(); ++i)
                    if (!used[i] && p.notes[i].midi == t.pitch && std::abs(p.notes[i].start.value() - t.start) <= 1.0 / 96) { found = i; break; }
                if (found >= 0) { used[found] = true; continue; }
                if (shown++ < 6) std::printf("    missed: pitch %d at %.3f for %.3f\n", t.pitch, t.start, t.duration);
            }
            shown = 0;
            for (int i = 0; i < p.notes.size(); ++i)
                if (!used[i] && shown++ < 6) {
                    const Note* n = s.find(p.notes[i].noteId);
                    std::printf("    extra: pitch %d at %.3f for %.3f (measure %s, %s)\n", p.notes[i].midi, p.notes[i].start.value(),
                                p.notes[i].duration.value(), n ? qPrintable(s.measures[n->measure].number) : "?", n ? qPrintable(n->name()) : "?");
                }
        }
        CHECK(!truth.isEmpty() && pct(a.matched, a.truth) >= piece.minNotes);
        CHECK(pct(a.read - a.matched, a.read) <= 100 - piece.minNotes);
        CHECK(pct(a.durations, a.matched) >= piece.minNotes - 2);
        CHECK(pct(a.hands, a.matched) >= 99);
        CHECK(pct(placed, int(s.notes.size())) >= 95);
        for (const Note& n : s.notes) CHECK(n.page < 0 || (n.box.left() >= 0 && n.box.right() <= 1 && n.box.top() >= 0 && n.box.bottom() <= 1));
        if (name == "tempo-marks") {
            bool flagged = false;
            for (const Issue& i : s.issues) flagged |= i.measure == 2 && i.text.contains("of 6 beats");
            CHECK(flagged);
        }
        if (name == "dense-chords") {
            bool flagged = false;
            for (const Issue& i : s.issues) flagged |= i.measure == 3 && i.text.contains("Measure 4");
            CHECK(flagged);
        }
        if (pct(a.matched, a.truth) == 100 && a.read == a.matched && name != "tempo-marks") {
            int doubtful = 0;
            for (const Note& n : s.notes) doubtful += n.confidence != Confidence::High;
            CHECK(doubtful * 10 <= int(s.notes.size()));
            if (doubtful * 10 > int(s.notes.size())) {
                QHash<QString, int> why;
                for (const Note& n : s.notes) for (const QString& d : n.doubts) ++why[d];
                for (auto it = why.begin(); it != why.end(); ++it) std::printf("    %3d × %s\n", it.value(), qPrintable(it.key()));
            }
        }
    }
    {
        Score s;
        QString err;
        CHECK(readMusicXmlFile(dir + "/engine/repeats-pages.xml", ReadOptions{}, &s, &err));
        OmrBook book;
        readOmrBook(dir + "/engine/repeats-pages.omr", &book, &err);
        applyGeometry(&s, book);
        CHECK(book.pages.size() == 2 && s.measures.last().page == 1 && s.measures.first().page == 0);
        CHECK(playingOrder(s, true).size() == s.measures.size() + 3);
    }

    section("Transcribe: printed tempo marks");
    {
        QString why;
        if (!textRecognitionAvailable(&why)) {
            std::printf("  SKIPPED: %s\n", qPrintable(why));
        } else {
            struct Expect { const char* name; QVector<QPair<int, double>> tempos; bool sameAsMidi; };
            const QList<Expect> expect = {
                {"grand-staff-basics", {{0, 96}}, true}, {"simple-melody", {{0, 100}}, true}, {"dense-chords", {{0, 72}}, true},
                {"separate-hands", {{0, 112}}, true}, {"rhythms", {{0, 80}}, true},
                {"meters-tempi", {{0, 60}, {2, 120}, {4, 132}, {6, 120}}, false},
                {"repeats-pages", {{0, 108}}, true}, {"small-print", {{0, 96}}, true},
                {"tempo-marks", {{0, 90}, {2, 72}, {4, 108}, {6, 76}}, true}};
            for (const Expect& e : expect) {
                const QString name = QString::fromLatin1(e.name);
                PdfFile pdf;
                QString err;
                CHECK(pdf.open(dir + "/" + name + ".pdf", &err));
                Record r;
                r.title = name;
                r.pdfPages = pdf.pageCount();
                QVector<TempoMark> all;
                for (int i = 0; i < pdf.pageCount(); ++i) {
                    r.pages << i;
                    r.sheetPages << i;
                    const int dpi = name == "small-print" ? 450 : 300;
                    const QImage img = pdf.render(i, dpi);
                    PageNote pn;
                    pn.page = i;
                    pn.aspect = double(img.height()) / img.width();
                    pn.tempoMarks = readTempoMarks(img, pdf.render(i, 200), &err);
                    CHECK(err.isEmpty());
                    all << pn.tempoMarks;
                    r.pageNotes << pn;
                }
                Score s;
                CHECK(buildScore({dir + "/engine/" + name + ".xml"}, dir + "/engine/" + name + ".omr", r, Settings{}, &s, nullptr, &err));
                QVector<QPair<int, double>> got;
                for (const Tempo& t : s.tempos) got << qMakePair(t.measure, std::round(t.bpm * 100) / 100);
                CHECK(got == e.tempos);
                if (got != e.tempos) {
                    std::printf("  FAILINFO %s tempos:", e.name);
                    for (const auto& g : got) std::printf(" m%d=%.2f", g.first, g.second);
                    std::printf("; marks:");
                    for (const TempoMark& m : all) std::printf(" [%s | %.0f × %s at %.3f,%.3f]", qPrintable(m.text), m.number, qPrintable(m.beat.toString()), m.box.x(), m.box.y());
                    std::printf("\n");
                }
                if (e.sameAsMidi) {
                    Midi::File f;
                    CHECK(Midi::parseFile(dir + "/" + name + ".mid", &f, &err) && !f.notes.isEmpty());
                    const Performance p = perform(s, true);
                    if (!f.notes.isEmpty() && !p.notes.isEmpty()) {
                        const double truth = f.tickToUs(f.notes.last().tick) / 1e6;
                        const double ours = p.seconds(p.notes.last().start);
                        CHECK(std::abs(truth - ours) < 0.02);
                        if (std::abs(truth - ours) >= 0.02) std::printf("  FAILINFO %s last note at %.3f s, MIDI %.3f s\n", e.name, ours, truth);
                    }
                }
            }
            {
                PdfFile pdf;
                QString err;
                pdf.open(dir + "/meters-tempi.pdf", &err);
                const QImage img = pdf.render(0, 300);
                bool half = false, quarter = false;
                for (const TempoMark& m : readTempoMarks(img, pdf.render(0, 200))) {
                    half |= m.number == 60 && m.beat == Frac(2);
                    quarter |= m.number == 60 && m.beat == Frac(1);
                }
                CHECK(half && quarter);
            }
            TempoMark m;
            m.box = QRectF(0.1, 0.2, 0.05, 0.02);
            m.number = 60;
            m.beat = Frac(3, 2);
            m.text = "♩. = 60";
            const TempoMark back = TempoMark::fromJson(m.toJson());
            CHECK(back.box == m.box && back.number == 60 && back.beat == Frac(3, 2) && back.text == m.text);
            CHECK(quarterBpm(m, 6, 8) == 90 && quarterBpm(TempoMark{{}, 60, {}, {}}, 6, 8) == 90 && quarterBpm(TempoMark{{}, 60, {}, {}}, 2, 2) == 120
                  && quarterBpm(TempoMark{{}, 72, {}, {}}, 4, 4) == 72);
        }
    }

    section("Transcribe: PDF pages, analysis and cleanup");
    {
        PdfFile pdf;
        QString err;
        CHECK(pdf.open(dir + "/grand-staff-basics.pdf", &err) && pdf.pageCount() == 1);
        CHECK(std::abs(pdf.pageSize(0).width() - 595.3) < 1.5 && std::abs(pdf.pageSize(0).height() - 841.9) < 1.5 && pdf.pageRotation(0) == 0);
        const QImage page = pdf.render(0, 300, &err);
        CHECK(!page.isNull() && std::abs(page.width() - 2480) <= 2 && std::abs(page.height() - 3508) <= 2);
        CHECK(pdf.renderFitting(0, 800).height() <= 800);
        const PageAnalysis a = analyzePage(page, 300);
        CHECK(a.staves.size() == 2 && a.systems == 1 && std::abs(a.skew) < 0.1 && !a.scanned() && !a.unreadable());
        CHECK(std::abs(a.interline - 21) < 2.5 && a.summary() == "1 piano system (2 staves)");
        CHECK(readingDpi({a}) == 300 && !a.smallPrint() && !a.largePrint());
        const QImage small = page.scaled(page.size() * 0.65, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        const PageAnalysis sa = analyzePage(small, 300);
        CHECK(sa.smallPrint() && sa.staves.size() == 2 && readingDpi({sa}) >= 425 && readingDpi({sa}) <= 475);
        CHECK(sa.problems().join(' ').contains("Small print"));
        CHECK(readingDpi({}) == 300 && readingDpi({analyzePage(QImage(), 300)}) == 300);
        CHECK(largestReadingDpi({QSizeF(595.3, 841.9)}) == 450 && largestReadingDpi({QSizeF(841.9, 1190.6)}) == 300);
        CHECK(largestReadingDpi({QSizeF(595.3, 841.9), QSizeF(612, 1008)}) == 400 && largestReadingDpi({}) >= 500);
        PdfFile sp;
        CHECK(sp.open(dir + "/small-print.pdf", &err));
        const PageAnalysis spa = analyzePage(sp.render(0, 300), 300);
        CHECK(spa.smallPrint() && std::min(readingDpi({spa}), largestReadingDpi({sp.pageSize(0)})) == 450);
        const PageAnalysis sp450 = analyzePage(sp.render(0, 450), 450);
        CHECK(!sp450.scanned() && !sp450.lowContrast() && sp450.contrast > 200 && sp450.staves.size() == 2);
        const QImage scan = scannedLook(page, 1.5, 7);
        const PageAnalysis b = analyzePage(scan, 300);
        CHECK(b.scanned() && b.skewed() && std::abs(b.skew - 1.5) < 0.25 && b.darkBorders() && b.grayPaper());
        CHECK(b.staves.size() == 2);
        QStringList done;
        const QImage clean = preparePage(scan, b, &done);
        const PageAnalysis c = analyzePage(clean, 300);
        CHECK(std::abs(c.skew) < 0.25 && !c.darkBorders() && !c.grayPaper() && c.staves.size() == 2 && done.size() >= 3);
        writeFile(tmp + "/not.pdf", "hello");
        PdfFile bad;
        CHECK(!bad.open(tmp + "/not.pdf", &err) && err.contains("isn't a PDF"));
        writeFile(tmp + "/broken.pdf", QByteArray("%PDF-1.7\n") + QByteArray(200, 'x'));
        CHECK(!bad.open(tmp + "/broken.pdf", &err) && err.contains("couldn't be opened"));
        CHECK(pdf.render(5, 100, &err).isNull() && err.contains("Page 6"));
        QImage blank(1240, 1754, QImage::Format_Grayscale8);
        blank.fill(255);
        const PageAnalysis e = analyzePage(blank, 150);
        CHECK(e.blank() && e.unreadable() && !e.problems().isEmpty());
    }
    CHECK(GetModuleHandleW(L"Windows.Data.Pdf.dll") == nullptr);

    section("Transcribe: corrections in review");
    {
        Score s;
        QString err;
        CHECK(readMusicXmlFile(dir + "/engine/grand-staff-basics.xml", ReadOptions{}, &s, &err));
        validate(&s);
        const int count = int(s.notes.size());
        const int g = s.notes.first().id;
        CHECK(s.find(g)->midi == 67 && s.find(g)->measure == 0);
        CHECK(setPitch(&s, g, 66) && s.find(g)->name() == "F♯4" && s.find(g)->accidental == kNoAccidental && s.find(g)->edited);
        CHECK(setPitch(&s, g, 65) && s.find(g)->name() == "F4" && s.find(g)->accidental == 0);
        CHECK(!setPitch(&s, g, 120) && s.find(g)->midi == 65);
        CHECK(moveOctave(&s, g, 1) && s.find(g)->midi == 77 && s.find(g)->octave == 5 && !moveOctave(&s, g, 3));
        CHECK(setAlteration(&s, g, 1) && s.find(g)->midi == 78 && s.find(g)->accidental == 1);
        CHECK(setDuration(&s, g, Frac(3, 2)) && s.find(g)->type == "quarter" && s.find(g)->dots == 1 && !setDuration(&s, g, Frac()));
        CHECK(setStart(&s, g, 0, Frac(1, 2)) && s.find(g)->offset == Frac(1, 2) && !setStart(&s, g, 0, Frac(4)) && !setStart(&s, g, 99, Frac()));
        CHECK(setStaff(&s, g, 2) && s.find(g)->hand == Hand::Left && setHand(&s, g, Hand::Right) && s.find(g)->staff == 2 && s.find(g)->hand == Hand::Right);
        int b = 0;
        for (const Note& n : s.notes) if (n.measure == 0 && n.step == 'B' && n.octave == 4) b = n.id;
        CHECK(b && setAlteration(&s, b, -1) && s.find(b)->midi == 70);
        const int added = addNote(&s, 1, Frac(3), 74, Frac(1), 1);
        CHECK(added && s.find(added)->added && !s.find(added)->edited && s.find(added)->name() == "D5" && s.find(added)->hand == Hand::Right);
        CHECK(!addNote(&s, 1, Frac(4), 74, Frac(1), 1) && !addNote(&s, 1, Frac(0), 130, Frac(1), 1));
        CHECK(int(s.notes.size()) == count + 1 && removeNote(&s, added) && int(s.notes.size()) == count && !removeNote(&s, added));
        validate(&s);
        CHECK(s.find(g)->confidence == Confidence::High);
        bool ordered = true;
        for (int i = 1; i < s.notes.size(); ++i)
            ordered &= s.notes[i - 1].measure < s.notes[i].measure || (s.notes[i - 1].measure == s.notes[i].measure && !(s.notes[i].offset < s.notes[i - 1].offset));
        CHECK(ordered);
        CHECK(setTempo(&s, 0, 120) && s.tempos.first().bpm == 120 && s.tempos.first().source == "you");
        CHECK(setTempo(&s, 4, 60) && s.tempos.size() == 2 && s.tempos[1].measure == 4);
        const Performance p = perform(s, true);
        CHECK(std::abs(p.seconds(s.measureStart(4)) - 16 * 60.0 / 120) < 1e-9);
        CHECK(!removeTempo(&s, 0) && removeTempo(&s, 1) && s.tempos.size() == 1 && !setTempo(&s, 0, 5));
        Score small;
        CHECK(readMusicXmlFile(dir + "/engine/simple-melody.xml", ReadOptions{}, &small, &err));
        const int first = small.notes.first().id;
        setPitch(&small, first, small.find(first)->midi + 2);
        const QByteArray mid = midiFor(small, Settings{});
        Midi::File f;
        CHECK(Midi::parse(mid, &f, &err) && f.notes.first().pitch == small.find(first)->midi);
        Settings set = Settings::load();
        const Settings saved = set;
        set.transpose = -5;
        set.detail = 400;
        set.defaultBpm = 88;
        set.pages = "2-3";
        set.save();
        const Settings back = Settings::load();
        CHECK(back.transpose == -5 && back.detail == 400 && back.defaultBpm == 88 && back.pages == "2-3");
        saved.save();
        CHECK(Settings::load().detail == saved.detail && Settings::load().transpose == saved.transpose);
    }

    section("Transcribe: listening to a transcription");
    {
        Score s;
        QString err;
        CHECK(readMusicXmlFile(dir + "/engine/separate-hands.xml", ReadOptions{}, &s, &err));
        Performance p = perform(s, true);
        for (PerformedNote& n : p.notes) n.velocity = 1;
        Preview preview;
        int stops = 0;
        double last = -1;
        QObject::connect(&preview, &Preview::stopped, [&] { ++stops; });
        QObject::connect(&preview, &Preview::positionChanged, [&](double at) { last = at; });
        const double total = p.totalSeconds();
        if (!preview.play(p, total - 0.6, &err)) {
            std::printf("  SKIPPED: no MIDI output here (%s)\n", qPrintable(err));
        } else {
            CHECK(preview.playing() && std::abs(preview.position() - (total - 0.6)) < 0.1);
            QElapsedTimer t;
            t.start();
            while (preview.playing() && t.elapsed() < 3000) wait(20);
            CHECK(!preview.playing() && stops == 1 && last > total - 0.3 && t.elapsed() > 400);
            CHECK(preview.play(p, 1.0, &err) && preview.playing());
            wait(150);
            CHECK(preview.position() > 1.05 && preview.position() < 1.6);
            preview.stop();
            CHECK(!preview.playing() && stops == 2);
            preview.stop();
            CHECK(stops == 2);
        }
    }

    section("Transcribe: history, conversion to a sheet");
    {
        auto& store = TranscriptionStore::instance();
        Score s;
        QString err;
        CHECK(readMusicXmlFile(dir + "/engine/separate-hands.xml", ReadOptions{}, &s, &err));
        validate(&s);
        Record r;
        r.id = store.newId();
        r.title = "Separate Hands";
        r.pdfName = "separate-hands.pdf";
        r.created = r.modified = QDateTime::currentDateTime();
        r.status = "recognized";
        r.notes = int(s.notes.size());
        store.put(r);
        CHECK(store.saveScore(r.id, s) && store.find(r.id));
        Score back;
        CHECK(store.loadScore(r.id, &back) && back.notes.size() == s.notes.size());
        const QByteArray data = store.exportData(r.id);
        const QString copy = store.importData(data, &err);
        CHECK(!copy.isEmpty() && copy != r.id && store.find(copy) && store.find(copy)->title == "Separate Hands");
        CHECK(store.importData("{\"format\":\"other\"}", &err).isEmpty() && err.contains("isn't a shhh transcription"));
        Settings set;
        s.title = "Separate Hands";
        const SheetConversion c = convertToSheet(s, r.id, set);
        CHECK(c.ok && !c.sheetId.isEmpty() && c.name == "Separate Hands" && store.find(r.id)->status == "converted" && store.find(r.id)->sheetId == c.sheetId);
        const SheetEntry* sheet = SheetStore::instance().find(c.sheetId);
        CHECK(sheet && !sheet->text.isEmpty() && Notation::parse(sheet->text).playable());
        const Notation::Sheet parsed = Notation::parse(sheet->text);
        CHECK(Timing::sourceFor(sheet->timing, sheet->text, int(parsed.events.size())).valid);
        CHECK(parsed.events.last().display().startsWith('['));
        CHECK(store.remove(copy) && !store.find(copy) && !QDir(store.folderOf(copy)).exists());
        CHECK(store.remove(r.id));
        SheetStore::instance().remove(c.sheetId);
    }
}

static void testTranscribeEngine(const QString& tmp) {
    using namespace Transcribe;
    section("Transcribe: end to end with the recognition engine");
    const QString omr = qEnvironmentVariable("SHHH_TEST_OMR");
    if (omr != "1" && omr != "cancel") { std::printf("  SKIPPED: set SHHH_TEST_OMR=1 to run the engine (about four minutes)\n"); return; }
    const bool readTests = omr == "1";
    const QString dir = corpusDir();
    CHECK(Engine::available());
    if (dir.isEmpty() || !Engine::available()) return;
    auto runJob = [&](const QString& pdf, Settings set, bool* ok) {
        Job job;
        bool done = false;
        QObject::connect(&job, &Job::finished, [&](bool success) { done = true; *ok = success; });
        QString err;
        CHECK(job.start(pdf, set, &err));
        QElapsedTimer t;
        t.start();
        while (!done && t.elapsed() < 300000) wait(50);
        Score s = job.score();
        Record r = job.record();
        if (!*ok) {
            std::printf("  job failed: %s\n", qPrintable(r.error));
            for (int i = 0; i < kStages; ++i) std::printf("    %s: %s\n", qPrintable(stageTitle(Stage(i))), qPrintable(job.detail(Stage(i))));
            QDirIterator logs(TranscriptionStore::instance().folderOf(r.id), {"*.log"}, QDir::Files, QDirIterator::Subdirectories);
            while (logs.hasNext()) {
                QFile f(logs.next());
                if (!f.open(QIODevice::ReadOnly)) continue;
                for (const QByteArray& l : f.readAll().split('\n'))
                    if (l.contains(" WARN ") || l.contains(" ERROR ")) std::printf("    log: %s\n", l.trimmed().left(220).constData());
            }
        }
        for (int i = 0; i < kStages - 1; ++i) CHECK(!*ok || job.state(Stage(i)) == StageState::Done);
        return std::make_pair(s, r);
    };
    if (readTests) {
        bool ok = false;
        Settings set;
        set.saveMidi = false;
        auto [s, r] = runJob(dir + "/small-print.pdf", set, &ok);
        const Accuracy a = compareToTruth(perform(s, true), truthOf(dir + "/small-print.mid"));
        std::printf("  small print: %.1f%% found, %.1f%% extra\n", pct(a.matched, a.truth), pct(a.read - a.matched, a.read));
        CHECK(ok && pct(a.matched, a.truth) == 100 && a.read == a.matched);
        TranscriptionStore::instance().remove(r.id);
        set.scans = Settings::Scans::Always;
        auto [s2, r2] = runJob(dir + "/small-print.pdf", set, &ok);
        const Accuracy a2 = compareToTruth(perform(s2, true), truthOf(dir + "/small-print.mid"));
        std::printf("  small print, cleaned up: %.1f%% found, %.1f%% extra\n", pct(a2.matched, a2.truth), pct(a2.read - a2.matched, a2.read));
        CHECK(ok && pct(a2.matched, a2.truth) >= 98);
        TranscriptionStore::instance().remove(r2.id);
    }
    if (readTests) {
        bool ok = false;
        Settings set;
        set.saveMidi = true;
        set.midiFolder = tmp + "/exported midi";
        auto [s, r] = runJob(dir + "/separate-hands.pdf", set, &ok);
        CHECK(ok && !s.notes.isEmpty() && r.status == "recognized");
        if (textRecognitionAvailable()) {
            CHECK(!s.tempos.isEmpty() && s.tempos.first().bpm == 112 && s.tempos.first().source == "score");
            if (!s.tempos.isEmpty()) std::printf("  clean PDF tempo: %.0f (%s)\n", s.tempos.first().bpm, qPrintable(s.tempos.first().source));
        }
        CHECK(r.midiExport == QDir(tmp + "/exported midi").filePath(s.title + ".mid") && QFileInfo(r.midiExport).size() > 100);
        CHECK(!s.title.isEmpty() && s.engine.startsWith("Audiveris"));
        {
            Midi::File f;
            QString err;
            CHECK(Midi::parseFile(r.midiExport, &f, &err) && f.notes.size() == perform(s, true).notes.size());
        }
        CHECK(!QFileInfo::exists(TranscriptionStore::instance().folderOf(r.id) + "/pages")
              && QFileInfo::exists(TranscriptionStore::instance().folderOf(r.id) + "/score.json"));
        CHECK(r.sheetPages == QList<int>{0} && canReinterpret(r.id));
        Settings other = set;
        other.topNoteOnly = true;
        other.handsBySplit = true;
        other.splitMidi = 72;
        Score again;
        QString err;
        CHECK(reinterpret(r.id, other, &again, &err) && again.notes.size() < s.notes.size());
        int placed = 0, leftAbove = 0;
        for (const Note& n : again.notes) { placed += n.page == 0 && !n.box.isNull(); leftAbove += n.hand == Hand::Left && n.midi >= 72; }
        CHECK(placed == int(again.notes.size()) && leftAbove == 0);
        CHECK(!canReinterpret("t-000000000000") && !reinterpret("t-000000000000", other, &again, &err) && !err.isEmpty());
        const Accuracy a = compareToTruth(perform(s, true), truthOf(dir + "/separate-hands.mid"));
        std::printf("  clean PDF: %.1f%% found, %.1f%% extra\n", pct(a.matched, a.truth), pct(a.read - a.matched, a.read));
        CHECK(pct(a.matched, a.truth) >= 98 && pct(a.read - a.matched, a.read) <= 2);
        CHECK(QFileInfo(TranscriptionStore::instance().midiPath(r.id)).size() > 0);
        TranscriptionStore::instance().remove(r.id);
    }
    if (readTests) {
        PdfFile pdf;
        QString err;
        CHECK(pdf.open(dir + "/repeats-pages.pdf", &err));
        QVector<QImage> pages;
        for (int i = 0; i < pdf.pageCount(); ++i) pages << scannedLook(pdf.render(i, 300), i == 0 ? 1.2 : -0.8, quint32(11 + i));
        const QString scan = tmp + "/scanned.pdf";
        CHECK(writeImagePdf(scan, pages, 300, pdf.pageSize(0)));
        bool ok = false;
        Settings set;
        set.saveMidi = false;
        auto [s, r] = runJob(scan, set, &ok);
        CHECK(ok && r.pageNotes.size() == 2 && !r.pageNotes[0].done.isEmpty() && std::abs(r.pageNotes[0].skew - 1.2) < 0.25);
        const Accuracy a = compareToTruth(perform(s, true), truthOf(dir + "/repeats-pages.mid"));
        std::printf("  scanned PDF: %.1f%% found, %.1f%% extra, durations %.1f%%\n", pct(a.matched, a.truth), pct(a.read - a.matched, a.read), pct(a.durations, a.matched));
        if (textRecognitionAvailable()) {
            CHECK(!s.tempos.isEmpty() && s.tempos.first().bpm == 108);
            if (!s.tempos.isEmpty()) std::printf("  scanned PDF tempo: %.0f (%s)\n", s.tempos.first().bpm, qPrintable(s.tempos.first().source));
        }
        CHECK(pct(a.matched, a.truth) >= 90 && pct(a.read - a.matched, a.read) <= 10);
        int placed = 0;
        for (const Note& n : s.notes) placed += n.page >= 0 && n.box.left() >= 0 && n.box.right() <= 1;
        CHECK(pct(placed, int(s.notes.size())) >= 90);
        TranscriptionStore::instance().remove(r.id);
    }
    auto enginesRunning = [] {
        int n = 0;
        const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        PROCESSENTRY32W pe{};
        pe.dwSize = sizeof pe;
        for (BOOL more = Process32FirstW(snap, &pe); more; more = Process32NextW(snap, &pe))
            n += QString::fromWCharArray(pe.szExeFile).compare(QLatin1String("Audiveris.exe"), Qt::CaseInsensitive) == 0;
        CloseHandle(snap);
        return n;
    };
    const int enginesBefore = enginesRunning();
    for (int delay : {100, 1500, 6000}) {
        Job job;
        bool done = false, ok = true;
        QObject::connect(&job, &Job::finished, [&](bool success) { done = true; ok = success; });
        QString err;
        Settings set;
        set.saveMidi = false;
        CHECK(job.start(dir + "/dense-chords.pdf", set, &err));
        QElapsedTimer t;
        t.start();
        while (job.state(Stage::Recognize) != StageState::Running && t.elapsed() < 60000) wait(20);
        wait(delay);
        job.cancel();
        while (!done && t.elapsed() < 90000) wait(20);
        const qint64 cancelledAt = t.elapsed();
        const QString where = TranscriptionStore::instance().folderOf(job.record().id);
        while ((enginesRunning() > enginesBefore || QFileInfo::exists(where)) && t.elapsed() - cancelledAt < 8000) wait(50);
        const bool kept = TranscriptionStore::instance().find(job.record().id) != nullptr;
        const bool folder = QFileInfo::exists(where);
        const int left = enginesRunning() - enginesBefore;
        if (!done || ok || kept || folder || left)
            std::printf("  cancel after %d ms: done %d ok %d kept %d folder %d engines left %d\n", delay, done, ok, kept, folder, left);
        CHECK(done && !ok && !kept && !folder && left == 0 && job.state(Stage::Recognize) == StageState::Skipped);
    }
    {
        auto* engine = new Engine;
        QString err;
        bool started = false;
        QObject::connect(engine, &Engine::progress, [&] { started = true; });
        CHECK(engine->start(dir + "/dense-chords.pdf", tmp + "/dropped", EngineOptions{}, &err));
        QElapsedTimer t;
        t.start();
        while (!started && t.elapsed() < 60000) wait(20);
        delete engine;
        t.restart();
        while (enginesRunning() > enginesBefore && t.elapsed() < 3000) wait(50);
        CHECK(started && enginesRunning() == enginesBefore);
    }
}

#include "ui/transcribe/PdfPageView.h"
#include "ui/transcribe/ScoreRoll.h"
#include "ui/transcribe/TranscribePage.h"

namespace {
void clickAt(QWidget* w, const QPointF& at) {
    QMouseEvent move(QEvent::MouseMove, at, w->mapToGlobal(at), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    QMouseEvent press(QEvent::MouseButtonPress, at, w->mapToGlobal(at), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent release(QEvent::MouseButtonRelease, at, w->mapToGlobal(at), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(w, &move);
    QApplication::sendEvent(w, &press);
    QApplication::sendEvent(w, &release);
}
void pressKey(QWidget* w, int key, Qt::KeyboardModifiers mods = Qt::NoModifier) {
    QKeyEvent ev(QEvent::KeyPress, key, mods);
    QApplication::sendEvent(w, &ev);
}

QString seedTranscription(const QString& dir, const QString& name) {
    using namespace Transcribe;
    auto& store = TranscriptionStore::instance();
    Record r;
    r.id = store.newId();
    r.pdfPath = QFileInfo(dir + "/" + name + ".pdf").absoluteFilePath();
    r.pdfName = name + ".pdf";
    r.pdfHash = sha256Of(r.pdfPath);
    r.pdfSize = QFileInfo(r.pdfPath).size();
    r.pdfPages = 1;
    r.pages = {0};
    r.sheetPages = {0};
    PageNote pn;
    pn.page = 0;
    pn.aspect = 841.9 / 595.3;
    pn.summary = "1 piano system (2 staves)";
    {
        PdfFile pdf;
        QString err;
        if (pdf.open(r.pdfPath, &err)) pn.tempoMarks = readTempoMarks(pdf.render(0, 300), pdf.render(0, 200));
    }
    r.pageNotes = {pn};
    r.created = r.modified = QDateTime::currentDateTime();
    r.status = "recognized";
    r.title = name;
    const QString engine = store.folderOf(r.id) + "/engine";
    QDir().mkpath(engine);
    QFile::copy(dir + "/engine/" + name + ".xml", engine + "/" + name + ".xml");
    QFile::copy(dir + "/engine/" + name + ".omr", engine + "/" + name + ".omr");
    Score s;
    QString err;
    if (!buildScore({engine + "/" + name + ".xml"}, engine + "/" + name + ".omr", r, Settings::load(), &s, nullptr, &err)) return {};
    r.title = s.title;
    r.engine = s.engine;
    r.notes = int(s.notes.size());
    store.saveScore(r.id, s);
    store.saveMidi(r.id, midiFor(s, Settings::load()));
    store.put(r);
    return r.id;
}
}

static void testTranscribeUi(const QString& tmp) {
    using namespace Transcribe;
    section("Transcribe: the page: start, review, corrections, conversion");
    const QString dir = corpusDir();
    if (dir.isEmpty()) { CHECK(false); return; }
    const QString shots = qEnvironmentVariable("SHHH_TRANSCRIBE_SHOTS");
    auto shoot = [&shots](QWidget* w, const QString& name) {
        if (shots.isEmpty() || !w) return;
        QDir().mkpath(shots);
        wait(120);
        w->grab().save(shots + "/" + name + ".png");
    };
    MainWindow window;
    window.askRecover = [](const RecoveryDraft&) { return 1; };
    window.resize(1500, 1000);
    window.show();
    wait(150);
    CHECK(window.sidebar()->item("transcribe") && MainWindow::pageOrder().contains("transcribe"));
    const QStringList order = MainWindow::pageOrder();
    CHECK(window.sidebar()->item("transcribe")->text() == "PDF Transcriber");
    CHECK(order.indexOf("humanization") == order.indexOf("humanizer") + 1 && order.indexOf("library") == order.indexOf("humanization") + 1 && order.indexOf("midi") == order.indexOf("collections") + 1
          && order.indexOf("librescore") == order.indexOf("midi") + 1 && order.indexOf("transcribe") == order.indexOf("librescore") + 1 && order.indexOf("audio") == order.indexOf("transcribe") + 1
          && order.indexOf("video") == order.indexOf("audio") + 1
          && order.indexOf("history") == order.indexOf("video") + 1);
    CHECK(MainWindow::digitForPage("settings") == 9 && MainWindow::digitForPage("statistics") == 8 && MainWindow::digitForPage("transcribe") == -1);
    CHECK(MainWindow::pageForDigit(9) == "settings" && MainWindow::pageForDigit(0) == "dashboard" && MainWindow::pageForDigit(4) == "library"
          && MainWindow::digitForPage("humanizer") == 3);
    CHECK(window.palette()->runId("page:transcribe") && window.current() == "transcribe");
    auto* page = window.findChild<TranscribePage*>();
    CHECK(page && page->view() == TranscribePage::View::Start && page->title() == "PDF Transcriber");
    if (!page) return;
    CHECK(page->findChild<Panel*>("transcribeRecognition") && page->findChild<Panel*>("transcribeInterpretation") && page->findChild<Panel*>("transcribeOutput"));
    auto* pages = page->findChild<QLineEdit*>("transcribePages");
    CHECK(pages);
    if (pages) {
        pages->setText("2-3");
        emit pages->editingFinished();
        CHECK(Settings::load().pages == "2-3" && page->settings().pages == "2-3");
        pages->setText("");
        emit pages->editingFinished();
        CHECK(Settings::load().pages.isEmpty());
    }
    CHECK(page->findChildren<ControlRow*>().size() >= 18);

    const QString id = seedTranscription(dir, "grand-staff-basics");
    CHECK(!id.isEmpty());
    wait(50);
    CHECK(page->findChildren<QWidget*>("transcriptionRow").size() >= 1);
    QString err;
    if (!shots.isEmpty()) {
        const QString other = seedTranscription(dir, "dense-chords");
        wait(50);
        shoot(&window, "transcribe_start");
        shoot(page->widget(), "transcribe_start_full");
        for (::Panel* p : page->findChildren<::Panel*>()) p->setExpanded(true, false);
        shoot(page->widget(), "transcribe_settings_full");
        for (::Panel* p : page->findChildren<::Panel*>()) if (p->objectName().startsWith("transcribe")) p->setExpanded(false, false);
        if (page->openRecord(other, &err)) {
            QElapsedTimer w8;
            w8.start();
            while (!page->pdfView()->rendered() && w8.elapsed() < 8000) wait(30);
            page->selectNextToCheck();
            wait(150);
            CHECK(page->pdfView()->y() < 80 && page->pdfView()->height() < 1000);
            shoot(&window, "transcribe_review");
            shoot(page->widget(), "transcribe_review_full");
            window.resize(1000, 900);
            wait(200);
            shoot(page->widget(), "transcribe_review_narrow");
            window.resize(1500, 1000);
            page->closeReview();
        }
        TranscriptionStore::instance().remove(other);
    }
    for (::Panel* p : page->findChildren<::Panel*>()) p->setExpanded(true, false);
    wait(50);
    CHECK(page->openRecord(id, &err) && page->view() == TranscribePage::View::Review);
    auto* pdf = page->pdfView();
    auto* roll = page->roll();
    CHECK(pdf->isOpen() && pdf->pageCount() == 1);
    QElapsedTimer t;
    t.start();
    while (!pdf->rendered() && t.elapsed() < 8000) wait(30);
    CHECK(pdf->rendered());
    wait(100);
    CHECK(pdf->y() < 80 && pdf->height() < 1000);
    if (!(pdf->y() < 80 && pdf->height() < 1000)) std::printf("  FAILINFO pdf view at y %d, %d tall\n", pdf->y(), pdf->height());
    const Score& s = page->score();
    CHECK(s.notes.size() == 43 && s.title == "grand-staff-basics");
    if (textRecognitionAvailable()) CHECK(s.tempos.size() == 1 && s.tempos.first().bpm == 96 && s.tempos.first().source == "score");
    const Note first = s.notes.first();
    const QRectF r = roll->noteRect(first.id);
    CHECK(!r.isNull());
    clickAt(roll, r.center());
    CHECK(page->selectedNote() == first.id && roll->selected() == first.id && pdf->selected() == first.id);
    auto* title = page->findChild<QLabel*>("noteTitle");
    CHECK(title && title->text() == first.name());
    const Note second = s.notes.value(5);
    {
        auto* canvas = pdf->findChild<QScrollArea*>("pdfScroll")->widget();
        const QRectF pageRect = QRectF(canvas->rect()).adjusted(12, 12, -12, -12);
        const QPointF at(pageRect.left() + second.box.center().x() * pageRect.width(), pageRect.top() + second.box.center().y() * pageRect.height());
        clickAt(canvas, at);
        CHECK(page->selectedNote() == second.id && roll->selected() == second.id);
    }
    page->selectNote(first.id);
    roll->setFocus();
    pressKey(roll, Qt::Key_Up);
    CHECK(page->score().find(first.id)->midi == first.midi + 1 && page->score().find(first.id)->edited && page->canUndo());
    pressKey(roll, Qt::Key_Down, Qt::ShiftModifier);
    CHECK(page->score().find(first.id)->midi == first.midi - 11);
    page->undo();
    page->undo();
    CHECK(page->score().find(first.id)->midi == first.midi && !page->score().find(first.id)->edited && page->canRedo());
    page->redo();
    CHECK(page->score().find(first.id)->midi == first.midi + 1);
    page->undo();
    roll->setAddMode(true);
    int measure = 0, midi = 0;
    Frac offset;
    QPointF spot;
    for (int y = roll->height() - 30; y > 30 && spot.isNull(); y -= 7)
        if (roll->locate(QPointF(200, y), &measure, &offset, &midi) && midi < 50) spot = QPointF(200, y);
    const int before = int(page->score().notes.size());
    clickAt(roll, spot);
    CHECK(int(page->score().notes.size()) == before + 1 && page->selectedNote() && page->score().find(page->selectedNote())->added);
    pressKey(roll, Qt::Key_Delete);
    CHECK(int(page->score().notes.size()) == before);
    roll->setAddMode(false);
    page->selectNote(0);
    page->selectNextToCheck();
    CHECK(page->edit("Change tempo", [](Score* sc) { return setTempo(sc, 0, 72); }) && page->score().tempos.first().bpm == 72);
    page->saveNow();
    {
        Score saved;
        CHECK(TranscriptionStore::instance().loadScore(id, &saved) && saved.tempos.first().bpm == 72);
        Midi::File f;
        CHECK(Midi::parseFile(TranscriptionStore::instance().midiPath(id), &f, &err) && !f.tempos.isEmpty() && f.tempos.first().second == 60000000 / 72);
        CHECK(TranscriptionStore::instance().find(id)->status == "reviewed");
    }
    {
        const QList<SegmentedControl*> segs = page->findChild<Panel*>("transcribeInterpretation")->findChildren<SegmentedControl*>();
        CHECK(segs.size() >= 2);
        const int notesBefore = int(page->score().notes.size());
        segs.value(1)->setIndex(1);
        CHECK(page->settings().topNoteOnly && Settings::load().topNoteOnly);
        CHECK(page->reread(&err) && int(page->score().notes.size()) < notesBefore);
        page->undo();
        CHECK(int(page->score().notes.size()) == notesBefore && page->score().tempos.first().bpm == 72);
        segs.value(1)->setIndex(0);
        CHECK(!Settings::load().topNoteOnly);
    }
    {
        using Transcribe::Confidence;
        auto doubtfulIds = [&] {
            QSet<int> ids;
            for (const Transcribe::Note& n : page->score().notes)
                if (n.confidence == Confidence::Low && !n.edited && !n.added) ids.insert(n.id);
            return ids;
        };
        QList<int> faint;
        for (const Transcribe::Note& n : page->score().notes) if (faint.size() < 3 && !n.edited && !n.added) faint << n.id;
        CHECK(page->edit("Faint notes", [faint](Transcribe::Score* sc) {
            for (Transcribe::Note& n : sc->notes) if (faint.contains(n.id)) n.engineScore = 0.05;
            return true;
        }));
        const QSet<int> doubtful = doubtfulIds();
        CHECK(doubtful.size() >= 3);
        const int total = int(page->score().notes.size());
        wait(30);
        auto* del = page->findChild<QAbstractButton*>("transcribeDeleteDoubtful");
        CHECK(del && del->isVisible() && del->toolTip().contains(QString::number(doubtful.size())));
        clickInModal("Cancel");
        if (del) del->click();
        CHECK(int(page->score().notes.size()) == total);
        clickInModal("Delete them");
        if (del) del->click();
        wait(30);
        CHECK(int(page->score().notes.size()) == total - int(doubtful.size()));
        bool onlyDoubtful = true;
        for (const Transcribe::Note& n : page->score().notes) onlyDoubtful &= !doubtful.contains(n.id);
        CHECK(onlyDoubtful && del && !del->isVisible());
        page->undo();
        CHECK(int(page->score().notes.size()) == total && doubtfulIds() == doubtful);
        page->undo();
    }
    CHECK(page->exportMidiTo(tmp + "/review.mid", &err) && QFileInfo(tmp + "/review.mid").size() > 100);
    CHECK(page->exportDataTo(tmp + "/review.shhhtranscription", &err));
    const SheetConversion c = page->convertNow(false);
    CHECK(c.ok && SheetStore::instance().find(c.sheetId) && Notation::parse(SheetStore::instance().find(c.sheetId)->text).playable());
    wait(30);
    CHECK(page->findChild<Card*>("transcribeConverted")->isVisible() && TranscriptionStore::instance().find(id)->status == "converted");
    CHECK(page->edit("Change pitch", [n = first](Score* sc) { return setPitch(sc, n.id, n.midi + 2); }));
    const SheetConversion again = page->convertNow(true);
    CHECK(again.ok && again.replaced && again.sheetId == c.sheetId && !SheetStore::instance().versions(c.sheetId).isEmpty());
    CHECK(Library::loadIntoAutoplayer(c.sheetId, page, false) && Autoplayer::instance().sheetId() == c.sheetId);
    page->listen(true);
    if (page->listening()) {
        wait(120);
        page->listen(false);
        CHECK(!page->listening());
    }
    for (int w : {1188, 960}) {
        window.resize(w, 900);
        wait(80);
        CHECK(page->widget()->width() <= page->viewport()->width());
    }
    window.resize(1500, 1000);
    {
        Record moved = *TranscriptionStore::instance().find(id);
        moved.pdfPath = tmp + "/gone/grand-staff-basics.pdf";
        TranscriptionStore::instance().put(moved);
        CHECK(page->openRecord(id, &err) && !pdf->isOpen());
        CHECK(!page->locatePdf(dir + "/simple-melody.pdf", &err) && err.contains("isn't the same PDF"));
        CHECK(page->locatePdf(dir + "/grand-staff-basics.pdf", &err) && pdf->isOpen());
    }
    CHECK(page->importDataFrom(tmp + "/review.shhhtranscription", &err) && page->recordId() != id);
    const QString copy = page->recordId();
    QString why;
    CHECK(!page->reread(&why) && !why.isEmpty());
    page->closeReview();
    CHECK(page->view() == TranscribePage::View::Start);
    TranscriptionStore::instance().remove(copy);
    TranscriptionStore::instance().remove(id);
    SheetStore::instance().remove(c.sheetId);

    if (Engine::available()) {
        QMimeData mime;
        mime.setUrls({QUrl::fromLocalFile(dir + "/simple-melody.pdf")});
        QDragEnterEvent enter(QPointF(50, 50), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(page->viewport(), &enter);
        CHECK(enter.isAccepted());
        QDropEvent drop(QPointF(50, 50), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(page->viewport(), &drop);
        CHECK(page->view() == TranscribePage::View::Progress && page->job() && page->job()->running());
        t.restart();
        while (page->job() && page->job()->state(Stage::Recognize) != StageState::Running && t.elapsed() < 30000) wait(30);
        if (!shots.isEmpty()) { wait(3000); shoot(&window, "transcribe_progress"); }
        const QString jobId = page->job()->record().id;
        page->job()->cancel();
        t.restart();
        while (page->view() != TranscribePage::View::Start && t.elapsed() < 15000) wait(30);
        CHECK(page->view() == TranscribePage::View::Start && !TranscriptionStore::instance().find(jobId));
    }
    CHECK(!page->startPdf(tmp + "/nothing-here.pdf", &err) && !err.isEmpty());
}

#include <QPainter>

static void testMeterRepair() {
    using namespace Transcribe;
    section("Transcribe: a misread time signature, rest bars, phantom measures, the MIDI's end");
    Score s;
    for (int m = 0; m < 8; ++m) {
        Measure meas;
        meas.number = QString::number(m + 1);
        meas.beats = 7;
        meas.beatType = 8;
        meas.expected = Frac(7, 2);
        meas.length = Frac(6);
        meas.page = 0;
        meas.box = QRectF(0.1 + 0.2 * (m % 4), 0.1 + 0.2 * (m / 4), 0.2, 0.1);
        s.measures << meas;
        for (int e = 0; e < 12; ++e) {
            Note n;
            n.id = s.nextId++;
            n.measure = m;
            n.offset = Frac(e, 2);
            n.duration = Frac(1, 2);
            n.midi = 60 + e % 5;
            s.notes << n;
        }
    }
    OmrBook book;
    OmrPage page;
    OmrTimeSymbol seven;
    seven.shape = "TIME_SEVEN";
    seven.value = 7;
    seven.grade = 0.15;
    page.times << seven;
    book.pages << page;
    QString read;
    CHECK(meterMisread(s, book, &read) && read == "7/8");
    CHECK(!meterMisread(s, OmrBook{}, &read));
    int beats = 0, beatType = 0;
    CHECK(inferMeter(s, 8, &beats, &beatType) && beats == 12 && beatType == 8);
    CHECK(inferMeter(s, 4, &beats, &beatType) && beats == 6 && beatType == 4);
    CHECK(fittingMeasures(s) == 0);
    Measure restBar = s.measures.last();
    restBar.number = "9";
    restBar.length = Frac(8);
    s.measures << restBar;
    s.rests << Rest{8, Frac(0), Frac(8), 1} << Rest{8, Frac(4), Frac(8), 2};
    applyMeter(&s, 12, 8);
    CHECK(fittingMeasures(s) == 8 && s.measures[0].expected == Frac(6) && s.measures[8].length == Frac(6));
    CHECK(s.rests.size() == 2 && s.rests[0].offset == Frac() && s.rests[0].duration == Frac(6) && s.rests[1].offset == Frac() && s.rests[1].duration == Frac(6));
    CHECK(!meterMisread(s, book, &read));
    Score p = s;
    Measure sliver = p.measures[2];
    sliver.box.setWidth(0.01);
    p.measures.insert(3, sliver);
    for (Note& n : p.notes) if (n.measure >= 3) ++n.measure;
    for (Rest& r : p.rests) if (r.measure >= 3) ++r.measure;
    for (int m = 4; m < p.measures.size(); ++m) p.measures[m].number = QString::number(m + 1);
    Measure empty = p.measures[5];
    p.measures.insert(6, empty);
    for (Note& n : p.notes) if (n.measure >= 6) ++n.measure;
    for (Rest& r : p.rests) if (r.measure >= 6) ++r.measure;
    for (Note& n : p.notes) if (n.measure == 6) n.measure = 5;
    for (int m = 0; m < p.measures.size(); ++m) p.measures[m].number = QString::number(m + 1);
    const int before = int(p.measures.size());
    CHECK(dropPhantomMeasures(&p) == 1 && p.measures.size() == before - 1);
    CHECK(p.measures[3].number == "4" && p.measures.last().number == QString::number(p.measures.size()));
    bool inPlace = true;
    for (const Note& n : p.notes) inPlace &= n.measure >= 0 && n.measure < p.measures.size();
    CHECK(inPlace);
    s.tempos << Tempo{0, Frac(), 60, "score"};
    const Performance perf = perform(s, true);
    Midi::File f;
    QString err;
    CHECK(Midi::parse(toMidi(s, perf, MidiOptions{}), &f, &err));
    CHECK(std::abs(f.seconds() - perf.totalSeconds()) < 0.01 && perf.totalSeconds() > 9 * 6 - 0.5);
    for (int kind = 0; kind < 3; ++kind) {
        QImage img(700, 220, QImage::Format_Grayscale8);
        img.fill(255);
        QPainter g(&img);
        g.setRenderHint(QPainter::Antialiasing, false);
        g.setPen(QPen(Qt::black, 2));
        const QRectF head(300, 140, 13, 9);
        if (kind == 0) { g.setBrush(Qt::NoBrush); g.drawEllipse(head); }
        else { g.setBrush(Qt::black); g.drawEllipse(head); }
        g.drawLine(QPointF(head.right(), head.center().y()), QPointF(head.right(), head.top() - 22));
        if (kind == 2) { g.setPen(Qt::NoPen); g.drawEllipse(QRectF(head.right() + 5, head.center().y() - 2, 4, 4)); }
        g.end();
        const QRectF equals(345, 136, 20, 12), number(380, 116, 40, 36);
        const Frac beat = metronomeBeat(img, equals, number);
        CHECK(beat == (kind == 0 ? Frac(2) : kind == 1 ? Frac(1) : Frac(3, 2)));
        if (!(beat == (kind == 0 ? Frac(2) : kind == 1 ? Frac(1) : Frac(3, 2)))) std::printf("  FAILINFO kind %d read %s\n", kind, qPrintable(beat.toString()));
    }
}
