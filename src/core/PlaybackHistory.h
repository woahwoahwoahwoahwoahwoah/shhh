#pragma once
#include <QDateTime>
#include <QObject>
#include <QTimer>
#include <QVector>

// One listening session, written when it ends. Only sessions in which at least one
// note was actually played are kept, so history and statistics reflect real use.
struct PlaybackSession {
    QString id;
    QString sheetId;          // may no longer exist; sheetName keeps the history readable
    QString sheetName;
    QDateTime started;
    QDateTime ended;
    qint64 activeMs = 0;      // time spent listening (pauses excluded)
    int notesPlayed = 0;      // trigger presses that played a note
    int total = 0;            // notes in the sheet
    int furthest = 0;         // furthest position reached
    bool completed = false;   // reached the last note at least once
    int loops = 0;            // times the sheet or a looped section wrapped around
    QString profileId, profileName;
    int transpose = 0, octave = 0;
    QString target;           // "System-wide" or the target program
    bool sectionLoop = false;
    bool draft = false;       // played from unsaved edits
    QString mode;             // "Manual" or "Automatic"
    QString humanizer;        // the Humanizer profile used
    // Time between one note played and the next (pauses and jumps excluded), up to
    // kMaxIntervals: how evenly the sheet was actually played.
    QVector<int> intervalsMs;
    static constexpr int kMaxIntervals = 2000;
};

// Playback history (history.json in the data folder), newest first.
class PlaybackHistory : public QObject {
    Q_OBJECT
public:
    static PlaybackHistory& instance();
    static constexpr int kMaxSessions = 5000;

    const QVector<PlaybackSession>& all() const { return m_items; }
    void add(const PlaybackSession& s);
    bool remove(const QString& id);
    void clear();
    void reload();
    // Retention (Settings › History): sessions that ended more than `days` ago (0 = never).
    int olderThan(int days, const QDateTime& now = QDateTime::currentDateTime()) const;
    int prune(int days, const QDateTime& now = QDateTime::currentDateTime());   // returns how many were deleted
    void applyRetention();   // prunes by the setting; runs at start, after every session and hourly

    // Simple aggregates used by the Dashboard and Statistics.
    qint64 totalActiveMs() const;
    QVector<QPair<QString, int>> mostPlayed(int limit) const;   // sheet name, sessions (by sheet id)
    const PlaybackSession* lastFor(const QString& sheetId) const;
    const PlaybackSession* lastCompletedFor(const QString& sheetId) const;

    static QString formatDuration(qint64 ms);   // "42s", "3:07", "1 h 12 min"

signals:
    void changed();

private:
    PlaybackHistory();
    bool save() const;
    QVector<PlaybackSession> m_items;
    QTimer m_retention;
};
