#include "core/Backups.h"
#include "core/Updates.h"
#include "core/update/Install.h"
#include "core/update/Updater.h"
#include "ui/shell/UpdateDialog.h"
#include <QCryptographicHash>
#include <QDirIterator>
#include <QHash>
#include <QProgressBar>
#include <QStandardPaths>
#include <QTextBrowser>
#include <QtCore/private/qzipwriter_p.h>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {
QByteArray sha(const QByteArray& data) { return QCryptographicHash::hash(data, QCryptographicHash::Sha256); }

bool putFile(const QString& path, const QByteArray& data) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(data) == data.size();
}

QByteArray fileData(const QString& path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

QHash<QString, QByteArray> filesIn(const QString& folder) {
    QHash<QString, QByteArray> out;
    QDirIterator it(folder, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = QDir(folder).relativeFilePath(it.next());
        if (!path.startsWith(QLatin1String(Update::kFolder))) out.insert(path, sha(fileData(QDir(folder).filePath(path))));
    }
    return out;
}

QByteArray programOf(const QString& version) {
#ifdef Q_OS_WIN
    static QHash<QString, QByteArray> made;
    if (made.contains(version)) return made.value(version);
    QTemporaryDir tmp;
    const QString path = tmp.filePath("program.exe");
    if (!QFile::copy(QStandardPaths::findExecutable("where.exe"), path)) return {};
    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    const QStringList n = version.split('.');
    const WORD parts[4] = {n.value(0).toUShort(), n.value(1).toUShort(), n.value(2).toUShort(), 0};
    struct {
        WORD length, valueLength, type;
        WCHAR key[16];
        WORD pad;
        VS_FIXEDFILEINFO info;
    } v{};
    v.length = sizeof v;
    v.valueLength = sizeof v.info;
    memcpy(v.key, L"VS_VERSION_INFO", sizeof v.key);
    v.info.dwSignature = 0xFEEF04BD;
    v.info.dwStrucVersion = 0x00010000;
    v.info.dwFileVersionMS = v.info.dwProductVersionMS = MAKELONG(parts[1], parts[0]);
    v.info.dwFileVersionLS = v.info.dwProductVersionLS = MAKELONG(parts[3], parts[2]);
    v.info.dwFileOS = VOS_NT_WINDOWS32;
    v.info.dwFileType = VFT_APP;
    HANDLE h = BeginUpdateResourceW(QDir::toNativeSeparators(path).toStdWString().c_str(), TRUE);
    UpdateResourceW(h, MAKEINTRESOURCEW(16), MAKEINTRESOURCEW(1), MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), &v, sizeof v);
    EndUpdateResourceW(h, FALSE);
    made.insert(version, fileData(path));
    return made.value(version);
#else
    Q_UNUSED(version);
    return {};
#endif
}

using FileSet = QMap<QString, QByteArray>;

QByteArray listOf(const QString& version, const FileSet& files) {
    Update::Contents c{version, {}};
    for (auto it = files.begin(); it != files.end(); ++it) c.files << Update::Entry{it.key(), it.value().size(), sha(it.value())};
    return c.json();
}

QByteArray zipOf(const QString& version, const FileSet& files, const QByteArray& list) {
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    QZipWriter zip(&buffer);
    const QString top = QStringLiteral("shhh-%1/").arg(version);
    for (auto it = files.begin(); it != files.end(); ++it) zip.addFile(top + it.key(), it.value());
    if (!list.isEmpty()) zip.addFile(top + Update::kList, list);
    zip.close();
    return data;
}

void layDown(const QString& folder, const QString& version, const FileSet& files) {
    for (auto it = files.begin(); it != files.end(); ++it) putFile(QDir(folder).filePath(it.key()), it.value());
    putFile(QDir(folder).filePath(Update::kList), listOf(version, files));
}

struct Shop {
    QByteArray zip;
    QString api = QStringLiteral("{}");
    int cutAfter = -1, cuts = 0, asked = 0, ranged = 0;
    bool noRange = false;
    QString elsewhere;
    int slowMs = 0;
    Http::Response serve(const Http::Request& q) {
        Http::Response r;
        ++asked;
        if (q.host == "api.github.com") {
            r.status = 200;
            r.body = api.toUtf8();
            r.etag = "W/\"one\"";
            for (const QString& h : q.headers) if (h == "If-None-Match: W/\"one\"") { r.status = 304; r.body.clear(); }
            return r;
        }
        if (q.host == "github.com") {
            r.status = 302;
            r.location = elsewhere.isEmpty() ? QStringLiteral("https://release-assets.githubusercontent.com/files/one?sig=a%2Bb") : elsewhere;
            return r;
        }
        qint64 from = 0;
        for (const QString& h : q.headers)
            if (h.startsWith("Range: bytes=")) { from = h.mid(13).chopped(1).toLongLong(); ++ranged; }
        if (noRange) from = 0;
        r.status = from ? 206 : 200;
        for (qint64 at = from; at < zip.size();) {
            if (q.cancel && q.cancel->cancelled()) { r.status = 0; r.error = "Cancelled"; return r; }
            if (cutAfter >= 0 && cuts > 0 && at - from >= cutAfter) { --cuts; r.status = 0; r.error = "The connection was cut"; return r; }
            const qint64 size = std::min<qint64>(4096, zip.size() - at);
            if (!q.sink(r.status, zip.constData() + at, size)) { r.truncated = true; return r; }
            at += size;
            if (slowMs) QThread::msleep(slowMs);
        }
        return r;
    }
};

Updates::Asset assetFor(const QString& version, const QByteArray& zip) {
    Updates::Asset a;
    a.name = Updates::assetName(version);
    a.url = Updates::projectPage() + "/releases/download/v" + version + "/" + a.name;
    a.size = zip.size();
    a.sha256 = sha(zip);
    return a;
}

QString releaseJson(const QString& version, const Updates::Asset& a) {
    return QString::fromUtf8(QJsonDocument(QJsonObject{{"tag_name", "v" + version}, {"name", "shhh v" + version}, {"html_url", Updates::projectPage() + "/releases/tag/v" + version},
        {"body", "## New Features\n- A thing"}, {"published_at", "2027-01-15T10:00:00Z"},
        {"assets", QJsonArray{QJsonObject{{"name", "notes.txt"}, {"state", "uploaded"}, {"size", 3}},
                              QJsonObject{{"name", a.name}, {"browser_download_url", a.url}, {"state", "uploaded"}, {"size", double(a.size)}, {"digest", "sha256:" + QString::fromLatin1(a.sha256.toHex())}}}}}).toJson());
}
}

static void testUpdateFiles() {
    using namespace Update;
    const QString current = QStringLiteral(SHHH_VERSION), next = QStringLiteral("99.1.0");

    section("Updates: the right file of a release, and GitHub isn't asked more than needed");
    {
        const QByteArray body(70000, 'x');
        const Updates::Asset a = assetFor(next, body);
        Updates::Release r = Updates::interpret(200, releaseJson(next, a).toUtf8(), current).release;
        CHECK(r.asset.valid() && r.asset.url == a.url && r.asset.size == a.size && r.asset.sha256 == a.sha256);
        Updates::Asset other = a;
        other.url = "https://github.com/someone/else/releases/download/v99.1.0/" + a.name;
        CHECK(!Updates::interpret(200, releaseJson(next, other).toUtf8(), current).release.asset.valid());
        other = a;
        other.name = "shhh-99.1.0-linux.zip";
        CHECK(!Updates::interpret(200, releaseJson(next, other).toUtf8(), current).release.asset.valid());
        other = a;
        other.sha256 = "short";
        CHECK(!Updates::interpret(200, releaseJson(next, other).toUtf8(), current).release.asset.valid());
        CHECK(Updates::interpret(200, releaseJson("0.7.2", assetFor("0.7.2", body)).toUtf8(), "0.8.0").kind == Updates::Result::Current);
        CHECK(Updates::interpret(200, releaseJson("0.8.1", assetFor("0.8.1", body)).toUtf8(), "0.8.0").kind == Updates::Result::Newer);

        const auto was = Updates::fetch;
        static Shop shop;
        shop = Shop();
        shop.api = releaseJson(next, a);
        static QStringList headers;
        Updates::fetch = [](const Http::Request& q) { headers = q.headers; return shop.serve(q); };
        QFile::remove(QDir(Paths::sub("updates")).filePath("latest.json"));
        const auto ask = [&](Updates::Ask how) {
            Updates::Result got;
            bool done = false;
            QObject context;
            Updates::check(&context, [&](const Updates::Result& r2) { got = r2; done = true; }, how);
            waitUntil([&] { return done; }, 4000);
            return got;
        };
        CHECK(ask(Updates::Ask::WhenDue).kind == Updates::Result::Newer && shop.asked == 1);
        CHECK(!headers.join('|').contains("If-None-Match"));
        const Updates::Result again = ask(Updates::Ask::WhenDue);
        CHECK(again.kind == Updates::Result::Newer && again.release.asset.sha256 == a.sha256 && shop.asked == 1);
        CHECK(ask(Updates::Ask::Now).release.version == next && shop.asked == 2 && headers.join('|').contains("If-None-Match: W/\"one\""));
        CHECK(Updates::lastAnswer().secsTo(QDateTime::currentDateTime()) < 10);
        const QString file = QDir(Paths::sub("updates")).filePath("latest.json");
        QJsonObject kept = QJsonDocument::fromJson(fileData(file)).object();
        kept["at"] = QDateTime::currentDateTimeUtc().addSecs(-7 * 3600).toString(Qt::ISODate);
        putFile(file, QJsonDocument(kept).toJson());
        CHECK(ask(Updates::Ask::WhenDue).kind == Updates::Result::Newer && shop.asked == 3);
        kept["at"] = QDateTime::currentDateTimeUtc().addDays(3).toString(Qt::ISODate);
        putFile(file, QJsonDocument(kept).toJson());
        CHECK(ask(Updates::Ask::WhenDue).kind == Updates::Result::Newer && shop.asked == 4);
        CHECK(ask(Updates::Ask::AtLaunch).kind == Updates::Result::Newer && shop.asked == 5);
        const auto online = Updates::fetch;
        Updates::fetch = [](const Http::Request&) { return Http::Response(); };
        CHECK(ask(Updates::Ask::AtLaunch).release.version == next);
        CHECK(ask(Updates::Ask::Now).kind == Updates::Result::Failed);
        kept["at"] = QDateTime::currentDateTimeUtc().addSecs(-7 * 3600).toString(Qt::ISODate);
        putFile(file, QJsonDocument(kept).toJson());
        CHECK(ask(Updates::Ask::AtLaunch).kind == Updates::Result::Failed);
        Updates::fetch = online;
        QFile::remove(file);
        Updates::fetch = was;
    }

    section("Updates: a download that follows GitHub, resumes, and is thrown away when it's wrong");
    {
        CHECK(trustedHost("github.com") && trustedHost("release-assets.githubusercontent.com") && !trustedHost("github.com.evil.net")
              && !trustedHost("evilgithubusercontent.com") && !trustedHost("example.com"));
        QTemporaryDir tmp;
        const auto was = Update::fetch;
        const int patience = patienceMs;
        patienceMs = 5;
        static Shop shop;
        Update::fetch = [](const Http::Request& q) { return shop.serve(q); };
        QByteArray zip(300000, Qt::Uninitialized);
        for (int i = 0; i < zip.size(); ++i) zip[i] = char((i * 7919) >> 3);
        const Updates::Asset a = assetFor(next, zip);
        const QString path = tmp.filePath("down/" + a.name);
        QString why;
        qint64 last = 0, all = 0;
        const Step step = [&](qint64 done, qint64 whole) { last = done; all = whole; };
        shop = Shop();
        shop.zip = zip;
        Http::Cancel cancel;
        CHECK(download(a, path, cancel, step, &why) && fileData(path) == zip && last == zip.size() && all == zip.size());
        CHECK(!QFile::exists(path + ".part") && !QFile::exists(path + ".note"));
        const int asked = shop.asked;
        CHECK(download(a, path, cancel, step, &why) && shop.asked == asked);
        forgetDownload(path);

        shop = Shop();
        shop.zip = zip;
        shop.cutAfter = 60000;
        shop.cuts = 3;
        CHECK(download(a, path, cancel, step, &why) && fileData(path) == zip && shop.ranged == 3);
        forgetDownload(path);

        shop = Shop();
        shop.zip = zip;
        shop.cutAfter = 60000;
        shop.cuts = 1;
        shop.noRange = true;
        CHECK(download(a, path, cancel, step, &why) && fileData(path) == zip);
        forgetDownload(path);

        shop = Shop();
        shop.zip = zip;
        shop.cutAfter = 0;
        shop.cuts = 100;
        CHECK(!download(a, path, cancel, step, &why) && why.contains("cut") && why.contains("kept"));

        shop = Shop();
        shop.zip = zip;
        shop.cutAfter = 90000;
        shop.cuts = 1;
        Http::Cancel stop;
        CHECK(!download(a, path, stop, [&](qint64 done, qint64) { if (done > 80000) stop.cancel(); }, &why) && why == "Cancelled");
        const qint64 got = downloadedSoFar(a, path);
        CHECK(got > 80000 && got < zip.size());
        shop = Shop();
        shop.zip = zip;
        CHECK(download(a, path, cancel, step, &why) && fileData(path) == zip && shop.ranged == 1);
        forgetDownload(path);

        shop = Shop();
        shop.zip = zip;
        shop.zip[1234] = char(shop.zip[1234] ^ 1);
        CHECK(!download(a, path, cancel, step, &why) && why.contains("checksum") && !QFile::exists(path) && !QFile::exists(path + ".part"));
        shop.zip = zip + "more";
        CHECK(!download(a, path, cancel, step, &why) && !QFile::exists(path));
        shop = Shop();
        shop.zip = zip;
        shop.elsewhere = "https://example.com/shhh.zip";
        CHECK(!download(a, path, cancel, step, &why) && why.contains("other than GitHub"));
        shop.elsewhere = "http://github.com/shhh.zip";
        CHECK(!download(a, path, cancel, step, &why) && why.contains("other than GitHub"));
        Updates::Asset unsigned_ = a;
        unsigned_.sha256.clear();
        const int before = shop.asked;
        CHECK(!download(unsigned_, path, cancel, step, &why) && why.contains("checksum") && shop.asked == before);
        Update::fetch = was;
        patienceMs = patience;
    }

    section("Updates: unpacking only what changed, and never over a file of yours");
    const FileSet old{{"shhh.exe", programOf(current)}, {"Qt6Core.dll", "qt core one"}, {"platforms/qwindows.dll", "windows plugin"},
                      {"audiveris/runtime/lib/modules", QByteArray(50000, 'm')}, {"audiveris/old.txt", "leaves"}, {"styles/gone.dll", "leaves too"}};
    const FileSet fresh{{"shhh.exe", programOf(next)}, {"Qt6Core.dll", "qt core two"}, {"platforms/qwindows.dll", "windows plugin"},
                        {"audiveris/runtime/lib/modules", QByteArray(50000, 'm')}, {"audio-reader/new.onnx", "a new model"}};
    CHECK(!programOf(current).isEmpty() && versionOf(QStandardPaths::findExecutable("where.exe")) != next);
    {
        CHECK(safePath("a/b.txt") && !safePath("../a") && !safePath("a/../b") && !safePath("/a") && !safePath("C:/a") && !safePath("a\\b") && !safePath("a//b") && !safePath("a./b")
              && !safePath("shhh-update/state.json"));
        QTemporaryDir tmp;
        const QString home = tmp.filePath("shhh"), zip = tmp.filePath("one.zip");
        layDown(home, current, old);
        putFile(home + "/my sheets/song.txt", "mine");
        const auto before = filesIn(home);
        QString why;
        CHECK(canUpdate(home, &why) && !canUpdate(tmp.path(), &why) && why.contains("release zip"));
        why.clear();
        Plan plan;
        const Http::Cancel cancel;
        putFile(zip, zipOf(next, fresh, listOf(next, fresh)));
        CHECK(unpack(zip, next, home, cancel, {}, &plan, &why));
        if (!why.isEmpty()) std::printf("  FAILINFO %s\n", qPrintable(why));
        CHECK_EQ(plan.put.join(' '), QString("Qt6Core.dll audio-reader/new.onnx shhh.exe app/release.json"));
        CHECK_EQ(plan.gone.join(' '), QString("audiveris/old.txt styles/gone.dll"));
        CHECK(plan.from == current && plan.to == next && Plan::read(home).stage == Plan::Stage::Ready && Plan::read(home).put == plan.put);
        CHECK(filesIn(home) == before);
        const auto refused = [&](const QByteArray& data, const char* what) {
            putFile(zip, data);
            why.clear();
            const bool no = !unpack(zip, next, home, cancel, {}, &plan, &why) && !why.isEmpty() && filesIn(home) == before && !QDir(home + "/shhh-update").exists();
            if (!no) std::printf("  FAILINFO %s was taken: %s\n", what, qPrintable(why));
            return no;
        };
        FileSet bad = fresh;
        bad["../evil.txt"] = "out";
        CHECK(refused(zipOf(next, bad, {}), "a path outside"));
        bad = fresh;
        bad.remove("shhh.exe");
        CHECK(refused(zipOf(next, bad, listOf(next, bad)), "no program"));
        bad = fresh;
        bad["shhh.exe"] = programOf("98.0.0");
        CHECK(refused(zipOf(next, bad, listOf(next, bad)), "another version") && why.contains("isn't shhh 99.1.0"));
        CHECK(refused(zipOf(next, fresh, listOf("98.0.0", fresh)), "a list of another version"));
        bad = fresh;
        bad["Qt6Core.dll"] = "qt core six";
        CHECK(refused(zipOf(next, bad, listOf(next, fresh)), "a file unlike its checksum"));
        bad = fresh;
        bad["extra.dll"] = "not listed";
        CHECK(refused(zipOf(next, bad, listOf(next, fresh)), "a file nobody listed"));
        CHECK(refused("not a zip at all", "no zip"));
        bad = fresh;
        bad["my sheets/song.txt"] = "theirs";
        CHECK(refused(zipOf(next, bad, listOf(next, bad)), "a file of yours") && why.contains("my sheets/song.txt"));
        putFile(zip, zipOf(next, fresh, {}));
        CHECK(unpack(zip, next, home, cancel, {}, &plan, &why) && plan.put.contains("platforms/qwindows.dll") && Contents::of(staged(home)).valid());
    }

    section("Updates: the swap happens whole or not at all");
    {
        QTemporaryDir tmp;
        const QString home = tmp.filePath("shhh"), zip = tmp.filePath("one.zip");
        layDown(home, current, old);
        putFile(home + "/my sheets/song.txt", "mine");
        putFile(home + "/styles/mine.txt", "mine as well");
        const auto before = filesIn(home);
        putFile(zip, zipOf(next, fresh, listOf(next, fresh)));
        QString why;
        Plan plan;
        CHECK(unpack(zip, next, home, Http::Cancel(), {}, &plan, &why));
        {
            QFile held(home + "/Qt6Core.dll");
            CHECK(held.open(QIODevice::ReadOnly));
            Plan locked = plan;
            CHECK(!swapIn(home, &locked, &why) && why.contains("Qt6Core.dll") && why.contains("in use"));
        }
        CHECK(filesIn(home) == before);
        CHECK(swapIn(home, &plan, &why) && Plan::read(home).stage == Plan::Stage::Trying);
        const auto after = filesIn(home);
        CHECK(after.value("shhh.exe") == sha(fresh["shhh.exe"]) && after.value("Qt6Core.dll") == sha("qt core two") && after.contains("audio-reader/new.onnx"));
        CHECK(!after.contains("audiveris/old.txt") && !after.contains("styles/gone.dll") && after.value("audiveris/runtime/lib/modules") == before.value("audiveris/runtime/lib/modules"));
        CHECK(after.value("my sheets/song.txt") == sha("mine") && after.value("styles/mine.txt") == sha("mine as well"));
        CHECK(Contents::of(home).release == next && versionOf(home + "/shhh.exe") == next);
        CHECK(swapBack(home, plan) && filesIn(home) == before);

        CHECK(unpack(zip, next, home, Http::Cancel(), {}, &plan, &why));
        putFile(staged(home, "Qt6Core.dll"), "tampered!!!");
        CHECK(!swapIn(home, &plan, &why) && why.contains("damaged") && filesIn(home) == before);

        CHECK(unpack(zip, next, home, Http::Cancel(), {}, &plan, &why));
        plan.stage = Plan::Stage::Swapping;
        CHECK(plan.write(home));
        QDir().mkpath(kept(home));
        CHECK(QFile::rename(home + "/Qt6Core.dll", kept(home, "Qt6Core.dll")) && QFile::rename(staged(home, "Qt6Core.dll"), home + "/Qt6Core.dll"));
        QDir().mkpath(kept(home, "audiveris"));
        CHECK(QFile::rename(home + "/audiveris/old.txt", kept(home, "audiveris/old.txt")));
        CHECK(filesIn(home) != before);
        CHECK(installPending(home, [](const QString&) {}, [](bool) {}) == Next::CarryOn);
        CHECK(filesIn(home) == before);
        const Arrived a = arrive(home, 0);
        CHECK(a.kind == Arrived::Failed && a.to == next && a.problem.contains("interrupted"));
        CHECK(waitUntil([&] { return !QDir(home + "/shhh-update").exists(); }, 5000));
    }

    section("Updates: a new version that doesn't start is taken back");
    {
        QTemporaryDir tmp;
        const QString home = tmp.filePath("shhh"), zip = tmp.filePath("one.zip");
        layDown(home, current, old);
        const auto before = filesIn(home);
        putFile(zip, zipOf(next, fresh, listOf(next, fresh)));
        QString why, shown;
        Plan plan;
        QStringList turns;
        CHECK(unpack(zip, next, home, Http::Cancel(), {}, &plan, &why));
        CHECK(installPending(home, [&](const QString& v) { shown = v; }, [&](bool give) { turns << (give ? "give" : "take"); }) == Next::CarryOn);
        CHECK(shown == next && turns.join(' ') == "give take" && filesIn(home) == before);
        const Plan failed = Plan::read(home);
        CHECK(failed.stage == Plan::Stage::Failed && failed.problem.contains("didn't start"));
        clear(home);
        quint32 code = 7;
        CHECK(tryStart(QCoreApplication::applicationFilePath(), {"--updated-by", QString::number(QCoreApplication::applicationPid())}, 30000, &code) == Outcome::Up);
        CHECK(tryStart(QStandardPaths::findExecutable("where.exe"), {"/?"}, 10000, &code) == Outcome::Ended);
        CHECK(tryStart(home + "/nothing.exe", {}, 1000, &code) == Outcome::Ended && code == 2);

        CHECK(unpack(zip, next, home, Http::Cancel(), {}, &plan, &why));
        plan.to = "0.0.1";
        CHECK(plan.write(home) && installPending(home, [](const QString&) {}, [](bool) {}) == Next::CarryOn && !QDir(home + "/shhh-update").exists() && filesIn(home) == before);

        CHECK(unpack(zip, next, home, Http::Cancel(), {}, &plan, &why) && swapIn(home, &plan, &why) && swapBack(home, plan) && Plan::read(home).stage == Plan::Stage::Trying);
        CHECK(installPending(home, [](const QString&) {}, [](bool) {}) == Next::CarryOn && filesIn(home) == before && arrive(home, 0).kind == Arrived::Failed);
        CHECK(waitUntil([&] { return !QDir(home + "/shhh-update").exists(); }, 5000));

        plan.stage = Plan::Stage::Trying;
        plan.from = "0.0.1";
        plan.to = current;
        CHECK(plan.write(home));
        const Arrived a = arrive(home, 0);
        CHECK(a.kind == Arrived::Updated && a.from == "0.0.1" && a.to == current);
        CHECK(waitUntil([&] { return !QDir(home + "/shhh-update").exists(); }, 5000) && arrive(home, 0).kind == Arrived::Nothing);
    }
}

static void testUpdateWindow() {
    using State = Updater::State;
    section("Updates in the interface, installed by shhh itself: offered, downloaded with its progress, ready, restarted, skipped, failed");
    CHECK(!Updater::installs());
    Updater::installer = &Update::kInstaller;
    CHECK(Updater::installs());
    const QString current = QStringLiteral(SHHH_VERSION), next = QStringLiteral("99.1.0");
    const FileSet old{{"shhh.exe", programOf(current)}, {"Qt6Core.dll", "qt core one"}};
    const FileSet fresh{{"shhh.exe", programOf(next)}, {"Qt6Core.dll", "qt core two"}, {"big.bin", QByteArray(400000, 'b')}};
    QTemporaryDir tmp;
    const QString home = tmp.filePath("shhh");
    layDown(home, current, old);
    static Shop shop;
    shop = Shop();
    QByteArray noise(400000, Qt::Uninitialized);
    for (int i = 0; i < noise.size(); ++i) noise[i] = char(seededRange(quint64(i) * 977, 0, 255));
    FileSet large = fresh;
    large["big.bin"] = noise;
    shop.zip = zipOf(next, large, listOf(next, large));
    const Updates::Asset asset = assetFor(next, shop.zip);
    shop.api = releaseJson(next, asset);
    const auto wasAsk = Updates::fetch;
    const auto wasGet = Update::fetch;
    const int patience = Update::patienceMs;
    Update::patienceMs = 5;
    Updates::fetch = [](const Http::Request& q) { return shop.serve(q); };
    Update::fetch = [](const Http::Request& q) { return shop.serve(q); };
    auto& u = Updater::instance();
    auto& prefs = Preferences::instance();
    const QString wasFolder = u.folder;
    u.folder = home;
    QFile::remove(QDir(Paths::sub("updates")).filePath("latest.json"));
    prefs.setSkippedUpdate({});
    CHECK(prefs.installUpdates());
    prefs.setInstallUpdates(false);

    MainWindow window;
    window.quit = [] {};
    QStringList launched;
    window.launch = [&](const QStringList& a) { launched = a; };
    window.confirmExit = [] { return true; };
    window.resize(1180, 760);
    window.show();
    wait(120);
    auto* button = window.findChild<UpdateButton*>();
    CHECK(button && !button->isVisible() && u.state() == State::None);
    int found = 0;
    const auto link = QObject::connect(&u, &Updater::found, [&] { ++found; });
    u.look(Updates::Ask::Now);
    CHECK(waitUntil([&] { return u.state() == State::Available; }, 4000) && found == 1);
    wait(40);
    CHECK(button->isVisible() && button->accessibleName() == "Update" && button->toolTip().contains(next));
    CHECK(!button->geometry().intersects(window.topBar()->paletteButton()->geometry().translated(-button->parentWidget()->pos())));
    u.look(Updates::Ask::Now);
    CHECK(waitUntil([&] { return !u.looking(); }, 4000) && found == 1);
    const int askedBefore = shop.asked;
    u.watch();
    CHECK(waitUntil([&] { return !u.looking(); }, 4000) && found == 1 && shop.asked == askedBefore + 1);

    button->click();
    auto* dialog = window.findChild<UpdateDialog*>();
    CHECK(dialog && dialog->isVisible());
    if (!dialog) return;
    const auto part = [&](const char* name) { return dialog->findChild<QAbstractButton*>(QString::fromLatin1(name)); };
    auto* title = dialog->findChild<QLabel*>("updateTitle");
    auto* say = dialog->findChild<QLabel*>("updateSay");
    auto* notes = dialog->findChild<QTextBrowser*>("updateNotes");
    CHECK(title && title->text() == "shhh 99.1.0 is out" && notes && notes->toPlainText().contains("A thing"));
    CHECK(dialog->findChild<QLabel*>("updateSub")->text().contains("You have " + current) && dialog->findChild<QLabel*>("updateSub")->text().contains("January 15, 2027"));
    CHECK(part("updateGo")->text() == "Update now" && part("updateLater")->text() == "Later" && part("updateSkip")->text() == "Skip this version" && part("updateView")->isVisible());
    shootWidget(dialog, "update_dialog");

    shop.slowMs = 6;
    double most = 0;
    QStringList said;
    const auto seen = QObject::connect(&u, &Updater::changed, [&] { most = std::max(most, u.part()); if (!said.contains(u.progress())) said << u.progress(); });
    part("updateGo")->click();
    CHECK(u.state() == State::Downloading && title->text() == "Getting shhh 99.1.0" && !part("updateGo")->isVisible() && part("updateSkip")->text() == "Cancel");
    CHECK(waitUntil([&] { return u.part() > 0.15; }, 5000));
    wait(30);
    CHECK(say->isVisible() && say->text().contains(" MB") && button->accessibleName().endsWith('%') && dialog->findChild<QWidget*>("updateProgress")->isVisible());
    shootWidget(dialog, "update_downloading");
    part("updateSkip")->click();
    CHECK(waitUntil([&] { return u.state() == State::Available; }, 4000) && u.problem().isEmpty());
    shop.slowMs = 0;
    part("updateGo")->click();
    CHECK(waitUntil([&] { return u.state() == State::Ready; }, 15000) && shop.ranged >= 1);
    wait(30);
    CHECK(title->text() == "shhh 99.1.0 is ready" && part("updateGo")->text() == "Restart and install" && part("updateLater")->text() == "Next time shhh starts");
    CHECK(say->text().contains("sheets and settings stay") && button->accessibleName() == "Restart to update");
    CHECK(Update::Plan::read(home).stage == Update::Plan::Stage::Ready && !QFile::exists(QDir(Paths::sub("updates")).filePath(asset.name)));
    CHECK(filesIn(home).value("shhh.exe") == sha(old["shhh.exe"]));
    shootWidget(dialog, "update_ready");

    auto* settings = window.findChild<SettingsPage*>();
    navigateTo("settings");
    emit Bus::instance().revealSetting("updates");
    wait(60);
    auto* now = window.findChild<QAbstractButton*>("updateNow");
    CHECK(settings && now && now->isVisible() && now->text() == "Install…");
    CHECK(window.findChild<Toggle*>("checkUpdates") && window.findChild<Toggle*>("installUpdates") && !window.findChild<Toggle*>("installUpdates")->isChecked());
    bool offered = false;
    for (const Command& c : window.commands()) offered |= c.id == "action:update" && c.title.contains(next);
    CHECK(offered);
    window.tray()->rebuildMenu();
    bool inTray = false;
    for (QAction* a : window.tray()->menu()->actions()) inTray |= a->text().contains("Update to shhh 99.1.0");
    CHECK(inTray);

    const int backups = int(Backups::instance().list().size());
    part("updateGo")->click();
    CHECK(launched.size() == 2 && launched.value(0) == "--after" && launched.value(1).toLongLong() == QCoreApplication::applicationPid());
    const auto kept = Backups::instance().list();
    CHECK(int(kept.size()) == backups + 1 && std::any_of(kept.begin(), kept.end(), [&](const BackupInfo& b) { return b.reason == "Before updating to 99.1.0" && b.valid; }));
    for (const BackupInfo& b : kept) if (b.reason.startsWith("Before updating")) Backups::instance().remove(b.path);

    u.skip();
    CHECK(u.state() == State::None && prefs.skippedUpdate() == next && !QDir(home + "/shhh-update").exists());
    wait(30);
    CHECK(!button->isVisibleTo(&window) && !window.findChild<UpdateDialog*>());
    found = 0;
    u.take(Updates::interpret(200, shop.api.toUtf8(), current));
    CHECK(u.state() == State::None && found == 0 && UpdateDialog::summary().contains("skipped"));
    u.look(Updates::Ask::Now);
    CHECK(waitUntil([&] { return u.state() == State::Available; }, 4000) && prefs.skippedUpdate().isEmpty());

    shop.zip[5000] = char(shop.zip[5000] ^ 1);
    u.begin();
    CHECK(waitUntil([&] { return u.state() == State::Failed; }, 8000) && u.problem().contains("checksum"));
    UpdateDialog::showFor(&window);
    dialog = window.findChild<UpdateDialog*>();
    CHECK(dialog && part("updateGo")->text() == "Try again" && dialog->findChild<QLabel*>("updateSay")->text().contains("checksum"));
    shootWidget(dialog, "update_failed");
    shop.zip[5000] = char(shop.zip[5000] ^ 1);
    part("updateGo")->click();
    CHECK(waitUntil([&] { return u.state() == State::Ready; }, 10000));
    u.skip();
    prefs.setSkippedUpdate({});
    wait(40);

    prefs.setInstallUpdates(true);
    CHECK(onDisk("updates/install").toBool());
    u.take(Updates::interpret(200, shop.api.toUtf8(), current));
    CHECK(u.busy());
    CHECK(waitUntil([&] { return u.state() == State::Ready; }, 10000));
    u.skip();
    prefs.setSkippedUpdate({});
    Update::Arrived gone{Update::Arrived::Failed, current, next, "it didn't start"};
    int fails = 0;
    const auto told = QObject::connect(&u, &Updater::failed, &window, [&] { ++fails; });
    u.setArrived(gone);
    QObject::disconnect(told);
    CHECK(u.state() == State::Failed && fails == 1 && u.problem().contains("You still have " + current));
    u.take(Updates::interpret(200, shop.api.toUtf8(), current));
    CHECK(u.state() == State::Failed);
    prefs.setInstallUpdates(false);

    u.folder = tmp.filePath("nowhere");
    QDir().mkpath(u.folder);
    u.retry();
    CHECK(u.state() == State::Failed && u.problem().contains("release zip"));
    u.folder = home;
    u.skip();
    prefs.setSkippedUpdate({});
    u.setArrived({Update::Arrived::Updated, "0.7.9", current, {}});
    CHECK(button->isVisibleTo(&window) && button->accessibleName() == "What's New");
    u.setArrived({});
    CHECK(!button->isVisibleTo(&window));
    QObject::disconnect(link);
    QObject::disconnect(seen);
    CHECK(most > 0.95 && said.join('|').contains("Checking and unpacking"));
    Paths::settings().remove("updates/failed");
    u.folder = wasFolder;
    Updates::fetch = wasAsk;
    Update::fetch = wasGet;
    Update::patienceMs = patience;
    QFile::remove(QDir(Paths::sub("updates")).filePath("latest.json"));
    Updater::installer = nullptr;
}

static void testUpdatePage() {
    using State = Updater::State;
    using namespace Update;
    section("Updates in the interface, by hand: the button opens the release's page, and nothing is downloaded or installed");
    const QString current = QStringLiteral(SHHH_VERSION), next = QStringLiteral("99.1.0");
    auto& u = Updater::instance();
    auto& prefs = Preferences::instance();
    CHECK(!Updater::installs() && u.state() == State::None);
    const bool wasInstall = prefs.installUpdates();
    prefs.setInstallUpdates(true);
    prefs.setSkippedUpdate({});
    int asked = 0;
    const auto wasGet = Update::fetch;
    Update::fetch = [&](const Http::Request&) { ++asked; return Http::Response(); };
    QStringList opened;
    const auto wasVisit = UpdateDialog::visit;
    UpdateDialog::visit = [&](const QString& url) { opened << url; };

    MainWindow window;
    window.quit = [] {};
    window.resize(1180, 760);
    window.show();
    wait(120);
    auto* button = window.findChild<UpdateButton*>();
    if (!shotsDir().isEmpty()) {
        Updates::Result same;
        same.kind = Updates::Result::Current;
        same.release.version = current;
        u.take(same);
        window.resize(1707, 1067);
        navigateTo("settings");
        emit Bus::instance().revealSetting("updates");
        wait(2500);
        shootWidget(&window, "settings_updates");
        window.resize(1180, 760);
        navigateTo("autoplayer");
        wait(60);
    }
    Updates::Asset asset;
    asset.name = Updates::assetName(next);
    asset.url = Updates::projectPage() + "/releases/download/v" + next + "/" + asset.name;
    asset.size = 365000000;
    asset.sha256 = QByteArray(32, 'x');
    const Updates::Result newer = Updates::interpret(200, releaseJson(next, asset).toUtf8(), current);
    CHECK(newer.kind == Updates::Result::Newer && newer.release.asset.valid());
    u.take(newer);
    wait(60);
    CHECK(u.state() == State::Available && !u.busy() && asked == 0);
    u.begin();
    u.retry();
    wait(60);
    CHECK(u.state() == State::Available && !u.busy() && asked == 0 && !u.able());
    CHECK(button && button->isVisible() && button->accessibleName() == "Update");
    window.tray()->rebuildMenu();
    bool inTray = false;
    for (QAction* a : window.tray()->menu()->actions()) inTray |= a->text().contains("Update to shhh 99.1.0");
    CHECK(inTray);

    button->click();
    wait(60);
    auto* dialog = window.findChild<UpdateDialog*>();
    const auto part = [&](const char* name) { return dialog->findChild<Button*>(name); };
    CHECK(dialog && dialog->findChild<QLabel*>("updateTitle")->text() == "shhh 99.1.0 is out");
    CHECK(part("updateGo")->isVisible() && part("updateGo")->isEnabled() && part("updateGo")->text() == "Open the download page" && !part("updateView")->isVisible());
    CHECK(part("updateLater")->text() == "Later" && part("updateSkip")->text() == "Skip this version");
    CHECK(dialog->findChild<QLabel*>("updateSay")->isVisible() && dialog->findChild<QLabel*>("updateSay")->text().contains("Unpack it into a new folder"));
    CHECK(!dialog->findChild<QWidget*>("updateProgress")->isVisible());
    shootWidget(dialog, "update_page");
    part("updateGo")->click();
    wait(40);
    CHECK(opened == QStringList{newer.release.url} && newer.release.url.startsWith(Updates::projectPage() + "/releases") && dialog->isVisible() && asked == 0);

    navigateTo("settings");
    emit Bus::instance().revealSetting("updates");
    wait(60);
    CHECK(window.findChild<Toggle*>("checkUpdates") && !window.findChild<Toggle*>("installUpdates"));
    part("updateSkip")->click();
    wait(40);
    CHECK(u.state() == State::None && prefs.skippedUpdate() == next && !button->isVisibleTo(&window));
    prefs.setSkippedUpdate({});

    QString help;
    for (const Guide::Topic& t : Guide::topics()) if (t.title == "Updates") help = t.body;
    CHECK(help.contains("Open the download page") && help.contains("Start with Windows") && !help.contains("Restart and install") && !help.contains("Install updates by itself"));
    Updater::installer = &kInstaller;
    for (const Guide::Topic& t : Guide::topics()) if (t.title == "Updates") help = t.body;
    Updater::installer = nullptr;
    CHECK(help.contains("Restart and install") && !help.contains("Open the download page"));

    UpdateDialog::visit = wasVisit;
    Update::fetch = wasGet;
    prefs.setInstallUpdates(wasInstall);
    u.setArrived({});

    section("Updates: what an older shhh installed is finished and cleaned up");
    QTemporaryDir tmp;
    const QString home = tmp.filePath("shhh"), left = home + "/shhh-update";
    putFile(home + "/shhh.exe", "new");
    CHECK(settle(home, 0).kind == Arrived::Nothing && !QFileInfo::exists(left));
    const auto leave = [&](Plan::Stage stage, const QString& to) {
        Plan p;
        p.stage = stage;
        p.from = "0.9.2";
        p.to = to;
        p.put = {"shhh.exe"};
        return p.write(home) && putFile(left + "/old/shhh.exe", "old") && putFile(left + "/new/app/a.dll", "a");
    };
    for (const Plan::Stage stage : {Plan::Stage::Trying, Plan::Stage::Swapping}) {
        CHECK(leave(stage, current));
        const Arrived a = settle(home, 0);
        CHECK(a.kind == Arrived::Updated && a.from == "0.9.2" && a.to == current && !QFileInfo::exists(planFile(home)));
        CHECK(waitUntil([&] { return !QFileInfo::exists(left); }, 5000) && fileData(home + "/shhh.exe") == "new" && settle(home, 0).kind == Arrived::Nothing);
    }
    for (const Plan::Stage stage : {Plan::Stage::Ready, Plan::Stage::Failed, Plan::Stage::Done}) {
        CHECK(leave(stage, next) && settle(home, 0).kind == Arrived::Nothing);
        CHECK(waitUntil([&] { return !QFileInfo::exists(left); }, 5000) && fileData(home + "/shhh.exe") == "new");
    }
    CHECK(putFile(left + "/old/shhh.exe", "old") && settle(home, 0).kind == Arrived::Nothing && waitUntil([&] { return !QFileInfo::exists(left); }, 5000));
}

static void testUpdateLive() {
    section("Updates against the real GitHub: the release's own file, downloaded, checked and unpacked");
    Updates::Result r;
    bool done = false;
    QObject context;
    Updates::check(&context, [&](const Updates::Result& got) { r = got; done = true; });
    CHECK(waitUntil([&] { return done; }, 20000));
    std::printf("  latest: %s, %s, %lld bytes, sha256 %s\n", qPrintable(r.release.tag), qPrintable(r.release.asset.name), r.release.asset.size, r.release.asset.sha256.toHex().constData());
    CHECK(r.release.asset.valid() && r.release.asset.url.startsWith(Updates::projectPage() + "/releases/download/"));
    if (!r.release.asset.valid()) return;
    const QString zip = QDir(Paths::sub("updates")).filePath(r.release.asset.name), home = QDir(Paths::dataDir()).filePath("live install");
    QDir().mkpath(home);
    QString why;
    Http::Cancel first;
    CHECK(!Update::download(r.release.asset, zip, first, [&](qint64 got, qint64) { if (got > 12000000) first.cancel(); }, &why));
    const qint64 half = Update::downloadedSoFar(r.release.asset, zip);
    std::printf("  stopped after %lld bytes: %s\n", half, qPrintable(why));
    QElapsedTimer t;
    t.start();
    const bool got = Update::download(r.release.asset, zip, Http::Cancel(), {}, &why);
    std::printf("  the rest in %.1f s: %s\n", t.elapsed() / 1000.0, got ? "checksum right" : qPrintable(why));
    CHECK(got && half > 12000000 && QFileInfo(zip).size() == r.release.asset.size);
    if (!got) return;
    Update::Plan plan;
    t.restart();
    const bool open = Update::unpack(zip, r.release.version, home, Http::Cancel(), {}, &plan, &why);
    std::printf("  unpacked %lld files in %.1f s%s\n", qint64(plan.put.size()), t.elapsed() / 1000.0, open ? "" : qPrintable(": " + why));
    CHECK(open && plan.to == r.release.version && plan.put.contains("shhh.exe") && plan.put.contains("app/platforms/qwindows.dll"));
    CHECK(Update::versionOf(Update::staged(home, "shhh.exe")) == r.release.version);
    Update::clear(home);
    QFile::remove(zip);
}
