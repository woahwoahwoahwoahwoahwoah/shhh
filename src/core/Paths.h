#pragma once
#include <QDir>
#include <QSettings>
#include <QStandardPaths>
#include <QString>

// Local storage layout: %LOCALAPPDATA%\shhh\{settings.ini, sheets\}
// SHHH_DATA_DIR overrides the location (used by the test suite). The sheets folder can be
// another one of your choosing (Settings › Application, "sheets/folder").
namespace Paths {

inline QString dataDir() {
    static const QString dir = [] {
        QString d = qEnvironmentVariable("SHHH_DATA_DIR");
        if (d.isEmpty())
            d = QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)).filePath(QStringLiteral("shhh"));
        QDir().mkpath(d);
        return d;
    }();
    return dir;
}

inline QString sub(const QString& name) {
    QString d = QDir(dataDir()).filePath(name);
    QDir().mkpath(d);
    return d;
}

inline QSettings& settings() {
    static QSettings s(QDir(dataDir()).filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    return s;
}

inline QString defaultSheetsDir() { return QDir(dataDir()).filePath(QStringLiteral("sheets")); }

// Your sheets: the folder you chose, else the one in the data folder. A chosen folder that
// can't be reached now (a drive that isn't there) falls back to the default, never to nothing.
inline QString sheetsDir() {
    const QString chosen = settings().value(QStringLiteral("sheets/folder")).toString();
    if (!chosen.isEmpty() && (QDir(chosen).exists() || QDir().mkpath(chosen))) return QDir(chosen).absolutePath();
    QDir().mkpath(defaultSheetsDir());
    return defaultSheetsDir();
}
inline bool sheetsDirIsCustom() { return !settings().value(QStringLiteral("sheets/folder")).toString().isEmpty(); }

} // namespace Paths
