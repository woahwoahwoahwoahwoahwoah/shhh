#include "Updates.h"
#include "Http.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QRegularExpression>
#include <QThread>

namespace Updates {

QString projectPage() { return QStringLiteral("https://github.com/%1").arg(QLatin1String(kRepository)); }
QString releasesPage() { return projectPage() + QStringLiteral("/releases"); }

std::function<int(const QString&, const QString&, QByteArray*)> fetch = [](const QString& host, const QString& pathAndQuery, QByteArray* body) {
    Http::Request request;
    request.host = host;
    request.pathAndQuery = pathAndQuery;
    request.maxBytes = 256 * 1024;
    request.timeoutMs = 8000;
    const Http::Response r = Http::get(request);
    if (body) *body = r.body;
    return r.status;
};

namespace {
struct Parts {
    QVector<int> numbers;
    QString pre;
};
Parts split(QString v) {
    Parts p;
    v = v.trimmed();
    if (v.startsWith(QLatin1Char('v'), Qt::CaseInsensitive)) v.remove(0, 1);
    const qsizetype plus = v.indexOf(QLatin1Char('+'));
    if (plus >= 0) v.truncate(plus);
    const qsizetype dash = v.indexOf(QLatin1Char('-'));
    if (dash >= 0) {
        p.pre = v.mid(dash + 1);
        v.truncate(dash);
    }
    for (const QString& part : v.split(QLatin1Char('.'))) {
        static const QRegularExpression digits(QStringLiteral("^\\d+"));
        const QRegularExpressionMatch m = digits.match(part);
        p.numbers << (m.hasMatch() ? m.captured(0).toInt() : 0);
    }
    while (p.numbers.size() > 1 && p.numbers.last() == 0) p.numbers.removeLast();
    return p;
}
}

int compareVersions(const QString& a, const QString& b) {
    const Parts x = split(a), y = split(b);
    const qsizetype n = std::max(x.numbers.size(), y.numbers.size());
    for (qsizetype i = 0; i < n; ++i) {
        const int p = x.numbers.value(i), q = y.numbers.value(i);
        if (p != q) return p < q ? -1 : 1;
    }
    if (x.pre.isEmpty() != y.pre.isEmpty()) return x.pre.isEmpty() ? 1 : -1;
    const int c = QString::compare(x.pre, y.pre, Qt::CaseInsensitive);
    return c < 0 ? -1 : c > 0 ? 1 : 0;
}

Result interpret(int status, const QByteArray& body, const QString& current) {
    Result r;
    if (status == 0) { r.error = QStringLiteral("GitHub couldn't be reached — no internet connection, or it's blocked"); return r; }
    if (status == 404) { r.kind = Result::NoRelease; return r; }
    if (status == 403 || status == 429) { r.error = QStringLiteral("GitHub asked shhh to wait (too many requests) — try again later"); return r; }
    if (status < 200 || status >= 300) { r.error = QStringLiteral("GitHub answered with an error (%1)").arg(status); return r; }
    QJsonParseError err{};
    const QJsonObject o = QJsonDocument::fromJson(body, &err).object();
    if (err.error != QJsonParseError::NoError || o.isEmpty()) { r.error = QStringLiteral("GitHub's answer couldn't be read"); return r; }
    if (o.value("draft").toBool() || o.value("prerelease").toBool()) { r.kind = Result::NoRelease; return r; }
    Release& rel = r.release;
    rel.tag = o.value("tag_name").toString().trimmed();
    if (rel.tag.isEmpty()) { r.error = QStringLiteral("GitHub's answer has no version in it"); return r; }
    rel.version = rel.tag.startsWith(QLatin1Char('v'), Qt::CaseInsensitive) ? rel.tag.mid(1) : rel.tag;
    rel.name = o.value("name").toString().trimmed();
    if (rel.name.isEmpty()) rel.name = rel.tag;
    rel.url = o.value("html_url").toString();
    if (!rel.url.startsWith(projectPage() + QLatin1Char('/'))) rel.url = releasesPage();
    rel.notes = o.value("body").toString().trimmed();
    rel.published = QDateTime::fromString(o.value("published_at").toString(), Qt::ISODate);
    r.kind = compareVersions(rel.version, current) > 0 ? Result::Newer : Result::Current;
    return r;
}

void check(QObject* context, const std::function<void(const Result&)>& done) {
    const QPointer<QObject> there(context);
    const QString current = QStringLiteral(SHHH_VERSION);
    auto* thread = QThread::create([there, done, current] {
        QByteArray body;
        const int status = fetch(QStringLiteral("api.github.com"), QStringLiteral("/repos/%1/releases/latest").arg(QLatin1String(kRepository)), &body);
        const Result result = interpret(status, body, current);
        QMetaObject::invokeMethod(qApp, [there, done, result] { if (there) done(result); }, Qt::QueuedConnection);
    });
    QObject::connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
}

}
