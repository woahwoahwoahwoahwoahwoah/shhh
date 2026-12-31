#include "Package.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <string>
#include <vector>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace Update {

namespace {
QStringList strings(const QJsonValue& v) {
    QStringList out;
    for (const QJsonValue& x : v.toArray()) out << x.toString();
    return out;
}
}

QString folderOf(const QString& install) { return QDir(install).filePath(QLatin1String(kFolder)); }
QString planFile(const QString& install) { return QDir(folderOf(install)).filePath(QStringLiteral("state.json")); }

bool safePath(const QString& path) {
    if (path.isEmpty() || path.size() > 220 || path.startsWith(QLatin1Char('/')) || path.contains(QLatin1Char('\\')) || path.contains(QLatin1Char(':'))) return false;
    for (const QChar c : path) if (c.unicode() < 0x20 || QStringLiteral("<>\"|?*").contains(c)) return false;
    for (const QString& part : path.split(QLatin1Char('/')))
        if (part.isEmpty() || part == QLatin1String(".") || part == QLatin1String("..") || part.endsWith(QLatin1Char('.')) || part.endsWith(QLatin1Char(' '))) return false;
    return path.section(QLatin1Char('/'), 0, 0).compare(QLatin1String(kFolder), Qt::CaseInsensitive) != 0;
}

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

}
