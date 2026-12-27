#include "Package.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStorageInfo>
#include <QtCore/private/qzipreader_p.h>
#include <algorithm>
#include <vector>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace Update {

namespace {
constexpr const char* kStages[] = {"", "ready", "swapping", "trying", "done", "failed"};

QString folderOf(const QString& install) { return QDir(install).filePath(QLatin1String(kFolder)); }
QString planFile(const QString& install) { return QDir(folderOf(install)).filePath(QStringLiteral("state.json")); }

QStringList strings(const QJsonValue& v) {
    QStringList out;
    for (const QJsonValue& x : v.toArray()) out << x.toString();
    return out;
}

QString megabytes(qint64 bytes) { return QStringLiteral("%1 MB").arg(std::max<qint64>(1, bytes / 1000000)); }

void hide(const QString& folder) {
#ifdef Q_OS_WIN
    SetFileAttributesW(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(folder).utf16()), FILE_ATTRIBUTE_HIDDEN);
#else
    Q_UNUSED(folder);
#endif
}
}

bool safePath(const QString& path) {
    if (path.isEmpty() || path.size() > 220 || path.startsWith(QLatin1Char('/')) || path.contains(QLatin1Char('\\')) || path.contains(QLatin1Char(':'))) return false;
    for (const QChar c : path) if (c.unicode() < 0x20 || QStringLiteral("<>\"|?*").contains(c)) return false;
    for (const QString& part : path.split(QLatin1Char('/')))
        if (part.isEmpty() || part == QLatin1String(".") || part == QLatin1String("..") || part.endsWith(QLatin1Char('.')) || part.endsWith(QLatin1Char(' '))) return false;
    return path.section(QLatin1Char('/'), 0, 0).compare(QLatin1String(kFolder), Qt::CaseInsensitive) != 0;
}

QString staged(const QString& install, const QString& path) { return folderOf(install) + QStringLiteral("/new") + (path.isEmpty() ? QString() : QLatin1Char('/') + path); }
QString kept(const QString& install, const QString& path) { return folderOf(install) + QStringLiteral("/old") + (path.isEmpty() ? QString() : QLatin1Char('/') + path); }

QSet<QString> Contents::names() const {
    QSet<QString> all;
    for (const Entry& e : files) all.insert(e.path.toLower());
    return all;
}

QByteArray Contents::json() const {
    QJsonArray list;
    for (const Entry& e : files) list << QJsonObject{{"path", e.path}, {"size", double(e.size)}, {"sha256", QString::fromLatin1(e.sha256.toHex())}};
    return QJsonDocument(QJsonObject{{"format", "shhh-release"}, {"release", release}, {"files", list}}).toJson(QJsonDocument::Compact);
}

Contents Contents::parse(const QByteArray& json) {
    Contents c;
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    if (o.value("format").toString() != QLatin1String("shhh-release")) return c;
    for (const QJsonValue& v : o.value("files").toArray()) {
        const QJsonObject f = v.toObject();
        Entry e{f.value("path").toString(), qint64(f.value("size").toDouble(-1)), QByteArray::fromHex(f.value("sha256").toString().toLatin1())};
        if (!safePath(e.path) || e.size < 0 || e.sha256.size() != 32) return {};
        c.files << e;
    }
    c.release = o.value("release").toString();
    return c;
}

Contents Contents::of(const QString& folder) {
    QFile f(QDir(folder).filePath(QLatin1String(kList)));
    return f.open(QIODevice::ReadOnly) ? parse(f.readAll()) : Contents();
}

Plan Plan::read(const QString& install) {
    Plan p;
    QFile f(planFile(install));
    if (!f.open(QIODevice::ReadOnly)) return p;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    if (o.value("format").toString() != QLatin1String("shhh-update")) return p;
    for (int i = 1; i < int(std::size(kStages)); ++i)
        if (o.value("stage").toString() == QLatin1String(kStages[i])) p.stage = Stage(i);
    p.from = o.value("from").toString();
    p.to = o.value("to").toString();
    p.problem = o.value("problem").toString();
    p.put = strings(o.value("put"));
    p.gone = strings(o.value("gone"));
    for (const QString& path : p.put + p.gone) if (!safePath(path)) return {};
    return p;
}

bool Plan::write(const QString& install) const {
    if (!QDir().mkpath(folderOf(install))) return false;
    hide(folderOf(install));
    QSaveFile f(planFile(install));
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(QJsonObject{{"format", "shhh-update"}, {"stage", kStages[int(stage)]}, {"from", from}, {"to", to}, {"problem", problem},
                                      {"put", QJsonArray::fromStringList(put)}, {"gone", QJsonArray::fromStringList(gone)}}).toJson());
    return f.commit();
}

QString versionOf(const QString& program) {
#ifdef Q_OS_WIN
    const std::wstring path = QDir::toNativeSeparators(program).toStdWString();
    const DWORD size = GetFileVersionInfoSizeW(path.c_str(), nullptr);
    if (!size) return {};
    std::vector<BYTE> data(size);
    VS_FIXEDFILEINFO* info = nullptr;
    UINT length = 0;
    if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data()) || !VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&info), &length) || !info) return {};
    return QStringLiteral("%1.%2.%3").arg(HIWORD(info->dwProductVersionMS)).arg(LOWORD(info->dwProductVersionMS)).arg(HIWORD(info->dwProductVersionLS));
#else
    Q_UNUSED(program);
    return {};
#endif
}

bool unpack(const QString& zipPath, const QString& version, const QString& install, const Http::Cancel& cancel, const Step& step, Plan* plan, QString* error) {
    const auto fail = [&](const QString& why) {
        *error = why;
        QDir(folderOf(install)).removeRecursively();
        return false;
    };
    const QString damaged = QStringLiteral("The download isn't a shhh release shhh can read, so nothing was changed");
    QZipReader zip(zipPath);
    if (!zip.isReadable()) return fail(damaged);
    const QVector<QZipReader::FileInfo> all = zip.fileInfoList();
    const QString top = all.isEmpty() ? QString() : all.first().filePath.section(QLatin1Char('/'), 0, 0) + QLatin1Char('/');
    QHash<QString, qint64> inZip;
    for (const QZipReader::FileInfo& f : all) {
        if (f.isDir || f.filePath.endsWith(QLatin1Char('/'))) continue;
        const QString path = f.filePath.mid(top.size());
        if (!f.filePath.startsWith(top) || f.isSymLink || !safePath(path)) return fail(damaged);
        inZip.insert(path, f.size);
    }
    if (!inZip.contains(QLatin1String(kProgram))) return fail(damaged);

    Contents fresh = Contents::parse(zip.fileData(top + QLatin1String(kList)));
    const bool listed = fresh.valid();
    if (listed) {
        if (fresh.release != version || fresh.files.size() != inZip.size() - 1) return fail(damaged);
        for (const Entry& e : std::as_const(fresh.files)) if (inZip.value(e.path, -1) != e.size) return fail(damaged);
    } else {
        fresh = {version, {}};
        for (auto it = inZip.cbegin(); it != inZip.cend(); ++it) if (it.key() != QLatin1String(kList)) fresh.files << Entry{it.key(), it.value(), {}};
        std::sort(fresh.files.begin(), fresh.files.end(), [](const Entry& a, const Entry& b) { return a.path < b.path; });
    }

    QDir(folderOf(install)).removeRecursively();
    if (!QDir().mkpath(staged(install))) return fail(QStringLiteral("shhh can't write to its own folder"));
    hide(folderOf(install));
    const Contents old = Contents::of(install);
    const QSet<QString> mine = old.names(), theirs = fresh.names();
    const QDir here(install);
    Plan made;
    made.stage = Plan::Stage::Ready;
    made.from = QStringLiteral(SHHH_VERSION);
    made.to = version;
    qint64 done = 0, whole = 0;
    for (const Entry& e : std::as_const(fresh.files)) whole += e.size;
    for (Entry& e : fresh.files) {
        if (cancel.cancelled()) return fail(QStringLiteral("Cancelled"));
        const QString now = here.filePath(e.path);
        const QFileInfo there(now);
        const bool same = !e.sha256.isEmpty() && there.isFile() && there.size() == e.size && hashOf(now, &cancel) == e.sha256;
        if (!same) {
            if (there.exists() && old.valid() && !mine.contains(e.path.toLower()))
                return fail(QStringLiteral("There is a file of yours in shhh's folder where the update needs its own: %1. Move it, then try again").arg(e.path));
            const QByteArray data = zip.fileData(top + e.path);
            const QByteArray sum = QCryptographicHash::hash(data, QCryptographicHash::Sha256);
            if (data.size() != e.size || (!e.sha256.isEmpty() && sum != e.sha256)) return fail(damaged);
            e.sha256 = sum;
            if (const qint64 room = QStorageInfo(install).bytesAvailable(); room >= 0 && room < e.size + 20 * 1000 * 1000)
                return fail(QStringLiteral("There isn't enough free space beside shhh to unpack the update (%1 free)").arg(megabytes(room)));
            const QString to = staged(install, e.path);
            QDir().mkpath(QFileInfo(to).absolutePath());
            QFile f(to);
            if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.flush()) return fail(QStringLiteral("%1 couldn't be written: %2").arg(e.path, f.errorString()));
            f.close();
            made.put << e.path;
        }
        done += e.size;
        if (step) step(done, whole);
    }
    QDir().mkpath(QFileInfo(staged(install, QLatin1String(kList))).absolutePath());
    QFile list(staged(install, QLatin1String(kList)));
    if (!list.open(QIODevice::WriteOnly) || list.write(fresh.json()) < 0) return fail(QStringLiteral("The update couldn't be written: %1").arg(list.errorString()));
    list.close();
    made.put << QLatin1String(kList);
    for (const Entry& e : old.files) if (!theirs.contains(e.path.toLower())) made.gone << e.path;

    const QString program = made.put.contains(QLatin1String(kProgram)) ? staged(install, QLatin1String(kProgram)) : here.filePath(QLatin1String(kProgram));
    if (versionOf(program) != version) return fail(QStringLiteral("The program in the download isn't shhh %1, so nothing was changed").arg(version));
    if (!made.write(install)) return fail(QStringLiteral("shhh can't write to its own folder"));
    *plan = made;
    return true;
}

}
