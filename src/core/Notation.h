#pragma once
#include <QPair>
#include <QString>
#include <QVector>

// Virtual piano sheet notation, parsed into trigger-sized events.
//
//   a        one note                     (one event)
//   [asd]    keys pressed together        (one event)
//   {asd}    a run: notes/chords played automatically, kRunSpacingMs apart (one event)
//   | -      bar lines and dashes are visual only, as are spaces and line breaks
//
// Keys come from the 61-key layout below (C2..C7, chromatic). Uppercase letters
// and the shifted digit symbols are the black keys and are sent with Shift.
//
// The parser is the single source of truth for what every character means: it
// produces the playable events, the problems it found, and a syntax kind for
// each character (used for coloring and for cleaning out unsupported text).
namespace Notation {

inline const QString& layout() {
    static const QString l = QStringLiteral("1!2@34$5%6^78*9(0qQwWeErtTyYuiIoOpPasSdDfgGhHjJklLzZxcCvVbBnm");
    return l;
}
inline int keyCount() { return int(layout().size()); }
inline int pitchOf(QChar c) { return int(layout().indexOf(c)); }   // -1 if not a note key
inline bool isNote(QChar c) { return pitchOf(c) >= 0; }
inline QChar keyAt(int pitch) { return pitch >= 0 && pitch < keyCount() ? layout().at(pitch) : QChar(); }
// Musical name of a layout position: 0 -> "C2", 1 -> "C#2", 60 -> "C7".
QString noteName(int pitch);
inline bool isSharp(int pitch) { const int n = ((pitch % 12) + 12) % 12; return n == 1 || n == 3 || n == 6 || n == 8 || n == 10; }
inline bool needsShift(QChar c) { return c.isUpper() || QStringLiteral("!@$%^*(").contains(c); }
inline bool isDelimiter(QChar c) { return c == u'[' || c == u']' || c == u'{' || c == u'}' || c == u'-' || c == u'|'; }
// Characters a sheet may contain. Everything else is unregistered and gets removed.
inline bool isRegistered(QChar c) { return isNote(c) || isDelimiter(c) || c.isSpace(); }

constexpr int kRunSpacingMs = 100; // spacing of notes inside {...}

// What each character of a sheet is. Dash/Bar carry their run length (1–5, capped).
enum class Syntax : quint8 {
    Space, Note,
    SquareDelim, SquareNote,   // [ ]  and the keys inside
    CurlyDelim, CurlyNote,     // { }  and the keys inside
    Dash1, Dash2, Dash3, Dash4, Dash5,
    Bar1, Bar2, Bar3, Bar4, Bar5,
    Unknown,                   // unregistered: removed by sanitize()
    Invalid,                   // a registered bracket used wrongly (unmatched / unclosed)
};

struct Step {
    int index = 0;  // position inside a run (delay = index * kRunSpacingMs)
    QString keys;   // keys pressed together
};

struct Event {
    QVector<Step> steps;
    bool run = false;
    int start = 0;   // source span, for highlighting
    int length = 0;
    QString display() const;
};

struct Issue {
    enum Severity { Warning, Error };
    Severity severity = Warning;
    int position = 0;
    int line = 1;
    int column = 1;
    QString message;
};

struct Sheet {
    QVector<Event> events;
    QVector<Issue> issues;
    QVector<Syntax> syntax;   // one entry per character of the source text
    int noteCount = 0;
    int errorCount() const;
    int warningCount() const { return int(issues.size()) - errorCount(); }
    bool playable() const { return !events.isEmpty() && errorCount() == 0; }
};

Sheet parse(const QString& text);

// Removes unregistered characters (and legacy "# …" comment lines) while keeping
// every note, delimiter, space and line break exactly where it was.
QString sanitize(const QString& text, int* removed = nullptr);

// Shifts every note by `semitones`. A note that leaves the 61-key range is moved by whole
// octaves back into it with keepInRange (counted in `folded`; a chord key that lands on one
// already in the chord is played once), else it's dropped (counted in `dropped`) and events
// left empty are removed. Notes in range are never affected; the order never changes.
Sheet transpose(const Sheet& sheet, int semitones, int* dropped = nullptr, bool keepInRange = false, int* folded = nullptr);
// The pitch moved by octaves into 0..keyCount()-1.
int foldIntoRange(int pitch);

// The text as it will actually be played: every note shifted by `semitones`, one
// character for one (so event spans and syntax still line up). A note pushed past
// either end of the 61-key range becomes kOutOfRange.
constexpr char16_t kOutOfRange = 0x00B7;   // '·' (middle dot)
QString transposeText(const QString& text, const Sheet& parsed, int semitones, bool keepInRange = false);

// The whole sheet moved by `semitones` (Transpose and Octave in the editors): every note key
// changes, one character for one, so brackets, runs, spacing, dashes, bar lines and line breaks
// stay exactly as they were. A note pushed past either end of the 61 keys moves by octaves back
// into range with keepInRange (counted in `folded`; a key that then lands on one its [chord]
// already has is played once — left out, counted in `merged`). Without keepInRange nothing
// changes: the text is returned as it was and `error` names the first note that won't fit.
QString shiftText(const QString& text, int semitones, bool keepInRange, int* folded = nullptr, int* merged = nullptr,
                  QString* error = nullptr);
// How far the sheet can move with every note staying on the keyboard: the most semitones down
// (≤ 0) and up (≥ 0). (0, 0) when it has no notes, or when a note is at both ends.
QPair<int, int> shiftRange(const QString& text);

QString describe(const Issue& issue); // "Line 3, column 7: …"

} // namespace Notation
