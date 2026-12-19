#pragma once
#include <QPair>
#include <QString>
#include <QVector>

namespace Notation {

inline const QString& layout() {
    static const QString l = QStringLiteral("1!2@34$5%6^78*9(0qQwWeErtTyYuiIoOpPasSdDfgGhHjJklLzZxcCvVbBnm");
    return l;
}
inline int keyCount() { return int(layout().size()); }
inline int pitchOf(QChar c) { return int(layout().indexOf(c)); }
inline bool isNote(QChar c) { return pitchOf(c) >= 0; }
constexpr int kMidiOffset = 36;
constexpr int kPianoLowest = 21, kPianoHighest = 108;
inline int foldMidi(int note, int lowest, int highest) {
    while (note < lowest) note += 12;
    while (note > highest) note -= 12;
    return note;
}
inline QChar keyAt(int pitch) { return pitch >= 0 && pitch < keyCount() ? layout().at(pitch) : QChar(); }
inline int outputNote(int truePitch, int keyNote, bool fullKeyboard, bool smart) {
    const int lowest = fullKeyboard ? kPianoLowest : kMidiOffset;
    const int highest = fullKeyboard ? kPianoHighest : kMidiOffset + keyCount() - 1;
    if (truePitch < 0 || truePitch > 127) return keyNote;
    if (truePitch >= lowest && truePitch <= highest) return truePitch;
    return smart && fullKeyboard ? foldMidi(truePitch, lowest, highest) : keyNote;
}
inline int octaveOffset(int truePitch, int keyNote) {
    if (truePitch < 0 || keyNote < 0) return 0;
    const int d = truePitch - keyNote;
    return d >= 0 ? (d + 6) / 12 : -((-d + 6) / 12);
}
QString noteName(int pitch);
QString midiName(int note);
inline bool isSharp(int pitch) { const int n = ((pitch % 12) + 12) % 12; return n == 1 || n == 3 || n == 6 || n == 8 || n == 10; }
inline bool needsShift(QChar c) { return c.isUpper() || QStringLiteral("!@$%^*(").contains(c); }
inline bool isDelimiter(QChar c) { return c == u'[' || c == u']' || c == u'{' || c == u'}' || c == u'-' || c == u'|'; }
inline bool isRegistered(QChar c) { return isNote(c) || isDelimiter(c) || c.isSpace(); }

constexpr int kRunSpacingMs = 100;

enum class Syntax : quint8 {
    Space, Note,
    SquareDelim, SquareNote,
    CurlyDelim, CurlyNote,
    Dash1, Dash2, Dash3, Dash4, Dash5,
    Bar1, Bar2, Bar3, Bar4, Bar5,
    Unknown,
    Invalid,
};

struct Step {
    int index = 0;
    QString keys;
    QVector<int> midi;
};
inline int midiOf(const Step& s, int k);

struct Event {
    QVector<Step> steps;
    bool run = false;
    int start = 0;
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
    QVector<Syntax> syntax;
    int noteCount = 0;
    int errorCount() const;
    int warningCount() const { return int(issues.size()) - errorCount(); }
    bool playable() const { return !events.isEmpty() && errorCount() == 0; }
};

Sheet parse(const QString& text);

QString sanitize(const QString& text, int* removed = nullptr);

Sheet transpose(const Sheet& sheet, int semitones, int* dropped = nullptr, bool keepInRange = false, int* folded = nullptr);
int foldIntoRange(int pitch);

constexpr char16_t kOutOfRange = 0x00B7;
QString transposeText(const QString& text, const Sheet& parsed, int semitones, bool keepInRange = false);

QString shiftText(const QString& text, int semitones, bool keepInRange, int* folded = nullptr, int* merged = nullptr,
                  QString* error = nullptr);
QPair<int, int> shiftRange(const QString& text);

QString describe(const Issue& issue);

inline int midiOf(const Step& s, int k) {
    if (k >= 0 && k < s.midi.size()) return s.midi[k];
    const int p = k >= 0 && k < s.keys.size() ? pitchOf(s.keys[k]) : -1;
    return p < 0 ? -1 : kMidiOffset + p;
}

}
