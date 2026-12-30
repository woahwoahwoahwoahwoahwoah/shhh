#include "Trouble.h"

#include <QDir>
#include <QRegularExpression>
#include <initializer_list>

namespace YouTube {

Trouble Trouble::of(Kind kind, const QString& more) {
    Trouble t;
    t.kind = kind;
    switch (kind) {
    case None: break;
    case Cancelled: t.text = QStringLiteral("Cancelled"); break;
    case Offline: t.text = QStringLiteral("YouTube can't be reached. Check your internet connection, then try again."); break;
    case Slow: t.text = QStringLiteral("YouTube stopped answering. Check your internet connection, then try again."); break;
    case Unavailable:
        t.text = more.isEmpty() ? QStringLiteral("This video isn't available. It may have been removed, or the link is wrong.")
                                : QStringLiteral("This video isn't available. YouTube says: “%1”").arg(more);
        break;
    case Private: t.text = QStringLiteral("This video is private. Only people its owner invited can watch it, so shhh can't get it."); break;
    case Region: t.text = QStringLiteral("This video isn't available in your country, so shhh can't get it."); break;
    case Age: t.text = QStringLiteral("YouTube shows this video only to people who sign in and confirm their age. shhh doesn't sign in to YouTube, so it can't get it."); break;
    case SignIn:
        t.text = QStringLiteral("YouTube wants a sign in from this connection, to be sure that you aren't a robot. shhh doesn't sign in to YouTube. "
                                "Wait a while and try again, or open a file of the video instead.");
        break;
    case Members: t.text = QStringLiteral("This video is for members of its channel only, so shhh can't get it."); break;
    case Paid: t.text = QStringLiteral("This video has to be paid for, so shhh can't get it."); break;
    case Protected: t.text = QStringLiteral("This video is copy protected, so shhh can't get it."); break;
    case Live:
        t.text = more.isEmpty() ? QStringLiteral("This is a live stream that is still running. Try again when it's over.")
                                : QStringLiteral("This live stream has just ended, and YouTube is still preparing it. Try again later.");
        break;
    case Upcoming: t.text = QStringLiteral("This video isn't out yet. Try again when it is."); break;
    case TooLong: t.text = QStringLiteral("This video is %1 long. shhh reads up to 2 hours.").arg(more); break;
    case Busy: t.text = QStringLiteral("YouTube got too many requests from this connection. Wait an hour, then try again."); break;
    case Refused: t.text = QStringLiteral("YouTube refused the download (error 403). This often passes by itself, so try again in a few minutes."); break;
    case NoFormats: t.text = QStringLiteral("YouTube didn't offer this video in any form that shhh can use."); break;
    case NoSound: t.text = QStringLiteral("This video has no sound, so there is nothing to listen to."); break;
    case NoPicture: t.text = QStringLiteral("This video has no picture, only sound. The Audio Reader reads those."); break;
    case Full: t.text = more.isEmpty() ? QStringLiteral("There isn't enough free space for the download.") : QStringLiteral("There isn't enough free space for the download. %1").arg(more); break;
    case Missing: t.text = QStringLiteral("A part of shhh is missing: %1. Unpack the whole zip file of shhh again.").arg(more); break;
    case Damaged: t.text = QStringLiteral("A part of shhh is damaged: %1. Unpack the whole zip file of shhh again.").arg(more); break;
    case Changed: t.text = QStringLiteral("YouTube's answer couldn't be understood. YouTube may have changed something that this version of yt-dlp doesn't know yet."); break;
    case Stopped: t.text = QStringLiteral("The download stopped unexpectedly."); break;
    case Unprepared: t.text = QStringLiteral("The video was downloaded, but it couldn't be prepared for reading."); break;
    case Partial: t.text = more.isEmpty() ? QStringLiteral("Only a part of the video arrived.") : QStringLiteral("Only a part of the video arrived (%1).").arg(more); break;
    case Folder: t.text = QStringLiteral("shhh couldn't write the download into its data folder. %1").arg(more).trimmed(); break;
    }
    t.newerMayHelp = kind == Refused || kind == NoFormats || kind == Changed || kind == Stopped;
    t.againMayHelp = t.newerMayHelp || kind == Offline || kind == Slow || kind == Partial;
    return t;
}

Trouble understand(const QStringList& said) {
    QString errors, everything;
    for (const QString& line : said) {
        everything += line + QLatin1Char('\n');
        if (line.startsWith(QLatin1String("ERROR:"))) errors += line + QLatin1Char('\n');
    }
    const QString& from = errors.isEmpty() ? everything : errors;
    const auto has = [&from](std::initializer_list<const char*> parts) {
        for (const char* p : parts) if (from.contains(QLatin1String(p), Qt::CaseInsensitive)) return true;
        return false;
    };
    if (has({"No space left on device", "[Errno 28]", "[WinError 112]", "There is not enough space on the disk"})) return Trouble::of(Trouble::Full);
    if (has({"not a bot", "captcha challenge"})) return Trouble::of(Trouble::SignIn);
    if (has({"confirm your age", "age-restricted", "age restricted", "inappropriate for some users"})) return Trouble::of(Trouble::Age);
    if (has({"Private video", "This video is private"})) return Trouble::of(Trouble::Private);
    if (has({"members-only", "members only", "available to this channel's members", "Join this channel"})) return Trouble::of(Trouble::Members);
    if (has({"requires payment", "rent or buy", "Music Premium", "available only to Premium", "YouTube Premium"})) return Trouble::of(Trouble::Paid);
    if (has({"DRM protected"})) return Trouble::of(Trouble::Protected);
    if (has({"in your country", "geo restriction", "geo-restriction", "not available from your location"})) return Trouble::of(Trouble::Region);
    if (has({"Premieres in", "This live event will begin", "live event will begin", "Premiere will begin"})) return Trouble::of(Trouble::Upcoming);
    if (has({"rate-limited by YouTube", "HTTP Error 429", "Too Many Requests", "try again later"})) return Trouble::of(Trouble::Busy);
    if (has({"HTTP Error 403", "403: Forbidden", "likely being blocked"})) return Trouble::of(Trouble::Refused);
    if (has({"getaddrinfo failed", "Failed to resolve", "Name or service not known", "Unable to connect to proxy", "Network is unreachable", "No route to host",
             "actively refused", "Failed to establish a new connection", "[WinError 10051]", "[WinError 10061]", "[WinError 10065]", "[Errno 11001]"}))
        return Trouble::of(Trouble::Offline);
    if (has({"timed out", "[WinError 10060]", "Connection aborted", "Connection reset", "[WinError 10054]", "Remote end closed connection", "IncompleteRead", "EOF occurred"}))
        return Trouble::of(Trouble::Slow);
    if (has({"content too short", "Did not get any data blocks", "The downloaded file is empty", "bytes, expected"})) return Trouble::of(Trouble::Partial);
    if (has({"Requested format is not available", "No video formats found", "Only images are available", "formats may be missing"})) return Trouble::of(Trouble::NoFormats);
    if (has({"Permission denied", "[Errno 13]", "Unable to create directory", "unable to open for writing", "Read-only file system"})) return Trouble::of(Trouble::Folder);
    if (has({"please report this issue", "Traceback", "Unable to extract", "Failed to extract", "No player URL", "Cannot identify player", "JSONDecodeError"}))
        return Trouble::of(Trouble::Changed);
    static const QRegularExpression reason(QStringLiteral("^ERROR: \\[[^\\]]*\\] (?:[A-Za-z0-9_-]{11}: )?(.+)$"), QRegularExpression::MultilineOption);
    if (const auto m = reason.match(errors); m.hasMatch()) {
        const QString text = withoutPrivate(m.captured(1)).simplified();
        static const QStringList usual{QStringLiteral("This video is unavailable"), QStringLiteral("Video unavailable"), QStringLiteral("Video unavailable. This video is unavailable")};
        QString plain = text;
        while (plain.endsWith(QLatin1Char('.'))) plain.chop(1);
        if (usual.contains(plain)) return Trouble::of(Trouble::Unavailable);
        if (text.size() <= 220 && !text.contains(QLatin1String("yt-dlp")) && !text.contains(QLatin1String("--"))) return Trouble::of(Trouble::Unavailable, text);
    }
    return Trouble::of(errors.isEmpty() ? Trouble::Stopped : Trouble::Changed);
}

QString withoutPrivate(const QString& line) {
    static const QRegularExpression media(QStringLiteral("https?://[^\\s'\"<>]*(?:googlevideo\\.com|youtubei|/videoplayback|manifest\\.)[^\\s'\"<>]*"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression query(QStringLiteral("(https?://(?!(?:www\\.)?youtube\\.com/watch\\?v=)[^\\s'\"<>?]+)\\?[^\\s'\"<>]*"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression address(QStringLiteral("\\b(?:\\d{1,3}\\.){3}\\d{1,3}\\b(?!\\.\\d)"));
    QString out = line;
    out.replace(media, QStringLiteral("[address of the media]"));
    out.replace(query, QStringLiteral("\\1"));
    out.replace(address, QStringLiteral("[IP address]"));
    const QString home = QDir::homePath();
    if (home.size() > 3) {
        out.replace(QDir::toNativeSeparators(home), QStringLiteral("~"), Qt::CaseInsensitive);
        out.replace(home, QStringLiteral("~"), Qt::CaseInsensitive);
        QString doubled = QDir::toNativeSeparators(home);
        doubled.replace(QLatin1Char('\\'), QLatin1String("\\\\"));
        out.replace(doubled, QStringLiteral("~"), Qt::CaseInsensitive);
    }
    return out;
}

}
