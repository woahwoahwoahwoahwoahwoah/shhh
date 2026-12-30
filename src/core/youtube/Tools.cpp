#include "Tools.h"
#include "Renewal.h"
#include "core/Paths.h"
#include "core/Updates.h"
#include "core/update/Package.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>

namespace YouTube {

namespace {
QString shippedYtDlp() { return programIn(Paths::shipped(QStringLiteral("youtube/yt-dlp"))); }
bool there(const QString& path) { const QFileInfo fi(path); return fi.isFile() && fi.size() > 0; }
}

std::function<Tools()> substitute;

QString programIn(const QString& folder) { return folder + QStringLiteral("/yt-dlp.exe"); }

QString shortPath(const QString& path) {
    const QString home = QCoreApplication::applicationDirPath() + QLatin1Char('/');
    if (!path.startsWith(home, Qt::CaseInsensitive)) return QFileInfo(path).fileName();
    const QString in = path.mid(home.size()), app = QStringLiteral("app/");
    return in.startsWith(app) || !QFileInfo::exists(home + QLatin1String(Update::kList)) ? in : app + in;
}

QString Tools::folder() { return Paths::sub(QStringLiteral("youtube")); }

QString Tools::shippedVersion() { return Update::versionOf(shippedYtDlp()); }

Tools Tools::find() {
    if (substitute) return substitute();
    Tools t;
    t.ytDlp = shippedYtDlp();
    t.ffmpeg = Paths::shipped(QStringLiteral("youtube/ffmpeg/ffmpeg.exe"));
    t.node = Paths::shipped(QStringLiteral("librescore/node_modules/node-win-x64/bin/node.exe"));
    t.version = shippedVersion();
    if (const Renewed newer = renewed(); !newer.version.isEmpty() && (t.version.isEmpty() || Updates::compareVersions(newer.version, t.version) > 0)) {
        t.ytDlp = newer.program;
        t.version = newer.version;
        t.own = false;
    }
    for (const QString& part : {t.ytDlp, t.ffmpeg, t.node})
        if (!there(part)) { t.trouble = Trouble::of(Trouble::Missing, shortPath(part)); break; }
    return t;
}

Trouble Tools::inspect() {
    const QString home = QCoreApplication::applicationDirPath();
    const Update::Contents list = Update::Contents::of(home);
    for (const Update::Entry& e : list.files) {
        if (!e.path.startsWith(QLatin1String("app/youtube/")) && !e.path.endsWith(QLatin1String("/node.exe"))) continue;
        const QString path = home + QLatin1Char('/') + e.path;
        const QFileInfo fi(path);
        if (!fi.isFile()) return Trouble::of(Trouble::Missing, e.path);
        if (fi.size() != e.size || Update::hashOf(path) != e.sha256) return Trouble::of(Trouble::Damaged, e.path);
    }
    return {};
}

}
