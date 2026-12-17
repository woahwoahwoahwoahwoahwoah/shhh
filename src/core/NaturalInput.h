#pragma once
#include <QChar>
#include <QSet>
#include <QString>
#include <QVector>
#include <functional>

// What a player's own key presses mean. Shared by Natural playback (you play the sheet and
// shhh follows) and playing with any keys (Manual: physical keys stand in for the trigger),
// and kept apart from playback so it can be checked on its own:
//
//   keyFor      the note key a physical key types — with Shift or not, on the keyboard layout
//               of the focused window (the layout notes are sent with), Caps Lock ignored.
//   KeyGrouper  groups presses into attempts. Keys pressed within the chord window of the first
//               one are one attempt (a chord). An attempt ends at once when it's complete,
//               otherwise when its window runs out. A key counts once until it's let go.
//   compare     an attempt against the keys expected: right, missing and extra keys.
//   assist      what Note Assist plays for an attempt that came close.
namespace NaturalInput {

enum Modifier : quint32 { Shift = 1, Ctrl = 2, Alt = 4, Win = 8 };

// The note key `vk` types with or without Shift, or a null QChar when it types none.
QChar keyFor(quint32 vk, bool shift);
// The same key without Shift: 'Q' -> 'q', '!' -> '1' (on the layout in use).
QChar base(QChar key);
bool same(QChar a, QChar b, bool ignoreCase);
// Keys 'a' and 'b' are this many semitones apart on the 61-key layout (-1: not note keys).
int distance(QChar a, QChar b);

struct Result {
    QString hit;        // expected keys that were pressed (as written in the sheet)
    QString missing;    // expected keys that weren't
    QString extra;      // pressed keys that aren't expected (as pressed)
    QString wrongCase;  // pressed keys that are an expected key in the other case (case matters)
    bool complete() const { return missing.isEmpty(); }
};
// `expected` against `pressed`. Each key counts once; a repeated key in either is ignored.
Result compare(const QString& expected, const QString& pressed, bool ignoreCase);

struct AssistSettings {
    bool enabled = false;
    int strength = 50;      // 10–100: the share of the keys needed is 100 − strength (%)
    int tolerance = 1;      // semitones
    bool notes = true;      // single notes
    bool chords = true;     // chords
    bool partial = true;    // fill in keys of a chord that weren't pressed at all
    bool missed = true;     // play the right key for one that was nearly hit
    int intensity = 100;    // share of the missing keys played (25–100)
    bool anyKey = false;    // any wrong key stands for a missing one, however far off (tolerance aside)
    // Always the right note: every wrong key stands for a missing one (the nearest first) and
    // everything missing is played — no closeness needed (strength, tolerance, missed and
    // intensity don't apply); keys of a chord not pressed at all only with `partial`.
    bool enforce = false;
};
// The keys Note Assist plays for an attempt at `expected` that ended as `r` (keys of `r.hit`
// already count), or "" when it doesn't help: nothing missing, nothing close enough, or a kind
// of note it's not set to help with. Never a key that was already pressed. `standsFor`, when
// given, gets one character for each key returned: the wrong key pressed that it puts right,
// or a null QChar for a key of a chord that wasn't pressed at all.
QString assist(const QString& expected, const Result& r, const AssistSettings& s, QString* standsFor = nullptr);

// ------------------------------------------------------------ KeyGrouper
struct Press {
    quint32 vk = 0;
    QChar key;          // the note key it types (may be null: any-key input counts presses only)
    qint64 at = 0;      // ms, on one clock for every press
};

class KeyGrouper {
public:
    int windowMs = 60;
    // The attempt so far is complete: it ends at once, without waiting out the window.
    std::function<bool(const QVector<Press>&)> complete;
    // After an attempt ended early, a press inside its window either joins it (an extra key of
    // the same chord) or — when this says so — begins the next attempt (a fast next note).
    std::function<bool(const Press&)> startsNext;
    std::function<void(const QVector<Press>&)> resolved;   // an attempt ended
    std::function<void(const Press&)> absorbed;            // a press joined an attempt that had ended

    void press(const Press& p);
    void release(quint32 vk) { m_down.remove(vk); }
    void expire(qint64 now);          // ends the open attempt once its window has passed
    qint64 deadline() const;          // when the current window ends; -1 when there is none
    bool collecting() const { return m_open; }
    int pending() const { return int(m_keys.size()); }
    bool isDown(quint32 vk) const { return m_down.contains(vk); }
    void reset();                     // forget everything (keys still down stay counted)
    void clearDown() { m_down.clear(); }

private:
    void begin(const Press& p);
    void end(bool early);
    QVector<Press> m_keys;
    qint64 m_start = 0;
    bool m_open = false;       // an attempt is collecting keys
    bool m_tail = false;       // the last attempt ended early and its window is still running
    QSet<quint32> m_down;      // keys down: each counts once until it's let go
};

} // namespace NaturalInput
