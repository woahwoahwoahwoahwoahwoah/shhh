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

// The session recorder: what was played on the virtual piano, note by note — the keys shhh
// plays (Manual, Automatic, Note Assist, playing with any keys) and the keys you play yourself
// on the QWERTY piano — with when each went down and how long it was held.
//
// Both come from shhh's own key layer, so nothing is guessed: shhh's notes as KeySender really
// sends them (down and up), your keys from the keyboard listener after shhh has decided about
// them — keys shhh kept from the game (the trigger, its shortcuts, a key Note Assist holds back)
// never played, so they're never recorded. A key that's already down isn't recorded twice, and
// every note ends when its key comes up (or when the recording pauses or stops).

struct RecordedNote {
    QChar key;                 // the note key ('t', 'T', '!'…)
    int pitch = 0;             // MIDI (C2 = 36)
    qint64 start = 0;          // ms from the start of the recording (paused time left out)
    qint64 length = 0;         // ms held
    bool byShhh = true;        // played by shhh; false: your own key
};

struct Recording {
    QString id;
    QString name;
    QDateTime created;
    qint64 duration = 0;       // ms
    QVector<RecordedNote> notes;   // by start
    QString sheetId;           // the sheet made from it, if one was

    int fromShhh() const;
    int fromKeys() const;
    // Groups of notes starting within `windowMs` of each other with more than one note.
    int chords(int windowMs = 30) const;
    // The part from `from` to `to` (ms), starting at 0: notes starting in it, cut at its end.
    Recording trimmed(qint64 from, qint64 to) const;
    // From its first note to the end of its last.
    Recording withoutSilence() const;
    QByteArray toMidi() const;                    // a standard MIDI file: 1 ms a tick, exact
    Transcribe::Performance performance() const;  // for listening (Transcribe's preview)
    QJsonObject toJson() const;
    static Recording fromJson(const QJsonObject& o);
    static constexpr const char* kFormat = "shhh-recording";
};

// A sheet made from a recording, through shhh's own MIDI import: the same chord grouping,
// key mapping, range and exact timing as importing a .mid file.
struct RecordingSheet {
    bool ok = false;
    QString sheetId, name, error;
    int notes = 0, folded = 0, dropped = 0;
};
RecordingSheet makeSheet(const Recording& recording, const QString& name, int chordWindowMs = 30, bool foldOutOfRange = true);

// Recordings kept: data\recordings\<id>.json.
class RecordingStore : public QObject {
    Q_OBJECT
public:
    static RecordingStore& instance();
    QString folder() const;
    const QVector<Recording>& all() const { return m_all; }   // newest first
    const Recording* find(const QString& id) const;
    QString newId() const;
    bool save(const Recording& r, QString* error = nullptr);    // add or replace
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
    bool busy() const { return m_state != State::Idle; }    // recording or paused
    bool start(QString* error = nullptr);
    void pause();
    void resume();
    // Ends it and returns what was recorded (not kept yet: save it to RecordingStore, or drop it).
    Recording stop();
    qint64 elapsedMs() const;
    int noteCount() const { return int(m_rec.notes.size()); }
    int keysDown() const { return int(m_open.size()); }

    // Your own keys: recorded only while your piano game is in front (the Autoplayer's target,
    // or any app but shhh when none is set), anywhere, or not at all.
    enum class OwnKeys { InGame, Anywhere, Off };
    OwnKeys ownKeys() const;
    void setOwnKeys(OwnKeys k);
    // Tests: decides instead of the focused window whether your keys count now.
    std::function<bool()> ownKeysHere;

    // The key events, as the key layer reports them (public for tests). `at`: ms on
    // KeyListener::nowMs().
    void shhhDown(const QString& keys, qint64 at);
    void shhhUp(QChar key, qint64 at);
    void keyEvent(quint32 vk, quint32 mods, bool down, bool repeat, bool consumed, qint64 at);

signals:
    void stateChanged(Recorder::State state);
    void noteRecorded(const RecordedNote& note);   // a note went down (its length comes later)
    // A recording ended without being asked for (shhh closing): it was kept as it was.
    void keptOnExit(const QString& recordingId);

private:
    Recorder();
    void setState(State s);
    qint64 timeOf(qint64 at) const;               // recording time of a key-layer moment
    void down(QChar key, bool byShhh, qint64 at);
    void up(QChar key, qint64 at);
    void closeAll(qint64 at);
    bool ownKeysNow() const;

    State m_state = State::Idle;
    Recording m_rec;
    qint64 m_startAt = 0;          // KeyListener::nowMs() at start
    qint64 m_pausedTotal = 0;
    qint64 m_pauseAt = 0;
    struct Open { int note = -1; int holders = 0; };
    QHash<QChar, Open> m_open;     // keys down now → their note
    QHash<quint32, QChar> m_ownDown;   // your keys down now (virtual key → note key)
};
