#include "AudioStore.h"
#include "core/Paths.h"
#include "core/transcribe/Store.h"
#include "core/youtube/Shelf.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTimer>
#include <QUuid>
#include <algorithm>
#include <utility>

namespace Audio {

Store& Store::instance() {
    static Store s(QStringLiteral("audio-transcriptions"), QLatin1Char('a'));
    return s;
}

Store& Store::video() {
    static Store s(QStringLiteral("video-transcriptions"), QLatin1Char('v'));
    return s;
}

Store::Store(const QString& folder, QChar letter) : m_folder(folder), m_letter(letter) {
    reload();
    removeLeftovers();
}

QString Store::folder() const { return QDir(Paths::dataDir()).filePath(m_folder); }
QString Store::folderOf(const QString& id) const { return QDir(folder()).filePath(id); }
QString Store::midiPath(const QString& id) const { return QDir(folderOf(id)).filePath(QStringLiteral("transcription.mid")); }

static void removeSoon(const QString& path, int tries = 12) {
    if (QFile::remove(path) || !QFile::exists(path) || tries <= 0) return;
    QTimer::singleShot(250, qApp, [path, tries] { removeSoon(path, tries - 1); });
}

void Store::removeLeftovers() {
    const QRegularExpression idLike(QStringLiteral("^%1-[0-9a-f]{12}$").arg(m_letter));
    const QDir dir(folder());
    const QDateTime old = QDateTime::currentDateTime().addSecs(-12 * 3600);
    for (const QFileInfo& fi : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!idLike.match(fi.fileName()).hasMatch() || find(fi.fileName())) continue;
        if (fi.lastModified() < old) QDir(fi.absoluteFilePath()).removeRecursively();
    }
    if (m_letter != QLatin1Char('a')) return;
    for (const QFileInfo& fi : QDir(QDir(Paths::dataDir()).filePath(QStringLiteral("audio-heard"))).entryInfoList({QStringLiteral("*.wav")}, QDir::Files)) {
        const bool used = std::any_of(m_records.cbegin(), m_records.cend(), [&](const Record& r) { return QFileInfo(r.sourcePath) == fi; });
        if (!used && fi.lastModified() < old) QFile::remove(fi.absoluteFilePath());
    }
}

void Store::reload() {
    m_records.clear();
    QFile f(QDir(folder()).filePath(QStringLiteral("history.json")));
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
        for (const QJsonValue& v : root.value("recordings").toArray()) {
            Record r = Record::fromJson(v.toObject());
            if (!r.id.isEmpty()) m_records << r;
        }
    }
    std::stable_sort(m_records.begin(), m_records.end(), [](const Record& a, const Record& b) { return a.modified > b.modified; });
}

void Store::save() {
    QDir().mkpath(folder());
    QJsonArray arr;
    for (const Record& r : m_records) arr.append(r.toJson());
    QSaveFile f(QDir(folder()).filePath(QStringLiteral("history.json")));
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(QJsonObject{{"format", "shhh-audio-transcriptions"}, {"version", 1}, {"recordings", arr}}).toJson(QJsonDocument::Indented));
        f.commit();
    }
    emit changed();
}

const Record* Store::find(const QString& id) const {
    for (const Record& r : m_records) if (r.id == id) return &r;
    return nullptr;
}

QString Store::newId() const { return QString(m_letter) + QLatin1Char('-') + QUuid::createUuid().toString(QUuid::Id128).left(12); }

void Store::put(const Record& r) {
    for (Record& x : m_records)
        if (x.id == r.id) {
            x = r;
            std::stable_sort(m_records.begin(), m_records.end(), [](const Record& a, const Record& b) { return a.modified > b.modified; });
            save();
            return;
        }
    m_records.prepend(r);
    save();
}

void Store::dropFiles(const Record& gone) {
    const QString heard = QFileInfo(QDir(Paths::dataDir()).filePath(QStringLiteral("audio-heard"))).absoluteFilePath();
    const bool used = std::any_of(m_records.cbegin(), m_records.cend(), [&](const Record& r) { return r.sourcePath == gone.sourcePath; });
    if (!gone.sourcePath.isEmpty() && !used && QFileInfo(gone.sourcePath).absolutePath() == heard) removeSoon(gone.sourcePath);
    YouTube::Shelf::dropUnused(gone.sourcePath);
    if (!gone.id.isEmpty() && !gone.id.contains(QLatin1Char('/')) && !gone.id.contains(QLatin1Char('\\')) && gone.id != QLatin1String(".."))
        Transcribe::removeFolder(folderOf(gone.id));
}

bool Store::remove(const QString& id) {
    const Record* found = find(id);
    if (!found) return false;
    const Record gone = *found;
    m_records.removeIf([&](const Record& r) { return r.id == id; });
    dropFiles(gone);
    save();
    return true;
}

int Store::clear() {
    const QVector<Record> gone = std::exchange(m_records, {});
    if (gone.isEmpty()) return 0;
    for (const Record& r : gone) dropFiles(r);
    save();
    return int(gone.size());
}

bool Store::saveTranscription(const QString& id, const Transcription& t) {
    QDir().mkpath(folderOf(id));
    QSaveFile f(QDir(folderOf(id)).filePath(QStringLiteral("transcription.json")));
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(t.toJson()).toJson(QJsonDocument::Compact));
    return f.commit();
}

bool Store::loadTranscription(const QString& id, Transcription* t, QString* error) const {
    QFile f(QDir(folderOf(id)).filePath(QStringLiteral("transcription.json")));
    if (!f.open(QIODevice::ReadOnly)) { if (error) *error = QStringLiteral("This reading's notes are missing"); return false; }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError || doc.object().value("format").toString() != QLatin1String("shhh-audio-transcription")) {
        if (error) *error = QStringLiteral("This reading's notes couldn't be read");
        return false;
    }
    if (doc.object().value("version").toInt() > 1) { if (error) *error = QStringLiteral("This reading was made by a newer version of shhh"); return false; }
    *t = Transcription::fromJson(doc.object());
    return true;
}

bool Store::saveAnalysis(const QString& id, const Activations& a, const Waveform& w) {
    QDir().mkpath(folderOf(id));
    QSaveFile f(QDir(folderOf(id)).filePath(QStringLiteral("analysis.bin")));
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(packAnalysis(a, w));
    return f.commit();
}

bool Store::loadAnalysis(const QString& id, Activations* a, Waveform* w, QString* error) const {
    QFile f(QDir(folderOf(id)).filePath(QStringLiteral("analysis.bin")));
    if (!f.open(QIODevice::ReadOnly) || !unpackAnalysis(f.readAll(), a, w)) {
        if (error) *error = QStringLiteral("What the note model heard is missing or damaged: read the recording again");
        return false;
    }
    return true;
}

bool Store::saveHeard(const QString& id, const Heard& h, const QString& name) {
    QDir().mkpath(folderOf(id));
    QSaveFile f(QDir(folderOf(id)).filePath(name));
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(h.pack());
    return f.commit();
}

bool Store::loadHeard(const QString& id, Heard* h, const QString& name) const {
    QFile f(QDir(folderOf(id)).filePath(name));
    return f.open(QIODevice::ReadOnly) && Heard::unpack(f.readAll(), h);
}

bool Store::saveDetails(const QString& id, const QJsonObject& o) {
    QDir().mkpath(folderOf(id));
    QSaveFile f(QDir(folderOf(id)).filePath(QStringLiteral("details.json")));
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
    return f.commit();
}

QJsonObject Store::loadDetails(const QString& id) const {
    QFile f(QDir(folderOf(id)).filePath(QStringLiteral("details.json")));
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
}

bool Store::saveMidi(const QString& id, const QByteArray& midi) {
    QDir().mkpath(folderOf(id));
    QSaveFile f(midiPath(id));
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(midi);
    return f.commit();
}

QString fingerprint(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    constexpr qint64 kPart = 4 * 1024 * 1024;
    QCryptographicHash h(QCryptographicHash::Sha256);
    const qint64 size = f.size();
    h.addData(QByteArray::number(size));
    h.addData(f.read(kPart));
    if (size > 2 * kPart) {
        f.seek(size - kPart);
        h.addData(f.read(kPart));
    } else if (size > kPart) {
        h.addData(f.readAll());
    }
    return QString::fromLatin1(h.result().toHex());
}

}
