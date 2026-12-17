#include "Notation.h"

#include <algorithm>
#include <vector>

namespace Notation {

namespace {
constexpr int kMaxIssues = 200;

bool isFiller(QChar c) { return c.isSpace() || c == u'|' || c == u'-'; }

class Parser {
public:
    explicit Parser(const QString& text) : t(text) {
        out.syntax.fill(Syntax::Unknown, text.size());
        // Precompute line starts for line/column lookup.
        lineStarts.push_back(0);
        for (int i = 0; i < t.size(); ++i)
            if (t[i] == u'\n') lineStarts.push_back(i + 1);
    }

    Sheet run() {
        int i = 0;
        const int n = int(t.size());
        while (i < n) {
            const QChar c = t[i];
            // Legacy "# …" comment lines are unregistered text (removed by sanitize()).
            if (atLineStart(i) && c == u'#') { i = endOfLine(i); continue; }
            if (isFiller(c)) { filler(i); ++i; continue; }
            if (c == u'[') {
                const int next = chord(i, nullptr);
                if (next < 0) mark(i, Syntax::Invalid);
                i = next < 0 ? i + 1 : next;
                continue;
            }
            if (c == u'{') { i = runGroup(i); continue; }
            if (c == u']' || c == u'}') {
                issue(Issue::Error, i, QStringLiteral("Unmatched '%1'").arg(c));
                mark(i, Syntax::Invalid);
                ++i;
                continue;
            }
            if (isNote(c)) {
                mark(i, Syntax::Note);
                Event e;
                e.steps.push_back({0, QString(c)});
                e.start = i;
                e.length = 1;
                out.noteCount += 1;
                out.events.push_back(e);
            } else {
                mark(i, Syntax::Unknown);
                unsupported(i);
            }
            ++i;
        }
        if (overflow > 0)
            out.issues.push_back({Issue::Warning, n, lineOf(n), 1, QStringLiteral("…and %1 more issues").arg(overflow)});
        runLevels();
        return out;
    }

private:
    void mark(int i, Syntax k) { out.syntax[i] = k; }
    // Whitespace, dashes and bars. Dash/bar intensity is assigned afterwards by runLevels().
    void filler(int i) {
        const QChar c = t[i];
        mark(i, c == u'-' ? Syntax::Dash1 : c == u'|' ? Syntax::Bar1 : Syntax::Space);
    }
    // Only immediately consecutive '-' (or '|') form a run; "- - -" is three runs of one.
    void runLevels() {
        const int n = int(t.size());
        for (int i = 0; i < n;) {
            const QChar c = t[i];
            if (c != u'-' && c != u'|') { ++i; continue; }
            int j = i;
            while (j < n && t[j] == c) ++j;
            const int level = std::min(j - i, 5) - 1;
            const Syntax k = Syntax(int(c == u'-' ? Syntax::Dash1 : Syntax::Bar1) + level);
            for (int x = i; x < j; ++x) out.syntax[x] = k;
            i = j;
        }
    }
    // True when only whitespace precedes position i on its line.
    bool atLineStart(int i) const {
        for (int j = i - 1; j >= 0 && t[j] != u'\n'; --j)
            if (!t[j].isSpace()) return false;
        return true;
    }
    int endOfLine(int i) const {
        const int nl = int(t.indexOf(u'\n', i));
        return nl < 0 ? int(t.size()) : nl + 1;
    }
    int lineOf(int pos) const {
        auto it = std::upper_bound(lineStarts.begin(), lineStarts.end(), pos);
        return int(it - lineStarts.begin());
    }
    void issue(Issue::Severity s, int pos, const QString& msg) {
        if (out.issues.size() >= kMaxIssues) { ++overflow; return; }
        const int line = lineOf(pos);
        out.issues.push_back({s, pos, line, pos - lineStarts[line - 1] + 1, msg});
    }
    void unsupported(int pos) {
        const QChar c = t[pos];
        const QString shown = c.isPrint() ? QString(c) : QStringLiteral("U+%1").arg(int(c.unicode()), 4, 16, QLatin1Char('0'));
        issue(Issue::Warning, pos, QStringLiteral("'%1' isn't a piano key and was skipped").arg(shown));
    }

    // Parses "[...]" starting at `open`. Appends a chord event, or (when `into` is set)
    // stores the keys there for use inside a run. Returns the index after the group,
    // or -1 when the group is malformed (the error is already reported).
    // Whitespace (including line breaks) inside a chord is ignored.
    // On failure the caller re-reads the following text, overwriting these marks.
    int chord(int open, QString* into) {
        QString keys;
        int i = open + 1;
        const int n = int(t.size());
        for (; i < n; ++i) {
            const QChar c = t[i];
            if (c == u']') break;
            if (c == u'[' || c == u'{' || c == u'}') {
                issue(Issue::Error, open, QStringLiteral("'[' isn't closed before '%1'").arg(c));
                return -1;
            }
            if (isFiller(c)) { filler(i); continue; }
            if (isNote(c)) { mark(i, Syntax::SquareNote); if (!keys.contains(c)) keys += c; }
            else { mark(i, Syntax::Unknown); unsupported(i); }
        }
        if (i >= n) {
            issue(Issue::Error, open, QStringLiteral("'[' is never closed"));
            return -1;
        }
        mark(open, Syntax::SquareDelim);
        mark(i, Syntax::SquareDelim);
        if (keys.isEmpty()) {
            issue(Issue::Warning, open, QStringLiteral("Empty chord '[]' skipped"));
            return i + 1;
        }
        if (into) {
            *into = keys;
        } else {
            Event e;
            e.steps.push_back({0, keys});
            e.start = open;
            e.length = i - open + 1;
            out.noteCount += int(keys.size());
            out.events.push_back(e);
        }
        return i + 1;
    }

    // Parses "{...}": a run of notes and chords played automatically, one trigger.
    int runGroup(int open) {
        Event e;
        e.run = true;
        e.start = open;
        int notes = 0;
        int i = open + 1;
        const int n = int(t.size());
        while (i < n) {
            const QChar c = t[i];
            if (c == u'}') break;
            if (c == u'{') {
                issue(Issue::Error, open, QStringLiteral("'{' isn't closed before another '{'"));
                mark(open, Syntax::Invalid);
                return open + 1;
            }
            if (c == u']') {
                issue(Issue::Error, i, QStringLiteral("Unmatched ']'"));
                mark(i, Syntax::Invalid);
                ++i;
                continue;
            }
            if (isFiller(c)) { filler(i); ++i; continue; }
            if (c == u'[') {
                QString keys;
                const int next = chord(i, &keys);
                if (next < 0) { mark(i, Syntax::Invalid); ++i; continue; } // error reported; keep parsing the run
                if (!keys.isEmpty()) {
                    e.steps.push_back({int(e.steps.size()), keys});
                    notes += int(keys.size());
                }
                i = next;
                continue;
            }
            if (isNote(c)) {
                mark(i, Syntax::CurlyNote);
                e.steps.push_back({int(e.steps.size()), QString(c)});
                ++notes;
            } else {
                mark(i, Syntax::Unknown);
                unsupported(i);
            }
            ++i;
        }
        if (i >= n) {
            issue(Issue::Error, open, QStringLiteral("'{' is never closed"));
            mark(open, Syntax::Invalid);
            return open + 1;
        }
        mark(open, Syntax::CurlyDelim);
        mark(i, Syntax::CurlyDelim);
        if (e.steps.isEmpty()) {
            issue(Issue::Warning, open, QStringLiteral("Empty run '{}' skipped"));
            return i + 1;
        }
        e.length = i - open + 1;
        out.noteCount += notes;
        out.events.push_back(e);
        return i + 1;
    }

    const QString& t;
    std::vector<int> lineStarts;
    Sheet out;
    int overflow = 0;
};
} // namespace

QString noteName(int pitch) {
    static const char* names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    if (pitch < 0 || pitch >= keyCount()) return {};
    return QString::fromLatin1(names[pitch % 12]) + QString::number(2 + pitch / 12);
}

QString Event::display() const {
    auto stepText = [](const Step& s) { return s.keys.size() > 1 ? QLatin1Char('[') + s.keys + QLatin1Char(']') : s.keys; };
    if (!run) return steps.isEmpty() ? QString() : stepText(steps.first());
    QString r = QStringLiteral("{");
    for (const Step& s : steps) r += stepText(s);
    return r + QLatin1Char('}');
}

int Sheet::errorCount() const {
    int n = 0;
    for (const Issue& i : issues) n += i.severity == Issue::Error;
    return n;
}

Sheet parse(const QString& text) { return Parser(text).run(); }

QString sanitize(const QString& text, int* removed) {
    const Sheet sheet = parse(text);
    QString out;
    out.reserve(text.size());
    int dropped = 0;
    for (int i = 0; i < text.size(); ++i) {
        if (sheet.syntax[i] == Syntax::Unknown && text[i] != u'\n') { ++dropped; continue; }
        out += text[i];
    }
    if (removed) *removed = dropped;
    return out;
}

int foldIntoRange(int pitch) {
    const int n = keyCount();
    while (pitch < 0) pitch += 12;
    while (pitch >= n) pitch -= 12;
    return pitch;
}

Sheet transpose(const Sheet& sheet, int semitones, int* dropped, bool keepInRange, int* folded) {
    int lost = 0, inRange = 0;
    Sheet out;
    out.issues = sheet.issues;
    out.syntax = sheet.syntax;
    for (const Event& e : sheet.events) {
        Event moved = e;
        moved.steps.clear();
        for (const Step& s : e.steps) {
            QString keys;
            for (QChar k : s.keys) {
                QChar m = keyAt(pitchOf(k) + semitones);
                if (m.isNull() && keepInRange) {
                    m = keyAt(foldIntoRange(pitchOf(k) + semitones));
                    if (!m.isNull()) ++inRange;
                }
                if (m.isNull()) { ++lost; continue; }
                if (!keys.contains(m)) keys += m;
            }
            if (!keys.isEmpty()) moved.steps.push_back({s.index, keys});
        }
        if (moved.steps.isEmpty()) continue;
        for (const Step& s : moved.steps) out.noteCount += int(s.keys.size());
        out.events.push_back(moved);
    }
    if (dropped) *dropped = lost;
    if (folded) *folded = inRange;
    return out;
}

QString transposeText(const QString& text, const Sheet& parsed, int semitones, bool keepInRange) {
    QString out = text;
    if (semitones == 0) return out;
    for (int i = 0; i < out.size() && i < parsed.syntax.size(); ++i) {
        const Syntax k = parsed.syntax[i];
        if (k != Syntax::Note && k != Syntax::SquareNote && k != Syntax::CurlyNote) continue;
        const int pitch = pitchOf(out[i]) + semitones;
        QChar moved = keyAt(pitch);
        if (moved.isNull() && keepInRange) moved = keyAt(foldIntoRange(pitch));
        out[i] = moved.isNull() ? QChar(kOutOfRange) : moved;
    }
    return out;
}

QString shiftText(const QString& text, int semitones, bool keepInRange, int* folded, int* merged, QString* error) {
    if (folded) *folded = 0;
    if (merged) *merged = 0;
    if (error) error->clear();
    if (semitones == 0) return text;
    const Sheet parsed = parse(text);
    QString out;
    out.reserve(text.size());
    int foldedCount = 0, mergedCount = 0;
    QString chord;          // keys of the [chord] being read (after the shift)
    bool inChord = false;
    for (int i = 0; i < text.size(); ++i) {
        const QChar c = text[i];
        const Syntax k = i < parsed.syntax.size() ? parsed.syntax[i] : Syntax::Unknown;
        if (k == Syntax::SquareDelim) {
            inChord = c == u'[';
            chord.clear();
            out += c;
            continue;
        }
        if ((k != Syntax::Note && k != Syntax::SquareNote && k != Syntax::CurlyNote) || !isNote(c)) {
            out += c;
            continue;
        }
        int pitch = pitchOf(c) + semitones;
        if (pitch < 0 || pitch >= keyCount()) {
            if (!keepInRange) {
                if (error) {
                    int line = 1, column = 1;
                    for (int j = 0; j < i; ++j) {
                        if (text[j] == u'\n') { ++line; column = 1; }
                        else ++column;
                    }
                    *error = QStringLiteral("%1 (%2, line %3, column %4) would be %5 the keyboard")
                                 .arg(QString(c), noteName(pitchOf(c))).arg(line).arg(column)
                                 .arg(pitch < 0 ? QStringLiteral("below") : QStringLiteral("above"));
                }
                return text;
            }
            pitch = foldIntoRange(pitch);
            ++foldedCount;
        }
        const QChar moved = keyAt(pitch);
        if (inChord && k == Syntax::SquareNote) {
            if (chord.contains(moved)) { ++mergedCount; continue; }   // the chord has it already
            chord += moved;
        }
        out += moved;
    }
    if (folded) *folded = foldedCount;
    if (merged) *merged = mergedCount;
    return out;
}

QPair<int, int> shiftRange(const QString& text) {
    const Sheet parsed = parse(text);
    int lo = keyCount(), hi = -1;
    for (int i = 0; i < text.size() && i < parsed.syntax.size(); ++i) {
        const Syntax k = parsed.syntax[i];
        if (k != Syntax::Note && k != Syntax::SquareNote && k != Syntax::CurlyNote) continue;
        const int p = pitchOf(text[i]);
        if (p < 0) continue;
        lo = std::min(lo, p);
        hi = std::max(hi, p);
    }
    if (hi < 0) return {0, 0};
    return {-lo, keyCount() - 1 - hi};
}

QString describe(const Issue& issue) {
    return QStringLiteral("Line %1, column %2: %3").arg(issue.line).arg(issue.column).arg(issue.message);
}

} // namespace Notation
