#pragma once
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QString>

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

inline QString shipped(const QString& name) {
    const QDir home(QCoreApplication::applicationDirPath());
    const QString packed = home.filePath(QStringLiteral("app/") + name);
    return QFileInfo::exists(packed) ? packed : home.filePath(name);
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

inline QString sheetsDir() {
    const QString chosen = settings().value(QStringLiteral("sheets/folder")).toString();
    if (!chosen.isEmpty() && (QDir(chosen).exists() || QDir().mkpath(chosen))) return QDir(chosen).absolutePath();
    QDir().mkpath(defaultSheetsDir());
    return defaultSheetsDir();
}
inline bool sheetsDirIsCustom() { return !settings().value(QStringLiteral("sheets/folder")).toString().isEmpty(); }

}
