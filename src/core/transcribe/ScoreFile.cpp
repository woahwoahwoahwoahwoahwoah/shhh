#include "ScoreFile.h"
#include "MuseScore.h"

#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QXmlStreamReader>
#include <QtCore/private/qzipreader_p.h>

namespace Transcribe {

namespace {
constexpr qint64 kLargest = 64 * 1024 * 1024;

bool fail(QString* error, const QString& text) {
    if (error) *error = text;
    return false;
}

QStringList rootsOf(const QByteArray& container) {
    QStringList roots;
    QXmlStreamReader x(container);
    while (!x.atEnd()) {
        x.readNext();
        if (!x.isStartElement() || x.name() != QLatin1String("rootfile")) continue;
        if (const QString path = x.attributes().value(QLatin1String("full-path")).toString(); !path.isEmpty()) roots << path;
    }
    return roots;
}

QString rootName(const QByteArray& xml) {
    QXmlStreamReader x(xml);
    return x.readNextStartElement() ? x.name().toString() : QString();
}

bool readXml(const QByteArray& xml, const QByteArray& style, const ReadOptions& options, Score* out, ScoreFacts* facts, QString* error) {
    ReadOptions o = options;
    o.asPlayed = true;
    o.defaultBpm = 120;
    const QString root = rootName(xml);
    if (root == QLatin1String("museScore")) return readMuseScore(xml, style, o, out, facts, error);
    if (root.startsWith(QLatin1String("score-"))) return readMusicXml(xml, o, out, error, facts);
    return fail(error, QStringLiteral("This isn't a MuseScore or MusicXML file"));
}

bool readZip(const QByteArray& data, const ReadOptions& options, Score* out, ScoreFacts* facts, QString* error) {
    QBuffer buffer;
    buffer.setData(data);
    buffer.open(QIODevice::ReadOnly);
    QZipReader zip(&buffer);
    const QVector<QZipReader::FileInfo> files = zip.fileInfoList();
    if (files.isEmpty()) return fail(error, QStringLiteral("The file is damaged and can't be opened"));
    QStringList names = rootsOf(zip.fileData(QStringLiteral("META-INF/container.xml")));
    for (const QZipReader::FileInfo& f : files) if (f.isFile && !names.contains(f.filePath)) names << f.filePath;
    names.removeIf([](const QString& n) { return n.startsWith(QLatin1String("META-INF/")) || n.startsWith(QLatin1String("Excerpts/")); });
    QString root;
    for (const char* ending : {".mscx", ".musicxml", ".xml"})
        for (const QString& n : std::as_const(names))
            if (root.isEmpty() && n.endsWith(QLatin1String(ending), Qt::CaseInsensitive)) root = n;
    if (root.isEmpty()) return fail(error, QStringLiteral("There is no score inside this file"));
    for (const QZipReader::FileInfo& f : files)
        if (f.filePath == root && f.size > kLargest) return fail(error, QStringLiteral("The score inside is larger than 64 MB"));
    const QByteArray xml = zip.fileData(root);
    if (xml.isEmpty()) return fail(error, QStringLiteral("The score inside the file is empty"));
    return readXml(xml, zip.fileData(QStringLiteral("score_style.mss")), options, out, facts, error);
}
}

QString scoreFileFilter() {
    return QStringLiteral("Scores (*.mscz *.mscx *.mxl *.musicxml *.xml);;MuseScore (*.mscz *.mscx);;MusicXML (*.mxl *.musicxml *.xml)");
}

bool isScoreFile(const QString& path) {
    static const QStringList endings = {"mscz", "mscx", "mxl", "musicxml", "xml"};
    return endings.contains(QFileInfo(path).suffix().toLower());
}

QString titleFromFile(const QString& path) {
    QString name = QFileInfo(path).completeBaseName();
    name.replace(QLatin1Char('_'), QLatin1Char(' '));
    return name.simplified();
}

bool readScoreData(const QByteArray& data, const ReadOptions& options, Score* out, ScoreFacts* facts, QString* error) {
    if (data.isEmpty()) return fail(error, QStringLiteral("The file is empty"));
    if (data.startsWith("PK")) return readZip(data, options, out, facts, error);
    if (data.startsWith("%PDF")) return fail(error, QStringLiteral("This is a PDF. The PDF Transcriber reads those."));
    if (data.startsWith("MThd")) return fail(error, QStringLiteral("This is a MIDI file. The MIDI Importer reads those."));
    return readXml(data, {}, options, out, facts, error);
}

bool readScoreFile(const QString& path, const ReadOptions& options, Score* out, ScoreFacts* facts, QString* error) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return fail(error, QStringLiteral("%1 couldn't be opened").arg(QFileInfo(path).fileName()));
    if (f.size() > kLargest) return fail(error, QStringLiteral("The file is larger than 64 MB"));
    if (!readScoreData(f.readAll(), options, out, facts, error)) return false;
    if (out->title.isEmpty()) out->title = titleFromFile(path);
    return true;
}

}
