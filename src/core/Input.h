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

struct WindowInfo {
    quintptr handle = 0;
    quint32 pid = 0;
    QString title;
    QString exe;
};

namespace Windows {
QVector<WindowInfo> list();
WindowInfo foreground();
QString foregroundExe();
QString processName(quint32 pid);
bool foregroundIsSelf();
quintptr findTarget(const QString& exe, const QString& title, quintptr prefer = 0);
bool isWindow(quintptr handle);
}

class KeyListener : public QObject {
    Q_OBJECT
public:
    static KeyListener& instance();
    bool install();
    void uninstall();
    bool installed() const;
    void keepInstalled(const QString& reason, bool on);
    bool kept() const { return !m_keep.isEmpty(); }
    bool keeps(const QString& reason) const { return m_keep.contains(reason); }
    bool keptOnlyFor(const QString& reason) const { return m_keep.size() == 1 && m_keep.contains(reason); }

    std::function<bool(quint32 vk, quint32 mods, bool down, bool repeat)> consume;
    std::function<void(quint32 vk, bool down, bool repeat)> act;
    std::atomic<bool> acceptInjected{false};
    static qint64 nowMs();

signals:
    void pressed(quint32 vk, bool repeat, quint32 mods, qint64 at);
    void released(quint32 vk);
    void keyEvent(quint32 vk, quint32 mods, bool down, bool repeat, bool consumed, qint64 at);

private:
    KeyListener() = default;
    friend struct HookAccess;
    struct Event { quint32 vk, mods; bool down, repeat, consumed; qint64 at; };
    void report(const Event& e);
    void deliver();
    QMutex m_mutex;
    QVector<Event> m_events;
    QSet<QString> m_keep;
    std::atomic<bool> m_installed{false};
};

class KeySender : public QObject {
    Q_OBJECT
public:
    static KeySender& instance();
    int press(const QString& keys, int holdMs, quint64* generation = nullptr, const QVector<int>& each = {},
              const QVector<int>& notes = {}, const QVector<int>& velocities = {}, bool realKeys = false);
    std::atomic<bool> noDoubles{false};
    void releaseHeld(quint64 generation, const QString& only = {});
    void releaseAll();
    void flush() { deliver(); }
    int keysDown() const { return m_count; }
    void setBackgroundWindow(quintptr window) { m_window = window; }
    quintptr backgroundWindow() const { return m_window; }
    QString lastError() const;
    static constexpr int kHeldLimitMs = 120000;
    std::atomic<bool> simulate{false};
    QStringList sent;
    QList<quintptr> sentTo;
    QList<qint64> sentAt;

signals:
    void pressedKeys(const QString& keys, qint64 at);
    void releasedKey(QChar key, qint64 at);

private:
    KeySender() = default;
    ~KeySender() override;
    struct Event { enum Kind { Down, Up, Sent } kind; QString keys; qint64 atUs; quintptr to; };
    void report(Event::Kind kind, const QString& keys);
    void deliver();
    QMutex m_mutex;
    QVector<Event> m_events;

    int pressNow(const QString& keys, int holdMs, quint64* generation, const QVector<int>& each,
                 const QVector<int>& notes, const QVector<int>& velocities, bool realKeys = false);
    void sound(const QString& keys, int holdMs, quint64 generation, const QVector<int>& each, const QVector<int>& notes,
               const QVector<int>& velocities, qint64 now);
    QHash<quint64, QHash<QChar, int>> m_heldNotes;
    QHash<QChar, qint64> m_simUntil;
    QHash<quint16, qint64> m_downUntil;
    void releaseHeldNow(quint64 generation, const QString& only);
    void counted() { m_count = int(m_down.size() + m_simDown.size()); }
    void release(quint16 scan, quint64 generation);
    QHash<quint16, quint64> m_down;
    QHash<quint16, quintptr> m_downIn;
    QHash<quint16, quint8> m_downVk;
    QHash<quint16, QChar> m_downChar;
    QHash<QChar, quint64> m_simDown;
    quint64 m_generation = 0;
    std::atomic<quintptr> m_window{0};
    std::atomic<int> m_count{0};
    QString m_lastError;
    int postPress(const QString& keys, int holdMs, quint64* generation, const QVector<int>& each,
                  const QVector<int>& notes, const QVector<int>& velocities);
    static int waitFor(int key, int holdMs, const QVector<int>& each);
    void liftKey(quint16 scan);
};
