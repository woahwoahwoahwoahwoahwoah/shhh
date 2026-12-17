#include "Store.h"
#include "core/Paths.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>
#include <QUuid>
#include <algorithm>

namespace Transcribe {

// ---------------------------------------------------------------- Settings
Settings Settings::load() {
    QSettings& s = Paths::settings();
    Settings o;
    const int detail = s.value("transcribe/detail", 0).toInt();
    o.detail = detail >= 400 ? 400 : detail >= 300 ? 300 : 0;
    const QString scans = s.value("transcribe/scans", "auto").toString();
    o.scans = scans == QLatin1String("always") ? Scans::Always : scans == QLatin1String("never") ? Scans::Never : Scans::Auto;
    o.pages = s.value("transcribe/pages").toString();
    o.sensitivity = std::clamp(s.value("transcribe/sensitivity", 1).toInt(), 0, 2);
    o.grandStaff = s.value("transcribe/grandStaff", true).toBool();
    o.handsBySplit = s.value("transcribe/handsBySplit", false).toBool();
    o.splitMidi = std::clamp(s.value("transcribe/splitMidi", 60).toInt(), 36, 84);
    o.topNoteOnly = s.value("transcribe/topNoteOnly", false).toBool();
    o.accidentalsLastMeasure = s.value("transcribe/accidentalsLastMeasure", true).toBool();
    o.useScoreTempo = s.value("transcribe/useScoreTempo", true).toBool();
    o.defaultBpm = std::clamp(s.value("transcribe/defaultBpm", 100).toInt(), 20, 300);
    o.useTimeSignatures = s.value("transcribe/useTimeSignatures", true).toBool();
    o.repeats = s.value("transcribe/repeats", true).toBool();
    o.keepGrace = s.value("transcribe/keepGrace", false).toBool();
    o.saveMidi = s.value("transcribe/saveMidi", true).toBool();
    o.midiFolder = s.value("transcribe/midiFolder").toString();
    o.trackPerHand = s.value("transcribe/trackPerHand", true).toBool();
    o.pedal = s.value("transcribe/pedal", true).toBool();
    o.foldOutOfRange = s.value("transcribe/foldOutOfRange", true).toBool();
    o.transpose = std::clamp(s.value("transcribe/transpose", 0).toInt(), -24, 24);
    o.nameFromTitle = s.value("transcribe/nameFromTitle", true).toBool();
    o.brackets = Midi::Brackets::load(QStringLiteral("transcribe"));
    return o;
}

void Settings::save() const {
    QSettings& s = Paths::settings();
    s.setValue("transcribe/detail", detail);
    s.setValue("transcribe/scans", scans == Scans::Always ? "always" : scans == Scans::Never ? "never" : "auto");
    s.setValue("transcribe/pages", pages);
    s.setValue("transcribe/sensitivity", sensitivity);
    s.setValue("transcribe/grandStaff", grandStaff);
    s.setValue("transcribe/handsBySplit", handsBySplit);
    s.setValue("transcribe/splitMidi", splitMidi);
    s.setValue("transcribe/topNoteOnly", topNoteOnly);
    s.setValue("transcribe/accidentalsLastMeasure", accidentalsLastMeasure);
    s.setValue("transcribe/useScoreTempo", useScoreTempo);
    s.setValue("transcribe/defaultBpm", defaultBpm);
    s.setValue("transcribe/useTimeSignatures", useTimeSignatures);
    s.setValue("transcribe/repeats", repeats);
    s.setValue("transcribe/keepGrace", keepGrace);
    s.setValue("transcribe/saveMidi", saveMidi);
    s.setValue("transcribe/midiFolder", midiFolder);
    s.setValue("transcribe/trackPerHand", trackPerHand);
    s.setValue("transcribe/pedal", pedal);
    s.setValue("transcribe/foldOutOfRange", foldOutOfRange);
    s.setValue("transcribe/transpose", transpose);
    s.setValue("transcribe/nameFromTitle", nameFromTitle);
    brackets.save(QStringLiteral("transcribe"));
    s.sync();
}

ReadOptions Settings::readOptions() const {
    ReadOptions r;
    r.grandStaff = grandStaff;
    r.handsBySplit = handsBySplit;
    r.splitMidi = splitMidi;
    r.topNoteOnly = topNoteOnly;
    r.accidentalsLastMeasure = accidentalsLastMeasure;
    r.useScoreTempo = useScoreTempo;
    r.defaultBpm = defaultBpm;
    r.useTimeSignatures = useTimeSignatures;
    r.keepGrace = keepGrace;
    return r;
}

ValidateOptions Settings::validateOptions() const {
    return sensitivity == 0 ? ValidateOptions::relaxed() : sensitivity == 2 ? ValidateOptions::strict() : ValidateOptions{};
}

MidiOptions Settings::midiOptions(const QString& title) const {
    MidiOptions m;
    m.trackPerHand = trackPerHand && grandStaff;
    m.pedal = pedal;
    m.title = title;
    return m;
}

QString Settings::midiFolderOrDefault() const {
    if (!midiFolder.isEmpty()) return midiFolder;
    return QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath(QStringLiteral("shhh transcriptions"));
}

QList<int> Settings::parsePages(const QString& text, int pageCount, QString* error) {
    QList<int> out;
    const QString t = text.simplified();
    if (t.isEmpty()) {
        for (int i = 0; i < pageCount; ++i) out << i;
        return out;
    }
    for (const QString& part : t.split(QRegularExpression(QStringLiteral("[,;]")), Qt::SkipEmptyParts)) {
        const QStringList ends = part.trimmed().split(QRegularExpression(QStringLiteral("\\s*[-–]\\s*")));
        bool ok1 = false, ok2 = true;
        const int a = ends.value(0).toInt(&ok1);
        const int b = ends.size() > 1 ? ends.value(1).toInt(&ok2) : a;
        if (!ok1 || !ok2 || ends.size() > 2 || a < 1 || b < a) {
            if (error) *error = QStringLiteral("“%1” isn't a page or a range like 2-4").arg(part.trimmed());
            return {};
        }
        if (b > pageCount) {
            if (error) *error = QStringLiteral("The PDF has %1 page%2").arg(pageCount).arg(pageCount == 1 ? "" : "s");
            return {};
        }
        for (int p = a; p <= b; ++p) if (!out.contains(p - 1)) out << p - 1;
    }
    std::sort(out.begin(), out.end());
    return out;
}

// ------------------------------------------------------------------ Record
QJsonObject Record::toJson() const {
    QJsonArray pg, notesArr, sheetsArr;
    for (int p : pages) pg.append(p);
    for (int p : sheetPages) sheetsArr.append(p);
    for (const PageNote& n : pageNotes)
        notesArr.append(QJsonObject{{"page", n.page}, {"summary", n.summary}, {"problems", QJsonArray::fromStringList(n.problems)},
                                    {"done", QJsonArray::fromStringList(n.done)}, {"skew", n.skew}, {"aspect", n.aspect},
                                    {"unreadable", n.unreadable}, {"tempoMarks", [&n] {
                                        QJsonArray a;
                                        for (const TempoMark& m : n.tempoMarks) a.append(m.toJson());
                                        return a;
                                    }()}});
    return {{"id", id}, {"title", title}, {"pdfPath", pdfPath}, {"pdfName", pdfName}, {"pdfHash", pdfHash}, {"pdfSize", pdfSize},
            {"pdfPages", pdfPages}, {"pages", pg}, {"created", created.toString(Qt::ISODate)}, {"modified", modified.toString(Qt::ISODate)},
            {"engine", engine}, {"status", status}, {"error", error}, {"sheetId", sheetId}, {"midiExport", midiExport},
            {"notes", notes}, {"high", high}, {"medium", medium}, {"low", low}, {"pageNotes", notesArr}, {"sheetPages", sheetsArr},
            {"meter", meter}, {"meterRead", meterRead}};
}

Record Record::fromJson(const QJsonObject& o) {
    Record r;
    r.id = o.value("id").toString();
    r.title = o.value("title").toString();
    r.pdfPath = o.value("pdfPath").toString();
    r.pdfName = o.value("pdfName").toString();
    r.pdfHash = o.value("pdfHash").toString();
    r.pdfSize = qint64(o.value("pdfSize").toDouble());
    r.pdfPages = o.value("pdfPages").toInt();
    for (const QJsonValue& v : o.value("pages").toArray()) r.pages << v.toInt();
    r.created = QDateTime::fromString(o.value("created").toString(), Qt::ISODate);
    r.modified = QDateTime::fromString(o.value("modified").toString(), Qt::ISODate);
    r.engine = o.value("engine").toString();
    r.status = o.value("status").toString();
    r.error = o.value("error").toString();
    r.sheetId = o.value("sheetId").toString();
    r.midiExport = o.value("midiExport").toString();
    r.notes = o.value("notes").toInt();
    r.high = o.value("high").toInt();
    r.medium = o.value("medium").toInt();
    r.low = o.value("low").toInt();
    for (const QJsonValue& v : o.value("pageNotes").toArray()) {
        const QJsonObject n = v.toObject();
        PageNote p;
        p.page = n.value("page").toInt();
        p.summary = n.value("summary").toString();
        for (const QJsonValue& s : n.value("problems").toArray()) p.problems << s.toString();
        for (const QJsonValue& s : n.value("done").toArray()) p.done << s.toString();
        p.skew = n.value("skew").toDouble();
        p.aspect = n.value("aspect").toDouble();
        p.unreadable = n.value("unreadable").toBool();
        for (const QJsonValue& m : n.value("tempoMarks").toArray()) p.tempoMarks << TempoMark::fromJson(m.toObject());
        r.pageNotes << p;
    }
    for (const QJsonValue& v : o.value("sheetPages").toArray()) r.sheetPages << v.toInt();
    r.meter = o.value("meter").toString();
    r.meterRead = o.value("meterRead").toString();
    return r;
}

// ------------------------------------------------------------------- store
TranscriptionStore& TranscriptionStore::instance() {
    static TranscriptionStore s;
    return s;
}

TranscriptionStore::TranscriptionStore() {
    reload();
    removeLeftovers();
}

void removeFolder(const QString& path) {
    if (path.isEmpty() || !QFileInfo(path).isDir()) return;
    if (QDir(path).removeRecursively()) return;
    auto* app = QCoreApplication::instance();
    if (!app) return;
    for (int ms : {250, 750, 1500, 3000, 6000})
        QTimer::singleShot(ms, app, [path] { if (QFileInfo(path).isDir()) QDir(path).removeRecursively(); });
}

void TranscriptionStore::removeLeftovers() {
    // A transcription's folder with no record: one stopped by a crash, or whose files were still
    // in use when it was cancelled. Left a while first (another copy of shhh may be using it).
    static const QRegularExpression idLike(QStringLiteral("^t-[0-9a-f]{12}$"));
    const QDir dir(folder());
    const QDateTime old = QDateTime::currentDateTime().addSecs(-12 * 3600);
    for (const QFileInfo& fi : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!idLike.match(fi.fileName()).hasMatch() || find(fi.fileName())) continue;
        if (fi.lastModified() < old) QDir(fi.absoluteFilePath()).removeRecursively();
    }
}

QString TranscriptionStore::folder() const { return QDir(Paths::dataDir()).filePath(QStringLiteral("transcriptions")); }
QString TranscriptionStore::folderOf(const QString& id) const { return QDir(folder()).filePath(id); }
QString TranscriptionStore::midiPath(const QString& id) const { return QDir(folderOf(id)).filePath(QStringLiteral("transcription.mid")); }

void TranscriptionStore::reload() {
    m_records.clear();
    QFile f(QDir(folder()).filePath(QStringLiteral("history.json")));
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
        for (const QJsonValue& v : root.value("transcriptions").toArray()) {
            Record r = Record::fromJson(v.toObject());
            if (!r.id.isEmpty()) m_records << r;
        }
    }
    std::stable_sort(m_records.begin(), m_records.end(), [](const Record& a, const Record& b) { return a.modified > b.modified; });
}

void TranscriptionStore::save() {
    QDir().mkpath(folder());
    QJsonArray arr;
    for (const Record& r : m_records) arr.append(r.toJson());
    QSaveFile f(QDir(folder()).filePath(QStringLiteral("history.json")));
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(QJsonObject{{"format", "shhh-transcriptions"}, {"version", 1}, {"transcriptions", arr}}).toJson(QJsonDocument::Indented));
        f.commit();
    }
    emit changed();
}

const Record* TranscriptionStore::find(const QString& id) const {
    for (const Record& r : m_records) if (r.id == id) return &r;
    return nullptr;
}

QString TranscriptionStore::newId() const { return QStringLiteral("t-") + QUuid::createUuid().toString(QUuid::Id128).left(12); }

void TranscriptionStore::put(const Record& r) {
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

bool TranscriptionStore::remove(const QString& id) {
    const int before = int(m_records.size());
    m_records.removeIf([&](const Record& r) { return r.id == id; });
    if (m_records.size() == before) return false;
    if (!id.isEmpty() && !id.contains(QLatin1Char('/')) && !id.contains(QLatin1Char('\\')) && id != QLatin1String(".."))
        removeFolder(folderOf(id));
    save();
    return true;
}

bool TranscriptionStore::saveScore(const QString& id, const Score& score) {
    QDir().mkpath(folderOf(id));
    QSaveFile f(QDir(folderOf(id)).filePath(QStringLiteral("score.json")));
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(score.toJson()).toJson(QJsonDocument::Compact));
    return f.commit();
}

bool TranscriptionStore::loadScore(const QString& id, Score* score, QString* error) const {
    QFile f(QDir(folderOf(id)).filePath(QStringLiteral("score.json")));
    if (!f.open(QIODevice::ReadOnly)) { if (error) *error = QStringLiteral("This transcription's notes are missing"); return false; }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError || doc.object().value("format").toString() != QLatin1String("shhh-transcription-score")) {
        if (error) *error = QStringLiteral("This transcription's notes couldn't be read");
        return false;
    }
    *score = Score::fromJson(doc.object());
    return true;
}

bool TranscriptionStore::saveMidi(const QString& id, const QByteArray& midi) {
    QDir().mkpath(folderOf(id));
    QSaveFile f(midiPath(id));
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(midi);
    return f.commit();
}

QByteArray TranscriptionStore::exportData(const QString& id) const {
    const Record* r = find(id);
    Score s;
    if (!r || !loadScore(id, &s)) return {};
    return QJsonDocument(QJsonObject{{"format", "shhh-transcription"}, {"version", 1}, {"record", r->toJson()}, {"score", s.toJson()}})
        .toJson(QJsonDocument::Indented);
}

QString TranscriptionStore::importData(const QByteArray& data, QString* error) {
    QJsonParseError pe;
    const QJsonObject o = QJsonDocument::fromJson(data, &pe).object();
    if (pe.error != QJsonParseError::NoError || o.value("format").toString() != QLatin1String("shhh-transcription")) {
        if (error) *error = QStringLiteral("This isn't a shhh transcription file");
        return {};
    }
    if (o.value("version").toInt() > 1) { if (error) *error = QStringLiteral("This transcription was made by a newer version of shhh"); return {}; }
    Record r = Record::fromJson(o.value("record").toObject());
    const Score s = Score::fromJson(o.value("score").toObject());
    r.id = newId();
    r.sheetId.clear();   // the sheet it became belongs to the library it came from
    r.modified = QDateTime::currentDateTime();
    if (!r.created.isValid()) r.created = r.modified;
    if (r.status == QLatin1String("converted")) r.status = QStringLiteral("reviewed");
    if (!saveScore(r.id, s)) { if (error) *error = QStringLiteral("The transcription couldn't be saved"); return {}; }
    put(r);
    return r.id;
}

QString sha256Of(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash h(QCryptographicHash::Sha256);
    h.addData(&f);
    return QString::fromLatin1(h.result().toHex());
}

} // namespace Transcribe
