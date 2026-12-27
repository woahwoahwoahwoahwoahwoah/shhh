#pragma once
#include <QDateTime>
#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QTimer>

class DownloadWatch : public QObject {
    Q_OBJECT
public:
    explicit DownloadWatch(QObject* parent = nullptr);
    bool start(const QString& folder = {});
    void stop();
    bool active() const { return !m_folder.isEmpty(); }
    QString folder() const { return m_folder; }
    static bool wanted(const QString& path);
    static constexpr int kMinutes = 30;

signals:
    void found(const QString& path);
    void ended();

private:
    void look();
    QFileSystemWatcher m_watcher;
    QTimer m_settle, m_end;
    QString m_folder;
    QHash<QString, QDateTime> m_known;
    QHash<QString, qint64> m_growing;
};
