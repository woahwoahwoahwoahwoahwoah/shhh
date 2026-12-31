#include "core/ProcessGroup.h"
#include "core/audio/Playback.h"
#include "core/youtube/Fetch.h"
#include "core/youtube/Renewal.h"
#include "ui/audio/YouTubeRow.h"
#include "ui/shell/CompactPages.h"
#include "ui/shell/CompactView.h"
#include <QCryptographicHash>
#include <QDirIterator>
#include <QProcess>

namespace {
constexpr const char* kStage = "SHHH_PLAY_YTDLP";

int playYtDlp(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);
    const QDir stage(qEnvironmentVariable(kStage));
    const QStringList args = app.arguments().mid(1);
    int number = 0;
    {
        QFile f(stage.filePath("calls.json"));
        QJsonArray calls;
        if (f.open(QIODevice::ReadOnly)) calls = QJsonDocument::fromJson(f.readAll()).array();
        f.close();
        number = int(calls.size());
        calls << QJsonObject{{"args", QJsonArray::fromStringList(args)}, {"path", qEnvironmentVariable("PATH")}, {"temp", qEnvironmentVariable("TEMP")},
                             {"python", qEnvironmentVariable("PYTHONPATH")}, {"folder", QDir::currentPath()}};
        if (f.open(QIODevice::WriteOnly)) f.write(QJsonDocument(calls).toJson());
    }
    QFile planFile(stage.filePath("plan.json"));
    QJsonArray plan;
    if (planFile.open(QIODevice::ReadOnly)) plan = QJsonDocument::fromJson(planFile.readAll()).array();
    const QJsonObject act = plan.isEmpty() ? QJsonObject() : plan.at(std::min<int>(number, int(plan.size()) - 1)).toObject();
    const auto after = [&](const char* name) { return args.value(args.indexOf(QLatin1String(name)) + 1); };
    for (const QJsonValue& line : act.value("say").toArray()) std::fprintf(stderr, "%s\n", line.toString().toUtf8().constData());
    std::fflush(stderr);
#ifdef Q_OS_WIN
    if (act.value("hang").toBool()) Sleep(60000);
    if (act.value("crash").toBool()) TerminateProcess(GetCurrentProcess(), 0xC0000005);
#endif
    if (const int code = act.value("code").toInt()) return code;
    if (args.contains("--version")) { std::printf("%s\n", qPrintable(act.value("version").toString())); return 0; }
    if (args.contains("--dump-single-json")) {
        QFile f(stage.filePath(act.value("info").toString("info.json")));
        if (f.open(QIODevice::ReadOnly)) std::printf("%s\n", f.readAll().constData());
        return 0;
    }
    const QString to = after("--paths");
    for (const QString& id : after("--format").split(',')) {
        const QStringList found = stage.entryList({id + ".*"}, QDir::Files);
        QFile from(stage.filePath(found.value(0)));
        if (found.isEmpty() || !from.open(QIODevice::ReadOnly)) { std::fprintf(stderr, "ERROR: [youtube] Requested format is not available\n"); return 1; }
        QByteArray all = from.readAll();
        const qint64 whole = all.size();
        if (const double keep = act.value("cut").toDouble(); keep > 0) all.truncate(qsizetype(double(whole) * keep));
        const QString path = act.value("elsewhere").toBool() ? stage.filePath("stolen-" + found.value(0)) : QDir(to).filePath(found.value(0));
        QFile out(path);
        if (!out.open(QIODevice::WriteOnly)) return 1;
        for (int i = 1; i <= 5; ++i) {
            const qint64 a = all.size() * (i - 1) / 5, b = all.size() * i / 5;
            out.write(all.constData() + a, b - a);
            std::printf("@part %s %lld %lld NA 2500000.5\n", qPrintable(id), b, whole);
            std::fflush(stdout);
            QThread::msleep(ulong(act.value("slow").toInt()));
        }
        out.close();
        std::printf("@file %s %s\n", qPrintable(id), QDir::toNativeSeparators(path).toUtf8().constData());
    }
    return 0;
}
}

struct Play {
    QDir folder;
    explicit Play(const QString& path) : folder(path) {
        QDir(path).removeRecursively();
        QDir().mkpath(path);
        qputenv(kStage, path.toUtf8());
    }
    ~Play() { qunsetenv(kStage); }
    void write(const QString& name, const QByteArray& data) const { QFile f(folder.filePath(name)); if (f.open(QIODevice::WriteOnly)) f.write(data); }
    void plan(const QJsonArray& acts) const { write("plan.json", QJsonDocument(acts).toJson()); QFile::remove(folder.filePath("calls.json")); }
    void info(const QJsonObject& o, const QString& name = "info.json") const { write(name, QJsonDocument(o).toJson(QJsonDocument::Compact)); }
    QJsonArray calls() const { QFile f(folder.filePath("calls.json")); return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).array() : QJsonArray(); }
    QStringList args(int call) const { QStringList out; for (const QJsonValue& v : calls().at(call).toObject().value("args").toArray()) out << v.toString(); return out; }
};

static QJsonObject format(const char* id, const char* ext, const char* picture, const char* sound, const QJsonObject& more = {}) {
    QJsonObject o{{"format_id", id}, {"ext", ext}, {"vcodec", picture}, {"acodec", sound}, {"protocol", "https"}};
    for (auto it = more.begin(); it != more.end(); ++it) o.insert(it.key(), it.value());
    return o;
}

static QJsonObject about(const QString& title, double seconds, const QJsonArray& formats, const QJsonObject& more = {}) {
    QJsonObject o{{"id", "abcdefghijk"}, {"title", title}, {"duration", seconds}, {"live_status", "not_live"}, {"formats", formats}};
    for (auto it = more.begin(); it != more.end(); ++it) o.insert(it.key(), it.value());
    return o;
}

static YouTube::Tools realTools() {
    const auto before = std::exchange(YouTube::substitute, nullptr);
    const YouTube::Tools t = YouTube::Tools::find();
    YouTube::substitute = before;
    return t;
}

static bool ffmpeg(const QStringList& args) {
    QProcess p;
    p.start(realTools().ffmpeg, QStringList{"-hide_banner", "-loglevel", "error", "-nostdin", "-y"} + args);
    return p.waitForStarted(20000) && p.waitForFinished(60000) && p.exitCode() == 0;
}

static QStringList inMedia() {
    QStringList out;
    QDirIterator it(YouTube::Shelf::folder(), QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) out << QFileInfo(it.next()).fileName();
    out.sort();
    return out;
}

static void testYouTubeLinks() {
    using YouTube::Link;
    using P = Link::Problem;
    section("YouTube: which links are videos");
    const QString id = "aqz-KE-bpKQ";
    for (const char* good : {"https://www.youtube.com/watch?v=aqz-KE-bpKQ", "http://youtube.com/watch?v=aqz-KE-bpKQ", "youtube.com/watch?v=aqz-KE-bpKQ", "www.youtube.com/watch?app=desktop&v=aqz-KE-bpKQ&t=1m30s",
                             "https://m.youtube.com/watch?v=aqz-KE-bpKQ&list=PLabc&index=4&pp=xyz", "https://music.youtube.com/watch?v=aqz-KE-bpKQ&si=1", "https://youtu.be/aqz-KE-bpKQ", "youtu.be/aqz-KE-bpKQ?si=Ab_c&t=12",
                             "https://www.youtube.com/shorts/aqz-KE-bpKQ?feature=share", "https://www.youtube.com/live/aqz-KE-bpKQ?si=x", "https://www.youtube.com/embed/aqz-KE-bpKQ", "https://www.youtube-nocookie.com/embed/aqz-KE-bpKQ?rel=0",
                             "https://www.youtube.com/v/aqz-KE-bpKQ", "  https://youtu.be/aqz-KE-bpKQ \n", "<https://youtu.be/aqz-KE-bpKQ>", "HTTPS://WWW.YOUTUBE.COM/watch?v=aqz-KE-bpKQ", "https://www.youtube.com/watch?v=aqz-KE-bpKQ#t=3"}) {
        const Link l = Link::read(QString::fromUtf8(good));
        CHECK(l.valid() && l.id == id && l.address() == "https://www.youtube.com/watch?v=aqz-KE-bpKQ" && l.why.isEmpty());
        if (!l.valid()) std::printf("  FAILINFO %s: %s\n", good, qPrintable(l.why));
    }
    struct Bad { const char* text; P problem; const char* says; };
    for (const Bad& b : {Bad{"", P::Empty, "Paste"}, Bad{"   ", P::Empty, "Paste"}, Bad{"moonlight sonata", P::NotALink, "isn't a link"}, Bad{"hello", P::NotALink, "isn't a link"}, Bad{"aqz-KE-bpKQ", P::NotALink, "isn't a link"},
                         Bad{"https://vimeo.com/12345", P::OtherSite, "vimeo.com"}, Bad{"https://youtube.com.evil.example/watch?v=aqz-KE-bpKQ", P::OtherSite, "evil.example"},
                         Bad{"https://notyoutube.com/watch?v=aqz-KE-bpKQ", P::OtherSite, "notyoutube.com"}, Bad{"https://www.youtube.com@evil.example/watch?v=aqz-KE-bpKQ", P::OtherSite, "usual"},
                         Bad{"https://youtube.com:8080/watch?v=aqz-KE-bpKQ", P::OtherSite, "usual"}, Bad{"file:///C:/Windows/win.ini", P::NotALink, "isn't a link"}, Bad{"javascript:alert(1)", P::NotALink, "isn't a link"},
                         Bad{"C:\\Music\\song.mp3", P::NotALink, "isn't a link"}, Bad{"ftp://youtube.com/watch?v=aqz-KE-bpKQ", P::NotALink, "isn't a link"},
                         Bad{"https://www.youtube.com/playlist?list=PL123", P::NotAVideo, "playlist"}, Bad{"https://www.youtube.com/@someone", P::NotAVideo, "channel"}, Bad{"https://www.youtube.com/channel/UCabc/videos", P::NotAVideo, "channel"},
                         Bad{"https://www.youtube.com/", P::NotAVideo, "isn't a video"}, Bad{"https://www.youtube.com/results?search_query=piano", P::NotAVideo, "isn't a video"},
                         Bad{"https://www.youtube.com/watch", P::Incomplete, "which video"}, Bad{"https://youtu.be/", P::Incomplete, "which video"}, Bad{"https://youtu.be/aqz-KE", P::Incomplete, "isn't complete"},
                         Bad{"https://youtu.be/aqz-KE-bpKQQQ", P::Incomplete, "isn't complete"}, Bad{"https://www.youtube.com/watch?v=aqz-KE-bp%22Q", P::Incomplete, "isn't complete"},
                         Bad{"https://www.youtube.com/watch?v=--exec=calc", P::Incomplete, "isn't complete"}, Bad{"https://www.youtube.com/shorts/", P::Incomplete, "which video"}}) {
        const Link l = Link::read(QString::fromUtf8(b.text));
        CHECK(!l.valid() && l.problem == b.problem && l.why.contains(QLatin1String(b.says)) && l.address().isEmpty());
        if (l.problem != b.problem || !l.why.contains(QLatin1String(b.says))) std::printf("  FAILINFO %s: %d %s\n", b.text, int(l.problem), qPrintable(l.why));
    }
}

static void testYouTubeAnswers() {
    using YouTube::Trouble;
    section("YouTube: what the messages of yt-dlp mean");
    struct Said { const char* line; Trouble::Kind kind; };
    for (const Said& s : {Said{"ERROR: [youtube] AAAAAAAAAAA: This video is unavailable", Trouble::Unavailable}, Said{"ERROR: [youtube] AAAAAAAAAAA: Video unavailable. This video has been removed by the uploader", Trouble::Unavailable},
                          Said{"ERROR: [youtube] AAAAAAAAAAA: Private video. Sign in if you've been granted access to this video. Use --cookies-from-browser or --cookies for the authentication.", Trouble::Private},
                          Said{"ERROR: [youtube] AAAAAAAAAAA: Sign in to confirm you’re not a bot. Use --cookies-from-browser or --cookies for the authentication.", Trouble::SignIn},
                          Said{"ERROR: [youtube] AAAAAAAAAAA: Sign in to confirm your age. This video may be inappropriate for some users. Use --cookies-from-browser", Trouble::Age},
                          Said{"ERROR: [youtube] AAAAAAAAAAA: Join this channel to get access to members-only content like this video, and other exclusive perks.", Trouble::Members},
                          Said{"ERROR: [youtube] AAAAAAAAAAA: Video unavailable. The uploader has not made this video available in your country", Trouble::Region},
                          Said{"ERROR: [youtube] AAAAAAAAAAA: This live event will begin in 3 hours.", Trouble::Upcoming}, Said{"ERROR: [youtube] AAAAAAAAAAA: Premieres in 2 days", Trouble::Upcoming},
                          Said{"ERROR: [youtube] AAAAAAAAAAA: This video is DRM protected", Trouble::Protected}, Said{"ERROR: [youtube] AAAAAAAAAAA: This video requires payment to watch", Trouble::Paid},
                          Said{"ERROR: unable to download video data: HTTP Error 403: Forbidden", Trouble::Refused}, Said{"ERROR: [youtube] AAAAAAAAAAA: Unable to download API page: HTTP Error 429: Too Many Requests", Trouble::Busy},
                          Said{"ERROR: [youtube] AAAAAAAAAAA: This content isn't available, try again later. The current session has been rate-limited by YouTube for up to an hour.", Trouble::Busy},
                          Said{"ERROR: [youtube] AAAAAAAAAAA: Unable to download API page: HTTPSConnection(host='www.youtube.com', port=443): Failed to resolve 'www.youtube.com' ([Errno 11001] getaddrinfo failed)", Trouble::Offline},
                          Said{"ERROR: [youtube] AAAAAAAAAAA: Unable to download webpage: The read operation timed out", Trouble::Slow}, Said{"ERROR: content too short (expected 5000 bytes and served 100)", Trouble::Partial},
                          Said{"ERROR: [youtube] AAAAAAAAAAA: Requested format is not available. Use --list-formats for a list of available formats", Trouble::NoFormats},
                          Said{"ERROR: unable to write data: [Errno 28] No space left on device", Trouble::Full}, Said{"ERROR: Unable to create directory: [Errno 13] Permission denied: 'C:\\\\x'", Trouble::Folder},
                          Said{"ERROR: [youtube] AAAAAAAAAAA: Unable to extract initial player response; please report this issue on  https://github.com/yt-dlp/yt-dlp/issues?q= , filling out the appropriate issue template.", Trouble::Changed}}) {
        const Trouble t = YouTube::understand({"WARNING: [youtube] something harmless", QString::fromUtf8(s.line)});
        CHECK(t.kind == s.kind && !t.text.isEmpty() && !t.text.contains("ERROR") && !t.text.contains("--") && !t.text.contains("[youtube]"));
        if (t.kind != s.kind) std::printf("  FAILINFO %s: %d %s\n", s.line, int(t.kind), qPrintable(t.text));
    }
    CHECK(YouTube::understand({"ERROR: [youtube] AAAAAAAAAAA: Video unavailable. This video has been removed by the uploader"}).text.contains("removed by the uploader"));
    CHECK(YouTube::understand({}).kind == Trouble::Stopped);
    for (int k = Trouble::Cancelled; k <= Trouble::Folder; ++k) {
        const QString text = Trouble::of(Trouble::Kind(k), "x").text;
        CHECK(!text.isEmpty() && !text.contains(QChar(0x2014)) && !text.contains(QChar(0x2013)) && !text.contains(';'));
    }
    CHECK(Trouble::of(Trouble::Refused).newerMayHelp && !Trouble::of(Trouble::SignIn).newerMayHelp && !Trouble::of(Trouble::Private).againMayHelp && Trouble::of(Trouble::Offline).againMayHelp);

    const QString home = QDir::toNativeSeparators(QDir::homePath());
    const QString secret = "GET https://rr4---sn-8x.googlevideo.com/videoplayback?expire=1798&ip=203.0.113.7&id=o-AE&sig=AE0s2 from 203.0.113.7 into " + home + "\\Music and https://example.org/a?token=abc for https://www.youtube.com/watch?v=aqz-KE-bpKQ";
    const QString clean = YouTube::withoutPrivate(secret);
    CHECK(!clean.contains("203.0.113.7") && !clean.contains("sig=") && !clean.contains("token") && !clean.contains(home) && clean.contains("watch?v=aqz-KE-bpKQ") && clean.contains("~\\Music"));
}

static void testYouTubeFormats() {
    using namespace YouTube;
    section("YouTube: which of the offered forms is taken");
    const QJsonObject de{{"language", "de"}, {"language_preference", -1}};
    const auto sound = [](const char* id, const char* ext, const char* codec, double rate, QJsonObject more = {}) {
        more.insert("abr", rate); more.insert("tbr", rate); more.insert("filesize", rate * 10000);
        if (!more.contains("audio_channels")) more.insert("audio_channels", 2);
        return format(id, ext, "none", codec, more);
    };
    const auto picture = [](const char* id, const char* codec, int w, int h, double fps, double rate, QJsonObject more = {}) {
        more.insert("width", w); more.insert("height", h); more.insert("fps", fps); more.insert("tbr", rate);
        if (!more.contains("filesize")) more.insert("filesize", rate * 10000);
        return format(id, "mp4", codec, "none", more);
    };
    const QJsonArray usual{format("sb0", "mhtml", "none", "none"), sound("139", "m4a", "mp4a.40.5", 49), sound("140-drc", "m4a", "mp4a.40.2", 130), sound("140", "m4a", "mp4a.40.2", 129), sound("251", "webm", "opus", 135),
                           sound("258", "m4a", "mp4a.40.2", 388, {{"audio_channels", 6}}), sound("140-9", "m4a", "mp4a.40.2", 131, {{"language_preference", -10}}),
                           format("18", "mp4", "avc1.42001E", "mp4a.40.2", {{"width", 640}, {"height", 360}, {"fps", 30}, {"tbr", 379}, {"filesize", 30000000}}),
                           picture("134", "avc1.4D401E", 640, 360, 30, 250), picture("136", "avc1.4D401F", 1280, 720, 30, 1195), picture("311", "avc1.4D4020", 1280, 720, 60, 3801, {{"protocol", "m3u8_native"}}),
                           picture("298", "avc1.4D4020", 1280, 720, 60, 2017), picture("299", "avc1.64002A", 1920, 1080, 60, 3558), picture("303", "vp9", 1920, 1080, 60, 3290), picture("701", "av01.0.13M.10", 3840, 2160, 60, 9000)};
    Choice c;
    CHECK(!choose(about("A song", 100, usual), Want::Sound, &c) && c.sound.id == "140" && !c.picture.exists() && c.ids() == QStringList{"140"} && c.title == "A song");
    CHECK(!choose(about("A song", 100, usual), Want::Video, &c) && c.picture.id == "298" && c.sound.id == "140" && !c.together && c.fps == 60 && c.height == 720 && c.ids() == (QStringList{"298", "140"}));
    CHECK(c.bytes() == qint64(20170000 + 1290000) && c.text().contains("1280 × 720") && c.text().contains("60 pictures a second") && c.text().contains("H.264"));
    {
        QJsonArray big;
        for (const QJsonValue& v : usual) { QJsonObject o = v.toObject(); if (o["vcodec"].toString() != "none") o["filesize"] = o["tbr"].toDouble() * 900000; big << o; }
        big << picture("135", "avc1.4D401F", 854, 480, 30, 406, {{"filesize", 360000000}});
        CHECK(!choose(about("Long", 7000, big), Want::Video, &c) && c.picture.id == "135");
    }
    const QJsonArray opus{sound("139", "m4a", "mp4a.40.5", 48), sound("251", "webm", "opus", 135)};
    CHECK(!choose(about("x", 10, opus), Want::Sound, &c) && c.sound.id == "251" && codecName(c.sound.codec) == "Opus");
    const QJsonArray one{format("18", "mp4", "avc1.42001E", "mp4a.40.2", {{"width", 640}, {"height", 360}, {"filesize", 1000}})};
    CHECK(!choose(about("x", 10, one), Want::Sound, &c) && c.sound.id == "18" && c.sound.codec == "mp4a.40.2");
    CHECK(!choose(about("x", 10, one), Want::Video, &c) && c.together && c.picture.id == "18" && !c.sound.exists());
    CHECK(!choose(about("x", 10, {picture("137", "avc1.64002A", 1920, 1080, 30, 2000), picture("303", "vp9", 1280, 720, 60, 900)}), Want::Video, &c) && c.picture.id == "137" && !c.sound.exists());
    CHECK(!choose(about("x", 10, {picture("134", "avc1.4D401E", 200, 144, 30, 60), picture("302", "vp9", 1280, 720, 60, 900)}), Want::Video, &c) && c.picture.id == "302");
    CHECK(!choose(about("short", 10, {picture("a", "avc1.1", 1080, 1920, 60, 2000), picture("b", "avc1.1", 720, 1280, 60, 1500), picture("c", "avc1.1", 360, 640, 30, 300)}), Want::Video, &c) && c.picture.id == "b");
    CHECK(choose(about("x", 10, {picture("298", "avc1.4D4020", 1280, 720, 60, 2017)}), Want::Sound, &c).kind == Trouble::NoSound);
    CHECK(choose(about("x", 10, opus), Want::Video, &c).kind == Trouble::NoPicture);
    CHECK(choose(about("x", 10, {}), Want::Video, &c).kind == Trouble::NoFormats);
    CHECK(choose(about("x", 10, {format("1", "mp4", "avc1", "mp4a", {{"has_drm", true}})}, {{"_has_drm", true}}), Want::Video, &c).kind == Trouble::Protected);
    CHECK(choose(about("x", 0, usual, {{"live_status", "is_live"}, {"is_live", true}}), Want::Sound, &c).kind == Trouble::Live);
    CHECK(choose(about("x", 0, usual, {{"live_status", "is_upcoming"}}), Want::Sound, &c).kind == Trouble::Upcoming);
    CHECK(choose(about("x", 7201, usual), Want::Sound, &c).kind == Trouble::TooLong && !choose(about("x", 7200, usual), Want::Sound, &c));
}

static void testYouTubeShelf(const QString& tmp) {
    using namespace YouTube;
    section("YouTube: where files are kept, and when they go");
    CHECK(Shelf::nameFor("A / B: \"C\" <d>|e?*", "id") == "A B C d e" && Shelf::nameFor("../../evil", "id") == "evil" && Shelf::nameFor("...", "aqz-KE-bpKQ") == "YouTube video aqz-KE-bpKQ");
    CHECK(Shelf::nameFor("nul", "x").startsWith("YouTube video") && Shelf::nameFor("COM1.txt", "x").startsWith("YouTube video") && Shelf::nameFor("Song #3 100%", "x") == "Song 3 100");
    CHECK(Shelf::nameFor(QString(300, 'a'), "x").size() == 80 && Shelf::nameFor(QString(79, 'a') + QString::fromUtf8("🎹🎹"), "x") == QString(79, 'a') && Shelf::nameFor(" name. ", "x") == "name");
    const QString one = Shelf::newFolder(), two = Shelf::newFolder();
    CHECK(QFileInfo(one).isDir() && one != two && one.startsWith(Paths::dataDir()) && Shelf::folderOf(one + "/a.mp4") == one && Shelf::folderOf(one + "/parts/x/a.mp4") == one);
    CHECK(!Shelf::ours(tmp + "/a.mp4") && !Shelf::ours({}) && !Shelf::ours(Shelf::folder()) && !Shelf::ours(Shelf::folder() + "/../yt-dlp/x") && !Shelf::ours(one + "/../../last.txt") && !Shelf::ours(Shelf::folder() + "/other/a.mp4"));
    const auto put = [](const QString& path) { QFile f(path); return f.open(QIODevice::WriteOnly) && f.write("x") == 1; };
    const QString mine = tmp + "/mine.mp4";
    CHECK(put(mine));
    Shelf::drop(mine);
    Shelf::letVideoGo(mine);
    CHECK(QFile::exists(mine));

    Media m{one + "/Song.mp4", one + "/Song.m4a", "Song: the title", "https://www.youtube.com/watch?v=aqz-KE-bpKQ", 12};
    CHECK(put(m.path) && put(m.sound) && Shelf::note(m));
    CHECK(Shelf::at(m.path).title == "Song: the title" && Shelf::at(m.path).address == m.address && Shelf::at(m.path).sound == m.sound && Shelf::at(mine).address.isEmpty());
    auto& store = Audio::Store::video();
    Audio::Record r;
    r.id = store.newId();
    r.title = m.title;
    r.sourcePath = m.path;
    r.link = m.address;
    r.modified = QDateTime::currentDateTime();
    store.put(r);
    CHECK(Audio::Record::fromJson(r.toJson()).link == m.address && !Audio::Record().toJson().contains("link"));
    CHECK(Shelf::used(m.path) && !Shelf::used(two + "/x"));
    {
        Shelf::Hold hold;
        hold.reset(m.path);
        Shelf::letVideoGo(m.path);
        Shelf::dropUnused(m.path);
        CHECK(QFile::exists(m.path));
    }
    CHECK(QFile::exists(m.path));
    Shelf::letVideoGo(m.path);
    CHECK(!QFile::exists(m.path) && QFile::exists(m.sound) && store.find(r.id)->sourcePath == m.sound);
    Audio::Record twin = r;
    twin.id = store.newId();
    twin.sourcePath = m.sound;
    store.put(twin);
    store.remove(r.id);
    CHECK(QFile::exists(m.sound));
    {
        Shelf::Hold hold;
        hold.reset(m.sound);
        store.remove(twin.id);
        CHECK(QFile::exists(m.sound));
    }
    CHECK(!QFileInfo::exists(one));

    CHECK(put(two + "/a.mp4"));
    { Shelf::Hold hold; hold.reset(two + "/a.mp4"); }
    CHECK(!QFileInfo::exists(two));

    const QString left = Shelf::folder() + "/0123456789ab", kept = Shelf::folder() + "/ba9876543210", foreign = Shelf::folder() + "/Notes of mine", fresh = Shelf::newFolder();
    for (const QString& f : {left, kept, foreign}) CHECK(QDir().mkpath(f + "/parts"));
    CHECK(put(left + "/a.mp4") && put(foreign + "/a.mp4") && put(kept + "/b.mp4") && put(kept + "/b.m4a") && put(kept + "/parts/c.part") && put(fresh + "/d.mp4"));
    CHECK(Shelf::note({kept + "/b.mp4", kept + "/b.m4a", "b", m.address, 1}));
    r.id = store.newId();
    r.sourcePath = kept + "/b.mp4";
    store.put(r);
    Shelf::tidy();
    CHECK(!QFileInfo::exists(left) && QFile::exists(foreign + "/a.mp4") && QFile::exists(fresh + "/d.mp4"));
    CHECK(!QFile::exists(kept + "/b.mp4") && QFile::exists(kept + "/b.m4a") && !QFileInfo::exists(kept + "/parts") && store.find(r.id)->sourcePath == kept + "/b.m4a");
    store.remove(r.id);
    CHECK(!QFileInfo::exists(kept));
    QDir(foreign).removeRecursively();
    Shelf::drop(fresh);
}

static void testYouTubeProgram(const QString& tmp) {
    using namespace YouTube;
    section("YouTube: helper programs are started safely, watched and ended");
    const Tools real = realTools();
    CHECK(real.complete() && real.own && real.version == "2026.12.12" && Tools::shippedVersion() == real.version);
    if (!real.complete()) { std::printf("  FAILINFO %s\n", qPrintable(real.trouble.text)); return; }
    const Play play(tmp + "/play here");
    std::atomic_bool stop{false};
    Program p;
    p.path = QCoreApplication::applicationFilePath();
    p.folder = tmp + "/work folder";
    CHECK(QDir().mkpath(p.folder));
    qputenv("PYTHONPATH", "C:/somewhere");
    const QStringList odd{"--dump-single-json", "a b", "\"quoted\"", "%PATH%", "&calc", "|more", "^", "ünïcødé 🎹", "", "back\\slash\\", "https://www.youtube.com/watch?v=a&b=c"};
    play.plan({QJsonObject{}});
    play.write("info.json", "{\"title\": \"ünïcødé 🎹\"}");
    p.arguments = odd;
    Ended e = run(p, stop);
    qunsetenv("PYTHONPATH");
    CHECK(e.ok() && QJsonDocument::fromJson(e.output).object().value("title").toString() == QString::fromUtf8("ünïcødé 🎹"));
    CHECK(play.args(0) == odd);
    const QJsonObject call = play.calls().at(0).toObject();
    CHECK(call["path"].toString().endsWith("System32;C:\\Windows", Qt::CaseInsensitive) && call["python"].toString().isEmpty() && QDir(call["temp"].toString()) == QDir(p.folder) && QDir(call["folder"].toString()) == QDir(p.folder));

    play.plan({QJsonObject{{"say", QJsonArray{"one", "two ü"}}, {"code", 3}}});
    e = run(p, stop);
    CHECK(e.kind == Ended::Done && e.code == 3 && !e.ok() && e.said == (QStringList{"one", QString::fromUtf8("two ü")}));
    play.plan({QJsonObject{{"crash", true}}});
    CHECK(run(p, stop).kind == Ended::Crashed);
    play.plan({QJsonObject{{"hang", true}}});
    p.silenceMs = 1500;
    QElapsedTimer clock;
    clock.start();
    CHECK(run(p, stop).kind == Ended::Silent && clock.elapsed() < 6000);
    p.silenceMs = 60000;
    clock.restart();
    auto* thread = QThread::create([&] { QThread::msleep(700); stop = true; });
    thread->start();
    CHECK(run(p, stop).kind == Ended::Cancelled && clock.elapsed() < 4000);
    thread->wait();
    delete thread;
    CHECK(run(p, stop).kind == Ended::Cancelled);
    stop = false;
    QFile fake(tmp + "/fake.exe");
    CHECK(fake.open(QIODevice::WriteOnly) && fake.write("this isn't a program") > 0);
    fake.close();
    p.path = fake.fileName();
    e = run(p, stop);
    CHECK(e.kind == Ended::NotStarted && !e.problem.isEmpty());
    p.path = tmp + "/nothing.exe";
    CHECK(run(p, stop).kind == Ended::NotStarted);
    p.path = real.node;
    p.arguments = {"--version"};
    e = run(p, stop);
    CHECK(e.ok() && e.output.trimmed().startsWith("v22."));
    p.path = real.ytDlp;
    p.arguments = {"--ignore-config", "--version"};
    e = run(p, stop);
    CHECK(e.ok() && QString::fromUtf8(e.output).trimmed() == real.version);

    const QString held = p.folder + "/left.txt";
    for (const bool closed : {false, true}) {
        QProcess helper;
        ProcessGroup group;
        helper.setWorkingDirectory(p.folder);
        group.prepare(&helper, true);
        helper.start("cmd.exe", {"/d", "/c", "start", "/b", "ping.exe", "-n", "30", "127.0.0.1", ">left.txt"});
        CHECK(helper.waitForFinished(5000) && helper.exitCode() == 0);
        CHECK(QFile::exists(held) && !QFile::remove(held));
        if (closed) group.close();
        else group.end();
        clock.restart();
        while (!QFile::remove(held) && clock.elapsed() < 3000) QThread::msleep(20);
        CHECK(!QFile::exists(held));
    }
}

static void testYouTubeFetch(const QString& tmp) {
    using namespace YouTube;
    using State = Transcribe::StageState;
    section("YouTube: getting a video, and everything that can go wrong");
    const Play play(tmp + "/play fetch");
    const Tools real = realTools();
    const auto pretend = [real] { Tools t = real; t.ytDlp = QCoreApplication::applicationFilePath(); return t; };
    substitute = pretend;
    const QString stage = play.folder.path() + "/";
    CHECK(ffmpeg({"-f", "lavfi", "-i", "sine=frequency=440:duration=6:sample_rate=44100", "-ac", "2", "-c:a", "aac", "-movflags", "+frag_keyframe+empty_moov+default_base_moof", stage + "140.m4a"}));
    CHECK(ffmpeg({"-f", "lavfi", "-i", "sine=frequency=440:duration=6:sample_rate=48000", "-ac", "2", "-c:a", "libopus", stage + "251.webm"}));
    CHECK(ffmpeg({"-f", "lavfi", "-i", "testsrc=size=640x360:rate=30:duration=6", "-c:v", "libx264", "-pix_fmt", "yuv420p", "-movflags", "+frag_keyframe+empty_moov+default_base_moof", stage + "136.mp4"}));
    CHECK(ffmpeg({"-f", "lavfi", "-i", "testsrc=size=320x180:rate=30:duration=6", "-c:v", "ffv1", stage + "777.mkv"}));
    CHECK(ffmpeg({"-i", stage + "136.mp4", "-i", stage + "140.m4a", "-c", "copy", stage + "18.mp4"}));
    const QJsonObject m4a = format("140", "m4a", "none", "mp4a.40.2", {{"abr", 129}, {"audio_channels", 2}, {"filesize", 97000}}), opus = format("251", "webm", "none", "opus", {{"abr", 129}, {"audio_channels", 2}, {"filesize", 90000}});
    const QJsonObject film = format("136", "mp4", "avc1.4D401F", "none", {{"width", 640}, {"height", 360}, {"fps", 30}, {"filesize", 200000}});
    const QString title = QString::fromUtf8("Nocturne #1: “Op. 9” / 100% 🎹 ünï");
    const Link link = Link::read("https://youtu.be/abcdefghijk?si=1");
    const int before = int(inMedia().size());
    const auto finish = [](Fetch& f, int ms = 60000) { return waitUntil([&] { return !f.running(); }, ms); };
    const auto lines = [](const QString& text) { return QJsonObject{{"say", QJsonArray{text}}, {"code", 1}}; };
    const QString refused = "ERROR: unable to download video data: HTTP Error 403: Forbidden", offline = "ERROR: [youtube] abcdefghijk: Unable to download API page: [Errno 11001] getaddrinfo failed";
    QString err;
    int asked = 0;
    const auto wasFetch = YouTube::fetch;
    YouTube::fetch = [&asked](const Http::Request& q) {
        ++asked;
        Http::Response r;
        r.status = 200;
        r.body = QJsonDocument(QJsonObject{{"tag_name", "2027.01.15"}, {"assets", QJsonArray{QJsonObject{{"name", "yt-dlp_win.zip"}, {"size", 24000000}, {"digest", "sha256:" + QString(64, '1')},
                     {"browser_download_url", "https://github.com/yt-dlp/yt-dlp/releases/download/2027.01.15/yt-dlp_win.zip"}}}}}).toJson();
        CHECK(q.host == "api.github.com" && q.pathAndQuery == "/repos/yt-dlp/yt-dlp/releases/latest");
        return r;
    };

    play.info(about(title, 6, {m4a, film}));
    {
        play.plan({QJsonObject{}, QJsonObject{{"slow", 120}}});
        Fetch f(Want::Sound), other(Want::Sound);
        QVector<double> parts;
        QObject::connect(&f, &Transcribe::Steps::changed, &f, [&] { if (f.state(Fetch::Download) == State::Running) parts << f.progress(); });
        CHECK(f.start(link, &err) && f.running() && Fetch::current() == &f);
        CHECK(!other.start(link, &err) && err.contains("already"));
        CHECK(!f.start(link, &err));
        CHECK(finish(f) && f.succeeded() && f.error().isEmpty() && !Fetch::current());
        if (!f.succeeded()) std::printf("  FAILINFO %s\n%s\n", qPrintable(f.error()), qPrintable(Fetch::report()));
        const Media m = f.media();
        CHECK(m.title == title && m.address == link.address() && m.seconds == 6 && m.path.endsWith(".m4a") && m.sound.isEmpty() && QFileInfo(m.path).completeBaseName() == Shelf::nameFor(title, "x"));
        CHECK(Shelf::at(m.path).title == title && QDir(Shelf::folderOf(m.path)).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).size() == 2);
        for (int i = 0; i < Fetch::kSteps; ++i) CHECK(f.state(i) == State::Done);
        CHECK(f.detail(Fetch::Look).contains(title) && f.detail(Fetch::Look).contains("0:06") && f.detail(Fetch::Download).contains("AAC") && f.progress() == 1);
        CHECK(parts.size() >= 3 && std::is_sorted(parts.begin(), parts.end()) && parts.first() < 0.5);
        double seconds = 0;
        Audio::SourceInfo i;
        CHECK(Audio::decode(m.path, [&](const float*, qint64 n) { seconds += double(n) / Audio::kSampleRate; return true; }, nullptr, &i, &err) && std::abs(seconds - 6) < 0.15);
        const QStringList a = play.args(0), b = play.args(1);
        CHECK(play.calls().size() == 2 && a.first() == "--ignore-config" && a.mid(a.size() - 2) == (QStringList{"--", "https://www.youtube.com/watch?v=abcdefghijk"}) && a.contains("--dump-single-json"));
        for (const QStringList& x : {a, b}) {
            CHECK(x.contains("--no-cookies") && x.contains("--no-cookies-from-browser") && x.contains("--no-playlist") && !x.contains("--force-ipv4") && x.value(x.indexOf("--js-runtimes") + 1) == "node:" + QDir::toNativeSeparators(real.node));
            for (const QString& arg : x) CHECK(!arg.startsWith("--cookies") && !arg.startsWith("--exec") && !arg.contains("player_client") && !arg.contains("po_token"));
        }
        CHECK(b.contains("--load-info-json") && b.value(b.indexOf("--format") + 1) == "140" && b.value(b.indexOf("--fixup") + 1) == "never");
        CHECK(Fetch::report().contains("chosen: 140") && Fetch::report().contains("yt-dlp 2026.12.12") && !Fetch::report().contains(QDir::toNativeSeparators(QDir::homePath())));
        Shelf::drop(m.path);
        CHECK_EQ(int(inMedia().size()), before);
    }
    {
        play.plan({QJsonObject{}});
        Fetch f(Want::Video);
        CHECK(f.start(link, &err) && finish(f) && f.succeeded());
        if (!f.succeeded()) std::printf("  FAILINFO %s\n%s\n", qPrintable(f.error()), qPrintable(Fetch::report()));
        const Media m = f.media();
        CHECK(m.path.endsWith(".mp4") && m.sound.endsWith(".m4a") && QFileInfo(m.sound).size() > 1000 && f.title(Fetch::Download) == "Downloading the video");
        Video::File v;
        Video::Picture one;
        CHECK(v.open(m.path, &err) && v.width() == 640 && std::abs(v.seconds() - 6) < 0.2 && v.at(4, &one, &err) && std::abs(one.time - 4) < 0.05);
        v.close();
        Audio::SourceInfo i;
        CHECK(Audio::decode(m.path, [](const float*, qint64) { return true; }, nullptr, &i, &err));
        Audio::Playback player;
        bool ready = false;
        QObject::connect(&player, &Audio::Playback::ready, &player, [&] { ready = true; });
        player.open(m.path);
        CHECK(waitUntil([&] { return ready; }, 8000));
        player.close();
        wait(200);
        CHECK(play.args(1).value(play.args(1).indexOf("--format") + 1) == "136,140");
        Shelf::drop(m.path);
        CHECK(waitUntil([&] { return int(inMedia().size()) == before; }, 4000));
    }
    {
        play.info(about("Opus only", 6, {opus}));
        play.plan({QJsonObject{}});
        Fetch f(Want::Sound);
        CHECK(f.start(link, &err) && finish(f) && f.succeeded() && f.media().path.endsWith("Opus only.opus") && f.detail(Fetch::Prepare).contains("Opus"));
        Audio::SourceInfo i;
        CHECK(Audio::decode(f.media().path, [](const float*, qint64) { return true; }, nullptr, &i, &err));
        Shelf::drop(f.media().path);
        play.info(about("Both in one", 6, {format("18", "mp4", "avc1.42001E", "mp4a.40.2", {{"width", 640}, {"height", 360}, {"filesize", 300000}})}));
        play.plan({QJsonObject{}});
        Fetch s(Want::Sound);
        CHECK(s.start(link, &err) && finish(s) && s.succeeded() && s.media().path.endsWith(".m4a"));
        Video::File v;
        CHECK(!v.open(s.media().path, &err));
        Shelf::drop(s.media().path);
        play.plan({QJsonObject{}});
        Fetch w(Want::Video);
        CHECK(w.start(link, &err) && finish(w) && w.succeeded() && w.media().path.endsWith(".mp4") && w.media().sound.endsWith(".m4a"));
        Shelf::drop(w.media().path);
        play.info(about("Odd picture", 6, {format("777", "mkv", "av01.0.05M.08", "none", {{"width", 320}, {"height", 180}, {"fps", 30}, {"filesize", 300000}}), m4a}));
        play.plan({QJsonObject{}});
        Fetch odd(Want::Video);
        CHECK(odd.start(link, &err) && finish(odd) && odd.succeeded() && odd.media().path.endsWith(".mp4") && odd.detail(Fetch::Prepare).contains("H.264"));
        if (!odd.succeeded()) std::printf("  FAILINFO %s\n%s\n", qPrintable(odd.error()), qPrintable(Fetch::report()));
        CHECK(v.open(odd.media().path, &err) && v.format() == "H.264" && v.width() == 320);
        v.close();
        Shelf::drop(odd.media().path);
        play.info(about("Silent film", 6, {film}));
        play.plan({QJsonObject{}});
        Fetch mute(Want::Video);
        CHECK(mute.start(link, &err) && finish(mute) && mute.succeeded() && mute.media().sound.isEmpty() && v.open(mute.media().path, &err));
        v.close();
        Shelf::drop(mute.media().path);
    }

    play.info(about(title, 6, {m4a, film}));
    struct Case { const char* name; QJsonArray plan; Want want; Trouble::Kind kind; int calls; bool ok; };
    for (const Case& c : {Case{"refused once", {QJsonObject{}, lines(refused), QJsonObject{}}, Want::Sound, Trouble::None, 4, true},
                          Case{"refused", {QJsonObject{}, lines(refused), QJsonObject{}, lines(refused)}, Want::Sound, Trouble::Refused, 4, false},
                          Case{"offline", {lines(offline)}, Want::Sound, Trouble::Offline, 2, false},
                          Case{"private", {lines("ERROR: [youtube] abcdefghijk: Private video. Sign in if you've been granted access to this video")}, Want::Video, Trouble::Private, 1, false},
                          Case{"robot check", {lines("ERROR: [youtube] abcdefghijk: Sign in to confirm you're not a bot.")}, Want::Sound, Trouble::SignIn, 1, false},
                          Case{"cut", {QJsonObject{}, QJsonObject{{"cut", 0.4}}, QJsonObject{}, QJsonObject{{"cut", 0.4}}}, Want::Sound, Trouble::Partial, 4, false},
                          Case{"cut once", {QJsonObject{}, QJsonObject{{"cut", 0.4}}, QJsonObject{}}, Want::Sound, Trouble::None, 4, true},
                          Case{"elsewhere", {QJsonObject{}, QJsonObject{{"elsewhere", true}}}, Want::Sound, Trouble::Stopped, 2, false},
                          Case{"crash", {QJsonObject{{"crash", true}}}, Want::Sound, Trouble::Stopped, 1, false},
                          Case{"nonsense", {QJsonObject{{"info", "nonsense.json"}}}, Want::Sound, Trouble::Changed, 1, false}}) {
        play.write("nonsense.json", "<html>not json</html>");
        play.plan(c.plan);
        asked = 0;
        Fetch f(c.want);
        CHECK(f.start(link, &err) && finish(f));
        const bool right = f.succeeded() == c.ok && f.trouble().kind == c.kind && play.calls().size() == c.calls;
        CHECK(right);
        if (!right) std::printf("  FAILINFO %s: %d %s, %lld calls\n%s\n", c.name, int(f.trouble().kind), qPrintable(f.error()), play.calls().size(), qPrintable(Fetch::report()));
        CHECK(c.ok || (f.media().isNull() && f.error() == f.trouble().text));
        CHECK(asked == (!c.ok && f.trouble().newerMayHelp ? 1 : 0) && f.newer() == (asked ? QString("2027.01.15") : QString()));
        if (c.calls == 4) CHECK(!play.args(1).contains("--force-ipv4") && play.args(2).contains("--force-ipv4") && play.args(3).contains("--force-ipv4"));
        if (c.ok) Shelf::drop(f.media().path);
        CHECK(waitUntil([&] { return int(inMedia().size()) == before; }, 4000));
    }
    wait(100);
    CHECK(Renewal::instance().state() == Renewal::State::Newer && Renewal::instance().newerVersion() == "2027.01.15");

    {
        play.plan({QJsonObject{}, QJsonObject{{"hang", true}}});
        Fetch f(Want::Sound);
        CHECK(f.start(link, &err) && waitUntil([&] { return f.state(Fetch::Download) == State::Running && play.calls().size() == 2; }, 20000));
        QElapsedTimer clock;
        clock.start();
        f.cancel();
        CHECK(finish(f) && clock.elapsed() < 4000 && !f.succeeded() && f.error() == "Cancelled" && f.media().isNull());
        CHECK(waitUntil([&] { return int(inMedia().size()) == before; }, 4000));
        play.plan({QJsonObject{{"hang", true}}});
        {
            Fetch gone(Want::Sound);
            CHECK(gone.start(link, &err));
            wait(500);
            clock.restart();
        }
        CHECK(clock.elapsed() < 4000 && !Fetch::current());
        CHECK(waitUntil([&] { return int(inMedia().size()) == before; }, 4000));
    }
    {
        QJsonObject huge = m4a;
        huge["filesize"] = 9e15;
        play.info(about("Huge", 6, {huge}));
        play.plan({QJsonObject{}});
        Fetch f(Want::Sound);
        CHECK(f.start(link, &err) && finish(f) && f.trouble().kind == Trouble::Full && f.error().contains("MB are free") && play.calls().size() == 1);
        play.info(about("Long", 7300, {m4a}));
        play.plan({QJsonObject{}});
        Fetch g(Want::Sound);
        CHECK(g.start(link, &err) && finish(g) && g.trouble().kind == Trouble::TooLong && g.error().contains("2:01:40"));
        play.info(about(title, 6, {m4a, film}));
    }
    {
        substitute = [real] { Tools t = real; t.ytDlp = "C:/gone/yt-dlp.exe"; t.trouble = Trouble::of(Trouble::Missing, "app/youtube/yt-dlp/yt-dlp.exe"); return t; };
        Fetch f(Want::Sound);
        CHECK(f.start(link, &err) && finish(f) && f.trouble().kind == Trouble::Missing && f.error().contains("yt-dlp.exe") && f.state(Fetch::Check) == State::Failed);
        QFile bad(tmp + "/broken.exe");
        CHECK(bad.open(QIODevice::WriteOnly) && bad.write("no program") > 0);
        bad.close();
        substitute = [real, path = bad.fileName()] { Tools t = real; t.ytDlp = path; return t; };
        Fetch g(Want::Sound);
        CHECK(g.start(link, &err) && finish(g) && g.trouble().kind == Trouble::Damaged && g.error().contains("broken.exe"));
        int looked = 0;
        substitute = [&looked, pretend, path = bad.fileName()] { Tools t = pretend(); if (++looked == 1) { t.ytDlp = path; t.own = false; } return t; };
        play.plan({QJsonObject{}});
        Fetch h(Want::Sound);
        CHECK(h.start(link, &err) && finish(h) && h.succeeded() && looked == 2 && Fetch::report().contains("came with shhh is used"));
        Shelf::drop(h.media().path);
        substitute = [real, pretend] { Tools t = pretend(); t.ffmpeg = QCoreApplication::applicationDirPath() + "/none.exe"; return t; };
        play.plan({QJsonObject{}});
        Fetch i(Want::Sound);
        CHECK(i.start(link, &err) && finish(i) && !i.succeeded() && i.state(Fetch::Prepare) == State::Failed);
    }
    CHECK(waitUntil([&] { return int(inMedia().size()) == before; }, 4000));
    YouTube::fetch = wasFetch;
    substitute = nullptr;
}

static void testYouTubeRenewal(const QString& tmp) {
    using namespace YouTube;
    section("YouTube: a newer yt-dlp");
    const auto answer = [](const QString& tag, const QByteArray& sha, qint64 size, const QString& from = {}) {
        return QJsonDocument(QJsonObject{{"tag_name", tag}, {"assets", QJsonArray{QJsonObject{{"name", "yt-dlp.exe"}, {"size", 5}},
                   QJsonObject{{"name", "yt-dlp_win.zip"}, {"size", double(size)}, {"digest", "sha256:" + QString::fromLatin1(sha.toHex())},
                               {"browser_download_url", from.isEmpty() ? QStringLiteral("https://github.com/yt-dlp/yt-dlp/releases/download/%1/yt-dlp_win.zip").arg(tag) : from}}}}}).toJson();
    };
    const QByteArray sum(32, 'a');
    CHECK(newest(200, answer("2027.01.15", sum, 100)).newerThan("2026.12.12") && !newest(200, answer("2026.12.12", sum, 100)).newerThan("2026.12.12") && !newest(200, answer("2026.11.30", sum, 100)).newerThan("2026.12.12"));
    for (const Newest& bad : {newest(0, {}), newest(403, {}), newest(500, {}), newest(200, "nonsense"), newest(200, answer("../../x", sum, 100)), newest(200, answer("2027.01.15", QByteArray("short"), 100)),
                              newest(200, answer("2027.01.15", sum, 0)), newest(200, answer("2027.01.15", sum, 100, "https://example.org/yt-dlp_win.zip"))})
        CHECK(!bad.error.isEmpty() && !bad.newerThan("2026.12.12") && !bad.asset.valid());

    const QString official = checkoutFile("third_party/yt-dlp-2026.12.12/yt-dlp_win.zip");
    CHECK(!official.isEmpty());
    if (official.isEmpty()) return;
    QFile f(official);
    CHECK(f.open(QIODevice::ReadOnly));
    const QByteArray whole = f.readAll();
    const auto wasDownload = Update::fetch;
    QByteArray served = whole;
    Update::fetch = [&served](const Http::Request& q) {
        Http::Response r;
        r.status = 200;
        for (qsizetype at = 0; at < served.size(); at += 1 << 20) if (!q.sink(200, served.constData() + at, std::min<qsizetype>(1 << 20, served.size() - at))) break;
        return r;
    };
    const auto offer = [&](const QString& tag) { return newest(200, answer(tag, QCryptographicHash::hash(served, QCryptographicHash::Sha256), served.size())); };
    const QString home = Tools::folder() + "/yt-dlp";
    const Http::Cancel go;
    QString err;
    forgetRenewed();
    CHECK(renewed().version.isEmpty());
    double part = 0;
    CHECK(install(offer("2026.12.12"), go, [&](qint64 done, qint64 all) { part = double(done) / double(all); }, &err) && part == 1);
    if (!err.isEmpty()) std::printf("  FAILINFO %s\n", qPrintable(err));
    CHECK(renewed().version == "2026.12.12" && QFileInfo(renewed().program).size() > 1000000 && QDir(home).entryList(QDir::AllEntries | QDir::NoDotAndDotDot) == (QStringList{"2026.12.12", "current.json"}));
    CHECK(Tools::find().own);
    Newest wrong = offer("2026.12.12");
    wrong.version = "2027.02.02";
    CHECK(!install(wrong, go, {}, &err) && err.contains("doesn't start") && renewed().version == "2026.12.12" && !QFileInfo::exists(home + "/new"));
    Newest changed = offer("2026.12.12");
    changed.asset.sha256[0] = char(changed.asset.sha256[0] ^ 1);
    CHECK(!install(changed, go, {}, &err) && err.contains("checksum") && renewed().version == "2026.12.12");
    for (const char* path : {"../../evil.exe", "C:/evil.exe", "_internal/../../evil.exe"}) {
        const QString zip = tmp + "/evil.zip";
        {
            QZipWriter w(zip);
            w.addFile("yt-dlp.exe", "x");
            w.addFile(QString::fromLatin1(path), "x");
        }
        QFile z(zip);
        CHECK(z.open(QIODevice::ReadOnly));
        served = z.readAll();
        CHECK(!install(offer("2027.03.03"), go, {}, &err) && err.contains("unpacked") && renewed().version == "2026.12.12");
        CHECK(!QFileInfo::exists(Tools::folder() + "/evil.exe") && !QFileInfo::exists(Paths::dataDir() + "/evil.exe"));
    }
    Http::Cancel no;
    no.cancel();
    CHECK(!install(offer("2027.03.03"), no, {}, &err));
    forgetOutdated();
    CHECK(renewed().version.isEmpty() && !QFileInfo::exists(home));
    served = whole;
    CHECK(install(offer("2026.12.12"), go, {}, &err));
    QFile::remove(renewed().program);
    CHECK(renewed().version.isEmpty() && Tools::find().complete());
    forgetRenewed();
    CHECK(!QFileInfo::exists(home));
    Update::fetch = wasDownload;
}

static void testYouTubePages(const QString& tmp) {
    using namespace YouTube;
    using View = ReaderPage::View;
    section("YouTube: links in both readers");
    const Play play(tmp + "/play pages");
    const Tools real = realTools();
    substitute = [real] { Tools t = real; t.ytDlp = QCoreApplication::applicationFilePath(); return t; };
    const auto wasFetch = YouTube::fetch;
    YouTube::fetch = [](const Http::Request&) { Http::Response r; r.error = "No network"; return r; };
    QVector<VideoMaker::Key> played;
    const QString made = layoutVideo(tmp + "/videos", VideoMaker::layouts()[0], &played);
    CHECK(!made.isEmpty() && ffmpeg({"-i", made, "-map", "0:v:0", "-c", "copy", play.folder.filePath("136.mp4")}) && ffmpeg({"-i", made, "-map", "0:a:0", "-c:a", "aac", play.folder.filePath("140.m4a")}));
    Video::File probe;
    QString err;
    CHECK(probe.open(made, &err));
    const double seconds = probe.seconds();
    probe.close();
    const QString title = "Minuet in G (piano)";
    play.info(about(title, seconds, {format("140", "m4a", "none", "mp4a.40.2", {{"abr", 129}, {"audio_channels", 2}, {"filesize", double(QFileInfo(play.folder.filePath("140.m4a")).size())}}),
                                     format("136", "mp4", "avc1.4D401F", "none", {{"width", 1280}, {"height", 720}, {"fps", 30}, {"filesize", double(QFileInfo(play.folder.filePath("136.mp4")).size())}})}));
    const QString url = "https://youtu.be/abcdefghijk?si=1";
    for (Audio::Store* s : {&Audio::Store::instance(), &Audio::Store::video()}) s->clear();
    MainWindow window;
    window.resize(1366, 760);
    window.show();
    window.go("audio", false);
    wait(200);
    auto* audio = window.findChild<AudioReaderPage*>();
    CHECK(audio);
    if (!audio) return;
    audio->setEngine(Audio::Engine::Legacy);
    audio->settings().saveMidi = false;
    auto* edit = audio->findChild<QLineEdit*>("audioLink");
    auto* read = audio->findChild<Button*>("audioLinkGo");
    auto* message = audio->findChild<QLabel*>("audioLinkMessage");
    CHECK(edit && read && message && edit->isVisible() && !read->isEnabled() && edit->placeholderText().contains("YouTube link"));
    CHECK(message->isHidden());
    edit->setText("https://vimeo.com/1");
    CHECK(!read->isEnabled() && message->isHidden());
    CHECK(waitUntil([&] { return message->text().contains("vimeo.com"); }, 2000) && message->isVisible());
    edit->setText(url);
    CHECK(read->isEnabled() && message->isHidden());
    CHECK_EQ(misfits(audio, QStringLiteral("the Audio Reader with a link")), 0);
    shootPage(window, "youtube_audio_start");

    play.plan({QJsonObject{}, QJsonObject{{"slow", 250}}});
    read->click();
    CHECK(audio->view() == View::Progress && audio->fetching() && audio->working() == audio->fetching() && !audio->reading() && audio->workingOn().contains("youtube.com"));
    CHECK(!audio->startFile(made, &err) && err.contains("downloaded already") && !audio->startLink(url, &err));
    CHECK(audio->findChild<QWidget*>("audioStep4") && !audio->findChild<QWidget*>("audioStep5"));
    auto* stop = audio->findChild<Button*>("audioCancel");
    CHECK(stop && stop->isVisible());
    if (stop) {
        const QImage still = stop->grab().toImage();
        QEnterEvent over(QPointF(5, 5), QPointF(5, 5), stop->mapToGlobal(QPointF(5, 5)));
        QApplication::sendEvent(stop, &over);
        wait(250);
        const QImage lit = stop->grab().toImage();
        CHECK(still != lit && still.size() == lit.size());
        for (const QPoint& p : {QPoint(0, 1), QPoint(still.width() - 1, 1), QPoint(still.width() / 2, 0), QPoint(1, still.height() - 1)}) CHECK(still.pixelColor(p) == lit.pixelColor(p));
        QEvent away(QEvent::Leave);
        QApplication::sendEvent(stop, &away);
    }
    CHECK(waitUntil([&] { return audio->fetching() && audio->fetching()->progress() > 0.3; }, 30000));
    shootPage(window, "youtube_audio_downloading");
    CHECK(audio->workingOn() == title);
    CHECK(waitUntil([&] { return audio->reading() != nullptr; }, 30000) && !audio->fetching() && audio->findChild<QWidget*>("audioStep7"));
    CHECK(waitUntil([&] { return audio->view() == View::Review; }, 120000));
    if (audio->view() != View::Review) { std::printf("  FAILINFO %s\n", audio->working() ? qPrintable(audio->working()->error()) : ""); return; }
    CHECK(edit->text().isEmpty());
    const QString heard = audio->recordId();
    CHECK(audio->record().link == "https://www.youtube.com/watch?v=abcdefghijk" && audio->record().title == title && Shelf::ours(audio->record().sourcePath) && audio->transcription().notes.size() > 5);
    CHECK(inMedia() == (QStringList{title + ".m4a", "about.json"}));
    CHECK(waitUntil([&] { return audio->playback()->isReady(); }, 8000) && std::abs(audio->playback()->duration() - seconds) < 0.5);
    CHECK(audio->readAgain(&err) && waitUntil([&] { return audio->view() == View::Review; }, 60000) && audio->recordId() == heard && audio->record().link.contains("abcdefghijk"));
    audio->closeReview();
    wait(300);
    CHECK(inMedia() == (QStringList{title + ".m4a", "about.json"}));
    bool said = false;
    for (QLabel* l : audio->findChildren<QLabel*>()) said |= l->isVisible() && l->text().startsWith("YouTube · ");
    CHECK(said);
    shootPage(window, "youtube_audio_history");

    play.plan({QJsonObject{{"hang", true}}});
    edit->setText(url);
    read->click();
    wait(400);
    window.setCompact(true, false);
    auto* cw = window.compactWindow();
    CHECK(cw);
    if (cw) {
        cw->showPage("transcribe");
        wait(300);
        auto* step = cw->findChild<QLabel*>("compactReaderStep");
        auto* cancel = cw->findChild<Button*>("compactReaderCancel");
        CHECK(step && step->isVisible() && cancel && cancel->isVisible());
        shootWidget(cw, "youtube_compact");
        if (cancel) cancel->click();
        CHECK(waitUntil([&] { return audio->view() == View::Start; }, 6000) && !audio->fetching());

        auto* field = cw->findChild<QLineEdit*>("compactLink");
        auto* go = cw->findChild<Button*>("compactLinkGo");
        auto* views = cw->findChild<QStackedWidget*>("compactTranscribeViews");
        CHECK(field && go && views && views->currentIndex() == 0 && field->isVisible() && !go->isEnabled() && cw->findChild<QLabel*>("compactLinkMessage")->isHidden());
        checkFits(cw->page(), "transcribe with a link field");
        shootWidget(cw, "youtube_compact_start");
        if (field && go && views) {
            YouTube::fetch = [](const Http::Request&) {
                Http::Response r;
                r.status = 200;
                r.body = QJsonDocument(QJsonObject{{"tag_name", "2027.01.15"}, {"assets", QJsonArray{QJsonObject{{"name", "yt-dlp_win.zip"}, {"size", 24000000}, {"digest", "sha256:" + QString(64, '1')},
                             {"browser_download_url", "https://github.com/yt-dlp/yt-dlp/releases/download/2027.01.15/yt-dlp_win.zip"}}}}}).toJson();
                return r;
            };
            const QJsonObject broken{{"say", QJsonArray{"ERROR: [youtube] abcdefghijk: Unable to extract initial player response; please report this issue on GitHub"}}, {"code", 1}};
            play.plan({broken, broken});
            field->setText(url);
            CHECK(go->isEnabled());
            go->click();
            CHECK(views->currentIndex() == 1 && waitUntil([&] { return audio->fetching() && !audio->fetching()->running(); }, 40000));
            wait(150);
            auto* renew = cw->findChild<Button*>("compactReaderRenew");
            auto* details = cw->findChild<Button*>("compactReaderDetails");
            auto* leave = cw->findChild<Button*>("compactReaderBack");
            CHECK(renew && details && leave && renew->isVisible() && renew->text() == "Get yt-dlp 2027.01.15 and try again" && details->isVisible() && leave->isVisible());
            CHECK(!cw->findChild<Button*>("compactReaderAgain")->isVisible() && cw->findChild<QLabel*>("compactReaderError")->text().contains("newer yt-dlp"));
            checkFits(cw->page(), "a download that failed");
            shootWidget(cw, "youtube_compact_failed");
            YouTube::fetch = [](const Http::Request&) { Http::Response r; r.error = "No network"; return r; };
            leave->click();
            CHECK(waitUntil([&] { return views->currentIndex() == 0; }, 2000) && field->text() == url);
            play.plan({QJsonObject{}});
            go->click();
            CHECK(waitUntil([&] { return audio->view() == View::Review; }, 120000) && views->currentIndex() == 2 && field->text().isEmpty());
            const QString again = audio->recordId();
            CHECK(audio->record().link.contains("abcdefghijk") && again != heard);
            audio->closeReview();
            Audio::Store::instance().remove(again);
            CHECK(waitUntil([&] { return inMedia().size() == 2; }, 8000));
        }
    }
    CHECK(waitUntil([&] { return audio->view() == View::Start; }, 6000) && !audio->fetching());
    window.setCompact(false, false);
    wait(300);
    window.go("audio", false);

    play.plan({QJsonObject{{"say", QJsonArray{"ERROR: [youtube] abcdefghijk: Private video. Sign in if you've been granted access to this video"}}, {"code", 1}}});
    CHECK(audio->startLink(url, &err) && waitUntil([&] { return audio->fetching() && !audio->fetching()->running(); }, 20000));
    wait(100);
    auto* problem = audio->findChild<QLabel*>("audioError");
    auto* report = audio->findChild<Button*>("audioReport");
    CHECK(audio->view() == View::Progress && problem->isVisible() && problem->text().contains("private") && report->isVisible() && !audio->findChild<Button*>("audioRenew")->isVisible());
    shootPage(window, "youtube_audio_failed");
    bool opened = false;
    QTimer::singleShot(300, &window, [&] {
        if (auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
            auto* text = d->findChild<QPlainTextEdit*>("youTubeReportText");
            opened = text && text->toPlainText().contains("Private video") && text->isReadOnly();
            if (auto* close = d->findChild<Button*>("youTubeReportClose")) close->click();
            else d->reject();
        }
    });
    report->click();
    CHECK(opened);
    audio->leaveProgress();
    CHECK(audio->view() == View::Start && !audio->fetching());

    {
        QMimeData mime;
        mime.setText(url);
        mime.setUrls({QUrl(url)});
        QDragEnterEvent enter(QPoint(20, 20), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(audio->viewport(), &enter);
        CHECK(enter.isAccepted());
        QMimeData other;
        other.setUrls({QUrl("https://vimeo.com/1")});
        QDragEnterEvent no(QPoint(20, 20), Qt::CopyAction, &other, Qt::LeftButton, Qt::NoModifier);
        no.ignore();
        QApplication::sendEvent(audio->viewport(), &no);
        CHECK(!no.isAccepted());
        play.plan({QJsonObject{{"hang", true}}});
        QDropEvent drop(QPointF(20, 20), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(audio->viewport(), &drop);
        CHECK(waitUntil([&] { return audio->fetching() != nullptr; }, 2000));
        if (audio->working()) audio->working()->cancel();
        CHECK(waitUntil([&] { return audio->view() == View::Start; }, 6000));
    }

    window.go("video", false);
    wait(200);
    auto* video = window.findChild<VideoReaderPage*>();
    CHECK(video);
    if (!video) return;
    video->setEngine(Audio::Engine::Off);
    video->settings().saveMidi = false;
    using Looking = VideoReaderPage::Looking;
    const auto ready = [&] { return video->view() == View::Setup && (video->looking() == Looking::Sure || video->looking() == Looking::Unsure || video->looking() == Looking::Missing); };
    play.plan({QJsonObject{}});
    video->findChild<QLineEdit*>("videoLink")->setText(url);
    video->findChild<Button*>("videoLinkGo")->click();
    CHECK(video->view() == View::Progress && waitUntil(ready, 60000) && video->looking() == Looking::Sure);
    CHECK(video->findChild<QLabel*>("videoSetupTitle")->text() == title && inMedia().count(title + ".mp4") == 1);
    video->leaveSetup();
    CHECK(video->view() == View::Start && waitUntil([&] { return !inMedia().contains(title + ".mp4") && inMedia().size() == 2; }, 8000));

    play.plan({QJsonObject{}});
    CHECK(video->startLink(url, &err) && waitUntil(ready, 60000));
    play.plan({QJsonObject{{"hang", true}}});
    CHECK(video->startLink(url, &err) && video->view() == View::Progress && !video->viewer()->isOpen() && waitUntil([&] { return !inMedia().contains(title + ".mp4"); }, 8000));
    video->working()->cancel();
    CHECK(waitUntil([&] { return video->view() == View::Start; }, 6000));
    play.plan({QJsonObject{}});
    CHECK(video->startLink(url, &err) && waitUntil(ready, 60000));
    CHECK(video->read(&err) && waitUntil([&] { return video->view() == View::Review; }, 60000));
    const QString id = video->recordId();
    CHECK(video->record().link.contains("abcdefghijk") && video->record().title == title && video->transcription().notes.size() > 5 && inMedia().contains(title + ".mp4"));
    CHECK(waitUntil([&] { return video->asideViewer()->isOpen(); }, 8000));
    auto* again = video->findChild<Button*>("videoGetAgain");
    CHECK(again && !again->isVisible() && video->findChild<Button*>("videoAdjustAgain")->isVisible());
    CHECK(video->adjustAgain(&err) && waitUntil(ready, 20000));
    video->leaveSetup();
    CHECK(video->view() == View::Review && QFile::exists(video->record().sourcePath));
    video->closeReview();
    CHECK(waitUntil([&] { return !inMedia().contains(title + ".mp4"); }, 8000) && Audio::Store::video().find(id)->sourcePath.endsWith(".m4a") && QFile::exists(Audio::Store::video().find(id)->sourcePath));
    CHECK(video->openRecord(id, &err) && again->isVisible() && !video->findChild<Button*>("videoAdjustAgain")->isVisible() && !video->readAgain(&err) && err.contains("Get it again"));
    CHECK(waitUntil([&] { return video->playback()->isReady(); }, 8000));
    wait(200);
    shootPage(window, "youtube_video_later");
    const int notes = int(video->transcription().notes.size());
    play.plan({QJsonObject{{"say", QJsonArray{"ERROR: [youtube] abcdefghijk: This video is unavailable"}}, {"code", 1}}});
    again->click();
    CHECK(video->view() == View::Progress && waitUntil([&] { return video->fetching() && !video->fetching()->running(); }, 20000));
    video->leaveProgress();
    CHECK(video->view() == View::Review && video->recordId() == id && int(video->transcription().notes.size()) == notes);
    play.plan({QJsonObject{}});
    CHECK(video->getAgain(&err) && waitUntil([&] { return video->view() == View::Review; }, 40000) && video->recordId() == id && !again->isVisible());
    CHECK(waitUntil([&] { return inMedia().count(title + ".mp4") == 1 && inMedia().count(title + ".m4a") == 2; }, 8000) && int(video->transcription().notes.size()) == notes);
    video->closeReview();
    CHECK(waitUntil([&] { return !inMedia().contains(title + ".mp4"); }, 8000));
    Audio::Store::video().remove(id);
    Audio::Store::instance().remove(heard);
    CHECK(waitUntil([&] { return inMedia().isEmpty(); }, 8000));

    CHECK(window.palette()->runId("action:watch-link") && window.focusWidget() == video->findChild<QLineEdit*>("videoLink"));
    window.go("settings", false);
    wait(200);
    auto* status = window.findChild<SettingRow*>("ytDlpStatus");
    auto* look = window.findChild<Button*>("renewYtDlp");
    CHECK(status && look && status->descriptionLabel()->text().contains("yt-dlp 2026.12.12"));
    if (look && status) {
        Renewal::instance().look();
        CHECK(waitUntil([&] { return !Renewal::instance().busy(); }, 5000) && status->descriptionLabel()->text().contains("GitHub can't be reached") && look->text() == "Look for a newer one");
        int asked = 0;
        YouTube::fetch = [&asked](const Http::Request&) { ++asked; Http::Response r; r.status = 403; return r; };
        look->click();
        CHECK(waitUntil([&] { return asked == 1 && !Renewal::instance().busy(); }, 5000) && status->descriptionLabel()->text().contains("too many requests"));
    }
    YouTube::fetch = wasFetch;
    substitute = nullptr;
}

static void testYouTubeLive(const QString& tmp) {
    using namespace YouTube;
    section("YouTube: real links");
    Q_UNUSED(tmp);
    for (const Want want : {Want::Sound, Want::Video}) {
        Fetch f(want);
        QString err;
        CHECK(f.start(Link::read("https://youtu.be/QWp2FgUQCFw"), &err) && waitUntil([&] { return !f.running(); }, 180000) && f.succeeded());
        std::printf("  %s %s\n%s\n", qPrintable(f.error()), qPrintable(f.media().path), qPrintable(Fetch::report()));
        Shelf::drop(f.media().path);
    }
    Fetch none(Want::Sound);
    QString err;
    CHECK(none.start(Link::read("https://youtu.be/AAAAAAAAAAA"), &err) && waitUntil([&] { return !none.running(); }, 60000) && none.trouble().kind == Trouble::Unavailable);
    const Newest n = askNewest();
    CHECK(n.error.isEmpty() && n.asset.valid());
    std::printf("  the newest yt-dlp is %s\n", qPrintable(n.version));
}

static void testYouTube(const QString& tmp, const QString& only = {}) {
    const auto want = [&](const char* name) { return only.isEmpty() || only == QLatin1String(name); };
    if (want("links")) testYouTubeLinks();
    if (want("answers")) testYouTubeAnswers();
    if (want("formats")) testYouTubeFormats();
    if (want("shelf")) testYouTubeShelf(tmp);
    if (want("program")) testYouTubeProgram(tmp);
    if (want("fetch")) testYouTubeFetch(tmp);
    if (want("renewal")) testYouTubeRenewal(tmp);
    if (want("pages")) testYouTubePages(tmp);
}
