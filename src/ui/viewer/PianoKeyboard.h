#pragma once
#include <QColor>
#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QPixmap>
#include <QSet>
#include <QPointer>
#include <QTimer>
#include <QVector>
#include <QWidget>
#include <functional>

class QPainter;
class RollView;
class SheetDocument;
namespace Timing { struct Plan; }
namespace Notation { struct Event; }
namespace Transcribe { class Preview; }

// Where each piano key is across a width: white keys side by side, each black key centered
// on the line between the two white keys around it. The one mapping both the keys and the
// notes falling onto them use, so a note always lands on its own key — whatever the size.
struct PianoLayout {
    int lo = 0, hi = 60;            // pitches covered (whole keys: never starts or ends on a black key)
    double left = 0, width = 0;
    double whiteW = 0, blackW = 0;
    static PianoLayout make(int lo, int hi, double left, double width);
    bool contains(int pitch) const { return pitch >= lo && pitch <= hi; }
    double x(int pitch) const;      // the key's left edge
    double w(int pitch) const;      // the key's width (white or black)
    double center(int pitch) const { return x(pitch) + w(pitch) / 2; }
    QVector<double> m_x;            // left edge of each pitch from lo
};

// Which piano keys are sounding right now — from the keys as they really go down and come up:
// those shhh sends (KeySender: every key of a chord together, a run's one after another, a key
// held with the trigger for as long as you hold it) and, in Natural playing, the keys you play
// yourself, plus the Piano Visualizer's preview. A key shhh plays stays lit for as long as its
// note sounds (its length in the sheet's timing) — or, set so (ViewerStyle::KeyDown), exactly
// while it's down; a quick tap at least kMinLitMs, so it's seen. It also eases each key down and
// back up (level), for the press animation, and keeps the presses of the last few seconds
// (history), for notes rising from the keys. One tracker for every keyboard on screen; its
// timer only runs while keys move — a key held steady wakes it once, when it's due to let go.
class SoundingKeys : public QObject {
    Q_OBJECT
public:
    static SoundingKeys& instance();
    static constexpr quint32 kPreviewSource = 0x10000;   // presses of the preview (not a key of the keyboard)
    // A key's press: when it went down and came up (-1 while it's held), on nowMs(); the note
    // (index, -1 if none) and its syntax role; vk: a key you pressed yourself (0: sent by shhh);
    // sustain: lit until then (its note's length), even once it's up.
    struct Press { int pitch; int role; int index; qint64 down; qint64 up; quint32 vk; qint64 sustain = 0; };
    // pitch (0–60, as played: transposition included) → its note's syntax role (SyntaxRole)
    const QHash<int, int>& active() const { return m_active; }
    bool isActive(int pitch) const { return m_active.contains(pitch); }
    double level(int pitch) const { return m_level.value(pitch, 0.0); }   // 0 up … 1 fully down
    int role(int pitch) const { return m_role.value(pitch, 0); }          // of the note that pressed it last
    bool animating() const { return !m_level.isEmpty() || !m_active.isEmpty(); }
    bool easing() const { return m_tick.isActive(); }                      // keys moving now (not just held)
    int lastIndex() const { return m_lastIndex; }                         // the note started last (-1: none since a stop)
    qint64 sinceLastMs() const { return m_lastIndex < 0 ? 0 : m_clock.elapsed() - m_lastAt; }
    // The notes played one after another up to now that may still sound: when each started, and
    // until when anything of it can be seen. None once playback stops, pauses or moves elsewhere.
    struct Started { qint64 at = 0, until = 0; };
    const QHash<int, Started>& startedNotes() const { return m_started; }
    bool ringing() const;                                                 // one of them still sounds
    const QVector<Press>& history() const { return m_history; }           // oldest first
    qint64 nowMs() const { return m_clock.elapsed(); }
    bool heldBy(int pitch, int index) const;                              // down now from that note's press
    bool playedWithin(qint64 ms) const;                                   // a key down now, or up less than `ms` ago
    void clear();
    // The preview (PianoPreview): its notes and keys, as if they were played.
    void previewNote(int index);
    void previewDown(int pitch);
    void previewUp(int pitch);
    void previewEnded();                                                  // every preview key lets go
signals:
    void changed();
private:
    SoundingKeys();
    void started(int index);
    void keysDown(const QString& keys, quint32 vk);
    void keyUp(int pitch, quint32 vk);
    void releaseAll();
    void recompute();
    qint64 litUntil(const Press& pr) const;
    int sustainFor(int index, int pitch) const;                            // how long this key of note `index` sounds (0: key-down only)
    QVector<Press> m_history;
    QHash<int, int> m_active, m_role;
    QHash<int, QPair<int, int>> m_noteOf;   // pitch → (index, role) of the note started last that has it
    QHash<int, double> m_level;
    QHash<quint32, int> m_physical;         // your own keys down (Natural): vk → pitch
    QElapsedTimer m_clock;
    QTimer m_tick;                          // frames, while keys ease down or up
    QTimer m_wake;                          // once, when a held-lit key is due to let go
    qint64 m_lastTick = 0, m_lastAt = 0;
    int m_lastIndex = -1;
    int m_sustainIndex = -1;                // the note started last, while its keys sound
    QHash<int, Started> m_started;          // note → when it started
};

// The Piano Visualizer's preview: the loaded sheet played on the pianos only — every piano on
// screen (the page, the Piano floaters, the Visual Viewer's piano) shows it as if it were
// playing — at Automatic timing and the current speed, and heard, when sound is on, through
// Windows' own MIDI synthesizer. No key reaches any window. It stops when a session starts, when
// the sheet or its timing changes (then it carries on from there), and at the end.
class PianoPreview : public QObject {
    Q_OBJECT
public:
    static PianoPreview& instance();
    bool playing() const { return m_playing; }
    bool start(int fromIndex = -1, QString* error = nullptr);   // -1: from the Autoplayer's place
    void stop();
    double nowMs() const;            // where it is, in the plan's time
    int position() const { return m_position; }   // the next note to start
    bool sound() const { return m_sound; }
    void setSound(bool on);          // kept (piano/previewSound)
signals:
    void changed();                  // started or stopped
    void positionChanged(int index);
private:
    PianoPreview();
    struct Ev { double at; int kind; int pitch; int index; };   // kind: 0 key up, 1 note starts, 2 key down
    void tick();
    QVector<Ev> m_events;
    int m_next = 0;
    int m_position = 0;
    bool m_playing = false;
    bool m_sound = false;
    double m_fromMs = 0, m_endMs = 0;
    QElapsedTimer m_clock;
    QTimer m_timer;
    QSet<int> m_soundDown;           // MIDI keys sounding now
    Transcribe::Preview* m_out = nullptr;   // for the sound
};

namespace PianoKeys {
// The keys at rest, kept as pictures so each frame only draws what's lit over them (made again
// when the size, the style or the theme changes — invalidate() — or the screen's scale does).
struct Cache {
    QPixmap white, black;   // the white keys, their labels and the key bed · the black keys, on a clear layer
    QSize size;
    qreal dpr = 0;
    void invalidate() { size = {}; }
};
// The keys along a width, laid out by `layout`, in `keys` (top = where notes land), in the key
// style chosen (ViewerStyle). `playing`: light the keys that sound (the viewer shows the sheet
// that's playing). With a cache, the keys at rest come from it.
void paintHorizontal(QPainter& p, const PianoLayout& layout, const QRectF& keys, bool playing, Cache* cache = nullptr);
// How long note `index` of the plan sounds (ms): its own length (an imported file's, or one a
// note setting gives it), else most of the time to the next note.
int soundingMs(const Timing::Plan& plan, int index);
// And one key of it: its own length, when a chord's or a group's keys have one; else a chord's
// keys sound as long as it does, a group's until its next ones.
int keySoundingMs(const Timing::Plan& plan, const Notation::Event& e, int index, int step, int key);
// A key's color as Key colors gives it (the theme's, or ivory and ebony), before a color of your own.
QColor themeKeyColor(bool black);
// The names of the sounding notes, each under its key, along a strip (the Piano Visualizer).
void paintNoteStrip(QPainter& p, const PianoLayout& layout, const QRectF& strip, bool playing);
// Beside a note view: one row per pitch, where `rowFor` puts that pitch's notes. The keys face
// the notes: toward the right when the keyboard is on the left of them, else toward the left.
void paintVertical(QPainter& p, const QRectF& area, int lo, int hi, const std::function<QRectF(int pitch)>& rowFor, bool playing,
                   bool facingRight = true);
// The moment playback is at, in the plan's time — what every piano and note view moving with
// playback uses. A note just started moves it on from that note's start, in real time, up to
// the next note's (Automatic keeps going; in Manual the next note waits for your press);
// otherwise it's where the next note starts. `shown`: the plan is the one playing.
double playbackNowMs(const Timing::Plan& plan, bool shown, double endMs);
}

// Notes falling onto a piano keyboard: the keys along the bottom (all 61, C2–C7), and above
// them the coming notes, each in its key's column, reaching the keys the moment it plays. In
// Manual the next note waits on its key until you press; in Automatic they fall in time.
class PianoKeyboard : public QWidget {
    Q_OBJECT
public:
    explicit PianoKeyboard(QWidget* parent = nullptr);
    QRectF stripRect() const;                        // the names of the sounding notes, under the keys (empty when off)
    void setDocument(SheetDocument* doc);           // the live sheet unless another is shown
    // Fill: take whatever room there is (the Piano floater), the keys up to 45% of it; else
    // a fixed height — the keys' size plus the falling notes' (Settings).
    void setFill(bool on);
    QSize sizeHint() const override;
    PianoLayout layout() const;                      // the mapping in use now
    QRectF keysRect() const;                         // where the keys are
    double nowMs() const;                            // the moment at the keys (plan time)
    QRectF noteRect(int index, int step = 0, int key = 0) const;   // a falling note's block (empty: not in view)
    bool playbackShown() const;
protected:
    void paintEvent(QPaintEvent*) override;
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;
    void changeEvent(QEvent* e) override;
private:
    void applyStyle();
    void syncFrames();                               // the frame timer runs only while something moves
    bool notesMoving() const;                        // the falling (or rising) notes move now
    bool onScreen() const;                           // shown, and its window not minimized
    void keysChanged();                              // the sounding keys changed: only what shows them is drawn again
    int shownPosition() const;                       // the next note, for what's drawn as played (-1: not playing)
    double pxPerMs() const;
    int noteDurationMs(int index) const;
    double notesEndMs() const;
    // A key's note above the keys now. `held`: over, but its key is still down — no bar any more,
    // a light over the key (0–1, as strong as it has come up) until it's let go.
    struct Bar { QRectF rect; double held = 0; };
    Bar barFor(int index, int step, int key) const;
    QPointer<SheetDocument> m_doc;
    QTimer m_frame;
    bool m_fill = false;
    PianoKeys::Cache m_cache;
    QSet<int> m_litShown;                            // the keys lit when the notes were last drawn
};
