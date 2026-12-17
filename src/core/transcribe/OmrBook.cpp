#include "OmrBook.h"

#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QXmlStreamReader>
#include <QtCore/private/qzipreader_p.h>
#include <algorithm>
#include <cmath>

namespace Transcribe {

namespace {
Frac fracOf(const QString& s) {
    const int slash = int(s.indexOf(QLatin1Char('/')));
    return slash > 0 ? Frac(s.left(slash).toLongLong(), s.mid(slash + 1).toLongLong()) : Frac(s.toLongLong());
}

int letterOf(QChar step, int octave) { return int(QStringLiteral("CDEFGAB").indexOf(step)) + 7 * octave; }

struct SheetParse {
    struct Stack { QRectF span; QHash<int, Frac> slotTimes; };   // span: left/right only (x), slot id → time (whole notes)
    struct Staff { int system = 0; double top = 1e9, bottom = -1e9; };
    struct VoiceEntry { int slot = 0; int chord = 0; };
    struct MeasureRec { int system = 0; int id = 0; QVector<VoiceEntry> begins; bool abnormal = false; QVector<int> chords; };
    QSize picture;
    QVector<QVector<int>> systemStaves;                     // system → its staff ids, top to bottom
    QHash<int, Staff> staves;
    QVector<QHash<int, Stack>> stacks;                      // system → stack id → stack
    QVector<MeasureRec> measures;
    QHash<int, int> chordStaff;                             // chord id → sheet staff id
    QHash<int, QVector<int>> chordHeads;                    // chord id → head ids (containment)
    QHash<int, OmrHead> heads;
    QHash<int, int> headStaff;
    QHash<int, int> alters, signOf;                         // accidental id → sharps; head id → its accidental
    QVector<OmrTimeSymbol> times;
    QVector<QRectF> metronomes;

    void parse(const QByteArray& data) {
        QXmlStreamReader x(data);
        int system = -1, staff = -1, stackId = -1, measure = -1;
        int interId = -1;
        bool interIsHead = false, interIsChord = false;
        int timeAt = -1;            // the time symbol whose bounds come next
        bool metronome = false;
        int relSource = -1, relTarget = -1;
        QString entryKey;
        QStringList path;
        while (!x.atEnd()) {
            x.readNext();
            if (x.isStartElement()) {
                const QString n = x.name().toString();
                const QString parent = path.isEmpty() ? QString() : path.last();
                path << n;
                const auto a = x.attributes();
                if (n == QLatin1String("picture")) {
                    picture = QSize(a.value(QLatin1String("width")).toInt(), a.value(QLatin1String("height")).toInt());
                } else if (n == QLatin1String("system") && a.hasAttribute(QLatin1String("id"))) {
                    ++system;
                    systemStaves.resize(system + 1);
                    stacks.resize(system + 1);
                } else if (n == QLatin1String("stack") && system >= 0) {
                    // A cautionary stack (the key or time of the next line, shown at this line's end)
                    // reuses the id of the measure before it, and holds no notes.
                    if (a.hasAttribute(QLatin1String("special"))) { stackId = -1; continue; }
                    stackId = a.value(QLatin1String("id")).toInt();
                    Stack st;
                    st.span = QRectF(a.value(QLatin1String("left")).toDouble(), 0,
                                     a.value(QLatin1String("right")).toDouble() - a.value(QLatin1String("left")).toDouble(), 0);
                    stacks[system].insert(stackId, st);
                } else if (n == QLatin1String("slot") && parent == QLatin1String("stack") && system >= 0 && stackId >= 0) {
                    stacks[system][stackId].slotTimes.insert(a.value(QLatin1String("id")).toInt(), fracOf(a.value(QLatin1String("time-offset")).toString()));
                } else if (n == QLatin1String("staff") && a.hasAttribute(QLatin1String("left")) && system >= 0) {
                    staff = a.value(QLatin1String("id")).toInt();
                    staves[staff].system = system;
                    if (!systemStaves[system].contains(staff)) systemStaves[system] << staff;
                } else if (n == QLatin1String("point") && staff >= 0 && path.contains(QLatin1String("lines"))) {
                    const double y = a.value(QLatin1String("y")).toDouble();
                    Staff& s = staves[staff];
                    s.top = std::min(s.top, y);
                    s.bottom = std::max(s.bottom, y);
                } else if (n == QLatin1String("measure") && parent == QLatin1String("part") && system >= 0) {
                    // "4C": the cautionary measure at a line's end — not one of the score's measures.
                    bool numeric = false;
                    const int id = a.value(QLatin1String("id")).toInt(&numeric);
                    if (!numeric) { measure = -1; continue; }
                    measure = int(measures.size());
                    measures << MeasureRec{system, id, {}, a.value(QLatin1String("abnormal")) == QLatin1String("true"), {}};
                } else if (n == QLatin1String("head-chords") && parent == QLatin1String("measure") && measure >= 0) {
                    for (const QString& id : x.readElementText().split(QLatin1Char(' '), Qt::SkipEmptyParts)) measures[measure].chords << id.toInt();
                    path.removeLast();
                } else if (n == QLatin1String("time-number") || n == QLatin1String("time-whole")) {
                    OmrTimeSymbol t;
                    t.shape = a.value(QLatin1String("shape")).toString();
                    t.value = a.value(QLatin1String("value")).toInt();
                    t.top = n == QLatin1String("time-whole") || a.value(QLatin1String("side")) != QLatin1String("BOTTOM");
                    t.grade = a.value(QLatin1String("grade")).toDouble();
                    t.staff = a.value(QLatin1String("staff")).toInt();
                    times << t;
                    timeAt = int(times.size()) - 1;
                } else if (n == QLatin1String("metronome")) {
                    metronome = true;
                } else if (n == QLatin1String("bounds") && timeAt >= 0 && (parent == QLatin1String("time-number") || parent == QLatin1String("time-whole"))) {
                    times[timeAt].box = QRectF(a.value(QLatin1String("x")).toDouble(), a.value(QLatin1String("y")).toDouble(),
                                               a.value(QLatin1String("w")).toDouble(), a.value(QLatin1String("h")).toDouble());
                } else if (n == QLatin1String("bounds") && metronome && parent == QLatin1String("metronome")) {
                    metronomes << QRectF(a.value(QLatin1String("x")).toDouble(), a.value(QLatin1String("y")).toDouble(),
                                         a.value(QLatin1String("w")).toDouble(), a.value(QLatin1String("h")).toDouble());
                } else if (n == QLatin1String("key") && parent == QLatin1String("entry")) {
                    entryKey = x.readElementText();
                    path.removeLast();
                } else if (n == QLatin1String("value") && parent == QLatin1String("entry") && measure >= 0) {
                    if (a.value(QLatin1String("status")) == QLatin1String("BEGIN"))
                        measures[measure].begins << VoiceEntry{entryKey.toInt(), a.value(QLatin1String("chord")).toInt()};
                } else if (n == QLatin1String("head-chord")) {
                    interId = a.value(QLatin1String("id")).toInt();
                    interIsChord = true;
                    interIsHead = false;
                    chordStaff.insert(interId, a.value(QLatin1String("staff")).toInt());
                } else if (n == QLatin1String("head")) {
                    interId = a.value(QLatin1String("id")).toInt();
                    interIsHead = true;
                    interIsChord = false;
                    OmrHead h;
                    h.pitch = a.value(QLatin1String("pitch")).toDouble();
                    const QStringView shape = a.value(QLatin1String("shape"));
                    h.small = shape.contains(QLatin1String("SMALL"));
                    h.kind = shape.contains(QLatin1String("WHOLE")) ? 2 : shape.contains(QLatin1String("VOID")) ? 1 : 0;
                    h.grade = a.hasAttribute(QLatin1String("ctx-grade")) ? a.value(QLatin1String("ctx-grade")).toDouble()
                                                                        : a.value(QLatin1String("grade")).toDouble();
                    heads.insert(interId, h);
                    headStaff.insert(interId, a.value(QLatin1String("staff")).toInt());
                } else if (n == QLatin1String("bounds") && interIsHead && parent == QLatin1String("head")) {
                    heads[interId].box = QRectF(a.value(QLatin1String("x")).toDouble(), a.value(QLatin1String("y")).toDouble(),
                                                a.value(QLatin1String("w")).toDouble(), a.value(QLatin1String("h")).toDouble());
                } else if (n == QLatin1String("alter")) {
                    static const QHash<QString, int> signs{{QStringLiteral("SHARP"), 1}, {QStringLiteral("FLAT"), -1}, {QStringLiteral("NATURAL"), 0},
                                                           {QStringLiteral("DOUBLE_SHARP"), 2}, {QStringLiteral("DOUBLE_FLAT"), -2}};
                    const QString shape = a.value(QLatin1String("shape")).toString();
                    if (signs.contains(shape)) alters.insert(a.value(QLatin1String("id")).toInt(), signs.value(shape));
                } else if (n == QLatin1String("alter-head") && parent == QLatin1String("relation")) {
                    signOf.insert(relTarget, relSource);
                } else if (n == QLatin1String("relation")) {
                    relSource = a.value(QLatin1String("source")).toInt();
                    relTarget = a.value(QLatin1String("target")).toInt();
                } else if (n == QLatin1String("containment") && parent == QLatin1String("relation")) {
                    chordHeads[relSource] << relTarget;
                }
                Q_UNUSED(interIsChord);
            } else if (x.isEndElement()) {
                const QString n = x.name().toString();
                if (!path.isEmpty()) path.removeLast();
                if (n == QLatin1String("staff")) staff = -1;
                else if (n == QLatin1String("measure")) measure = -1;
                else if (n == QLatin1String("head") || n == QLatin1String("head-chord")) { interIsHead = false; interIsChord = false; }
                else if (n == QLatin1String("time-number") || n == QLatin1String("time-whole")) timeAt = -1;
                else if (n == QLatin1String("metronome")) metronome = false;
            }
        }
    }

    OmrPage page(int sheet) const {
        OmrPage p;
        p.sheet = sheet;
        p.picture = picture;
        p.heads = heads;
        p.times = times;
        p.metronomes = metronomes;
        for (const MeasureRec& m : measures) {
            OmrMeasure om;
            const auto& sysStacks = stacks.value(m.system);
            const Stack st = sysStacks.value(m.id);
            const QVector<int> sysStaves = systemStaves.value(m.system);
            double top = 1e9, bottom = -1e9;
            for (int sid : sysStaves) { top = std::min(top, staves.value(sid).top); bottom = std::max(bottom, staves.value(sid).bottom); }
            if (top < bottom) om.box = QRectF(st.span.left(), top, st.span.width(), bottom - top);
            for (const VoiceEntry& e : m.begins) {
                if (!st.slotTimes.contains(e.slot)) continue;
                const Frac quarters = st.slotTimes.value(e.slot) * Frac(4);
                // A chord's staff: its own, else its first head's (chords don't always carry one).
                int staffId = chordStaff.value(e.chord);
                if (staffId <= 0)
                    for (int h : chordHeads.value(e.chord)) if (headStaff.value(h) > 0) { staffId = headStaff.value(h); break; }
                const int staffLocal = int(sysStaves.indexOf(staffId)) + 1;
                if (staffLocal <= 0) continue;
                const QString key = QStringLiteral("%1|%2").arg(quarters.toString()).arg(staffLocal);
                for (int h : chordHeads.value(e.chord))
                    if (heads.contains(h) && !om.heads[key].contains(h)) om.heads[key] << h;
            }
            // Heads seen in the measure whose chord never starts in any voice: left out of the music.
            om.abnormal = m.abnormal;
            QSet<int> placed;
            for (const VoiceEntry& e : m.begins) placed.insert(e.chord);
            for (int c : m.chords) {
                if (placed.contains(c)) continue;
                int regular = 0;   // grace and cue notes take no time: they're never in a voice's slots
                for (int h : chordHeads.value(c)) {
                    if (!heads.contains(h) || heads.value(h).small) continue;
                    ++regular;
                    om.loose << h;
                    p.heads[h].staff = int(sysStaves.indexOf(headStaff.value(h) > 0 ? headStaff.value(h) : chordStaff.value(c))) + 1;
                    p.heads[h].accidental = alters.value(signOf.value(h), kNoAccidental);
                }
                om.unplacedHeads += regular;
            }
            p.measures << om;
        }
        return p;
    }
};
} // namespace

bool readOmrBook(const QString& path, OmrBook* out, QString* error) {
    QZipReader zip(path);
    if (!zip.isReadable()) { if (error) *error = QStringLiteral("%1 couldn't be opened").arg(QFileInfo(path).fileName()); return false; }
    OmrBook book;
    const QByteArray bookXml = zip.fileData(QStringLiteral("book.xml"));
    {
        QXmlStreamReader x(bookXml);
        while (!x.atEnd()) {
            x.readNext();
            if (x.isStartElement() && x.name() == QLatin1String("book")) { book.version = x.attributes().value(QLatin1String("software-version")).toString(); break; }
        }
    }
    // Sheets in number order: "sheet#1/sheet#1.xml", "sheet#2/sheet#2.xml"…
    QMap<int, QString> sheets;
    static const QRegularExpression re(QStringLiteral("^sheet#(\\d+)/sheet#\\1\\.xml$"));
    for (const QZipReader::FileInfo& f : zip.fileInfoList()) {
        const QRegularExpressionMatch m = re.match(f.filePath);
        if (m.hasMatch()) sheets.insert(m.captured(1).toInt(), f.filePath);
    }
    if (sheets.isEmpty()) { if (error) *error = QStringLiteral("The book has no pages"); return false; }
    for (auto it = sheets.begin(); it != sheets.end(); ++it) {
        SheetParse sp;
        sp.parse(zip.fileData(it.value()));
        book.pages << sp.page(it.key());
    }
    *out = book;
    return true;
}

int applyGeometry(Score* score, const OmrBook& book, const QVector<int>& pdfPageOfSheet) {
    if (!score) return 0;
    int matched = 0;
    // The score's measures page by page, in order, against the book's.
    // Where a letter and octave sit on each staff (its clef): letter number + staff position is the same
    // for every note of a clef. measure → staff → that sum → how many notes say so.
    QVector<QHash<int, QHash<int, int>>> clefs(score->measures.size());
    QHash<int, int> bookMeasure;  // score measure → the book's page it's on
    QHash<int, int> localIndex;   // score measure → its index on its page
    QHash<int, int> counter;
    for (int m = 0; m < score->measures.size(); ++m) localIndex.insert(m, counter[score->measures[m].page]++);
    auto pageOf = [&](int bookPage) {
        const int sheet = book.pages.value(bookPage).sheet;
        return sheet - 1 < pdfPageOfSheet.size() && sheet >= 1 ? pdfPageOfSheet.value(sheet - 1) : sheet - 1;
    };
    for (int m = 0; m < score->measures.size(); ++m) {
        Measure& meas = score->measures[m];
        if (meas.page < 0 || meas.page >= book.pages.size()) continue;
        const OmrPage& pg = book.pages[meas.page];
        const int k = localIndex.value(m);
        if (k >= pg.measures.size() || pg.picture.isEmpty()) continue;
        const OmrMeasure& om = pg.measures[k];
        const double W = pg.picture.width(), H = pg.picture.height();
        if (!om.box.isNull()) meas.box = QRectF(om.box.x() / W, om.box.y() / H, om.box.width() / W, om.box.height() / H);
        meas.unplacedHeads = om.unplacedHeads;
        // Notes of this measure by moment and staff, paired with the heads there top to bottom.
        QHash<QString, QVector<int>> groups;
        for (int i = 0; i < score->notes.size(); ++i) {
            const Note& n = score->notes[i];
            if (n.measure != m) continue;
            // Staves count from the system's top one: a grand staff is 1 (upper) and 2 (lower).
            groups[QStringLiteral("%1|%2").arg(n.offset.toString()).arg(n.staff)] << i;
        }
        for (auto it = groups.begin(); it != groups.end(); ++it) {
            QVector<int> notes = it.value();
            QVector<int> heads = om.heads.value(it.key());
            if (heads.isEmpty()) continue;
            std::sort(notes.begin(), notes.end(), [&](int a, int b) { return score->notes[a].midi > score->notes[b].midi; });
            std::sort(heads.begin(), heads.end(), [&](int a, int b) { return pg.heads.value(a).pitch < pg.heads.value(b).pitch; });
            for (int j = 0; j < notes.size() && j < heads.size(); ++j) {
                Note& n = score->notes[notes[j]];
                const OmrHead& h = pg.heads.value(heads[j]);
                n.page = pageOf(meas.page);
                n.box = QRectF(h.box.x() / W, h.box.y() / H, h.box.width() / W, h.box.height() / H);
                n.engineScore = h.grade;
                ++matched;
                if (notes.size() == heads.size()) ++clefs[m][n.staff][letterOf(n.step, n.octave) + int(std::lround(h.pitch))];
            }
        }
        bookMeasure.insert(m, meas.page);
        meas.page = pageOf(meas.page);
    }
    // The heads left out: their letter and octave by the clef of the notes around them.
    for (int m = 0; m < score->measures.size(); ++m) {
        if (!bookMeasure.contains(m)) continue;
        Measure& meas = score->measures[m];
        const OmrPage& pg = book.pages[bookMeasure.value(m)];
        const double W = pg.picture.width(), H = pg.picture.height();
        meas.loose.clear();
        for (int id : pg.measures[localIndex.value(m)].loose) {
            const OmrHead& h = pg.heads.value(id);
            if (h.staff <= 0 || h.box.isNull()) continue;
            LooseHead l;
            l.staff = h.staff;
            l.kind = h.kind;
            l.grade = h.grade;
            l.accidental = h.accidental;
            l.page = meas.page;
            l.box = QRectF(h.box.x() / W, h.box.y() / H, h.box.width() / W, h.box.height() / H);
            for (int away = 0; away < 12 && l.step.isNull(); ++away)
                for (int k : {m - away, m + away}) {
                    if (k < 0 || k >= clefs.size() || !l.step.isNull()) continue;
                    const QHash<int, int> votes = clefs[k].value(h.staff);
                    int best = 0, total = 0, sum = 0;
                    for (auto it = votes.begin(); it != votes.end(); ++it) { total += it.value(); if (it.value() > best) { best = it.value(); sum = it.key(); } }
                    if (!best) continue;
                    const int letter = sum - int(std::lround(h.pitch));
                    if (letter < 0) continue;
                    l.step = QStringLiteral("CDEFGAB").at(letter % 7);
                    l.octave = letter / 7;
                    l.sureStaff = away == 0 && best * 5 >= total * 4;
                }
            meas.loose << l;
        }
    }
    return matched;
}

} // namespace Transcribe
