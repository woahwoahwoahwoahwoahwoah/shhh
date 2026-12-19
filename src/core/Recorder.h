#pragma once
#include <QChar>
#include <QDateTime>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QVector>
#include <functional>

namespace Transcribe { struct Performance; }

struct RecordedNote {
    QChar key;
    int pitch = 0;
    qint64 start = 0;
    qint64 length = 0;
    bool byShhh = true;
};

struct Recording {
    QString id;
    QString name;
    QDateTime created;
    qint64 duration = 0;
    QVector<RecordedNote> notes;
    QString sheetId;

    int fromShhh() const;
    int fromKeys() const;
    int chords(int windowMs = 30) const;
    Recording trimmed(qint64 from, qint64 to) const;
    Recording withoutSilence() const;
    QByteArray toMidi() const;
    Transcribe::Performance performance() const;
    QJsonObject toJson() const;
    static Recording fromJson(const QJsonObject& o);
    static constexpr const char* kFormat = "shhh-recording";
};

struct RecordingSheet {
    bool ok = false;
    QString sheetId, name, error;
    int notes = 0, folded = 0, dropped = 0;
};
RecordingSheet makeSheet(const Recording& recording, const QString& name, int chordWindowMs = 30, bool foldOutOfRange = true);

class RecordingStore : public QObject {
    Q_OBJECT
public:
    static RecordingStore& instance();
    QString folder() const;
    const QVector<Recording>& all() const { return m_all; }
    const Recording* find(const QString& id) const;
    QString newId() const;
    bool save(const Recording& r, QString* error = nullptr);
    bool rename(const QString& id, const QString& name, QString* error = nullptr);
    bool setSheet(const QString& id, const QString& sheetId);
    bool remove(const QString& id);
    QString uniqueName(const QString& base) const;
    void reload();

signals:
    void changed();

private:
    RecordingStore();
    QVector<Recording> m_all;
};

class Recorder : public QObject {
    Q_OBJECT
public:
    enum class State { Idle, Recording, Paused };
    static Recorder& instance();

    State state() const { return m_state; }
    bool busy() const { return m_state != State::Idle; }
    bool start(QString* error = nullptr);
    void pause();
    void resume();
    Recording stop();
    qint64 elapsedMs() const;
    int noteCount() const { return int(m_rec.notes.size()); }
    int keysDown() const { return int(m_open.size()); }

    enum class OwnKeys { InGame, Anywhere, Off };
    OwnKeys ownKeys() const;
    void setOwnKeys(OwnKeys k);
    std::function<bool()> ownKeysHere;

    void shhhDown(const QString& keys, qint64 at);
    void shhhUp(QChar key, qint64 at);
    void keyEvent(quint32 vk, quint32 mods, bool down, bool repeat, bool consumed, qint64 at);

signals:
    void stateChanged(Recorder::State state);
    void noteRecorded(const RecordedNote& note);
    void keptOnExit(const QString& recordingId);

private:
    Recorder();
    void setState(State s);
    qint64 timeOf(qint64 at) const;
    void down(QChar key, bool byShhh, qint64 at);
    void up(QChar key, qint64 at);
    void closeAll(qint64 at);
    bool ownKeysNow() const;

    State m_state = State::Idle;
    Recording m_rec;
    qint64 m_startAt = 0;
    qint64 m_pausedTotal = 0;
    qint64 m_pauseAt = 0;
    struct Open { int note = -1; int holders = 0; };
    QHash<QChar, Open> m_open;
    QHash<quint32, QChar> m_ownDown;
};
