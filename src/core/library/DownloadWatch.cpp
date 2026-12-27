#include "DownloadWatch.h"
#include "core/transcribe/ScoreFile.h"

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

DownloadWatch::DownloadWatch(QObject* parent) : QObject(parent) {
    m_settle.setSingleShot(true);
    m_settle.setInterval(500);
    m_end.setSingleShot(true);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_settle.start(); });
    connect(&m_settle, &QTimer::timeout, this, &DownloadWatch::look);
    connect(&m_end, &QTimer::timeout, this, [this] {
        stop();
        emit ended();
    });
}

bool DownloadWatch::wanted(const QString& path) {
    const QString suffix = QFileInfo(path).suffix().toLower();
    return Transcribe::isScoreFile(path) || suffix == QLatin1String("mid") || suffix == QLatin1String("midi");
}

bool DownloadWatch::start(const QString& folder) {
    stop();
    const QString where = folder.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::DownloadLocation) : folder;
    if (where.isEmpty() || !QDir(where).exists() || !m_watcher.addPath(where)) return false;
    m_folder = where;
    for (const QFileInfo& f : QDir(where).entryInfoList(QDir::Files)) if (wanted(f.filePath())) m_known.insert(f.filePath(), f.lastModified());
    m_end.start(kMinutes * 60 * 1000);
    return true;
}

void DownloadWatch::stop() {
    if (!m_folder.isEmpty()) m_watcher.removePath(m_folder);
    m_folder.clear();
    m_known.clear();
    m_growing.clear();
    m_settle.stop();
    m_end.stop();
}

void DownloadWatch::look() {
    if (!active()) return;
    QString ready;
    bool again = false;
    for (const QFileInfo& f : QDir(m_folder).entryInfoList(QDir::Files, QDir::Time)) {
        const QString path = f.filePath();
        if (!wanted(path) || m_known.value(path) == f.lastModified()) continue;
        if (f.size() == 0 || m_growing.value(path, -1) != f.size()) {
            m_growing.insert(path, f.size());
            again = true;
            continue;
        }
        m_known.insert(path, f.lastModified());
        m_growing.remove(path);
        if (ready.isEmpty()) ready = path;
    }
    if (again) m_settle.start();
    if (!ready.isEmpty()) emit found(ready);
}
