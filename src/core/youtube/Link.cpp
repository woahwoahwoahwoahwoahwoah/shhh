#include "Link.h"

#include <QRegularExpression>
#include <QStringList>
#include <QUrl>
#include <QUrlQuery>

namespace YouTube {

QString Link::address() const { return valid() ? QStringLiteral("https://www.youtube.com/watch?v=") + id : QString(); }

Link Link::read(const QString& text) {
    const auto no = [](Problem p, const QString& why) {
        Link l;
        l.problem = p;
        l.why = why;
        return l;
    };
    QString t = text.trimmed();
    if (t.startsWith(QLatin1Char('<')) && t.endsWith(QLatin1Char('>'))) t = t.mid(1, t.size() - 2).trimmed();
    if (t.isEmpty()) return no(Problem::Empty, QStringLiteral("Paste a YouTube link first."));
    const QString notALink = QStringLiteral("That isn't a link. Copy the address of a YouTube video and paste it here.");
    static const QRegularExpression space(QStringLiteral("\\s")), scheme(QStringLiteral("^[A-Za-z][A-Za-z0-9+.-]*:"));
    if (t.size() > 2000 || t.contains(space)) return no(Problem::NotALink, notALink);
    static const QRegularExpression port(QStringLiteral("^[A-Za-z0-9.-]+:\\d+(/|$)"));
    if (!scheme.match(t).hasMatch() || port.match(t).hasMatch()) t.prepend(QLatin1String("https://"));
    const QUrl url(t, QUrl::StrictMode);
    const QString kind = url.scheme().toLower();
    if (!url.isValid() || (kind != QLatin1String("https") && kind != QLatin1String("http"))) return no(Problem::NotALink, notALink);
    QString host = url.host().toLower();
    if (host.endsWith(QLatin1Char('.'))) host.chop(1);
    if (host.isEmpty() || !host.contains(QLatin1Char('.'))) return no(Problem::NotALink, notALink);
    if (!url.userInfo().isEmpty() || url.port() != -1) return no(Problem::OtherSite, QStringLiteral("That isn't a usual YouTube link. Copy it again from YouTube."));

    static const QStringList full{QStringLiteral("youtube.com"), QStringLiteral("www.youtube.com"), QStringLiteral("m.youtube.com"), QStringLiteral("music.youtube.com"),
                                  QStringLiteral("youtube-nocookie.com"), QStringLiteral("www.youtube-nocookie.com")};
    static const QStringList brief{QStringLiteral("youtu.be"), QStringLiteral("www.youtu.be")};
    const QStringList path = url.path().split(QLatin1Char('/'), Qt::SkipEmptyParts);
    const QString first = path.value(0).toLower();
    QString id;
    if (brief.contains(host)) {
        id = path.value(0);
    } else if (full.contains(host)) {
        static const QStringList named{QStringLiteral("shorts"), QStringLiteral("live"), QStringLiteral("embed"), QStringLiteral("v")};
        if (first == QLatin1String("watch")) id = QUrlQuery(url).queryItemValue(QStringLiteral("v"));
        else if (named.contains(first)) id = path.value(1);
        else if (first == QLatin1String("playlist")) return no(Problem::NotAVideo, QStringLiteral("That's a playlist. Open one of its videos and copy the link of that video."));
        else if (first.startsWith(QLatin1Char('@')) || first == QLatin1String("channel") || first == QLatin1String("c") || first == QLatin1String("user"))
            return no(Problem::NotAVideo, QStringLiteral("That's a channel. Open one of its videos and copy the link of that video."));
        else return no(Problem::NotAVideo, QStringLiteral("That page of YouTube isn't a video. Open the video and copy its link."));
    } else {
        return no(Problem::OtherSite, QStringLiteral("That link leads to %1. Only links to YouTube videos can be read here.").arg(host));
    }
    static const QRegularExpression whole(QStringLiteral("^[A-Za-z0-9_-]{11}$"));
    if (!whole.match(id).hasMatch())
        return no(Problem::Incomplete, id.isEmpty() ? QStringLiteral("That link doesn't say which video it means. Copy it again from YouTube.")
                                                    : QStringLiteral("That link isn't complete. Copy it again from YouTube."));
    Link l;
    l.id = id;
    l.problem = Problem::None;
    return l;
}

}
