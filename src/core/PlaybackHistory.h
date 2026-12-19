#pragma once
#include <QDateTime>
#include <QObject>
#include <QTimer>
#include <QVector>

struct PlaybackSession {
    QString id;
    QString sheetId;
    QString sheetName;
    QDateTime started;
    QDateTime ended;
    qint64 activeMs = 0;
    int notesPlayed = 0;
    int total = 0;
    int furthest = 0;
    bool completed = false;
    int loops = 0;
    QString profileId, profileName;
    int transpose = 0, octave = 0;
    QString target;
    bool sectionLoop = false;
    bool draft = false;
    QString mode;
    QString humanizer;
    QVector<int> intervalsMs;
    static constexpr int kMaxIntervals = 2000;
};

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
    int olderThan(int days, const QDateTime& now = QDateTime::currentDateTime()) const;
    int prune(int days, const QDateTime& now = QDateTime::currentDateTime());
    void applyRetention();

    qint64 totalActiveMs() const;
    QVector<QPair<QString, int>> mostPlayed(int limit) const;
    const PlaybackSession* lastFor(const QString& sheetId) const;
    const PlaybackSession* lastCompletedFor(const QString& sheetId) const;

    static QString formatDuration(qint64 ms);

signals:
    void changed();

private:
    PlaybackHistory();
    bool save() const;
    QVector<PlaybackSession> m_items;
    QTimer m_retention;
};
