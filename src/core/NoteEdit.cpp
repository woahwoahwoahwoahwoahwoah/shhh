#include "NoteEdit.h"
#include "Notation.h"
#include "Preferences.h"
#include "Timing.h"

#include <QJsonArray>
#include <QSet>
#include <algorithm>

namespace NoteEdit {
namespace {

struct Op { int pos = 0; int removeLen = 0; QString insert; };

QString applyOps(QString text, QVector<Op> ops) {
    std::sort(ops.begin(), ops.end(), [](const Op& a, const Op& b) { return a.pos > b.pos; });
    for (const Op& o : ops) text.replace(o.pos, o.removeLen, o.insert);
    return text;
}

// Where an old text position ends up, or -1 if it was removed.
int mapPos(const QVector<Op>& ops, int pos) {
    int delta = 0;
    for (const Op& o : ops) {
        if (pos >= o.pos && pos < o.pos + o.removeLen) return -1;
        if (o.pos < pos || (o.pos == pos && o.removeLen == 0)) delta += int(o.insert.size()) - (o.pos < pos ? o.removeLen : 0);
    }
    return pos + delta;
}

// Old event index → new event index, by where each event's text went.
QVector<int> mapEvents(const Notation::Sheet& before, const Notation::Sheet& after, const QVector<Op>& ops) {
    QHash<int, int> byStart;
    for (int j = 0; j < after.events.size(); ++j) byStart.insert(after.events[j].start, j);
    QVector<int> map;
    for (const auto& e : before.events) {
        const int p = mapPos(ops, e.start);
        map << (p < 0 ? -1 : byStart.value(p, -1));
    }
    return map;
}

// The events as played, the way every player builds them (notes out of range kept or not).
Notation::Sheet transposed(const Notation::Sheet& parsed, int shift) {
    return Notation::transpose(parsed, shift, nullptr, Preferences::instance().keepInRange());
}
Notation::Sheet played(const QString& text, int shift) { return transposed(Notation::parse(text), shift); }

bool isBlank(QChar c) { return c == u' ' || c == u'\t'; }

// Fills in the maps and checks that only the intended notes changed.
void finish(Result& r, const QVector<Op>& ops, int expectRemoved, int expectAdded) {
    const Notation::Sheet oldParsed = Notation::parse(r.oldText), newParsed = Notation::parse(r.text);
    const Notation::Sheet oldPlayed = transposed(oldParsed, r.shift), newPlayed = transposed(newParsed, r.shift);
    r.map = mapEvents(oldPlayed, newPlayed, ops);
    r.parsedMap = mapEvents(oldParsed, newParsed, ops);
    QSet<int> kept;
    for (int j : r.parsedMap) if (j >= 0) kept.insert(j);
    for (int j = 0; j < newParsed.events.size(); ++j) if (!kept.contains(j)) r.parsedNew << j;
    const int removed = int(std::count(r.parsedMap.begin(), r.parsedMap.end(), -1));
    if (newParsed.errorCount() > oldParsed.errorCount()) { r.error = QStringLiteral("That would make the notation invalid"); return; }
    if (removed != expectRemoved || int(r.parsedNew.size()) != expectAdded
        || newParsed.events.size() != oldParsed.events.size() - expectRemoved + expectAdded) {
        r.error = QStringLiteral("That edit would change other notes too, so it wasn't made");
        return;
    }
    // Every note that stays must read exactly as before.
    for (int i = 0; i < oldParsed.events.size(); ++i) {
        const int j = r.parsedMap[i];
        if (j < 0) continue;
        const auto& a = oldParsed.events[i];
        const auto& b = newParsed.events[j];
        if (r.oldText.mid(a.start, a.length) != r.text.mid(b.start, b.length)) {
            r.error = QStringLiteral("That edit would change other notes too, so it wasn't made");
            return;
        }
    }
    QSet<int> keptPlayed;
    for (int j : r.map) if (j >= 0) keptPlayed.insert(j);
    for (int j = 0; j < newPlayed.events.size(); ++j)
        if (!keptPlayed.contains(j)) { if (r.firstNew < 0) r.firstNew = j; ++r.added; }
    r.ok = true;
}
} // namespace

Result remove(const QString& text, int shift, const QVector<int>& indices) {
    Result r;
    r.oldText = text;
    r.shift = shift;
    const Notation::Sheet sheet = played(text, shift);
    QVector<int> idx = indices;
    std::sort(idx.begin(), idx.end());
    idx.erase(std::unique(idx.begin(), idx.end()), idx.end());
    if (idx.isEmpty()) { r.error = QStringLiteral("Select the notes to delete"); return r; }
    QVector<QPair<int, int>> ranges;
    for (int i : idx) {
        if (i < 0 || i >= sheet.events.size()) { r.error = QStringLiteral("That note no longer exists"); return r; }
        const auto& e = sheet.events[i];
        int a = e.start, b = e.start + e.length;
        // Take the spaces after the note with it (or, at the end of a line, the ones before).
        int t = b;
        while (t < text.size() && isBlank(text[t])) ++t;
        if (t > b) b = t;
        else while (a > 0 && isBlank(text[a - 1])) --a;
        ranges.push_back({a, b});
    }
    std::sort(ranges.begin(), ranges.end());
    QVector<QPair<int, int>> merged;
    for (const auto& rg : ranges) {
        if (!merged.isEmpty() && rg.first <= merged.last().second) merged.last().second = std::max(merged.last().second, rg.second);
        else merged.push_back(rg);
    }
    // A removal that ends a line (or the sheet) takes the spaces before it too, so no
    // trailing spaces are left behind.
    for (auto& rg : merged) {
        if (rg.second < text.size() && text[rg.second] != u'\n') continue;
        while (rg.first > 0 && isBlank(text[rg.first - 1])) --rg.first;
    }
    QVector<Op> ops;
    for (const auto& rg : merged) ops.push_back({rg.first, rg.second - rg.first, {}});
    r.text = applyOps(text, ops);
    // Count the notation's own notes being removed (a note dropped by transposition can't be selected).
    const Notation::Sheet parsed = Notation::parse(text);
    int parsedRemoved = 0;
    for (const auto& e : parsed.events) if (mapPos(ops, e.start) < 0) ++parsedRemoved;
    finish(r, ops, parsedRemoved, 0);
    if (r.ok && int(std::count(r.map.begin(), r.map.end(), -1)) != idx.size()) {
        r.ok = false;
        r.error = QStringLiteral("That edit would change other notes too, so it wasn't made");
    }
    return r;
}

Result insert(const QString& text, int shift, int after, const QString& notation) {
    Result r;
    r.oldText = text;
    r.shift = shift;
    const QString clean = Notation::sanitize(notation).simplified();
    const Notation::Sheet add = Notation::parse(clean);
    if (clean.isEmpty() || add.events.isEmpty()) { r.error = QStringLiteral("Type the notes to insert, e.g. a or [tu]"); return r; }
    if (add.errorCount()) { r.error = Notation::describe(add.issues.first()).replace(QStringLiteral("Line 1, column"), QStringLiteral("Column")); return r; }
    const Notation::Sheet sheet = played(text, shift);
    if (after < -1 || after >= sheet.events.size()) { r.error = QStringLiteral("That note no longer exists"); return r; }
    Op op;
    if (sheet.events.isEmpty()) {
        op.pos = int(text.size());
        op.insert = text.isEmpty() || text.endsWith(u'\n') || text.endsWith(u' ') ? clean : QStringLiteral(" ") + clean;
    } else if (after < 0) {
        op.pos = sheet.events.first().start;
        op.insert = clean + QStringLiteral(" ");
    } else {
        const auto& e = sheet.events[after];
        op.pos = e.start + e.length;
        op.insert = QStringLiteral(" ") + clean;
    }
    r.text = applyOps(text, {op});
    finish(r, {op}, 0, int(add.events.size()));
    return r;
}

namespace {
QString keysOf(const Notation::Event& e) {
    QString keys;
    for (const auto& st : e.steps) keys += st.keys;
    return keys;
}

// How long each key of a note lasts (µs), in the order they're written: its own, or the note's.
QVector<double> lengthsOf(const QJsonObject& ev, int keys) {
    const QJsonArray own = ev.value("l").toArray();
    QVector<double> out;
    for (int k = 0; k < keys; ++k)
        out << (own.size() == keys ? own[k].toDouble() : ev.value("h").toDouble() > 0 ? ev.value("h").toDouble() : ev.value("d").toDouble());
    return out;
}

// A note that got other keys keeps its place and length; what its file says of single keys (when
// each starts, how long it lasts) goes with the keys that are still there. `from`: the notes it
// was made of, each with its keys and timing.
QJsonObject rekeyed(const QVector<QPair<QString, QJsonObject>>& from, const Notation::Event& now) {
    QJsonObject ev = from.first().second;
    const QString keys = keysOf(now);
    const bool one = from.size() == 1;
    const bool wasRun = ev.contains("h");
    const double whole = ev.value("d").toDouble(), usual = wasRun ? ev.value("h").toDouble() : whole;
    QHash<QChar, double> length, offset;
    bool known = false;
    for (const auto& [was, timed] : from) {
        const QJsonArray o = timed.value("o").toArray();
        const QVector<double> l = lengthsOf(timed, int(was.size()));
        known |= !one || timed.contains("l");
        for (int k = 0; k < was.size(); ++k) {
            length[was[k]] = std::max(length.value(was[k]), l[k]);
            if (one && o.size() == was.size() && !offset.contains(was[k])) offset.insert(was[k], o[k].toDouble());
        }
    }
    // Nothing known of single keys; or other keys altogether, as many as before: each in its place.
    if (!known) return ev;
    if (one && wasRun == now.run && from.first().first.size() == keys.size()
        && std::none_of(keys.cbegin(), keys.cend(), [&](QChar c) { return length.contains(c); })) return ev;
    ev.remove("l");
    ev.remove("o");
    ev.remove("h");
    // A chord made a group, or the other way around: its keys don't start when they did.
    bool spread = !offset.isEmpty() && now.run == wasRun;
    QJsonArray offsets, lengths;
    double longest = 0;
    for (const QChar c : keys) {
        spread &= !now.run || offset.contains(c);   // a key the group didn't have: it has no time in it
        offsets.append(offset.value(c, 0.0));
        const double l = length.value(c, usual);
        longest = std::max(longest, l);
        lengths.append(l);
    }
    if (keys.size() > 1 && spread) ev["o"] = offsets;
    if (keys.size() == 1) { ev["d"] = longest; return ev; }
    if (!one) ev["d"] = std::max(whole, longest);
    if (now.run) ev["h"] = longest;
    ev["l"] = lengths;
    return ev;
}
} // namespace

QJsonObject remapTiming(const QJsonObject& timing, const Result& r) {
    if (timing.isEmpty()) return timing;
    const Notation::Sheet oldParsed = Notation::parse(r.oldText);
    if (!Timing::sourceFor(timing, r.oldText, int(oldParsed.events.size())).valid) return timing;   // already out of date
    if (r.reorder) {
        // Notes moved: the file's timing stays with the places in the music, not the notes that moved.
        QJsonObject t = timing;
        t["textHash"] = Timing::textHash(r.text);
        return t;
    }
    const QJsonArray old = timing.value("events").toArray();
    const int newCount = int(oldParsed.events.size()) - int(std::count(r.parsedMap.begin(), r.parsedMap.end(), -1)) + int(r.parsedNew.size());
    QVector<QJsonObject> out(newCount);
    QVector<bool> filled(newCount, false);
    const Notation::Sheet newParsed = Notation::parse(r.text);
    for (int i = 0; i < r.parsedMap.size(); ++i)
        if (const int j = r.parsedMap[i]; j >= 0 && j < newCount) {
            out[j] = old[i].toObject();
            filled[j] = true;
            if (i >= oldParsed.events.size() || j >= newParsed.events.size()) continue;
            const Notation::Event& was = oldParsed.events[i];
            const Notation::Event& now = newParsed.events[j];
            if (r.shifted) {   // the same keys, higher or lower (two that became one key: it sounds once)
                if (keysOf(was).size() != keysOf(now).size()) { out[j].remove("l"); out[j].remove("o"); }
                continue;
            }
            QVector<QPair<QString, QJsonObject>> from{{keysOf(was), out[j]}};
            if (i == r.joinedFrom)
                for (int k = i + 1; k <= r.joinedTo && k < oldParsed.events.size(); ++k) from << qMakePair(keysOf(oldParsed.events[k]), old[k].toObject());
            if (from.size() == 1 && was.run == now.run && keysOf(was) == keysOf(now)) continue;   // the same note
            out[j] = rekeyed(from, now);
        }
    // New notes share the time between their neighbors (after the last note: 300 ms apart;
    // before the first: everything else moves later to make room).
    constexpr double kGapUs = 300000.0;
    int j = 0;
    while (j < newCount) {
        if (filled[j]) { ++j; continue; }
        int k = j;
        while (k < newCount && !filled[k]) ++k;   // [j, k) are new
        const int n = k - j;
        if (j == 0 && k < newCount) {
            for (int m = k; m < newCount; ++m) out[m]["t"] = out[m].value("t").toDouble() + kGapUs * n;
        }
        const double prevT = j > 0 ? out[j - 1].value("t").toDouble() : 0.0;
        const double nextT = k < newCount ? out[k].value("t").toDouble() : -1.0;
        const int vel = j > 0 ? out[j - 1].value("v").toInt(80) : k < newCount ? out[k].value("v").toInt(80) : 80;
        for (int m = 0; m < n; ++m) {
            double t, slot;
            if (j == 0) { t = kGapUs * m; slot = kGapUs; }
            else if (nextT >= 0) { slot = (nextT - prevT) / (n + 1); t = prevT + slot * (m + 1); }
            else { slot = kGapUs; t = prevT + kGapUs * (m + 1); }
            out[j + m] = QJsonObject{{"t", t}, {"d", std::max(1000.0, std::min(250000.0, slot))}, {"v", vel}};
            filled[j + m] = true;
        }
        j = k;
    }
    QJsonArray events;
    for (const auto& o : out) events.append(o);
    QJsonObject t = timing;
    t["events"] = events;
    t["textHash"] = Timing::textHash(r.text);
    return t;
}

DelayProfile remapProfile(const DelayProfile& p, const QStringList& oldIds, const QStringList& newIds, const QVector<int>& map) {
    DelayProfile out = p;
    out.notes.clear();
    const QSet<QString> mine(oldIds.begin(), oldIds.end());
    for (auto it = p.notes.begin(); it != p.notes.end(); ++it)
        if (!mine.contains(it.key())) out.notes.insert(it.key(), it.value());   // settings for notes of other sheets stay
    for (int i = 0; i < oldIds.size() && i < map.size(); ++i) {
        const auto it = p.notes.constFind(oldIds[i]);
        if (it == p.notes.constEnd() || map[i] < 0 || map[i] >= newIds.size()) continue;
        out.notes.insert(newIds[map[i]], it.value());
    }
    return out;
}

int mapForward(const QVector<int>& map, int index, int newTotal) {
    for (int i = std::max(0, index); i < map.size(); ++i)
        if (map[i] >= 0) return map[i];
    return newTotal;
}

namespace {
int mapBackward(const QVector<int>& map, int index) {
    for (int i = std::min(index, int(map.size()) - 1); i >= 0; --i)
        if (map[i] >= 0) return map[i];
    return -1;
}
} // namespace

SheetState remapState(const SheetState& s, const QStringList& newIds, const QVector<int>& map) {
    SheetState out = s;
    const int total = int(newIds.size());
    out.bookmarks.clear();
    for (Bookmark b : s.bookmarks) {
        if (b.index < 0 || b.index >= map.size() || map[b.index] < 0) continue;   // its note was deleted
        b.index = map[b.index];
        b.noteId = newIds.value(b.index);
        out.bookmarks << b;
    }
    out.loops.clear();
    for (SavedLoop l : s.loops) {
        const int first = mapForward(map, l.first, total), last = mapBackward(map, l.last);
        if (first >= total || last < first) continue;
        l.first = first;
        l.last = last;
        out.loops << l;
    }
    out.labels.clear();
    for (NoteLabel l : s.labels) {
        const bool section = !l.endNoteId.isEmpty() && l.endIndex >= l.index;
        int first = l.index >= 0 && l.index < map.size() ? map[l.index] : -1;
        if (section) {
            first = mapForward(map, l.index, total);
            const int last = mapBackward(map, l.endIndex);
            if (first >= total || last < first) continue;
            l.endIndex = last;
            l.endNoteId = newIds.value(last);
        }
        if (first < 0 || first >= total) continue;
        l.index = first;
        l.noteId = newIds.value(first);
        out.labels << l;
    }
    out.lastPosition = s.lastPosition > 0 ? std::min(mapForward(map, s.lastPosition, total), total) : 0;
    if (out.lastPosition >= total) out.lastPosition = 0;
    return out;
}

// ----------------------------------------------------------------- pitch, replace
QStringList idsFor(const QString& text, int shift) {
    const Notation::Sheet s = played(text, shift);
    return Timing::noteIds(text, s);
}

Result transposeNotes(const QString& text, int shift, const QVector<int>& indices, int semitones) {
    Result r;
    r.oldText = text;
    r.shift = shift;
    const Notation::Sheet sheet = played(text, shift);
    if (indices.isEmpty() || semitones == 0) { r.error = QStringLiteral("Select the notes to move up or down"); return r; }
    QString out = text;
    for (int i : indices) {
        if (i < 0 || i >= sheet.events.size()) { r.error = QStringLiteral("That note no longer exists"); return r; }
        const auto& e = sheet.events[i];
        for (int k = e.start; k < e.start + e.length; ++k) {
            const int p = Notation::pitchOf(text[k]);
            if (p < 0) continue;
            const int np = p + semitones;
            if (np < 0 || np >= Notation::keyCount()) { r.error = QStringLiteral("That would go past the end of the keyboard"); return r; }
            out[k] = Notation::keyAt(np);
        }
    }
    r.text = out;
    const Notation::Sheet a = Notation::parse(text), b = Notation::parse(out);
    if (a.events.size() != b.events.size() || b.errorCount() > a.errorCount()) { r.error = QStringLiteral("That would make the notation invalid"); return r; }
    for (int i = 0; i < a.events.size(); ++i) r.parsedMap << i;
    r.shifted = true;
    const Notation::Sheet pb = played(out, shift);
    if (pb.events.size() != sheet.events.size()) { r.error = QStringLiteral("That would move notes past the keyboard at this transposition"); return r; }
    for (int i = 0; i < sheet.events.size(); ++i) r.map << i;
    r.ok = true;
    return r;
}

Result shiftSheet(const QString& text, int shift, int semitones, bool keepInRange, int* folded, int* merged) {
    Result r;
    r.oldText = text;
    r.shift = shift;
    if (folded) *folded = 0;
    if (merged) *merged = 0;
    if (semitones == 0) { r.error = QStringLiteral("Choose how far to move the sheet"); return r; }
    QString why;
    int f = 0, m = 0;
    r.text = Notation::shiftText(text, semitones, keepInRange, &f, &m, &why);
    if (!why.isEmpty()) {
        r.error = QStringLiteral("Can't move the sheet %1 %2: %3. Keep transposed notes in range (Settings › Playback) moves such notes "
                                 "by octaves instead")
                      .arg(std::abs(semitones) % 12 == 0 ? QStringLiteral("%1 octave%2").arg(std::abs(semitones) / 12).arg(std::abs(semitones) == 12 ? "" : "s")
                                                         : QStringLiteral("%1 semitone%2").arg(std::abs(semitones)).arg(std::abs(semitones) == 1 ? "" : "s"),
                           semitones > 0 ? QStringLiteral("up") : QStringLiteral("down"), why);
        return r;
    }
    const Notation::Sheet a = Notation::parse(text), b = Notation::parse(r.text);
    if (a.events.size() != b.events.size() || b.errorCount() > a.errorCount()) { r.error = QStringLiteral("That would make the notation invalid"); return r; }
    for (int i = 0; i < a.events.size(); ++i) r.parsedMap << i;
    r.shifted = true;
    const Notation::Sheet before = played(text, shift), after = played(r.text, shift);
    if (before.events.size() != after.events.size()) {
        r.error = QStringLiteral("That would move notes past the keyboard at this Transpose and Octave — set them back to 0 first");
        return r;
    }
    for (int i = 0; i < before.events.size(); ++i) r.map << i;
    if (folded) *folded = f;
    if (merged) *merged = m;
    r.ok = true;
    return r;
}

namespace {
// One note's keys as written in the sheet (untransposed), per step.
QVector<QString> stepsOf(const QString& text, const Notation::Event& played, const Notation::Sheet& parsed) {
    // The played event keeps the span of the written one: read the keys from the notation.
    for (const auto& e : parsed.events)
        if (e.start == played.start) {
            QVector<QString> out;
            for (const auto& st : e.steps) out << st.keys;
            return out;
        }
    Q_UNUSED(text);
    return {};
}

QString stepText(const QString& keys) { return keys.size() > 1 ? QStringLiteral("[") + keys + QStringLiteral("]") : keys; }

// Sorted, unique, and next to each other.
bool consecutive(QVector<int>& idx, int total, QString* error) {
    std::sort(idx.begin(), idx.end());
    idx.erase(std::unique(idx.begin(), idx.end()), idx.end());
    if (idx.size() < 2) { *error = QStringLiteral("Select two or more notes next to each other"); return false; }
    if (idx.first() < 0 || idx.last() >= total) { *error = QStringLiteral("That note no longer exists"); return false; }
    if (idx.last() - idx.first() + 1 != idx.size()) { *error = QStringLiteral("Only notes next to each other can be combined"); return false; }
    return true;
}

// Replaces notes first..last (one span of text) with one note: it takes the first one's place.
Result replaceSpan(const QString& text, int shift, int first, int last, const QString& notation, const Notation::Sheet& sheet) {
    Result r;
    r.oldText = text;
    r.shift = shift;
    const Op op{sheet.events[first].start, sheet.events[last].start + sheet.events[last].length - sheet.events[first].start, notation};
    r.text = applyOps(text, {op});
    const Notation::Sheet parsed = Notation::parse(text);
    int parsedIn = 0;
    for (const auto& e : parsed.events) parsedIn += e.start >= op.pos && e.start < op.pos + op.removeLen;
    const int addedParsed = int(Notation::parse(notation).events.size());
    finish(r, {op}, parsedIn, addedParsed);
    if (!r.ok) return r;
    // The new note(s) take the place of the first one replaced: its settings and timing stay with it.
    const int firstOld = r.parsedMap.indexOf(-1);
    r.joinedFrom = firstOld;
    r.joinedTo = firstOld + parsedIn - 1;
    if (r.firstNew >= 0) r.map[first] = r.firstNew;
    if (firstOld >= 0 && !r.parsedNew.isEmpty()) r.parsedMap[firstOld] = r.parsedNew.first();
    if (!r.parsedNew.isEmpty()) r.parsedNew.removeFirst();
    r.added = std::max(0, r.added - 1);
    if (r.added == 0) r.firstNew = -1;
    else ++r.firstNew;   // the others are new notes, after it
    return r;
}
} // namespace

QString combined(const QString& text, int shift, const QVector<int>& indices, Group kind) {
    const Notation::Sheet sheet = played(text, shift);
    QVector<int> idx = indices;
    QString err;
    if (!consecutive(idx, int(sheet.events.size()), &err)) return {};
    const Notation::Sheet parsed = Notation::parse(text);
    QString out;
    if (kind == Group::Chord) {
        for (int i : idx)
            for (const QString& keys : stepsOf(text, sheet.events[i], parsed))
                for (QChar c : keys) if (!out.contains(c)) out += c;
        return out.size() > 1 ? QStringLiteral("[") + out + QStringLiteral("]") : out;
    }
    for (int i : idx)
        for (const QString& keys : stepsOf(text, sheet.events[i], parsed)) out += stepText(keys);
    return QStringLiteral("{") + out + QStringLiteral("}");
}

Result combine(const QString& text, int shift, const QVector<int>& indices, Group kind) {
    Result r;
    r.oldText = text;
    r.shift = shift;
    const Notation::Sheet sheet = played(text, shift);
    QVector<int> idx = indices;
    if (!consecutive(idx, int(sheet.events.size()), &r.error)) return r;
    const QString notation = combined(text, shift, idx, kind);
    if (notation.isEmpty()) { r.error = QStringLiteral("Those notes can't be combined"); return r; }
    return replaceSpan(text, shift, idx.first(), idx.last(), notation, sheet);
}

Result split(const QString& text, int shift, int index) {
    Result r;
    r.oldText = text;
    r.shift = shift;
    const Notation::Sheet sheet = played(text, shift);
    if (index < 0 || index >= sheet.events.size()) { r.error = QStringLiteral("That note no longer exists"); return r; }
    const auto& e = sheet.events[index];
    const QVector<QString> steps = stepsOf(text, e, Notation::parse(text));
    QStringList parts;
    if (e.run) {
        for (const QString& keys : steps) parts << stepText(keys);
    } else {
        for (const QString& keys : steps) for (QChar c : keys) parts << QString(c);
    }
    if (parts.size() < 2) { r.error = QStringLiteral("Only a chord or a run of two or more notes can be split"); return r; }
    return replaceSpan(text, shift, index, index, parts.join(QLatin1Char(' ')), sheet);
}

Result convert(const QString& text, int shift, int index, Group kind) {
    Result r;
    r.oldText = text;
    r.shift = shift;
    const Notation::Sheet sheet = played(text, shift);
    if (index < 0 || index >= sheet.events.size()) { r.error = QStringLiteral("That note no longer exists"); return r; }
    const auto& e = sheet.events[index];
    const QVector<QString> steps = stepsOf(text, e, Notation::parse(text));
    QString keys;
    for (const QString& s : steps) for (QChar c : s) if (!keys.contains(c)) keys += c;
    if (keys.size() < 2) { r.error = QStringLiteral("A single key is neither a chord nor a run"); return r; }
    if ((kind == Group::Run) == e.run) {
        r.error = kind == Group::Run ? QStringLiteral("That's a run already") : QStringLiteral("That's a chord already");
        return r;
    }
    QString notation;
    if (kind == Group::Run) {
        // Every key of the chord, one after another: lowest first, as a rolled chord sounds.
        QString sorted = keys;
        std::sort(sorted.begin(), sorted.end(), [](QChar a, QChar b) { return Notation::pitchOf(a) < Notation::pitchOf(b); });
        notation = QStringLiteral("{") + sorted + QStringLiteral("}");
    } else {
        notation = QStringLiteral("[") + keys + QStringLiteral("]");
    }
    return replace(text, shift, index, notation);
}

Result move(const QString& text, int shift, int first, int last, int before) {
    Result r;
    r.oldText = text;
    r.shift = shift;
    const Notation::Sheet sheet = played(text, shift);
    const int total = int(sheet.events.size());
    if (first > last) std::swap(first, last);
    if (first < 0 || last >= total || before < 0 || before > total) { r.error = QStringLiteral("That note no longer exists"); return r; }
    if (before >= first && before <= last + 1) { r.error = QStringLiteral("Those notes are there already"); return r; }
    const int a = sheet.events[first].start, b = sheet.events[last].start + sheet.events[last].length;
    const QString block = text.mid(a, b - a);
    // Out of its place, with the spaces after it (or, at the end of a line, the ones before).
    int from = a, to = b;
    while (to < text.size() && isBlank(text[to])) ++to;
    if (to == b) while (from > 0 && isBlank(text[from - 1])) --from;
    // A block that was a whole line takes its line break along: no empty line is left behind.
    if (to < text.size() && text[to] == u'\n' && (from == 0 || text[from - 1] == u'\n')) ++to;
    // Into its new place: before a note, or after the last one.
    Op put;
    if (before < total) {
        put = {sheet.events[before].start, 0, block + QStringLiteral(" ")};
    } else {
        const auto& lastEvent = sheet.events[total - 1];
        put = {lastEvent.start + lastEvent.length, 0, QStringLiteral(" ") + block};
    }
    const QVector<Op> ops{{from, to - from, {}}, put};
    r.text = applyOps(text, ops);
    // Where each note went: the others keep their order, the block lands where it was put.
    auto order = [&](const Notation::Sheet& s) {
        QVector<int> rest, moved;
        int insertAt = -1;
        for (int i = 0; i < s.events.size(); ++i) {
            const int start = s.events[i].start;
            if (start >= a && start < b) { moved << i; continue; }
            if (insertAt < 0 && start >= put.pos && before < total) insertAt = int(rest.size());
            rest << i;
        }
        if (insertAt < 0) insertAt = int(rest.size());
        QVector<int> map(s.events.size(), -1);
        QVector<int> sequence = rest.mid(0, insertAt) + moved + rest.mid(insertAt);
        for (int n = 0; n < sequence.size(); ++n) map[sequence[n]] = n;
        return map;
    };
    const Notation::Sheet oldParsed = Notation::parse(text), newParsed = Notation::parse(r.text);
    const Notation::Sheet newPlayed = played(r.text, shift);
    r.map = order(sheet);
    r.parsedMap = order(oldParsed);
    // Check: the same notes, each reading exactly as before, in their new order.
    if (newParsed.events.size() != oldParsed.events.size() || newPlayed.events.size() != sheet.events.size()
        || newParsed.errorCount() > oldParsed.errorCount()) {
        r.error = QStringLiteral("That move would change the notes, so it wasn't made");
        return r;
    }
    for (int i = 0; i < oldParsed.events.size(); ++i) {
        const auto& x = oldParsed.events[i];
        const auto& y = newParsed.events[r.parsedMap[i]];
        if (text.mid(x.start, x.length) != r.text.mid(y.start, y.length)) {
            r.error = QStringLiteral("That move would change the notes, so it wasn't made");
            return r;
        }
    }
    r.reorder = true;
    r.ok = true;
    return r;
}

Result replace(const QString& text, int shift, int index, const QString& notation) {
    Result r;
    r.oldText = text;
    r.shift = shift;
    const QString clean = Notation::sanitize(notation).simplified();
    const Notation::Sheet add = Notation::parse(clean);
    if (add.events.size() != 1 || add.errorCount()) {
        r.error = add.errorCount() ? Notation::describe(add.issues.first()).replace(QStringLiteral("Line 1, column"), QStringLiteral("Column"))
                                   : QStringLiteral("Type one note, chord or run, e.g. a, [tu] or {asd}");
        return r;
    }
    const Notation::Sheet sheet = played(text, shift);
    if (index < 0 || index >= sheet.events.size()) { r.error = QStringLiteral("That note no longer exists"); return r; }
    const auto& e = sheet.events[index];
    if (text.mid(e.start, e.length) == clean) { r.error = QStringLiteral("That's the note already"); return r; }
    const Op op{e.start, e.length, clean};
    r.text = applyOps(text, {op});
    finish(r, {op}, 1, 1);
    if (!r.ok) return r;
    // The new notation takes the note's place: its settings and timing stay with it.
    const int oldParsed = int(r.parsedMap.indexOf(-1));
    if (r.firstNew >= 0) r.map[index] = r.firstNew;
    if (oldParsed >= 0 && !r.parsedNew.isEmpty()) r.parsedMap[oldParsed] = r.parsedNew.first();
    r.parsedNew.clear();
    r.added = 0;
    return r;
}

} // namespace NoteEdit
