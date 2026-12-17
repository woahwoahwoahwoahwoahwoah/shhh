#pragma once
#include <QHash>
#include <QMutex>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>
#include <atomic>
#include <functional>

// ---------------------------------------------------------------- windows
struct WindowInfo {
    quintptr handle = 0;
    quint32 pid = 0;
    QString title;
    QString exe;     // image file name, e.g. "RobloxPlayerBeta.exe"
};

namespace Windows {
QVector<WindowInfo> list();         // visible top-level app windows of other processes
WindowInfo foreground();
QString foregroundExe();          // fast: no window-text query, safe inside the hook
QString processName(quint32 pid);
bool foregroundIsSelf();
// The window of `exe` to send keys to in the background: `prefer` while it's still that app's
// open window, otherwise its window titled `title`, otherwise its first visible window. 0: none open.
quintptr findTarget(const QString& exe, const QString& title, quintptr prefer = 0);
bool isWindow(quintptr handle);
} // namespace Windows

// ---------------------------------------------------------- KeyListener
// System-wide key listener (WH_KEYBOARD_LL). It is installed only while the
// autoplayer is active, reports physical key presses, and ignores synthetic
// input so the notes shhh sends can never re-trigger it.
// Keys are heard on the playback thread, so a busy window never delays them (nor, the hook
// being system-wide, anyone else's typing); the signals arrive on the main thread.
class KeyListener : public QObject {
    Q_OBJECT
public:
    static KeyListener& instance();
    bool install();
    void uninstall();                 // not while something keeps it (keepInstalled)
    bool installed() const;
    // Something besides playback needs your key presses (the session recorder): while any reason
    // is set the hook stays installed — uninstall() leaves it — and setting one installs it.
    void keepInstalled(const QString& reason, bool on);
    bool kept() const { return !m_keep.isEmpty(); }

    // Evaluated inside the hook (on the playback thread) for every key going down (`down`;
    // `repeat` when it was already down: auto-repeat) or up: return true to stop it from reaching
    // other apps. `mods`: the modifier keys held at that moment (NaturalInput::Modifier bits).
    std::function<bool(quint32 vk, quint32 mods, bool down, bool repeat)> consume;
    // Then what the key does at once, on the playback thread: play the next note, stop the notes.
    // (Its signals follow on the main thread, for everything else.)
    std::function<void(quint32 vk, bool down, bool repeat)> act;
    std::atomic<bool> acceptInjected{false}; // tests only (keys shhh sends itself are never heard)
    // The clock key presses are timed on (ms): when a key really went down, even if shhh was
    // busy for a moment before it heard of it.
    static qint64 nowMs();

signals:
    // `mods`: modifiers held with the key; `at`: when it went down, on nowMs().
    void pressed(quint32 vk, bool repeat, quint32 mods, qint64 at);
    void released(quint32 vk);
    // Every key down and up, after shhh decided about it: `consumed` when shhh kept it from the
    // game (its own trigger and shortcut keys, a key Note Assist holds back) — it never played.
    void keyEvent(quint32 vk, quint32 mods, bool down, bool repeat, bool consumed, qint64 at);

private:
    KeyListener() = default;
    friend struct HookAccess;
    struct Event { quint32 vk, mods; bool down, repeat, consumed; qint64 at; };
    void report(const Event& e);      // any thread
    void deliver();                   // main thread: the signals for what was reported
    QMutex m_mutex;                   // guards m_events
    QVector<Event> m_events;
    QSet<QString> m_keep;
    std::atomic<bool> m_installed{false};
};

// ------------------------------------------------------------ KeySender
// Sends note keys with SendInput (scan codes, so games that read raw input see
// them). Black keys are wrapped in Shift; every press is released after holdMs.
// The keys go down and come up on the playback thread, exactly when they're due; calling from
// another thread waits for it (a fraction of a millisecond). The signals are the main thread's.
class KeySender : public QObject {
    Q_OBJECT
public:
    static KeySender& instance();
    // Presses `keys` together. Returns how many keys were sent. With holdMs < 0 the keys stay
    // down until releaseHeld(generation) — never longer than kHeldLimitMs, so no key can stick.
    // `each`: how long each of the keys stays down, in the same order, when they differ (still one
    // press: they go down together).
    int press(const QString& keys, int holdMs, quint64* generation = nullptr, const QVector<int>& each = {});
    // `only`: just these keys of the press (empty: all of them).
    void releaseHeld(quint64 generation, const QString& only = {});
    void releaseAll();
    void flush() { deliver(); }       // main thread: the signals of what was sent so far, now
    int keysDown() const { return m_count; }
    // Playing in the background: keys go to this window as window messages (key down, the
    // character, key up) instead of to whatever is focused — it isn't brought forward. 0: as
    // usual (SendInput, to the focused window). Apps that read the keyboard directly (many
    // games) don't see these: shhh can't tell, so it never claims they played.
    void setBackgroundWindow(quintptr window) { m_window = window; }
    quintptr backgroundWindow() const { return m_window; }
    // Why the last press sent nothing to the background window (closed, or Windows refused); empty if it went.
    QString lastError() const;
    static constexpr int kHeldLimitMs = 120000;
    // Tests only: keys are written down in `sent` instead of being sent to the focused window
    // (with the background window they'd have gone to in `sentTo`, 0 for the focused one).
    std::atomic<bool> simulate{false};
    QStringList sent;
    QList<quintptr> sentTo;
    QList<qint64> sentAt;             // when, on PlaybackThread::nowUs()

signals:
    // Every key as it really goes down and comes up (a re-struck key comes up, then down again):
    // what the pianos light, for exactly as long as the key is held. `at`: when, on
    // KeyListener::nowMs() — the main thread may hear of it a moment later.
    void pressedKeys(const QString& keys, qint64 at);
    void releasedKey(QChar key, qint64 at);

private:
    KeySender() = default;
    ~KeySender() override;
    // What happened on the playback thread, told on the main one.
    struct Event { enum Kind { Down, Up, Sent } kind; QString keys; qint64 atUs; quintptr to; };
    void report(Event::Kind kind, const QString& keys);
    void deliver();
    QMutex m_mutex;                   // guards m_events
    QVector<Event> m_events;

    // From here on: the playback thread's own.
    int pressNow(const QString& keys, int holdMs, quint64* generation, const QVector<int>& each);
    void releaseHeldNow(quint64 generation, const QString& only);
    void counted() { m_count = int(m_down.size() + m_simDown.size()); }
    void release(quint16 scan, quint64 generation);
    QHash<quint16, quint64> m_down;   // scan code -> press generation
    QHash<quint16, quintptr> m_downIn;   // scan code -> the background window it went down in (0: SendInput)
    QHash<quint16, quint8> m_downVk;     // scan code -> its virtual key (for window messages)
    QHash<quint16, QChar> m_downChar;    // scan code -> the character it plays
    QHash<QChar, quint64> m_simDown;     // tests (simulate): keys "down" -> press generation
    quint64 m_generation = 0;
    std::atomic<quintptr> m_window{0};
    std::atomic<int> m_count{0};
    QString m_lastError;
    int postPress(const QString& keys, int holdMs, quint64* generation, const QVector<int>& each);
    static int waitFor(int key, int holdMs, const QVector<int>& each);
    void liftKey(quint16 scan);
};
