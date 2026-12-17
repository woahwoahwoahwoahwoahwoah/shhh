#include "Backups.h"
#include "Paths.h"

#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSettings>

namespace {
constexpr const char* kFormat = "shhh-backup";
constexpr int kVersion = 1;
constexpr qint64 kMaxBackupBytes = 256ll * 1024 * 1024;

QJsonValue readJsonFile(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return QJsonValue();
    const QJsonDocument d = QJsonDocument::fromJson(f.readAll());
    if (d.isArray()) return d.array();
    if (d.isObject()) return d.object();
    return QJsonValue();
}

bool writeFile(const QString& path, const QByteArray& bytes, QString* error) {
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit()) {
        if (error) *error = QStringLiteral("Couldn't write %1: %2").arg(QFileInfo(path).fileName(), f.errorString());
        return false;
    }
    return true;
}

QString dataFile(const char* name) { return QDir(Paths::dataDir()).filePath(QString::fromLatin1(name)); }

QJsonObject readBackup(const QString& path, QString* problem) {
    const QFileInfo fi(path);
    if (!fi.isFile()) { *problem = QStringLiteral("The file doesn't exist"); return {}; }
    if (fi.size() > kMaxBackupBytes) { *problem = QStringLiteral("The file is too large to be a shhh backup"); return {}; }
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) { *problem = QStringLiteral("The file couldn't be opened"); return {}; }
    QJsonParseError err{};
    const QJsonDocument d = QJsonDocument::fromJson(f.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !d.isObject()) { *problem = QStringLiteral("The file is damaged or isn't a shhh backup"); return {}; }
    const QJsonObject o = d.object();
    if (o.value("format").toString() != QLatin1String(kFormat)) { *problem = QStringLiteral("This isn't a shhh backup"); return {}; }
    if (o.value("version").toInt() < 1 || o.value("version").toInt() > kVersion) {
        *problem = QStringLiteral("This backup was made by a newer version of shhh");
        return {};
    }
    if (!o.value("sheets").isArray() || !o.value("settings").isObject()) { *problem = QStringLiteral("The backup is incomplete"); return {}; }
    for (const QJsonValue& v : o.value("sheets").toArray()) {
        const QJsonObject s = v.toObject().value("data").toObject();
        const QString id = v.toObject().value("id").toString();
        if (id.isEmpty() || id.contains('/') || id.contains('\\') || id.contains("..") ||
            s.value("name").toString().trimmed().isEmpty() || !s.value("text").isString()) {
            *problem = QStringLiteral("A sheet in the backup is damaged");
            return {};
        }
    }
    return o;
}
} // namespace

Backups& Backups::instance() {
    static Backups b;
    return b;
}

QString Backups::location() const {
    const QString custom = Paths::settings().value("backup/location").toString();
    const QString dir = custom.isEmpty() ? QDir(Paths::dataDir()).filePath(QStringLiteral("backups")) : custom;
    QDir().mkpath(dir);
    return dir;
}

bool Backups::setLocation(const QString& dir, QString* error) {
    if (dir.isEmpty()) { Paths::settings().remove("backup/location"); emit changed(); return true; }
    if (!QDir().mkpath(dir)) { if (error) *error = QStringLiteral("That folder can't be used"); return false; }
    QFile probe(QDir(dir).filePath(QStringLiteral(".shhh-write-test")));
    if (!probe.open(QIODevice::WriteOnly)) { if (error) *error = QStringLiteral("shhh can't write to that folder"); return false; }
    probe.close();
    probe.remove();
    Paths::settings().setValue("backup/location", QDir::cleanPath(dir));
    emit changed();
    return true;
}

Backups::Frequency Backups::frequency() const {
    const QString f = Paths::settings().value("backup/frequency", "weekly").toString();
    return f == QLatin1String("off") ? Frequency::Off : f == QLatin1String("daily") ? Frequency::Daily : Frequency::Weekly;
}

void Backups::setFrequency(Frequency f) {
    Paths::settings().setValue("backup/frequency", f == Frequency::Off ? "off" : f == Frequency::Daily ? "daily" : "weekly");
    emit changed();
}

QDateTime Backups::lastAutomatic() const {
    return QDateTime::fromString(Paths::settings().value("backup/lastAutomatic").toString(), Qt::ISODate);
}

BackupInfo Backups::inspect(const QString& path) {
    BackupInfo info;
    info.path = path;
    info.bytes = QFileInfo(path).size();
    const QJsonObject o = readBackup(path, &info.problem);
    if (o.isEmpty()) return info;
    info.valid = true;
    info.created = QDateTime::fromString(o.value("created").toString(), Qt::ISODate);
    info.reason = o.value("reason").toString();
    info.appVersion = o.value("app").toString();
    info.sheets = int(o.value("sheets").toArray().size());
    info.collections = int(o.value("collections").toArray().size());
    info.themes = int(o.value("themes").toArray().size());
    info.sessions = int(o.value("history").toArray().size());
    return info;
}

QVector<BackupInfo> Backups::list() const {
    QVector<BackupInfo> out;
    const QDir dir(location());
    for (const QFileInfo& fi : dir.entryInfoList({QStringLiteral("*.shhhbackup")}, QDir::Files))
        out << inspect(fi.absoluteFilePath());
    std::sort(out.begin(), out.end(), [](const BackupInfo& a, const BackupInfo& b) {
        const QDateTime da = a.created.isValid() ? a.created : QFileInfo(a.path).lastModified();
        const QDateTime db = b.created.isValid() ? b.created : QFileInfo(b.path).lastModified();
        return da > db;
    });
    return out;
}

QString Backups::create(const QString& reason, QString* error) {
    QSettings& settings = Paths::settings();
    settings.sync();
    QJsonObject o;
    const QDateTime now = QDateTime::currentDateTime();
    o["format"] = kFormat;
    o["version"] = kVersion;
    o["created"] = now.toString(Qt::ISODate);
    o["reason"] = reason;
    o["app"] = QStringLiteral(SHHH_VERSION);

    QJsonArray sheets;
    const QDir sheetDir(Paths::sheetsDir());
    for (const QFileInfo& fi : sheetDir.entryInfoList({QStringLiteral("*.json")}, QDir::Files)) {
        const QJsonValue data = readJsonFile(fi.absoluteFilePath());
        if (!data.isObject()) continue;
        QJsonObject entry{{"id", fi.completeBaseName()}, {"data", data.toObject()}};
        QFile thumb(sheetDir.filePath(QStringLiteral("thumbs/") + fi.completeBaseName() + QStringLiteral(".png")));
        if (thumb.open(QIODevice::ReadOnly)) entry["thumbnail"] = QString::fromLatin1(thumb.readAll().toBase64());
        sheets.append(entry);
    }
    o["sheets"] = sheets;
    o["collections"] = readJsonFile(dataFile("collections.json")).toArray();
    o["themes"] = readJsonFile(dataFile("themes.json")).toArray();
    o["history"] = readJsonFile(dataFile("history.json")).toArray();
    QJsonObject values;
    for (const QString& key : settings.allKeys()) {
        if (key.startsWith(QLatin1String("backup/"))) continue;   // where backups go stays a property of this PC
        values[key] = QJsonValue::fromVariant(settings.value(key));
    }
    o["settings"] = values;

    const QString base = QStringLiteral("shhh-%1%2").arg(now.toString("yyyy-MM-dd-HHmmss"),
                                                        reason == QLatin1String("Automatic") ? QStringLiteral("-auto") : QString());
    QString path = QDir(location()).filePath(base + QStringLiteral(".shhhbackup"));
    for (int n = 2; QFile::exists(path); ++n)   // never overwrite an existing backup
        path = QDir(location()).filePath(QStringLiteral("%1-%2.shhhbackup").arg(base).arg(n));
    if (!writeFile(path, QJsonDocument(o).toJson(QJsonDocument::Compact), error)) return {};
    if (reason == QLatin1String("Automatic")) {
        settings.setValue("backup/lastAutomatic", now.toString(Qt::ISODate));
        pruneAutomatic();
    }
    emit changed();
    return path;
}

bool Backups::restore(const QString& path, QString* error, QString* safetyBackup) {
    QString problem;
    const QJsonObject o = readBackup(path, &problem);
    if (o.isEmpty()) { if (error) *error = problem; return false; }
    // Keep what's here now before anything is replaced.
    const QString safety = create(QStringLiteral("Before restoring"), error);
    if (safety.isEmpty()) return false;
    if (safetyBackup) *safetyBackup = safety;

    const QDir sheetDir(Paths::sheetsDir());
    for (const QFileInfo& fi : sheetDir.entryInfoList({QStringLiteral("*.json")}, QDir::Files)) QFile::remove(fi.absoluteFilePath());
    const QDir thumbs(Paths::sub(QStringLiteral("sheets/thumbs")));
    for (const QFileInfo& fi : thumbs.entryInfoList({QStringLiteral("*.png")}, QDir::Files)) QFile::remove(fi.absoluteFilePath());
    for (const QJsonValue& v : o.value("sheets").toArray()) {
        const QJsonObject entry = v.toObject();
        const QString id = entry.value("id").toString();
        if (!writeFile(sheetDir.filePath(id + QStringLiteral(".json")),
                       QJsonDocument(entry.value("data").toObject()).toJson(QJsonDocument::Indented), error))
            return false;
        const QByteArray png = QByteArray::fromBase64(entry.value("thumbnail").toString().toLatin1());
        if (!png.isEmpty()) writeFile(thumbs.filePath(id + QStringLiteral(".png")), png, nullptr);
    }
    auto writeArray = [&](const char* file, const char* key) {
        return writeFile(dataFile(file), QJsonDocument(o.value(key).toArray()).toJson(QJsonDocument::Compact), error);
    };
    if (!writeArray("collections.json", "collections") || !writeArray("themes.json", "themes") ||
        !writeArray("history.json", "history"))
        return false;

    QSettings& settings = Paths::settings();
    const QString keepLocation = settings.value("backup/location").toString();
    const QString keepFrequency = settings.value("backup/frequency").toString();
    const QString keepLast = settings.value("backup/lastAutomatic").toString();
    settings.clear();
    const QJsonObject values = o.value("settings").toObject();
    for (auto it = values.begin(); it != values.end(); ++it) settings.setValue(it.key(), it.value().toVariant());
    if (!keepLocation.isEmpty()) settings.setValue("backup/location", keepLocation);
    if (!keepFrequency.isEmpty()) settings.setValue("backup/frequency", keepFrequency);
    if (!keepLast.isEmpty()) settings.setValue("backup/lastAutomatic", keepLast);
    settings.sync();
    emit changed();
    return true;
}

bool Backups::remove(const QString& path, QString* error) {
    if (QFileInfo(path).suffix() != QLatin1String("shhhbackup") || !QFile::remove(path)) {
        if (error) *error = QStringLiteral("Couldn't delete the backup");
        return false;
    }
    emit changed();
    return true;
}

void Backups::pruneAutomatic() {
    int kept = 0;
    for (const BackupInfo& b : list()) {
        if (!b.automatic()) continue;
        if (++kept > kKeepAutomatic) QFile::remove(b.path);
    }
}

bool Backups::maybeAutoBackup() {
    const Frequency f = frequency();
    if (f == Frequency::Off) return false;
    const QDateTime last = lastAutomatic();
    const int days = f == Frequency::Daily ? 1 : 7;
    if (last.isValid() && last.addDays(days) > QDateTime::currentDateTime()) return false;
    return !create(QStringLiteral("Automatic")).isEmpty();
}
