#include "YouTube.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QRegularExpression>
#include <QThread>
#include <QUrlQuery>

#ifdef Q_OS_WIN
#include <windows.h>
#include <winhttp.h>
#endif

namespace YouTube {

namespace {
bool isId(const QString& s) {
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9_-]{11}$"));
    return re.match(s).hasMatch();
}

// "90", "90s", "1m30s", "1h2m3s" → seconds.
int secondsOf(const QString& s) {
    static const QRegularExpression re(QStringLiteral("^(?:(\\d+)h)?(?:(\\d+)m)?(?:(\\d+)s?)?$"));
    const QRegularExpressionMatch m = re.match(s.trimmed().toLower());
    if (!m.hasMatch()) return 0;
    const qint64 t = qint64(m.captured(1).toInt()) * 3600 + qint64(m.captured(2).toInt()) * 60 + m.captured(3).toInt();
    return t > 0 && t < 24 * 3600 ? int(t) : 0;
}

#ifdef Q_OS_WIN
// Windows' own web client (it follows the PC's proxy settings and checks certificates).
int fetchWithWindows(const QString& host, const QString& pathAndQuery, QByteArray* body) {
    int status = 0;
    HINTERNET session = WinHttpOpen(L"shhh", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) return 0;
    WinHttpSetTimeouts(session, 6000, 6000, 8000, 8000);
    HINTERNET connection = WinHttpConnect(session, reinterpret_cast<LPCWSTR>(host.utf16()), INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET request = connection ? WinHttpOpenRequest(connection, L"GET", reinterpret_cast<LPCWSTR>(pathAndQuery.utf16()), nullptr, WINHTTP_NO_REFERER,
                                                        WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                                   : nullptr;
    if (request && WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) && WinHttpReceiveResponse(request, nullptr)) {
        DWORD code = 0, size = sizeof(code);
        if (WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &size, WINHTTP_NO_HEADER_INDEX))
            status = int(code);
        char buffer[4096];
        DWORD got = 0;
        while (body && body->size() < 256 * 1024 && WinHttpReadData(request, buffer, sizeof(buffer), &got) && got > 0) body->append(buffer, int(got));
    }
    if (request) WinHttpCloseHandle(request);
    if (connection) WinHttpCloseHandle(connection);
    WinHttpCloseHandle(session);
    return status;
}
#endif
} // namespace

std::function<int(const QString&, const QString&, QByteArray*)> fetch =
#ifdef Q_OS_WIN
    fetchWithWindows;
#else
    [](const QString&, const QString&, QByteArray*) { return 0; };
#endif

QUrl Link::watchUrl() const {
    QUrl u(QStringLiteral("https://www.youtube.com/watch"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("v"), id);
    if (start > 0) q.addQueryItem(QStringLiteral("t"), QStringLiteral("%1s").arg(start));
    u.setQuery(q);
    return u;
}

bool looksLikeLink(const QString& text) {
    const QString t = text.trimmed();
    if (t.contains(QRegularExpression(QStringLiteral("\\s")))) return false;
    return t.startsWith(QLatin1String("http://"), Qt::CaseInsensitive) || t.startsWith(QLatin1String("https://"), Qt::CaseInsensitive)
           || t.contains(QLatin1String("youtube.com/"), Qt::CaseInsensitive) || t.contains(QLatin1String("youtu.be/"), Qt::CaseInsensitive);
}

Link parse(const QString& text, QString* error) {
    auto fail = [&](const QString& why) { if (error) *error = why; return Link{}; };
    QString t = text.trimmed();
    if (t.startsWith(QLatin1Char('<')) && t.endsWith(QLatin1Char('>'))) t = t.mid(1, t.size() - 2).trimmed();
    if (t.isEmpty()) return fail(QStringLiteral("Paste a YouTube link first"));
    if (!t.contains(QLatin1String("://"))) t.prepend(QLatin1String("https://"));
    const QUrl url(t, QUrl::TolerantMode);
    const QString scheme = url.scheme().toLower();
    QString host = url.host().toLower();
    if (!url.isValid() || host.isEmpty() || !host.contains(QLatin1Char('.')) || (scheme != QLatin1String("https") && scheme != QLatin1String("http")))
        return fail(QStringLiteral("That isn't a web address. Copy the link from YouTube's Share button, or from the browser's address bar"));
    for (const char* prefix : {"www.", "m.", "music."}) if (host.startsWith(QLatin1String(prefix))) { host = host.mid(int(qstrlen(prefix))); break; }
    const QStringList path = url.path().split(QLatin1Char('/'), Qt::SkipEmptyParts);
    const QUrlQuery query(url);
    QString id;
    if (host == QLatin1String("youtu.be")) {
        id = path.value(0);
    } else if (host == QLatin1String("youtube.com") || host == QLatin1String("youtube-nocookie.com")) {
        const QString first = path.value(0).toLower();
        if (first == QLatin1String("watch")) id = query.queryItemValue(QStringLiteral("v"));
        else if (first == QLatin1String("shorts") || first == QLatin1String("live") || first == QLatin1String("embed") || first == QLatin1String("v")) id = path.value(1);
        else if (first == QLatin1String("playlist"))
            return fail(QStringLiteral("That's a playlist. Open one of its videos and paste that video's link"));
        else if (first.startsWith(QLatin1Char('@')) || first == QLatin1String("channel") || first == QLatin1String("c") || first == QLatin1String("user"))
            return fail(QStringLiteral("That's a channel. Open one of its videos and paste that video's link"));
        else return fail(QStringLiteral("That YouTube page isn't a video. Open the video and paste its link"));
    } else {
        return fail(QStringLiteral("That link goes to %1, not YouTube. Only YouTube videos can be opened by link; for anything else, use the recording's file").arg(host));
    }
    if (!isId(id)) return fail(id.isEmpty() ? QStringLiteral("That link doesn't say which video it is. Copy it again from YouTube's Share button")
                                            : QStringLiteral("That link is incomplete: a video's code has 11 characters and this one has %1. Copy it again").arg(id.size()));
    Link l;
    l.id = id;
    const QString at = query.hasQueryItem(QStringLiteral("t")) ? query.queryItemValue(QStringLiteral("t")) : query.queryItemValue(QStringLiteral("start"));
    l.start = secondsOf(at);
    if (error) error->clear();
    return l;
}

Info interpret(const Link& link, int http, const QByteArray& body) {
    Info i;
    i.link = link;
    if (http == 200) {
        const QJsonObject o = QJsonDocument::fromJson(body).object();
        i.title = o.value(QStringLiteral("title")).toString().simplified();
        i.channel = o.value(QStringLiteral("author_name")).toString().simplified();
        if (!i.title.isEmpty()) {
            i.status = Info::Status::Found;
            return i;
        }
        i.status = Info::Status::Busy;
        i.problem = QStringLiteral("YouTube's answer couldn't be read. Try again in a moment");
    } else if (http == 400 || http == 404) {
        i.status = Info::Status::NotFound;
        i.problem = QStringLiteral("YouTube has no such video: it may have been removed, or the link has a typing mistake");
    } else if (http == 401 || http == 403) {
        i.status = Info::Status::Private;
        i.problem = QStringLiteral("YouTube doesn't share this video: it's private, or its owner limits where it plays");
    } else if (http == 0) {
        i.status = Info::Status::Offline;
        i.problem = QStringLiteral("YouTube couldn't be reached. Check the internet connection (or a firewall blocking shhh) and try again");
    } else {
        i.status = Info::Status::Busy;
        i.problem = http == 429 ? QStringLiteral("YouTube is answering too many requests right now. Try again in a minute")
                                : QStringLiteral("YouTube didn't answer as it should (code %1). Try again in a moment").arg(http);
    }
    return i;
}

void lookUp(const Link& link, QObject* context, const std::function<void(const Info&)>& done) {
    const QPointer<QObject> there(context);
    auto* thread = QThread::create([link, there, done] {
        // (Escaped twice over: the video's address is itself a part of the lookup's.)
        const QString watch = QStringLiteral("https://www.youtube.com/watch?v=") + link.id;
        QByteArray body;
        const int status = fetch(QStringLiteral("www.youtube.com"),
                                 QStringLiteral("/oembed?format=json&url=") + QString::fromLatin1(QUrl::toPercentEncoding(watch)), &body);
        const Info info = interpret(link, status, body);
        QMetaObject::invokeMethod(qApp, [there, done, info] { if (there) done(info); }, Qt::QueuedConnection);
    });
    QObject::connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
}

} // namespace YouTube
