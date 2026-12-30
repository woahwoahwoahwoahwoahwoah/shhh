#include "Shelf.h"
#include "Tools.h"
#include "core/audio/AudioStore.h"
#include "core/audio/Decoder.h"
#include "core/transcribe/Store.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QTimer>
#include <QUuid>
#include <utility>

namespace YouTube::Shelf {

namespace {
QMutex g_lock;
QSet<QString> g_made;
QHash<QString, int> g_held;

bool held(const QString& folder) {
    QMutexLocker l(&g_lock);
    return g_held.value(folder) > 0;
}

QString aboutFile(const QString& folder) { return folder + QStringLiteral("/about.json"); }

void removeSoon(const QString& path, int tries = 40) {
    if (QFile::remove(path) || !QFile::exists(path) || tries <= 0 || !qApp) return;
    QTimer::singleShot(250, qApp, [path, tries] { removeSoon(path, tries - 1); });
}

QStringList videosIn(const QString& folder) {
    QStringList out;
    for (const QFileInfo& fi : QDir(folder).entryInfoList(QDir::Files)) if (Audio::isVideoExtension(fi.suffix())) out << fi.absoluteFilePath();
    return out;
}
}

QString folder() {
    const QString d = Tools::folder() + QStringLiteral("/media");
    QDir().mkpath(d);
    return d;
}

QString newFolder() {
    const QString name = QUuid::createUuid().toString(QUuid::Id128).left(12), made = folder() + QLatin1Char('/') + name;
    if (!QDir().mkpath(made)) return {};
    QMutexLocker l(&g_lock);
    g_made.insert(name);
    return made;
}

QString folderOf(const QString& path) {
    if (path.isEmpty()) return {};
    const QString root = QDir::cleanPath(QFileInfo(folder()).absoluteFilePath()) + QLatin1Char('/'), full = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    if (!full.startsWith(root, Qt::CaseInsensitive)) return {};
    const QString name = full.mid(root.size()).section(QLatin1Char('/'), 0, 0);
    static const QRegularExpression made(QStringLiteral("^[0-9a-f]{12}$"));
    return made.match(name).hasMatch() ? root + name : QString();
}

QString nameFor(const QString& title, const QString& id) {
    static const QRegularExpression bad(QStringLiteral("[\\\\/:*?\"<>|#%\\x{0000}-\\x{001f}\\x{007f}]")), device(QStringLiteral("^(?:con|prn|aux|nul|com\\d|lpt\\d)(?:\\..*)?$"), QRegularExpression::CaseInsensitiveOption);
    QString name = title;
    name.replace(bad, QStringLiteral(" "));
    name = name.simplified().left(80);
    if (!name.isEmpty() && name.back().isHighSurrogate()) name.chop(1);
    while (name.endsWith(QLatin1Char('.')) || name.endsWith(QLatin1Char(' '))) name.chop(1);
    while (name.startsWith(QLatin1Char('.')) || name.startsWith(QLatin1Char(' '))) name.remove(0, 1);
    if (name.isEmpty() || device.match(name).hasMatch()) name = QStringLiteral("YouTube video ") + id;
    return name;
}

bool note(const Media& m) {
    const QString in = folderOf(m.path);
    if (in.isEmpty()) return false;
    QSaveFile f(aboutFile(in));
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(QJsonObject{{"title", m.title}, {"address", m.address}, {"seconds", m.seconds}, {"sound", QFileInfo(m.sound).fileName()}}).toJson());
    return f.commit();
}

Media at(const QString& path) {
    const QString in = folderOf(path);
    QFile f(aboutFile(in));
    if (in.isEmpty() || !f.open(QIODevice::ReadOnly)) return {};
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    Media m;
    m.path = path;
    m.title = o.value("title").toString();
    m.address = o.value("address").toString();
    m.seconds = o.value("seconds").toDouble();
    if (const QString sound = QFileInfo(o.value("sound").toString()).fileName(); !sound.isEmpty()) m.sound = in + QLatin1Char('/') + sound;
    return m;
}

bool used(const QString& path) {
    const QString in = folderOf(path);
    if (in.isEmpty()) return false;
    for (const Audio::Store* store : {&Audio::Store::instance(), &Audio::Store::video()})
        for (const Audio::Record& r : store->all()) if (folderOf(r.sourcePath) == in) return true;
    return false;
}

void drop(const QString& path) {
    if (const QString in = folderOf(path); !in.isEmpty()) Transcribe::removeFolder(in);
}

void dropUnused(const QString& path) { if (const QString in = folderOf(path); !in.isEmpty() && !held(in) && !used(path)) drop(path); }

void Hold::reset(const QString& path) {
    const QString next = folderOf(path), before = std::exchange(m_folder, next);
    {
        QMutexLocker l(&g_lock);
        if (!next.isEmpty()) ++g_held[next];
        if (!before.isEmpty() && --g_held[before] <= 0) g_held.remove(before);
    }
    if (!before.isEmpty()) dropUnused(before + QStringLiteral("/about.json"));
}

void letVideoGo(const QString& path) {
    const QString in = folderOf(path);
    if (in.isEmpty() || held(in)) return;
    if (!used(path)) { drop(path); return; }
    const QStringList videos = videosIn(in);
    if (videos.isEmpty()) return;
    const QString sound = at(path).sound;
    for (Audio::Store* store : {&Audio::Store::instance(), &Audio::Store::video()}) {
        QVector<Audio::Record> moved;
        for (const Audio::Record& r : store->all()) if (folderOf(r.sourcePath) == in && r.sourcePath != sound) moved << r;
        for (Audio::Record& r : moved) {
            if (!QFileInfo(sound).isFile()) continue;
            r.sourcePath = sound;
            store->put(r);
        }
    }
    for (const QString& v : videos) removeSoon(v);
}

void tidy() {
    for (const QFileInfo& fi : QDir(folder()).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        {
            QMutexLocker l(&g_lock);
            if (g_made.contains(fi.fileName())) continue;
        }
        letVideoGo(fi.absoluteFilePath() + QStringLiteral("/about.json"));
        QDir(fi.absoluteFilePath() + QStringLiteral("/parts")).removeRecursively();
    }
}

}
