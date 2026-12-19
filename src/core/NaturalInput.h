#pragma once
#include <QChar>
#include <QSet>
#include <QString>
#include <QVector>
#include <functional>

namespace NaturalInput {

enum Modifier : quint32 { Shift = 1, Ctrl = 2, Alt = 4, Win = 8 };

QChar keyFor(quint32 vk, bool shift);
QChar base(QChar key);
bool same(QChar a, QChar b, bool ignoreCase);
int distance(QChar a, QChar b);

struct Result {
    QString hit;
    QString missing;
    QString extra;
    QString wrongCase;
    bool complete() const { return missing.isEmpty(); }
};
Result compare(const QString& expected, const QString& pressed, bool ignoreCase);

struct AssistSettings {
    bool enabled = false;
    int strength = 50;
    int tolerance = 1;
    bool notes = true;
    bool chords = true;
    bool partial = true;
    bool missed = true;
    int intensity = 100;
    bool anyKey = false;
    bool enforce = false;
};
QString assist(const QString& expected, const Result& r, const AssistSettings& s, QString* standsFor = nullptr);

struct Press {
    quint32 vk = 0;
    QChar key;
    qint64 at = 0;
};

class KeyGrouper {
public:
    int windowMs = 60;
    std::function<bool(const QVector<Press>&)> complete;
    std::function<bool(const Press&)> startsNext;
    std::function<void(const QVector<Press>&)> resolved;
    std::function<void(const Press&)> absorbed;

    void press(const Press& p);
    void release(quint32 vk) { m_down.remove(vk); }
    void expire(qint64 now);
    qint64 deadline() const;
    bool collecting() const { return m_open; }
    int pending() const { return int(m_keys.size()); }
    bool isDown(quint32 vk) const { return m_down.contains(vk); }
    void reset();
    void clearDown() { m_down.clear(); }

private:
    void begin(const Press& p);
    void end(bool early);
    QVector<Press> m_keys;
    qint64 m_start = 0;
    bool m_open = false;
    bool m_tail = false;
    QSet<quint32> m_down;
};

}
