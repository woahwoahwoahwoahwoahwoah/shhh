#include "Renewal.h"
#include "Program.h"
#include "Tools.h"
#include "core/update/Package.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QThread>
#include <QtCore/private/qzipreader_p.h>
#include <atomic>

namespace YouTube {

std::function<Http::Response(const Http::Request&)> fetch = [](const Http::Request& request) { return Http::get(request); };

namespace {
constexpr const char* kProject = "yt-dlp/yt-dlp";
constexpr const char* kPackage = "yt-dlp_win.zip";
constexpr qint64 kMostUnpacked = 400LL * 1000 * 1000;

QString home() { return Tools::folder() + QStringLiteral("/yt-dlp"); }
QString note() { return home() + QStringLiteral("/current.json"); }

bool isVersion(const QString& v) {
    static const QRegularExpression re(QStringLiteral("^\\d{4}\\.\\d{1,2}\\.\\d{1,2}(\\.\\d{1,8})?$"));
    return re.match(v).hasMatch();
}

QString plain(const QString& version) {
    QStringList out;
    for (const QString& part : version.split(QLatin1Char('.')).mid(0, 3)) out << QString::number(part.toInt());
    return out.join(QLatin1Char('.'));
}

bool unpack(const QString& zipPath, const QString& folder, const Http::Cancel& cancel, QString* error) {
    const auto fail = [&](const QString& why) { *error = why; return false; };
    const QString damaged = QStringLiteral("The download couldn't be unpacked, so nothing was changed.");
    QZipReader zip(zipPath);
    if (!zip.isReadable()) return fail(damaged);
    const QVector<QZipReader::FileInfo> all = zip.fileInfoList();
    const auto pathOf = [](const QZipReader::FileInfo& f) { return f.filePath.endsWith(QLatin1Char('/')) ? f.filePath.chopped(1) : f.filePath; };
    QSet<QString> folders;
    qint64 whole = 0;
    bool program = false;
    for (const QZipReader::FileInfo& f : all) {
        const QString path = pathOf(f);
        if (f.isSymLink || !Update::safePath(path)) return fail(damaged);
        for (qsizetype at = path.indexOf(QLatin1Char('/')); at > 0; at = path.indexOf(QLatin1Char('/'), at + 1)) folders.insert(path.left(at));
        if (f.isDir || f.filePath != path) folders.insert(path);
        whole += f.size;
        program |= path == QLatin1String("yt-dlp.exe");
    }
    if (!program || whole > kMostUnpacked) return fail(damaged);
    for (const QString& f : std::as_const(folders))
        if (!QDir().mkpath(folder + QLatin1Char('/') + f)) return fail(QStringLiteral("shhh couldn't write to its data folder."));
    for (const QZipReader::FileInfo& f : all) {
        if (cancel.cancelled()) return fail(QStringLiteral("Cancelled"));
        const QString path = pathOf(f);
        if (folders.contains(path)) continue;
        const QByteArray data = zip.fileData(f.filePath);
        if (data.size() != f.size) return fail(damaged);
        QFile out(folder + QLatin1Char('/') + path);
        if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size() || !out.flush())
            return fail(QStringLiteral("%1 couldn't be written: %2").arg(path.section(QLatin1Char('/'), -1), out.errorString()));
    }
    return true;
}
}

Renewed renewed() {
    QFile f(note());
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QString version = QJsonDocument::fromJson(f.readAll()).object().value("version").toString();
    if (!isVersion(version)) return {};
    const QString program = programIn(home() + QLatin1Char('/') + version);
    if (Update::versionOf(program) != plain(version)) return {};
    return {version, program};
}

void forgetRenewed() {
    QFile::remove(note());
    QDir(home()).removeRecursively();
}

void forgetOutdated() {
    const QString mine = Tools::shippedVersion();
    if (const Renewed r = renewed(); !mine.isEmpty() && !r.version.isEmpty() && Updates::compareVersions(r.version, mine) <= 0) forgetRenewed();
}

Newest newest(int status, const QByteArray& body) {
    Newest n;
    if (status == 0) { n.error = QStringLiteral("GitHub can't be reached. Check your internet connection."); return n; }
    if (status == 403 || status == 429) { n.error = QStringLiteral("GitHub got too many requests. Try again later."); return n; }
    if (status < 200 || status >= 300) { n.error = QStringLiteral("GitHub answered with an error (%1).").arg(status); return n; }
    const QJsonObject o = QJsonDocument::fromJson(body).object();
    const QString tag = o.value("tag_name").toString();
    if (!isVersion(tag) || o.value("draft").toBool() || o.value("prerelease").toBool()) { n.error = QStringLiteral("GitHub's answer couldn't be read."); return n; }
    const QString from = QStringLiteral("https://github.com/%1/releases/download/%2/%3").arg(QLatin1String(kProject), tag, QLatin1String(kPackage));
    static const QRegularExpression sha(QStringLiteral("^sha256:([0-9a-fA-F]{64})$"));
    for (const QJsonValue& v : o.value("assets").toArray()) {
        const QJsonObject a = v.toObject();
        if (a.value("name").toString() != QLatin1String(kPackage) || a.value("browser_download_url").toString() != from) continue;
        n.asset.name = QLatin1String(kPackage);
        n.asset.url = from;
        n.asset.size = qint64(a.value("size").toDouble());
        if (const auto m = sha.match(a.value("digest").toString()); m.hasMatch()) n.asset.sha256 = QByteArray::fromHex(m.captured(1).toLatin1());
    }
    if (!n.asset.valid()) { n.error = QStringLiteral("The newest yt-dlp has no download that shhh can check."); return n; }
    n.version = tag;
    return n;
}

Newest askNewest(const Http::Cancel* cancel) {
    Http::Request q;
    q.host = QStringLiteral("api.github.com");
    q.pathAndQuery = QStringLiteral("/repos/%1/releases/latest").arg(QLatin1String(kProject));
    q.headers << QStringLiteral("Accept: application/vnd.github+json");
    q.maxBytes = 4 * 1024 * 1024;
    q.cancel = cancel;
    const Http::Response r = fetch(q);
    return newest(r.status, r.body);
}

bool install(const Newest& n, const Http::Cancel& cancel, const Update::Step& step, QString* error) {
    if (!isVersion(n.version)) { *error = QStringLiteral("GitHub's answer couldn't be read."); return false; }
    const QString zip = home() + QLatin1Char('/') + QLatin1String(kPackage), fresh = home() + QStringLiteral("/new"), folder = home() + QLatin1Char('/') + n.version;
    QDir().mkpath(home());
    if (!Update::download(n.asset, zip, cancel, step, error)) return false;
    const auto fail = [&](const QString& why) {
        *error = why;
        QDir(fresh).removeRecursively();
        return false;
    };
    QDir(fresh).removeRecursively();
    if (!QDir().mkpath(fresh)) return fail(QStringLiteral("shhh couldn't write to its data folder."));
    if (!unpack(zip, fresh, cancel, error)) return fail(*error);
    Program p;
    p.path = programIn(fresh);
    p.arguments = {QStringLiteral("--ignore-config"), QStringLiteral("--version")};
    p.folder = home();
    p.silenceMs = 60000;
    const std::atomic_bool stop{false};
    const Ended e = run(p, stop);
    if (!e.ok() || QString::fromUtf8(e.output).trimmed() != n.version) return fail(QStringLiteral("The new yt-dlp doesn't start on this PC, so shhh keeps the one it has."));
    if (QFileInfo::exists(folder) && !QDir(folder).removeRecursively()) return fail(QStringLiteral("shhh couldn't replace the yt-dlp it has. Try again later."));
    if (!QDir().rename(fresh, folder)) return fail(QStringLiteral("shhh couldn't write to its data folder."));
    QSaveFile f(note());
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(QJsonObject{{"version", n.version}}).toJson()) < 0 || !f.commit())
        return fail(QStringLiteral("shhh couldn't write to its data folder."));
    Update::forgetDownload(zip);
    for (const QFileInfo& old : QDir(home()).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
        if (old.fileName() != n.version) QDir(old.absoluteFilePath()).removeRecursively();
    return true;
}

Renewal& Renewal::instance() {
    static auto* r = [] {
        auto* made = new Renewal;
        made->moveToThread(qApp->thread());
        QObject::connect(qApp, &QCoreApplication::aboutToQuit, made, [made] {
            made->cancel();
            if (made->m_thread) made->m_thread->wait(8000);
        });
        return made;
    }();
    return *r;
}

Renewal::~Renewal() = default;

QString Renewal::version() const { return Tools::find().version; }

void Renewal::set(State s, const QString& problem) {
    m_state = s;
    m_problem = problem;
    emit changed();
}

void Renewal::run(const std::function<void()>& work) {
    auto* thread = QThread::create(work);
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    m_thread = thread;
    thread->start();
}

void Renewal::found(const Newest& n) {
    if (busy()) return;
    m_newest = n;
    if (!n.error.isEmpty()) set(State::Failed, n.error);
    else set(n.newerThan(version()) ? State::Newer : State::Current);
}

void Renewal::look() {
    if (busy()) return;
    m_cancel = std::make_shared<Http::Cancel>();
    set(State::Looking);
    run([this, cancel = m_cancel] {
        const Newest n = askNewest(cancel.get());
        QMetaObject::invokeMethod(this, [this, cancel, n] {
            if (cancel != m_cancel || m_state != State::Looking) return;
            m_state = State::Idle;
            found(n);
        }, Qt::QueuedConnection);
    });
}

void Renewal::get() {
    if (busy() || !m_newest.asset.valid()) return;
    m_cancel = std::make_shared<Http::Cancel>();
    m_part = 0;
    set(State::Getting);
    run([this, cancel = m_cancel, n = m_newest] {
        QString error;
        qint64 shown = -1;
        const bool ok = install(n, *cancel, [this, cancel, &shown](qint64 done, qint64 all) {
            if (all <= 0 || (done - shown < all / 100 && done < all)) return;
            shown = done;
            QMetaObject::invokeMethod(this, [this, cancel, part = double(done) / double(all)] {
                if (cancel != m_cancel) return;
                m_part = part;
                emit changed();
            }, Qt::QueuedConnection);
        }, &error);
        QMetaObject::invokeMethod(this, [this, cancel, ok, error] {
            if (cancel != m_cancel) return;
            if (ok) set(State::Done);
            else if (cancel->cancelled()) set(State::Newer);
            else set(State::Failed, error);
        }, Qt::QueuedConnection);
    });
}

void Renewal::cancel() { if (m_cancel) m_cancel->cancel(); }

}
