#include "Updates.h"
#include "Paths.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QRegularExpression>
#include <QSaveFile>
#include <QThread>

namespace Updates {

QString projectPage() { return QStringLiteral("https://github.com/%1").arg(QLatin1String(kRepository)); }
QString releasesPage() { return projectPage() + QStringLiteral("/releases"); }
QString assetName(const QString& version) { return QStringLiteral("shhh-%1-windows-x64.zip").arg(version); }

std::function<Http::Response(const Http::Request&)> fetch = [](const Http::Request& request) { return Http::get(request); };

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

Asset assetOf(const QJsonObject& release, const Release& r) {
    const QString wanted = assetName(r.version), from = projectPage() + QStringLiteral("/releases/download/%1/%2").arg(r.tag, wanted);
    for (const QJsonValue& v : release.value("assets").toArray()) {
        const QJsonObject o = v.toObject();
        if (o.value("name").toString() != wanted || o.value("browser_download_url").toString() != from) continue;
        if (o.value("state").toString(QStringLiteral("uploaded")) != QLatin1String("uploaded")) continue;
        Asset a;
        a.name = wanted;
        a.url = from;
        a.size = qint64(o.value("size").toDouble());
        const QString digest = o.value("digest").toString();
        static const QRegularExpression sha(QStringLiteral("^sha256:([0-9a-fA-F]{64})$"));
        if (const auto m = sha.match(digest); m.hasMatch()) a.sha256 = QByteArray::fromHex(m.captured(1).toLatin1());
        return a;
    }
    return {};
}

struct Answer {
    QString etag;
    QDateTime at;
    QByteArray body;
};

QString answerFile() { return QDir(Paths::sub(QStringLiteral("updates"))).filePath(QStringLiteral("latest.json")); }

Answer keptAnswer() {
    Answer a;
    QFile f(answerFile());
    if (!f.open(QIODevice::ReadOnly)) return a;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    a.etag = o.value("etag").toString();
    a.at = QDateTime::fromString(o.value("at").toString(), Qt::ISODate);
    a.body = o.value("body").toString().toUtf8();
    return a;
}

void keepAnswer(const Answer& a) {
    QSaveFile f(answerFile());
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(QJsonObject{{"etag", a.etag}, {"at", a.at.toUTC().toString(Qt::ISODate)}, {"body", QString::fromUtf8(a.body)}}).toJson(QJsonDocument::Compact));
    f.commit();
}

bool fresh(const Answer& a) {
    if (a.body.isEmpty() || !a.at.isValid()) return false;
    const qint64 ago = a.at.secsTo(QDateTime::currentDateTimeUtc());
    return ago >= 0 && ago < kFreshHours * 3600;
}

Result ask(const QString& current) {
    Answer kept = keptAnswer();
    Http::Request q;
    q.host = QStringLiteral("api.github.com");
    q.pathAndQuery = QStringLiteral("/repos/%1/releases/latest").arg(QLatin1String(kRepository));
    q.headers << QStringLiteral("Accept: application/vnd.github+json");
    if (!kept.etag.isEmpty() && !kept.body.isEmpty()) q.headers << QStringLiteral("If-None-Match: ") + kept.etag;
    const Http::Response r = fetch(q);
    if (r.status == 304 && !kept.body.isEmpty()) {
        kept.at = QDateTime::currentDateTimeUtc();
        keepAnswer(kept);
        return interpret(200, kept.body, current);
    }
    const Result result = interpret(r.status, r.body, current);
    if (result.kind == Result::Newer || result.kind == Result::Current) keepAnswer({r.etag, QDateTime::currentDateTimeUtc(), r.body});
    return result;
}
}

QDateTime lastAnswer() { return keptAnswer().at.toLocalTime(); }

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
    if (status == 0) { r.error = QStringLiteral("GitHub couldn't be reached: no internet connection, or it's blocked"); return r; }
    if (status == 404) { r.kind = Result::NoRelease; return r; }
    if (status == 403 || status == 429) { r.error = QStringLiteral("GitHub asked shhh to wait (too many requests): try again later"); return r; }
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
    rel.asset = assetOf(o, rel);
    r.kind = compareVersions(rel.version, current) > 0 ? Result::Newer : Result::Current;
    return r;
}

void check(QObject* context, const std::function<void(const Result&)>& done, Ask how) {
    const QPointer<QObject> there(context);
    const QString current = QStringLiteral(SHHH_VERSION);
    if (how == Ask::WhenDue) {
        if (const Answer kept = keptAnswer(); fresh(kept)) {
            const Result result = interpret(200, kept.body, current);
            QMetaObject::invokeMethod(qApp, [there, done, result] { if (there) done(result); }, Qt::QueuedConnection);
            return;
        }
    }
    auto* thread = QThread::create([there, done, current, how] {
        Result result = ask(current);
        if (how == Ask::AtLaunch && result.kind == Result::Failed) {
            if (const Answer kept = keptAnswer(); fresh(kept)) result = interpret(200, kept.body, current);
        }
        QMetaObject::invokeMethod(qApp, [there, done, result] { if (there) done(result); }, Qt::QueuedConnection);
    });
    QObject::connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
}

}
