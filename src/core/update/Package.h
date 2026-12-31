#pragma once
#include "Download.h"

#include <QSet>
#include <QStringList>
#include <QVector>

namespace Update {

constexpr const char* kProgram = "shhh.exe";
constexpr const char* kList = "app/release.json";
constexpr const char* kFolder = "shhh-update";
inline constexpr const char* kStages[] = {"", "ready", "swapping", "trying", "done", "failed"};

struct Entry {
    QString path;
    qint64 size = 0;
    QByteArray sha256;
};

struct Contents {
    QString release;
    QVector<Entry> files;
    bool valid() const { return !release.isEmpty() && !files.isEmpty(); }
    QSet<QString> names() const;
    QByteArray json() const;
    static Contents parse(const QByteArray& json);
    static Contents of(const QString& folder);
};

struct Plan {
    enum class Stage { None, Ready, Swapping, Trying, Done, Failed } stage = Stage::None;
    QString from, to, problem;
    QStringList put, gone;
    static Plan read(const QString& install);
    bool write(const QString& install) const;
};

struct Installer {
    bool (*able)(const QString& install, QString* why);
    bool (*unpack)(const QString& zip, const QString& version, const QString& install, const Http::Cancel& cancel, const Step& step, Plan* plan, QString* error);
};

QString folderOf(const QString& install);
QString planFile(const QString& install);
bool safePath(const QString& path);
QString versionOf(const QString& program);

}
