#include "MuseScoreLink.h"
#include "core/Paths.h"
#include "core/SheetStore.h"
#include "core/transcribe/ScoreJob.h"

#include <QFileInfo>
#include <QRegularExpression>
#include <QTemporaryFile>
#include <QUrl>

MuseScoreLink MuseScoreLink::parse(const QString& text) {
    QString input = text.trimmed();
    if (input.isEmpty() || input.size() > 4096) return {};
    if (!input.contains(QLatin1String("://"))) input.prepend(QStringLiteral("https://"));
    const QUrl url(input, QUrl::StrictMode);
    if (!url.isValid() || (url.scheme() != "https" && url.scheme() != "http")
        || (url.host() != "musescore.com" && url.host() != "www.musescore.com" && url.host() != "s.musescore.com")
        || url.authority() != url.host()) return {};
    static const QRegularExpression path(QStringLiteral("^/(?:([A-Za-z0-9_-][A-Za-z0-9_.-]*|user/[1-9][0-9]{0,17})/scores|score)/([1-9][0-9]{0,17})/?$"));
    const auto match = path.match(url.path(QUrl::FullyEncoded));
    if (!match.hasMatch()) return {};
    if (match.captured(1) == "user") return {};
    QString pathOnly = url.path(QUrl::FullyEncoded);
    if (pathOnly.endsWith('/')) pathOnly.chop(1);
    return {match.captured(2), QStringLiteral("https://musescore.com") + pathOnly};
}

QString MuseScoreLink::existingSheet() const {
    if (number.isEmpty()) return {};
    const QString id = QStringLiteral("musescore/") + number;
    for (const SheetEntry& entry : SheetStore::instance().all())
        if (entry.timing.value("scoreId").toString() == id) return entry.id;
    return {};
}

QString MuseScoreLink::save(const Transcribe::ScoreJob& job, const QString& name, QString* file, QString* error) {
    const auto& result = job.result();
    const auto link = parse(job.request().libreScoreInput);
    const auto& bytes = job.sourceData();
    if (!result.ok || result.sourceFile.isEmpty() || bytes.isEmpty() || !result.sheet.events || result.sheet.text.isEmpty()) {
        *error = QStringLiteral("No playable notes were found. Check the key range in LibreScore.");
        return {};
    }
    const QDir dir(Paths::sub(QStringLiteral("scores")));
    const QString stem = QFileInfo(result.sourceFile).completeBaseName();
    const QString suffix = "." + QFileInfo(result.sourceFile).suffix();
    QTemporaryFile temp(dir.filePath(QStringLiteral("import-XXXXXX.part")));
    bool created = false;
    for (int n = 1; ; ++n) {
        *file = stem + (n == 1 ? QString() : QStringLiteral(" (%1)").arg(n)) + suffix;
        const QString path = dir.filePath(*file);
        QFile original(path);
        if (!original.exists()) {
            if (!temp.open() || temp.write(bytes) != bytes.size() || !temp.flush() || !temp.rename(path)) {
                *error = QStringLiteral("Could not save the original score in %1. %2").arg(dir.absolutePath(), temp.errorString());
                return {};
            }
            temp.close();
            created = true;
        }
        if (!QFileInfo(path).isSymLink() && original.size() == bytes.size() && original.open(QIODevice::ReadOnly) && original.readAll() == bytes) break;
        if (created) {
            *error = QStringLiteral("The saved file could not be verified. Please try again.");
            return {};
        }
    }

    SheetEntry entry;
    entry.name = name.simplified().isEmpty() ? result.score.title : name.simplified();
    entry.description = QStringLiteral("LibreScore • %1\n%2").arg(result.sourceFile, link.url);
    if (!result.file.credit.isEmpty()) entry.description += "\n" + result.file.credit;
    entry.author = result.file.author;
    entry.text = result.sheet.text;
    entry.keys88 = job.request().sheet.keys == 88;
    entry.timing = result.sheet.timing;
    entry.timing["file"] = *file;
    entry.timing["originalTitle"] = result.score.title;
    entry.timing["originalFile"] = result.sourceFile;
    if (!link.number.isEmpty()) {
        entry.timing["scoreId"] = QStringLiteral("musescore/") + link.number;
        entry.timing["scoreUrl"] = link.url;
    }
    const auto imported = SheetStore::instance().importContent(SheetStore::toShhhJson(entry), true, *file, stem);
    if (!imported.ok) {
        *error = imported.message;
        return {};
    }
    if (created) temp.setAutoRemove(false);
    return imported.id;
}
