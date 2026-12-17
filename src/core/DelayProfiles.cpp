#include "DelayProfiles.h"
#include "Paths.h"
#include "SheetStore.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QUuid>
#include <algorithm>

namespace {
QString path(const char* name) { return QDir(Paths::dataDir()).filePath(QString::fromLatin1(name)); }

bool writeJson(const QString& file, const QJsonObject& o) {
    QSaveFile f(file);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
    return f.commit();
}

QJsonObject readJson(const QString& file) {
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}
} // namespace

// ------------------------------------------------------------ NoteOverride
bool NoteOverride::isEmpty() const {
    return gapMode == Gap::Inherit && minMs < 0 && maxMs < 0 && variationMs < 0 && pressMs < 0 && rollMs < 0 && runMs < 0 &&
           holdMs < 0 && strikes < 0 && speedPercent < 0 && group.isEmpty();
}

QJsonObject NoteOverride::toJson() const {
    QJsonObject o;
    if (gapMode != Gap::Inherit) { o["gapMode"] = gapMode == Gap::Fixed ? "fixed" : "offset"; o["gapMs"] = gapMs; }
    if (minMs >= 0) o["minMs"] = minMs;
    if (maxMs >= 0) o["maxMs"] = maxMs;
    if (variationMs >= 0) o["variationMs"] = variationMs;
    if (pressMs >= 0) o["pressMs"] = pressMs;
    if (rollMs >= 0) o["rollMs"] = rollMs;
    if (runMs >= 0) o["runMs"] = runMs;
    if (holdMs >= 0) o["holdMs"] = holdMs;
    if (strikes >= 1) o["strikes"] = strikes;
    if (speedPercent > 0) o["speed"] = speedPercent;
    if (!group.isEmpty()) o["group"] = group;
    return o;
}

NoteOverride NoteOverride::fromJson(const QJsonObject& o) {
    NoteOverride n;
    const QString mode = o.value("gapMode").toString();
    n.gapMode = mode == "fixed" ? Gap::Fixed : mode == "offset" ? Gap::Offset : Gap::Inherit;
    n.gapMs = std::clamp(o.value("gapMs").toInt(), -10000, 60000);
    auto opt = [&](const char* k, int max) { return o.contains(QLatin1String(k)) ? std::clamp(o.value(QLatin1String(k)).toInt(), 0, max) : -1; };
    n.minMs = opt("minMs", 60000);
    n.maxMs = opt("maxMs", 60000);
    n.variationMs = opt("variationMs", 1000);
    n.pressMs = opt("pressMs", 10000);
    n.rollMs = opt("rollMs", 2000);
    n.runMs = opt("runMs", 5000);
    n.holdMs = o.contains(QLatin1String("holdMs")) ? std::clamp(o.value(QLatin1String("holdMs")).toInt(), 5, 5000) : -1;
    n.strikes = o.contains(QLatin1String("strikes")) ? std::clamp(o.value(QLatin1String("strikes")).toInt(), 1, 10) : -1;
    n.speedPercent = o.contains(QLatin1String("speed")) ? std::clamp(o.value(QLatin1String("speed")).toInt(), 10, 1000) : -1;
    n.group = o.value("group").toString().simplified().left(40);
    return n;
}

// ------------------------------------------------------------ DelayProfile
QJsonObject DelayProfile::toJson() const {
    QJsonObject notesJson, groupsJson;
    for (auto it = notes.begin(); it != notes.end(); ++it) if (!it.value().isEmpty()) notesJson[it.key()] = it.value().toJson();
    for (auto it = groups.begin(); it != groups.end(); ++it) groupsJson[it.key()] = it.value().settings.toJson();
    return {{"id", id}, {"name", name}, {"notes", notesJson}, {"groups", groupsJson},
            {"modified", modified.toString(Qt::ISODate)}};
}

DelayProfile DelayProfile::fromJson(const QJsonObject& o) {
    DelayProfile p;
    p.id = o.value("id").toString();
    p.name = o.value("name").toString().simplified().left(60);
    p.modified = QDateTime::fromString(o.value("modified").toString(), Qt::ISODate);
    const QJsonObject n = o.value("notes").toObject(), g = o.value("groups").toObject();
    for (auto it = n.begin(); it != n.end(); ++it) {
        if (it.key().size() > 200) continue;
        const NoteOverride ov = NoteOverride::fromJson(it.value().toObject());
        if (!ov.isEmpty()) p.notes.insert(it.key(), ov);
    }
    for (auto it = g.begin(); it != g.end(); ++it) {
        const QString name = it.key().simplified().left(40);
        if (name.isEmpty()) continue;
        DelayGroup grp{name, NoteOverride::fromJson(it.value().toObject())};
        grp.settings.group.clear();
        p.groups.insert(name, grp);
    }
    return p;
}

NoteOverride DelayProfile::effective(const QString& noteId, bool* fromGroup) const {
    const NoteOverride own = notes.value(noteId);
    if (fromGroup) *fromGroup = false;
    if (own.group.isEmpty() || !groups.contains(own.group)) return own;
    // Group settings fill in whatever the note leaves to inherit.
    NoteOverride r = groups.value(own.group).settings;
    bool used = false;
    auto take = [&](int& mine, int theirs) { if (mine < 0 && theirs >= 0) { mine = theirs; used = true; } };
    NoteOverride out = own;
    if (out.gapMode == NoteOverride::Gap::Inherit && r.gapMode != NoteOverride::Gap::Inherit) {
        out.gapMode = r.gapMode;
        out.gapMs = r.gapMs;
        used = true;
    }
    take(out.minMs, r.minMs);
    take(out.maxMs, r.maxMs);
    take(out.variationMs, r.variationMs);
    take(out.pressMs, r.pressMs);
    take(out.rollMs, r.rollMs);
    take(out.runMs, r.runMs);
    take(out.holdMs, r.holdMs);
    take(out.strikes, r.strikes);
    take(out.speedPercent, r.speedPercent);
    if (fromGroup) *fromGroup = used;
    return out;
}

// -------------------------------------------------------------- DelayStore
DelayStore& DelayStore::instance() {
    static DelayStore s;
    return s;
}

DelayStore::DelayStore() { reload(); }

void DelayStore::reload() {
    m_items.clear();
    const QJsonObject root = readJson(path("delays.json"));
    for (const QJsonValue& v : root.value("profiles").toArray()) {
        DelayProfile p = DelayProfile::fromJson(v.toObject());
        if (!p.id.isEmpty() && !p.name.isEmpty()) m_items << p;
    }
    emit changed();
}

bool DelayStore::write() const {
    QJsonArray arr;
    for (const auto& p : m_items) arr.append(p.toJson());
    return writeJson(path("delays.json"), {{"format", "shhh-delay-store"}, {"version", kVersion}, {"profiles", arr}});
}

const DelayProfile* DelayStore::find(const QString& id) const {
    for (const auto& p : m_items) if (p.id == id) return &p;
    return nullptr;
}

QString DelayStore::uniqueName(const QString& base) const {
    auto taken = [this](const QString& n) {
        return std::any_of(m_items.begin(), m_items.end(), [&](const auto& p) { return p.name.compare(n, Qt::CaseInsensitive) == 0; });
    };
    const QString stem = base.simplified().isEmpty() ? QStringLiteral("Note delays") : base.simplified().left(50);
    QString name = stem;
    for (int n = 2; taken(name); ++n) name = QStringLiteral("%1 %2").arg(stem).arg(n);
    return name;
}

QString DelayStore::create(const QString& name) {
    DelayProfile p;
    p.id = QStringLiteral("delays-") + QUuid::createUuid().toString(QUuid::Id128).left(10);
    p.name = uniqueName(name);
    p.modified = QDateTime::currentDateTime();
    m_items << p;
    write();
    emit changed();
    return p.id;
}

bool DelayStore::save(const DelayProfile& profile) {
    for (auto& p : m_items) {
        if (p.id != profile.id) continue;
        p = profile;
        p.modified = QDateTime::currentDateTime();
        for (auto it = p.notes.begin(); it != p.notes.end();) it = it.value().isEmpty() ? p.notes.erase(it) : std::next(it);
        write();
        emit changed();
        return true;
    }
    return false;
}

QString DelayStore::duplicate(const QString& id, const QString& name) {
    const DelayProfile* src = find(id);
    if (!src) return {};
    DelayProfile p = *src;
    p.id = QStringLiteral("delays-") + QUuid::createUuid().toString(QUuid::Id128).left(10);
    p.name = uniqueName(name.isEmpty() ? src->name + QStringLiteral(" copy") : name);
    p.modified = QDateTime::currentDateTime();
    m_items << p;
    write();
    emit changed();
    return p.id;
}

bool DelayStore::rename(const QString& id, const QString& name, QString* error) {
    const QString clean = name.simplified().left(60);
    if (clean.isEmpty()) { if (error) *error = QStringLiteral("Give the profile a name"); return false; }
    for (const auto& p : m_items)
        if (p.id != id && p.name.compare(clean, Qt::CaseInsensitive) == 0) {
            if (error) *error = QStringLiteral("There's already a profile called “%1”").arg(clean);
            return false;
        }
    for (auto& p : m_items) {
        if (p.id != id) continue;
        p.name = clean;
        write();
        emit changed();
        return true;
    }
    return false;
}

bool DelayStore::remove(const QString& id) {
    const auto before = m_items.size();
    m_items.erase(std::remove_if(m_items.begin(), m_items.end(), [&](const auto& p) { return p.id == id; }), m_items.end());
    if (m_items.size() == before) return false;
    write();
    emit changed();
    return true;
}

int DelayStore::matching(const DelayProfile& p, const QStringList& noteIds) {
    int n = 0;
    for (auto it = p.notes.begin(); it != p.notes.end(); ++it) n += noteIds.contains(it.key());
    return n;
}

bool DelayStore::exportProfile(const QString& id, const QString& file, QString* error) const {
    const DelayProfile* p = find(id);
    if (!p) { if (error) *error = QStringLiteral("Profile not found"); return false; }
    QJsonObject o{{"format", "shhh-delays"}, {"version", kVersion}, {"profile", p->toJson()}};
    if (!writeJson(file, o)) { if (error) *error = QStringLiteral("Couldn't write the file"); return false; }
    return true;
}

QString DelayStore::importProfile(const QString& file, QString* error) {
    QFile f(file);
    if (f.size() > 8 * 1024 * 1024 || !f.open(QIODevice::ReadOnly)) { if (error) *error = QStringLiteral("The file couldn't be read"); return {}; }
    QJsonParseError pe{};
    const QJsonObject o = QJsonDocument::fromJson(f.readAll(), &pe).object();
    if (pe.error != QJsonParseError::NoError || o.value("format").toString() != "shhh-delays") {
        if (error) *error = QStringLiteral("This isn't a shhh delay profile");
        return {};
    }
    if (o.value("version").toInt() > kVersion) { if (error) *error = QStringLiteral("Made by a newer shhh"); return {}; }
    DelayProfile p = DelayProfile::fromJson(o.value("profile").toObject());
    p.id = QStringLiteral("delays-") + QUuid::createUuid().toString(QUuid::Id128).left(10);
    p.name = uniqueName(p.name.isEmpty() ? QStringLiteral("Imported delays") : p.name);
    p.modified = QDateTime::currentDateTime();
    m_items << p;
    write();
    emit changed();
    return p.id;
}

// --------------------------------------------------------- SheetStateStore
SheetStateStore& SheetStateStore::instance() {
    static SheetStateStore s;
    return s;
}

SheetStateStore::SheetStateStore() {
    reload();
    // A deleted sheet's state goes with it.
    connect(&SheetStore::instance(), &SheetStore::changed, this, [this] {
        bool dirty = false;
        for (auto it = m_states.begin(); it != m_states.end();) {
            if (!SheetStore::instance().find(it.key())) { it = m_states.erase(it); dirty = true; }
            else ++it;
        }
        if (dirty) write();
    });
}

SheetState SheetState::fromJson(const QJsonObject& o) {
    SheetState s;
    for (const QJsonValue& b : o.value("bookmarks").toArray()) {
        const QJsonObject bo = b.toObject();
        s.bookmarks.push_back({bo.value("id").toString(), bo.value("name").toString().left(60), bo.value("noteId").toString(),
                               std::max(0, bo.value("index").toInt())});
    }
    for (const QJsonValue& l : o.value("loops").toArray()) {
        const QJsonObject lo = l.toObject();
        s.loops.push_back({lo.value("name").toString().left(60), std::max(0, lo.value("first").toInt()),
                           std::max(0, lo.value("last").toInt()), std::clamp(lo.value("count").toInt(), 0, 999)});
    }
    s.lastPosition = std::max(0, o.value("lastPosition").toInt());
    s.manualDelays = o.value("manualDelays").toString();
    s.autoDelays = o.value("autoDelays").toString();
    s.viewerZoom = std::clamp(o.value("viewerZoom").toDouble(1.0), 0.1, 20.0);
    for (const QJsonValue& l : o.value("labels").toArray()) {
        const QJsonObject lo = l.toObject();
        NoteLabel nl{lo.value("noteId").toString(), lo.value("endNoteId").toString(), lo.value("text").toString().simplified().left(60),
                     std::max(0, lo.value("index").toInt()), lo.value("endIndex").toInt(-1), {}, {}, {}};
        nl.kind = lo.value("kind").toString();
        if (!NoteLabel::kinds().contains(nl.kind)) nl.kind.clear();
        nl.manualHumanizer = lo.value("manualHumanizer").toString();
        nl.autoHumanizer = lo.value("autoHumanizer").toString();
        if (!nl.noteId.isEmpty() && !nl.text.isEmpty()) s.labels.push_back(nl);
    }
    s.config = o.value("config").toObject();
    return s;
}

QJsonObject SheetState::toJson() const {
    const SheetState& s = *this;
    QJsonArray bookmarks, loops, labels;
    for (const auto& l : s.labels) {
        QJsonObject lo{{"noteId", l.noteId}, {"text", l.text}, {"index", l.index}};
        if (!l.endNoteId.isEmpty()) { lo["endNoteId"] = l.endNoteId; lo["endIndex"] = l.endIndex; }
        if (!l.kind.isEmpty()) lo["kind"] = l.kind;
        if (!l.manualHumanizer.isEmpty()) lo["manualHumanizer"] = l.manualHumanizer;
        if (!l.autoHumanizer.isEmpty()) lo["autoHumanizer"] = l.autoHumanizer;
        labels.append(lo);
    }
    for (const auto& b : s.bookmarks) bookmarks.append(QJsonObject{{"id", b.id}, {"name", b.name}, {"noteId", b.noteId}, {"index", b.index}});
    for (const auto& l : s.loops) loops.append(QJsonObject{{"name", l.name}, {"first", l.first}, {"last", l.last}, {"count", l.count}});
    QJsonObject o{{"bookmarks", bookmarks}, {"loops", loops}, {"lastPosition", s.lastPosition},
                  {"manualDelays", s.manualDelays}, {"autoDelays", s.autoDelays}, {"viewerZoom", s.viewerZoom}};
    if (!labels.isEmpty()) o["labels"] = labels;
    if (!s.config.isEmpty()) o["config"] = s.config;
    return o;
}

void SheetStateStore::reload() {
    m_states.clear();
    const QJsonObject sheets = readJson(path("sheetstate.json")).value("sheets").toObject();
    for (auto it = sheets.begin(); it != sheets.end(); ++it) m_states.insert(it.key(), SheetState::fromJson(it.value().toObject()));
}

bool SheetStateStore::write() const {
    QJsonObject sheets;
    for (auto it = m_states.begin(); it != m_states.end(); ++it) sheets[it.key()] = it.value().toJson();
    return writeJson(path("sheetstate.json"), {{"format", "shhh-sheet-state"}, {"version", kVersion}, {"sheets", sheets}});
}

void SheetStateStore::set(const QString& sheetId, const SheetState& s) {
    if (sheetId.isEmpty()) return;
    m_states.insert(sheetId, s);
    write();
    emit changed(sheetId);
}

void SheetStateStore::forget(const QString& sheetId) {
    if (m_states.remove(sheetId)) { write(); emit changed(sheetId); }
}
