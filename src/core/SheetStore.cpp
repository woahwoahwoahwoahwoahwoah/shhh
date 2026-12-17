#include "SheetStore.h"
#include "DelayProfiles.h"
#include "Notation.h"
#include "Paths.h"

#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStringDecoder>
#include <QUuid>
#include <algorithm>

namespace {
QString newId() { return QUuid::createUuid().toString(QUuid::Id128).left(12); }

bool checkName(QString& name, QString* error) {
    name = name.simplified();
    if (name.isEmpty()) { if (error) *error = QStringLiteral("Give the sheet a name"); return false; }
    if (name.size() > 80) name.truncate(80);
    return true;
}

bool checkText(const QString& text, QString* error) {
    if (text.toUtf8().size() > SheetStore::kMaxBytes) {
        if (error) *error = QStringLiteral("Sheet is larger than 512 KB");
        return false;
    }
    return true;
}

QStringList cleanTags(const QStringList& tags) {
    QStringList out;
    for (QString t : tags) {
        t = t.simplified().left(32);
        if (!t.isEmpty() && !out.contains(t, Qt::CaseInsensitive)) out << t;
    }
    return out.mid(0, 12);
}

QString iso(const QDateTime& d) { return d.isValid() ? d.toString(Qt::ISODateWithMs) : QString(); }
QDateTime fromIso(const QJsonValue& v) { return QDateTime::fromString(v.toString(), Qt::ISODateWithMs); }

QString thumbsDir() {
    const QString d = QDir(Paths::sheetsDir()).filePath(QStringLiteral("thumbs"));
    QDir().mkpath(d);
    return d;
}

// Decodes text bytes: UTF-8/UTF-16 with a BOM, else UTF-8, else the Windows ANSI code page.
bool decodeText(const QByteArray& bytes, QString* out, QString* error) {
    if (bytes.contains('\0') && !bytes.startsWith("\xFF\xFE") && !bytes.startsWith("\xFE\xFF")) {
        if (error) *error = QStringLiteral("This doesn't look like a text file");
        return false;
    }
    QString decoded;
    if (const auto enc = QStringConverter::encodingForData(bytes)) {
        QStringDecoder dec(*enc);
        decoded = dec.decode(bytes);
        if (dec.hasError()) { if (error) *error = QStringLiteral("The file's text encoding is damaged"); return false; }
    } else {
        QStringDecoder utf8(QStringConverter::Utf8);
        decoded = utf8.decode(bytes);
        if (utf8.hasError()) {
            QStringDecoder ansi(QStringConverter::System);
            decoded = ansi.decode(bytes);
            if (ansi.hasError()) { if (error) *error = QStringLiteral("The file's text encoding isn't supported"); return false; }
        }
    }
    if (decoded.startsWith(QChar(0xFEFF))) decoded.remove(0, 1);
    decoded.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(QLatin1Char('\r'), QLatin1Char('\n'));
    *out = decoded;
    return true;
}
} // namespace

SheetStore& SheetStore::instance() {
    static SheetStore s;
    return s;
}

SheetStore::SheetStore() {
    reload();
    // First run: add one example so the library and autoplayer have something to show.
    QSettings& s = Paths::settings();
    if (!s.value("sheets/seeded", false).toBool()) {
        s.setValue("sheets/seeded", true);
        if (m_sheets.isEmpty())
            create(QStringLiteral("Ode to Joy (example)"),
                   QStringLiteral("[tu] u i o | o i u y | [et] t y u | u y y\n"
                                  "[tu] u i o | o i u y | [et] t y u | y t t\n"
                                  "y y u t | y {ui} u t | y {ui} u y | t y w\n"
                                  "[tu] u i o | o i u y | [et] t y u | y t [et]\n"));
    }
}

QString SheetStore::pathFor(const QString& id) const {
    return QDir(Paths::sheetsDir()).filePath(id + QStringLiteral(".json"));
}

QString SheetStore::versionsDir(const QString& id) const {
    return QDir(Paths::sheetsDir()).filePath(QStringLiteral("versions/") + id);
}

void SheetStore::reload() {
    m_sheets.clear();
    const QDir dir(Paths::sheetsDir());
    for (const QFileInfo& fi : dir.entryInfoList({QStringLiteral("*.json")}, QDir::Files)) {
        QFile f(fi.absoluteFilePath());
        if (fi.size() > kMaxBytes * 2 || !f.open(QIODevice::ReadOnly)) continue;
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        f.close(); // must be closed before a cleaned copy can replace it (Windows file locking)
        const QString name = o.value("name").toString().simplified();
        if (name.isEmpty() || !o.value("text").isString()) continue;
        SheetEntry e;
        e.id = fi.completeBaseName();
        e.name = name.left(80);
        e.text = o.value("text").toString();
        // Sheets from older versions may hold text the notation doesn't support: clean them once.
        int removed = 0;
        const QString clean = Notation::sanitize(e.text, &removed);
        e.created = fromIso(o.value("created"));
        e.modified = fromIso(o.value("modified"));
        e.lastOpened = fromIso(o.value("lastOpened"));
        e.imported = fromIso(o.value("imported"));
        e.description = o.value("description").toString().left(2000);
        e.author = o.value("author").toString().simplified().left(80);
        QStringList tags;
        for (const QJsonValue& t : o.value("tags").toArray()) tags << t.toString();
        e.tags = cleanTags(tags);
        e.favorite = o.value("favorite").toBool();
        e.timing = o.value("timing").toObject();
        const QString thumb = QDir(thumbsDir()).filePath(e.id + QStringLiteral(".png"));
        if (QFile::exists(thumb)) e.thumbnail = thumb;
        if (!e.created.isValid()) e.created = fi.birthTime().isValid() ? fi.birthTime() : fi.lastModified();
        if (!e.modified.isValid()) e.modified = fi.lastModified();
        if (removed > 0) {
            e.text = clean;
            write(e, nullptr);
            m_cleaned << e.name;
        }
        m_sheets.push_back(e);
    }
    std::sort(m_sheets.begin(), m_sheets.end(), [](const SheetEntry& a, const SheetEntry& b) {
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    emit changed();
}

const SheetEntry* SheetStore::find(const QString& id) const {
    for (const auto& s : m_sheets)
        if (s.id == id) return &s;
    return nullptr;
}

SheetEntry* SheetStore::findMutable(const QString& id) {
    for (auto& s : m_sheets)
        if (s.id == id) return &s;
    return nullptr;
}

const SheetEntry* SheetStore::findByName(const QString& name) const {
    for (const auto& s : m_sheets)
        if (s.name.compare(name, Qt::CaseInsensitive) == 0) return &s;
    return nullptr;
}

// What a .json sheet carries besides the notation: per-note settings for both playback
// modes, sections, labels, bookmarks, saved loops and the sheet's configuration.
QJsonObject SheetStore::settingsFor(const QString& id) {
    const SheetState st = SheetStateStore::instance().get(id);
    auto profile = [](const QString& pid) -> QJsonObject {
        const DelayProfile* p = DelayStore::instance().find(pid);
        if (!p || (p->notes.isEmpty() && p->groups.isEmpty())) return {};
        QJsonObject o = p->toJson();
        o.remove(QStringLiteral("id"));
        return o;
    };
    QJsonObject out;
    if (const QJsonObject m = profile(st.manualDelays); !m.isEmpty()) out["manual"] = m;
    if (const QJsonObject a = profile(st.autoDelays); !a.isEmpty()) out["automatic"] = a;
    if (!st.manualDelays.isEmpty() && st.manualDelays == st.autoDelays && out.contains("manual")) out["shared"] = true;
    QJsonObject state = st.toJson();
    for (const char* k : {"lastPosition", "manualDelays", "autoDelays", "viewerZoom"}) state.remove(QLatin1String(k));
    if (state.value("bookmarks").toArray().isEmpty()) state.remove(QStringLiteral("bookmarks"));
    if (state.value("loops").toArray().isEmpty()) state.remove(QStringLiteral("loops"));
    if (!state.isEmpty()) out["state"] = state;
    return out;
}

void SheetStore::applySettings(const QString& id, const QString& name, const QJsonObject& settings) {
    if (settings.isEmpty()) return;
    SheetState st = SheetState::fromJson(settings.value("state").toObject());
    st.lastPosition = 0;
    st.manualDelays.clear();
    st.autoDelays.clear();
    auto make = [&](const QJsonObject& o, const QString& mode) -> QString {
        DelayProfile p = DelayProfile::fromJson(o);
        if (p.notes.isEmpty() && p.groups.isEmpty()) return {};
        p.id = DelayStore::instance().create(QStringLiteral("%1 — %2").arg(name, mode));
        p.name = DelayStore::instance().find(p.id)->name;
        DelayStore::instance().save(p);
        return p.id;
    };
    st.manualDelays = make(settings.value("manual").toObject(), QStringLiteral("Manual"));
    st.autoDelays = settings.value("shared").toBool() ? st.manualDelays : make(settings.value("automatic").toObject(), QStringLiteral("Automatic"));
    SheetStateStore::instance().set(id, st);
}

QByteArray SheetStore::toShhhJson(const SheetEntry& e) {
    QJsonObject o{{"format", "shhh-sheet"}, {"version", 1}, {"name", e.name}, {"text", e.text},
                  {"description", e.description}, {"author", e.author}, {"tags", QJsonArray::fromStringList(e.tags)}};
    if (!e.timing.isEmpty()) o.insert("timing", e.timing);
    if (const QJsonObject settings = settingsFor(e.id); !settings.isEmpty()) o.insert("settings", settings);
    return QJsonDocument(o).toJson(QJsonDocument::Indented);
}

bool SheetStore::write(const SheetEntry& e, QString* error) const {
    QSaveFile f(pathFor(e.id));
    if (!f.open(QIODevice::WriteOnly)) { if (error) *error = f.errorString(); return false; }
    QJsonObject o{{"name", e.name}, {"text", e.text}, {"created", iso(e.created)}, {"modified", iso(e.modified)},
                  {"favorite", e.favorite}, {"description", e.description}, {"author", e.author},
                  {"tags", QJsonArray::fromStringList(e.tags)}};
    if (e.lastOpened.isValid()) o.insert("lastOpened", iso(e.lastOpened));
    if (e.imported.isValid()) o.insert("imported", iso(e.imported));
    if (!e.timing.isEmpty()) o.insert("timing", e.timing);
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    if (!f.commit()) { if (error) *error = f.errorString(); return false; }
    return true;
}

void SheetStore::commit(const SheetEntry& e) {
    if (SheetEntry* existing = findMutable(e.id)) *existing = e;
    else m_sheets.push_back(e);
    std::sort(m_sheets.begin(), m_sheets.end(), [](const SheetEntry& a, const SheetEntry& b) {
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    emit changed();
}

QString SheetStore::uniqueName(const QString& base) const {
    auto taken = [this](const QString& n) { return findByName(n) != nullptr; };
    QString name = base.simplified().isEmpty() ? QStringLiteral("Untitled sheet") : base.simplified().left(72);
    const QString stem = name;
    for (int n = 2; taken(name); ++n) name = QStringLiteral("%1 (%2)").arg(stem).arg(n);
    return name;
}

QString SheetStore::create(const QString& name, const QString& text, QString* error) {
    SheetEntry e;
    e.name = name;
    if (!checkName(e.name, error) || !checkText(text, error)) return {};
    e.id = newId();
    e.text = Notation::sanitize(text);
    e.created = e.modified = QDateTime::currentDateTime();
    if (!write(e, error)) return {};
    commit(e);
    return e.id;
}

bool SheetStore::update(const QString& id, const QString& name, const QString& text, QString* error) {
    const SheetEntry* existing = find(id);
    if (!existing) { if (error) *error = QStringLiteral("Sheet no longer exists"); return false; }
    SheetEntry e = *existing;
    e.name = name;
    if (!checkName(e.name, error) || !checkText(text, error)) return false;
    const QString clean = Notation::sanitize(text);
    if (clean == existing->text && e.name == existing->name) return true;   // nothing to write
    if (clean != existing->text) {
        // Keep the text being replaced — once per editing burst, so history stays meaningful.
        const auto history = versions(id);
        if (history.isEmpty() || history.first().savedAt.secsTo(QDateTime::currentDateTime()) >= kVersionGapSecs)
            saveVersion(id, QStringLiteral("Earlier version"));
    }
    e.text = clean;
    e.modified = QDateTime::currentDateTime();
    if (!write(e, error)) return false;
    commit(e);
    return true;
}

bool SheetStore::rename(const QString& id, const QString& name, QString* error) {
    const SheetEntry* e = find(id);
    if (!e) { if (error) *error = QStringLiteral("Sheet no longer exists"); return false; }
    return update(id, name, e->text, error);
}

bool SheetStore::remove(const QString& id) {
    if (!find(id) || !QFile::remove(pathFor(id))) return false;
    QDir(versionsDir(id)).removeRecursively();
    QFile::remove(QDir(thumbsDir()).filePath(id + QStringLiteral(".png")));
    m_editors.remove(id);
    m_sheets.erase(std::remove_if(m_sheets.begin(), m_sheets.end(), [&](const SheetEntry& s) { return s.id == id; }),
                   m_sheets.end());
    emit changed();
    return true;
}

QStringList SheetStore::removeMany(const QStringList& ids) {
    QStringList done;
    for (const QString& id : ids) {
        if (!find(id) || !QFile::remove(pathFor(id))) continue;
        QDir(versionsDir(id)).removeRecursively();
        QFile::remove(QDir(thumbsDir()).filePath(id + QStringLiteral(".png")));
        m_editors.remove(id);
        m_sheets.erase(std::remove_if(m_sheets.begin(), m_sheets.end(), [&](const SheetEntry& s) { return s.id == id; }), m_sheets.end());
        done << id;
    }
    if (!done.isEmpty()) emit changed();
    return done;
}

bool SheetStore::setFavorite(const QString& id, bool on) {
    SheetEntry* e = findMutable(id);
    if (!e) return false;
    if (e->favorite == on) return true;
    SheetEntry copy = *e;
    copy.favorite = on;
    if (!write(copy, nullptr)) return false;
    commit(copy);
    return true;
}

bool SheetStore::setTiming(const QString& id, const QJsonObject& timing) {
    const SheetEntry* existing = find(id);
    if (!existing) return false;
    SheetEntry e = *existing;
    e.timing = timing;
    if (!write(e, nullptr)) return false;
    commit(e);
    return true;
}

bool SheetStore::markImported(const QString& id) {
    const SheetEntry* existing = find(id);
    if (!existing) return false;
    SheetEntry e = *existing;
    e.imported = QDateTime::currentDateTime();
    if (!write(e, nullptr)) return false;
    commit(e);
    return true;
}

bool SheetStore::setMeta(const QString& id, const SheetMeta& meta, QString* error) {
    const SheetEntry* existing = find(id);
    if (!existing) { if (error) *error = QStringLiteral("Sheet no longer exists"); return false; }
    SheetEntry e = *existing;
    e.name = meta.name;
    if (!checkName(e.name, error)) return false;
    e.description = meta.description.trimmed().left(2000);
    e.author = meta.author.simplified().left(80);
    e.tags = cleanTags(meta.tags);
    e.modified = QDateTime::currentDateTime();
    if (!write(e, error)) return false;
    commit(e);
    return true;
}

bool SheetStore::setThumbnail(const QString& id, const QString& imagePath, QString* error) {
    const SheetEntry* existing = find(id);
    if (!existing) { if (error) *error = QStringLiteral("Sheet no longer exists"); return false; }
    QImage img(imagePath);
    if (img.isNull()) { if (error) *error = QStringLiteral("That file isn't an image shhh can read"); return false; }
    img = img.scaled(320, 320, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    // Square center crop so every thumbnail sits the same way.
    const int side = std::min(img.width(), img.height());
    img = img.copy((img.width() - side) / 2, (img.height() - side) / 2, side, side);
    const QString target = QDir(thumbsDir()).filePath(id + QStringLiteral(".png"));
    if (!img.save(target, "PNG")) { if (error) *error = QStringLiteral("Couldn't save the thumbnail"); return false; }
    SheetEntry e = *existing;
    e.thumbnail = target;
    commit(e);
    return true;
}

bool SheetStore::clearThumbnail(const QString& id) {
    const SheetEntry* existing = find(id);
    if (!existing) return false;
    QFile::remove(QDir(thumbsDir()).filePath(id + QStringLiteral(".png")));
    SheetEntry e = *existing;
    e.thumbnail.clear();
    commit(e);
    return true;
}

void SheetStore::markOpened(const QString& id) {
    const SheetEntry* existing = find(id);
    if (!existing) return;
    // Opening the same sheet again within a minute isn't worth a disk write.
    if (existing->lastOpened.isValid() && existing->lastOpened.secsTo(QDateTime::currentDateTime()) < 60) return;
    SheetEntry e = *existing;
    e.lastOpened = QDateTime::currentDateTime();
    if (write(e, nullptr)) commit(e);
}

// ---------------------------------------------------------------- versions
QVector<SheetVersion> SheetStore::versions(const QString& id) const {
    QVector<SheetVersion> out;
    const QDir dir(versionsDir(id));
    for (const QFileInfo& fi : dir.entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Name | QDir::Reversed)) {
        QFile f(fi.absoluteFilePath());
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        if (!o.value("text").isString()) continue;
        out.push_back({fi.completeBaseName(), fromIso(o.value("savedAt")), o.value("name").toString(),
                       o.value("text").toString(), o.value("label").toString()});
    }
    return out;
}

bool SheetStore::saveVersion(const QString& id, const QString& label) {
    const SheetEntry* e = find(id);
    if (!e) return false;
    QDir().mkpath(versionsDir(id));
    const QDateTime now = QDateTime::currentDateTime();
    QString stem = now.toString("yyyyMMdd-HHmmsszzz");
    while (QFile::exists(QDir(versionsDir(id)).filePath(stem + ".json"))) stem += 'x';
    QSaveFile f(QDir(versionsDir(id)).filePath(stem + ".json"));
    if (!f.open(QIODevice::WriteOnly)) return false;
    const QJsonObject o{{"name", e->name}, {"text", e->text}, {"savedAt", iso(now)}, {"label", label}};
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    if (!f.commit()) return false;
    pruneVersions(id);
    return true;
}

void SheetStore::pruneVersions(const QString& id) const {
    const QDir dir(versionsDir(id));
    const auto files = dir.entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Name | QDir::Reversed);
    for (int i = kMaxVersions; i < files.size(); ++i) QFile::remove(files[i].absoluteFilePath());
}

bool SheetStore::restoreVersion(const QString& id, const QString& versionId, QString* error) {
    const SheetEntry* existing = find(id);
    if (!existing) { if (error) *error = QStringLiteral("Sheet no longer exists"); return false; }
    SheetVersion chosen;
    bool found = false;
    for (const SheetVersion& v : versions(id))
        if (v.id == versionId) { chosen = v; found = true; break; }
    if (!found) { if (error) *error = QStringLiteral("That version no longer exists"); return false; }
    // The current text is always kept first, so restoring can be undone.
    if (!saveVersion(id, QStringLiteral("Before restoring"))) {
        if (error) *error = QStringLiteral("Couldn't keep the current version, so nothing was restored");
        return false;
    }
    SheetEntry e = *existing;
    e.text = Notation::sanitize(chosen.text);
    e.modified = QDateTime::currentDateTime();
    if (!write(e, error)) return false;
    commit(e);
    return true;
}

// ---------------------------------------------------------- import/export
bool SheetStore::isImportable(const QString& path) {
    const QString s = QFileInfo(path).suffix().toLower();
    return s == "txt" || s == "json";
}

ImportResult SheetStore::importFile(const QString& path) {
    ImportResult r;
    const QFileInfo fi(path);
    r.file = fi.fileName();
    auto fail = [&](const QString& m) { r.message = m; return r; };
    if (!fi.isFile()) return fail(QStringLiteral("File not found"));
    if (!isImportable(path)) return fail(QStringLiteral("Unsupported file type (use .txt or a shhh .json sheet)"));
    if (fi.size() == 0) return fail(QStringLiteral("The file is empty"));
    if (fi.size() > kMaxBytes * 2) return fail(QStringLiteral("The file is too large to be a sheet"));
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return fail(f.errorString());
    return importContent(f.readAll(), fi.suffix().compare("json", Qt::CaseInsensitive) == 0, fi.fileName(), fi.completeBaseName());
}

ImportResult SheetStore::importContent(const QByteArray& bytes, bool json, const QString& label, const QString& baseName) {
    ImportResult r;
    r.file = label;
    auto fail = [&](const QString& m) { r.message = m; return r; };
    if (bytes.isEmpty()) return fail(QStringLiteral("The file is empty"));
    if (bytes.size() > kMaxBytes * 2) return fail(QStringLiteral("The file is too large to be a sheet"));
    const QString base = baseName.simplified().isEmpty() ? QStringLiteral("Imported sheet") : baseName.simplified();

    SheetEntry e;
    QString text, error;
    QJsonObject settings;
    if (json) {
        QJsonParseError pe;
        const QJsonDocument doc = QJsonDocument::fromJson(bytes, &pe);
        if (pe.error != QJsonParseError::NoError) return fail(QStringLiteral("The file is damaged (%1)").arg(pe.errorString()));
        const QJsonObject o = doc.object();
        if (o.value("format").toString() != "shhh-sheet") return fail(QStringLiteral("Not a shhh sheet file"));
        if (o.value("version").toInt(0) > 1) return fail(QStringLiteral("Made by a newer shhh; update to import it"));
        if (!o.value("text").isString()) return fail(QStringLiteral("The sheet has no notation"));
        text = o.value("text").toString();
        e.name = o.value("name").toString();
        e.description = o.value("description").toString().left(2000);
        e.author = o.value("author").toString().simplified().left(80);
        QStringList tags;
        for (const QJsonValue& t : o.value("tags").toArray()) tags << t.toString();
        e.tags = cleanTags(tags);
        e.timing = o.value("timing").toObject();
        settings = o.value("settings").toObject();
    } else {
        if (bytes.size() > kMaxBytes) return fail(QStringLiteral("The file is larger than 512 KB"));
        if (!decodeText(bytes, &text, &error)) return fail(error);
        e.name = base;
    }
    if (text.trimmed().isEmpty()) return fail(QStringLiteral("The file is empty"));
    e.text = Notation::sanitize(text, &r.removed);
    const Notation::Sheet parsed = Notation::parse(e.text);
    if (parsed.events.isEmpty() && parsed.errorCount() == 0) return fail(QStringLiteral("No piano notes were found"));
    if (!checkText(e.text, &error)) return fail(error);
    if (e.name.simplified().isEmpty()) e.name = base;
    const QString wanted = e.name.simplified().left(80);
    e.name = uniqueName(wanted);
    r.renamed = e.name != wanted;
    e.id = newId();
    e.created = e.modified = e.imported = QDateTime::currentDateTime();
    if (!write(e, &error)) return fail(error);
    applySettings(e.id, e.name, settings);   // before it's announced, so it arrives complete
    commit(e);
    r.ok = true;
    r.id = e.id;
    r.name = e.name;
    QStringList notes;
    if (r.renamed) notes << QStringLiteral("saved as “%1” (that name was taken)").arg(e.name);
    if (r.removed) notes << QStringLiteral("%1 unsupported character%2 removed").arg(r.removed).arg(r.removed == 1 ? "" : "s");
    if (parsed.errorCount()) notes << QStringLiteral("%1 notation error%2 to fix").arg(parsed.errorCount()).arg(parsed.errorCount() == 1 ? "" : "s");
    r.message = notes.join(QStringLiteral(" · "));
    return r;
}

QVector<ImportResult> SheetStore::importFiles(const QStringList& paths) {
    QVector<ImportResult> out;
    for (const QString& p : paths) out << importFile(p);
    return out;
}

bool SheetStore::exportSheet(const QString& id, const QString& path, Format format, QString* error) const {
    const SheetEntry* e = find(id);
    if (!e) { if (error) *error = QStringLiteral("Sheet no longer exists"); return false; }
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) { if (error) *error = f.errorString(); return false; }
    f.write(format == Format::Shhh ? toShhhJson(*e) : e->text.toUtf8());
    if (!f.commit()) { if (error) *error = f.errorString(); return false; }
    return true;
}

bool SheetStore::readText(const QString& path, QString* name, QString* text, QString* error, int* removed) {
    auto fail = [&](const QString& m) { if (error) *error = m; return false; };
    const QFileInfo fi(path);
    if (!fi.isFile()) return fail(QStringLiteral("File not found"));
    if (fi.suffix().compare("txt", Qt::CaseInsensitive) != 0) return fail(QStringLiteral("Only .txt files can be imported"));
    if (fi.size() == 0) return fail(QStringLiteral("The file is empty"));
    if (fi.size() > kMaxBytes) return fail(QStringLiteral("The file is larger than 512 KB"));
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return fail(f.errorString());
    QString decoded, err;
    if (!decodeText(f.readAll(), &decoded, &err)) return fail(err);
    if (decoded.trimmed().isEmpty()) return fail(QStringLiteral("The file is empty"));
    int dropped = 0;
    decoded = Notation::sanitize(decoded, &dropped);
    if (decoded.trimmed().isEmpty()) return fail(QStringLiteral("The file has no piano notation in it"));
    if (removed) *removed = dropped;
    if (text) *text = decoded;
    if (name) *name = fi.completeBaseName().simplified().left(80);
    return true;
}

bool SheetStore::writeText(const QString& path, const QString& text, QString* error) {
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) { if (error) *error = f.errorString(); return false; }
    f.write(text.toUtf8());
    if (!f.commit()) { if (error) *error = f.errorString(); return false; }
    return true;
}

// ------------------------------------------------------------- edit claims
bool SheetStore::claimEdit(const QString& id, QObject* owner) {
    auto it = m_editors.find(id);
    if (it != m_editors.end() && it.value() && it.value() != owner) return false;
    m_editors.insert(id, owner);
    return true;
}

void SheetStore::releaseEdit(const QString& id, QObject* owner) {
    auto it = m_editors.find(id);
    if (it != m_editors.end() && (it.value() == owner || !it.value())) m_editors.erase(it);
}

QObject* SheetStore::editor(const QString& id) const {
    auto it = m_editors.constFind(id);
    return it == m_editors.constEnd() ? nullptr : it.value().data();
}

// ------------------------------------------------------------ the folder
bool SheetStore::changeFolder(const QString& folderIn, bool move, QString* error, int* moved) {
    auto fail = [&](const QString& m) { if (error) *error = m; return false; };
    const QString current = QDir::cleanPath(Paths::sheetsDir());
    const QString target = QDir::cleanPath(folderIn.trimmed().isEmpty() ? Paths::defaultSheetsDir() : QDir(folderIn.trimmed()).absolutePath());
    auto inside = [](const QString& a, const QString& b) {   // a is b or inside b
        return a.compare(b, Qt::CaseInsensitive) == 0 || a.startsWith(b + QLatin1Char('/'), Qt::CaseInsensitive);
    };
    if (target.compare(current, Qt::CaseInsensitive) == 0) return fail(QStringLiteral("That's the folder your sheets are in already"));
    if (move && (inside(target, current) || inside(current, target)))
        return fail(QStringLiteral("Choose a folder that isn't inside the sheets folder (or the other way around)"));
    for (auto it = m_editors.begin(); it != m_editors.end(); ++it)
        if (it.value()) return fail(QStringLiteral("A sheet is open for editing: save or close it first"));
    if (!QDir().mkpath(target)) return fail(QStringLiteral("%1 can't be made or reached").arg(QDir::toNativeSeparators(target)));
    {   // somewhere shhh can write
        QFile probe(QDir(target).filePath(QStringLiteral(".shhh-write-check")));
        if (!probe.open(QIODevice::WriteOnly)) return fail(QStringLiteral("shhh can't write in %1").arg(QDir::toNativeSeparators(target)));
        probe.close();
        probe.remove();
    }
    int count = 0;
    if (move) {
        // The sheets, their versions and their pictures (nothing else in the folder is touched).
        QStringList files;
        const QDir from(current);
        for (const QString& f : from.entryList({QStringLiteral("*.json")}, QDir::Files)) files << f;
        for (const QString& sub : {QStringLiteral("versions"), QStringLiteral("thumbs")}) {
            QDirIterator it(from.filePath(sub), QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext()) files << from.relativeFilePath(it.next());
        }
        const QDir to(target);
        auto bytes = [](const QString& path) {
            QFile f(path);
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        int clashes = 0;
        for (const QString& rel : files)
            if (QFileInfo::exists(to.filePath(rel)) && bytes(to.filePath(rel)) != bytes(from.filePath(rel))) ++clashes;
        if (clashes)
            return fail(QStringLiteral("That folder already has other files named like %1 of your sheets' files. Choose an empty folder, "
                                       "or use the sheets that are in it instead").arg(clashes));
        QStringList made;
        for (const QString& rel : files) {
            const QString dst = to.filePath(rel);
            if (QFileInfo::exists(dst)) continue;   // the very same file already there
            QDir().mkpath(QFileInfo(dst).absolutePath());
            if (!QFile::copy(from.filePath(rel), dst) || bytes(dst) != bytes(from.filePath(rel))) {
                for (const QString& m : made) QFile::remove(m);
                QFile::remove(dst);
                return fail(QStringLiteral("Copying to %1 failed; your sheets stay where they were").arg(QDir::toNativeSeparators(target)));
            }
            made << dst;
        }
        // All there: now the old copies go.
        for (const QString& rel : files) QFile::remove(from.filePath(rel));
        for (const QString& sub : {QStringLiteral("versions"), QStringLiteral("thumbs")}) {
            QDirIterator it(from.filePath(sub), QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
            QStringList dirs;
            while (it.hasNext()) dirs << it.next();
            std::sort(dirs.begin(), dirs.end(), [](const QString& a, const QString& b) { return a.size() > b.size(); });
            for (const QString& d : dirs) QDir().rmdir(d);
            QDir().rmdir(from.filePath(sub));
        }
        for (const QString& f : files) count += !f.contains(QLatin1Char('/'));
    }
    if (target.compare(QDir::cleanPath(Paths::defaultSheetsDir()), Qt::CaseInsensitive) == 0) Paths::settings().remove(QStringLiteral("sheets/folder"));
    else Paths::settings().setValue(QStringLiteral("sheets/folder"), target);
    Paths::settings().sync();
    if (moved) *moved = count;
    reload();
    return true;
}
