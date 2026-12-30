#include "Fetch.h"
#include "Renewal.h"
#include "core/Paths.h"
#include "core/audio/Listen.h"
#include "core/audio/Reading.h"
#include "core/video/VideoFile.h"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QPointer>
#include <QSaveFile>
#include <QStorageInfo>
#include <algorithm>
#include <cmath>

namespace YouTube {

using Transcribe::StageState;

namespace {
QPointer<Fetch> g_current;
constexpr qint64 kSpare = 100LL * 1000 * 1000;

QString native(const QString& path) { return QDir::toNativeSeparators(path); }
QString megabytes(qint64 bytes) { return QStringLiteral("%1 MB").arg(std::max<qint64>(1, bytes / 1000000)); }

QString shownBytes(qint64 done, qint64 all) {
    const auto mb = [](qint64 b) { return b / (1024.0 * 1024.0); };
    if (all <= 0) return Audio::sizeText(done);
    return QStringLiteral("%1 of %2 MB").arg(mb(done), 0, 'f', 1).arg(mb(all), 0, 'f', 1);
}
}

QString Fetch::stepTitle(Step s, Want want) {
    const bool sound = want == Want::Sound;
    switch (s) {
    case Check: return QStringLiteral("Checking the link");
    case Look: return QStringLiteral("Getting the video's details");
    case Download: return sound ? QStringLiteral("Downloading the sound") : QStringLiteral("Downloading the video");
    case Prepare: return sound ? QStringLiteral("Getting the sound ready") : QStringLiteral("Getting the video ready");
    }
    return {};
}

static QVector<Transcribe::Steps::StepInfo> stepList(Want want) {
    QVector<Transcribe::Steps::StepInfo> out;
    for (int i = 0; i < Fetch::kSteps; ++i) out << Transcribe::Steps::StepInfo{Fetch::stepTitle(Fetch::Step(i), want), i == Fetch::Download ? 1.0 : 0.0};
    return out;
}

Fetch::Fetch(Want want, QObject* parent) : Steps(stepList(want), QStringLiteral("YouTube"), parent), m_want(want) {}

Fetch::~Fetch() {
    stop();
    if (g_current == this) g_current = nullptr;
    if (!m_ok && !m_folder.isEmpty()) Shelf::drop(m_folder);
}

Fetch* Fetch::current() { return g_current && g_current->running() ? g_current.data() : nullptr; }

QString Fetch::videoTitle() const { QMutexLocker l(&m_lock); return m_title; }

bool Fetch::start(const Link& link, QString* error) {
    const auto no = [error](const QString& why) { if (error) *error = why; return false; };
    if (!link.valid()) return no(link.why);
    if (!idle()) return no(QStringLiteral("This download has started already"));
    if (current()) return no(QStringLiteral("Another video is being downloaded already. Wait for it, or cancel it."));
    if (!m_folder.isEmpty()) Shelf::drop(m_folder);
    m_folder = Shelf::newFolder();
    m_parts = m_folder + QStringLiteral("/parts");
    if (m_folder.isEmpty() || !QDir().mkpath(m_parts)) return no(Trouble::of(Trouble::Folder).text);
    m_link = link;
    m_media = Media{};
    m_trouble = Trouble{};
    m_choice = Choice{};
    m_newer.clear();
    m_files.clear();
    m_log.clear();
    m_title.clear();
    m_info = m_parts + QStringLiteral("/details.json");
    g_current = this;
    launch(false);
    return true;
}

void Fetch::begin(Step step, const QString& detail) {
    m_at = step;
    set(step, StageState::Running, detail);
}

void Fetch::say(const QString& line) {
    m_log << withoutPrivate(line);
    if (m_log.size() > 1500) m_log.removeFirst();
}

QStringList Fetch::usual(const Round& round) const {
    QStringList a{QStringLiteral("--ignore-config"), QStringLiteral("--no-playlist"), QStringLiteral("--no-cookies"), QStringLiteral("--no-cookies-from-browser"),
                  QStringLiteral("--color"), QStringLiteral("never"), QStringLiteral("--encoding"), QStringLiteral("utf-8"),
                  QStringLiteral("--no-js-runtimes"), QStringLiteral("--js-runtimes"), QStringLiteral("node:") + native(m_tools.node),
                  QStringLiteral("--ffmpeg-location"), native(m_tools.ffmpeg), QStringLiteral("--cache-dir"), native(Tools::folder() + QStringLiteral("/cache")),
                  QStringLiteral("--socket-timeout"), QStringLiteral("20"), QStringLiteral("--retries"), QStringLiteral("3"),
                  QStringLiteral("--fragment-retries"), QStringLiteral("3"), QStringLiteral("--extractor-retries"), QStringLiteral("2"),
                  QStringLiteral("--abort-on-unavailable-fragments")};
    if (round.plainAddresses) a << QStringLiteral("--force-ipv4");
    return a;
}

Ended Fetch::ask(const Program& p, const QString& what) {
    say(QStringLiteral("%1  %2: %3 %4").arg(QTime::currentTime().toString(QStringLiteral("HH:mm:ss")), what, QFileInfo(p.path).fileName(), p.arguments.join(QLatin1Char(' '))));
    QElapsedTimer clock;
    clock.start();
    const Ended e = run(p, m_cancel);
    for (const QString& line : e.said) say(QStringLiteral("    ") + line);
    static const char* const how[] = {"ended", "couldn't start", "stopped unexpectedly", "stopped answering and was ended", "was cancelled"};
    say(QStringLiteral("          %1%2 after %3 s").arg(QLatin1String(how[int(e.kind)]), e.kind == Ended::Done || e.kind == Ended::Crashed ? QStringLiteral(" with code %1").arg(e.code)
                                                                                         : e.problem.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(e.problem))
            .arg(clock.elapsed() / 1000.0, 0, 'f', 1));
    return e;
}

Trouble Fetch::blame(const Ended& e, const QString& program) {
    if (e.kind == Ended::Cancelled || m_cancel) return Trouble::of(Trouble::Cancelled);
    if (e.kind == Ended::Silent) return Trouble::of(Trouble::Slow);
    if (e.kind == Ended::NotStarted || e.kind == Ended::Crashed) {
        if (const Trouble t = Tools::inspect()) return t;
        return e.kind == Ended::NotStarted ? Trouble::of(Trouble::Damaged, shortPath(program)) : Trouble::of(Trouble::Stopped);
    }
    return understand(e.said);
}

Trouble Fetch::look(const Round& round, QJsonObject* info) {
    begin(Look);
    Program p;
    p.path = m_tools.ytDlp;
    p.folder = m_parts;
    p.arguments = usual(round) + QStringList{QStringLiteral("--dump-single-json"), QStringLiteral("--"), m_link.address()};
    const Ended e = ask(p, QStringLiteral("details"));
    if (!e.ok()) return blame(e, p.path);
    *info = QJsonDocument::fromJson(e.output).object();
    if (info->isEmpty()) return Trouble::of(Trouble::Changed);
    QSaveFile f(m_info);
    if (!f.open(QIODevice::WriteOnly) || f.write(e.output) != e.output.size() || !f.commit()) return Trouble::of(Trouble::Folder, f.errorString());
    return {};
}

Trouble Fetch::download(const Round& round) {
    begin(Download);
    m_files.clear();
    const QStringList ids = m_choice.ids();
    QHash<QString, qint64> done, all;
    if (m_choice.picture.exists()) all.insert(m_choice.picture.id, m_choice.picture.bytes);
    if (m_choice.sound.exists()) all.insert(m_choice.sound.id, m_choice.sound.bytes);
    QHash<QString, QString> files;
    QElapsedTimer clock;
    clock.start();
    Program p;
    p.path = m_tools.ytDlp;
    p.folder = m_parts;
    p.arguments = usual(round) + QStringList{QStringLiteral("--load-info-json"), native(m_info), QStringLiteral("--format"), ids.join(QLatin1Char(',')),
        QStringLiteral("--fixup"), QStringLiteral("never"), QStringLiteral("--no-mtime"), QStringLiteral("--quiet"), QStringLiteral("--progress"), QStringLiteral("--newline"),
        QStringLiteral("--progress-delta"), QStringLiteral("0.2"),
        QStringLiteral("--progress-template"), QStringLiteral("download:@part %(info.format_id)s %(progress.downloaded_bytes)s %(progress.total_bytes)s %(progress.total_bytes_estimate)s %(progress.speed)s"),
        QStringLiteral("--print"), QStringLiteral("after_move:@file %(format_id)s %(filepath)s"),
        QStringLiteral("--paths"), native(m_parts), QStringLiteral("--output"), QStringLiteral("%(format_id)s.%(ext)s")};
    p.heard = [&](const QString& line) {
        if (line.startsWith(QLatin1String("@file "))) {
            files.insert(line.section(QLatin1Char(' '), 1, 1), line.section(QLatin1Char(' '), 2));
            return;
        }
        if (!line.startsWith(QLatin1String("@part "))) return;
        const QStringList said = line.split(QLatin1Char(' '));
        const QString id = said.value(1);
        done[id] = std::max<qint64>(0, qint64(said.value(2).toDouble()));
        const qint64 exact = qint64(said.value(3).toDouble()), about = qint64(said.value(4).toDouble());
        if (exact > 0) all[id] = exact;
        else if (about > 0) all[id] = about;
        qint64 have = 0, whole = 0;
        for (const qint64 v : std::as_const(done)) have += v;
        for (const qint64 v : std::as_const(all)) whole += v;
        whole = std::max(whole, have);
        const double fraction = whole > 0 ? double(have) / double(whole) : 0;
        QStringList text{shownBytes(have, whole)};
        if (const double speed = said.value(5).toDouble(); speed > 0) text << QStringLiteral("%1 a second").arg(Audio::sizeText(qint64(speed)));
        if (const QString left = Audio::timeLeft(clock.elapsed() / 1000.0, fraction); !left.isEmpty()) text << left;
        part(Download, fraction, text.join(QStringLiteral(" · ")));
    };
    const Ended e = ask(p, QStringLiteral("download"));
    if (!e.ok()) return blame(e, p.path);
    const QString folder = QDir::cleanPath(QFileInfo(m_parts).absoluteFilePath());
    qint64 bytes = 0;
    for (const QString& id : ids) {
        const QFileInfo fi(files.value(id));
        if (files.value(id).isEmpty() || QDir::cleanPath(fi.absolutePath()).compare(folder, Qt::CaseInsensitive) != 0) return Trouble::of(Trouble::Stopped);
        if (!fi.isFile() || fi.size() <= 0) return Trouble::of(Trouble::Partial);
        bytes += fi.size();
        m_files << fi.absoluteFilePath();
    }
    QStringList text{QStringLiteral("%1 in %2").arg(Audio::sizeText(bytes), Audio::clockText(std::max(1.0, clock.elapsed() / 1000.0)))};
    if (m_choice.picture.exists()) {
        if (m_choice.width > 0 && m_choice.height > 0) text << QStringLiteral("%1 × %2").arg(m_choice.width).arg(m_choice.height);
        if (m_choice.fps > 0) text << QStringLiteral("%1 pictures a second").arg(std::lround(m_choice.fps));
        text << codecName(m_choice.picture.codec);
    } else text << codecName(m_choice.sound.codec);
    set(Download, StageState::Done, text.join(QStringLiteral(" · ")));
    return {};
}

Trouble Fetch::convert(const QStringList& arguments, const QString& to, const QString& doing, double seconds, double* reached) {
    Program p;
    p.path = m_tools.ffmpeg;
    p.folder = m_parts;
    p.arguments = QStringList{QStringLiteral("-hide_banner"), QStringLiteral("-nostdin"), QStringLiteral("-loglevel"), QStringLiteral("warning"), QStringLiteral("-nostats"),
                              QStringLiteral("-stats_period"), QStringLiteral("0.3"), QStringLiteral("-progress"), QStringLiteral("pipe:1"), QStringLiteral("-y")}
                  + arguments + QStringList{native(to)};
    double at = 0;
    p.heard = [&](const QString& line) {
        if (!line.startsWith(QLatin1String("out_time_us="))) return;
        at = std::max(at, line.mid(12).toDouble() / 1e6);
        if (seconds <= 0 || doing.isEmpty()) return;
        const double done = std::clamp(at / seconds, 0.0, 1.0);
        part(Prepare, done, QStringLiteral("%1 · %2%").arg(doing).arg(int(std::floor(done * 100))));
    };
    const Ended e = ask(p, QStringLiteral("prepare"));
    if (reached) *reached = at;
    if (e.ok() && QFileInfo(to).size() > 0) return {};
    const Trouble t = blame(e, p.path);
    if (t.kind == Trouble::Cancelled || t.kind == Trouble::Full || t.kind == Trouble::Damaged || t.kind == Trouble::Missing) return t;
    return Trouble::of(Trouble::Unprepared);
}

Trouble Fetch::prepare() {
    begin(Prepare);
    const bool video = m_want == Want::Video;
    const QString picture = video ? m_files.value(0) : QString();
    const QString heard = !video ? m_files.value(0) : m_choice.together ? picture : m_files.value(1);
    const QString name = m_folder + QLatin1Char('/') + Shelf::nameFor(m_choice.title, m_link.id);
    const auto partial = [this](double reached) {
        return m_choice.seconds > 5 && reached < m_choice.seconds * 0.96 - 2
                   ? Trouble::of(Trouble::Partial, QStringLiteral("%1 of %2").arg(Audio::clockText(reached), Audio::clockText(m_choice.seconds))) : Trouble{};
    };
    QString sound, soundCodec = m_choice.together ? QString() : m_choice.sound.codec;
    QString how;
    if (!heard.isEmpty()) {
        const bool opus = soundCodec.startsWith(QLatin1String("opus"));
        const bool keep = opus || soundCodec.isEmpty() || soundCodec.startsWith(QLatin1String("mp4a"));
        sound = m_parts + (opus ? QStringLiteral("/sound.opus") : QStringLiteral("/sound.m4a"));
        const QStringList same{QStringLiteral("-c:a"), QStringLiteral("copy")}, anew{QStringLiteral("-c:a"), QStringLiteral("aac"), QStringLiteral("-b:a"), QStringLiteral("256k")};
        const QStringList from{QStringLiteral("-i"), native(heard), QStringLiteral("-map"), QStringLiteral("0:a:0"), QStringLiteral("-vn"), QStringLiteral("-map_metadata"), QStringLiteral("-1")};
        double reached = 0;
        Trouble t = convert(from + (keep ? same : anew), sound, QStringLiteral("Taking out the sound"), m_choice.seconds, &reached);
        if (t.kind == Trouble::Unprepared && keep) {
            sound = m_parts + QStringLiteral("/sound.m4a");
            t = convert(from + anew, sound, QStringLiteral("Converting the sound"), m_choice.seconds, &reached);
            how = QStringLiteral("Sound converted to AAC");
        }
        if (t) return t;
        if (const Trouble less = partial(reached)) return less;
        if (how.isEmpty()) how = opus ? QStringLiteral("Opus, as YouTube has it") : keep ? QStringLiteral("AAC, as YouTube has it") : QStringLiteral("Converted to AAC");
    }
    Media m;
    m.title = m_choice.title;
    m.address = m_link.address();
    m.seconds = m_choice.seconds;
    if (!video) {
        m.path = name + QLatin1Char('.') + QFileInfo(sound).suffix();
        if (!QFile::rename(sound, m.path)) return Trouble::of(Trouble::Folder);
    } else {
        const bool easy = isH264(m_choice.picture.codec);
        const bool aac = !sound.isEmpty() && sound.endsWith(QLatin1String(".m4a"));
        QStringList from{QStringLiteral("-i"), native(picture)};
        if (!sound.isEmpty()) from << QStringLiteral("-i") << native(sound);
        from << QStringLiteral("-map") << QStringLiteral("0:v:0");
        if (!sound.isEmpty()) from << QStringLiteral("-map") << QStringLiteral("1:a:0");
        from << QStringLiteral("-map_metadata") << QStringLiteral("-1");
        const QStringList voice = sound.isEmpty() ? QStringList{} : aac ? QStringList{QStringLiteral("-c:a"), QStringLiteral("copy")}
                                                                        : QStringList{QStringLiteral("-c:a"), QStringLiteral("aac"), QStringLiteral("-b:a"), QStringLiteral("192k")};
        QString joined = m_parts + (easy ? QStringLiteral("/joined.mp4") : QStringLiteral("/joined.mkv"));
        double reached = 0;
        const QString doing = sound.isEmpty() ? QStringLiteral("Taking out the picture") : QStringLiteral("Joining picture and sound");
        const auto readable = [](const QString& path) {
            Video::File file;
            Video::Picture first;
            QString why;
            return file.open(path, &why) && file.next(&first, 0, -1, &why);
        };
        Trouble t = convert(from + QStringList{QStringLiteral("-c:v"), QStringLiteral("copy")} + voice, joined, doing, m_choice.seconds, &reached);
        if (t && t.kind != Trouble::Unprepared) return t;
        how = sound.isEmpty() ? QStringLiteral("The picture as YouTube has it, without sound") : QStringLiteral("Picture and sound in one file, as YouTube has them");
        if (t || !readable(joined)) {
            say(QStringLiteral("          Windows can't show this picture as it is"));
            joined = m_parts + QStringLiteral("/converted.mp4");
            t = convert(from + QStringList{QStringLiteral("-c:v"), QStringLiteral("libx264"), QStringLiteral("-preset"), QStringLiteral("veryfast"), QStringLiteral("-crf"), QStringLiteral("17"),
                                           QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"), QStringLiteral("-fps_mode"), QStringLiteral("passthrough"),
                                           QStringLiteral("-vf"), QStringLiteral("scale=-2:'min(720,ih)'")} + voice,
                        joined, QStringLiteral("Converting the picture"), m_choice.seconds, &reached);
            if (t) return t;
            if (!readable(joined)) return Trouble::of(Trouble::Unprepared);
            how = QStringLiteral("Converted to H.264, so that Windows can show it");
        }
        if (const Trouble less = partial(reached)) return less;
        m.path = name + QLatin1Char('.') + QFileInfo(joined).suffix();
        if (!QFile::rename(joined, m.path)) return Trouble::of(Trouble::Folder);
        if (!sound.isEmpty()) {
            m.sound = name + QLatin1Char('.') + QFileInfo(sound).suffix();
            if (!QFile::rename(sound, m.sound)) return Trouble::of(Trouble::Folder);
        }
    }
    if (!Shelf::note(m)) return Trouble::of(Trouble::Folder);
    QDir(m_parts).removeRecursively();
    m_media = m;
    set(Prepare, StageState::Done, how);
    return {};
}

Trouble Fetch::attempt(const Round& round) {
    QJsonObject info;
    if (const Trouble t = look(round, &info)) return t;
    if (m_cancel) return Trouble::of(Trouble::Cancelled);
    if (const Trouble t = choose(info, m_want, &m_choice)) return t;
    if (m_choice.title.isEmpty()) m_choice.title = QStringLiteral("YouTube video ") + m_link.id;
    {
        QMutexLocker l(&m_lock);
        m_title = m_choice.title;
    }
    say(QStringLiteral("          chosen: %1 (%2)").arg(m_choice.ids().join(QStringLiteral(" and ")), m_choice.text()));
    set(Look, StageState::Done, QStringLiteral("“%1”%2").arg(m_choice.title, m_choice.seconds > 0 ? QStringLiteral(" · %1").arg(Audio::clockText(m_choice.seconds)) : QString()));
    const qint64 need = 2 * m_choice.bytes() + kSpare, room = QStorageInfo(m_parts).bytesAvailable();
    if (room >= 0 && room < need) return Trouble::of(Trouble::Full, QStringLiteral("It needs about %1, and %2 are free.").arg(megabytes(need), megabytes(room)));
    if (const Trouble t = download(round)) return t;
    if (m_cancel) return Trouble::of(Trouble::Cancelled);
    return prepare();
}

void Fetch::work() {
    begin(Check);
    m_tools = Tools::find();
    say(QStringLiteral("shhh %1, %2").arg(QStringLiteral(SHHH_VERSION), QDateTime::currentDateTime().toString(Qt::ISODate)));
    say(QStringLiteral("%1 of %2").arg(m_want == Want::Sound ? QStringLiteral("Sound") : QStringLiteral("Video"), m_link.address()));
    say(QStringLiteral("yt-dlp %1 (%2), %3, %4").arg(m_tools.version, m_tools.own ? QStringLiteral("came with shhh") : QStringLiteral("newer one"), native(m_tools.ffmpeg), native(m_tools.node)));
    const auto passing = [](Trouble::Kind k) { return k == Trouble::Refused || k == Trouble::Slow || k == Trouble::Offline || k == Trouble::Partial; };
    const auto tryTwice = [&] {
        set(Check, StageState::Done);
        const Trouble first = attempt({false});
        if (!first || m_cancel || !passing(first.kind)) return first;
        say(QStringLiteral("          asking YouTube again for new addresses"));
        QDir(m_parts).removeRecursively();
        QDir().mkpath(m_parts);
        return attempt({true});
    };
    Trouble t = m_tools.trouble ? m_tools.trouble : tryTwice();
    if (!m_tools.own && !m_cancel && (t.kind == Trouble::Stopped || t.kind == Trouble::Damaged || t.kind == Trouble::Missing)) {
        say(QStringLiteral("          the newer yt-dlp doesn't work, so the one that came with shhh is used"));
        forgetRenewed();
        m_tools = Tools::find();
        t = m_tools.trouble ? m_tools.trouble : tryTwice();
    }
    if (m_cancel) t = Trouble::of(Trouble::Cancelled);
    if (!t) {
        m_ok = true;
        writeReport();
        return;
    }
    if (t.kind == Trouble::NoFormats || t.kind == Trouble::Changed || t.kind == Trouble::Stopped)
        if (const Trouble own = Tools::inspect()) t = own;
    if (t.newerMayHelp) {
        const Newest n = askNewest();
        say(n.error.isEmpty() ? QStringLiteral("          the newest yt-dlp is %1").arg(n.version) : QStringLiteral("          %1").arg(n.error));
        if (n.newerThan(m_tools.version)) m_newer = n.version;
        QMetaObject::invokeMethod(&Renewal::instance(), [n] { Renewal::instance().found(n); }, Qt::QueuedConnection);
    }
    m_trouble = t;
    say(QStringLiteral("          %1").arg(t.text));
    writeReport();
    if (t.kind != Trouble::Cancelled) fail(m_at, t.text);
}

void Fetch::ended() {
    if (g_current == this) g_current = nullptr;
    if (m_ok) return;
    if (m_trouble.kind == Trouble::Cancelled) setError(QStringLiteral("Cancelled"));
    Shelf::drop(m_folder);
    m_folder.clear();
}

QString Fetch::reportFile() { return Tools::folder() + QStringLiteral("/last.txt"); }

QString Fetch::report() {
    QFile f(reportFile());
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

void Fetch::writeReport() const {
    QSaveFile f(reportFile());
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(m_log.join(QLatin1Char('\n')).toUtf8());
    f.commit();
}

}
