#include "Collections.h"
#include "Paths.h"
#include "SheetStore.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QUuid>
#include <numeric>
#include <algorithm>

namespace {
QString filePath() { return QDir(Paths::dataDir()).filePath(QStringLiteral("collections.json")); }
}

CollectionStore& CollectionStore::instance() {
    static CollectionStore s;
    return s;
}

CollectionStore::CollectionStore() {
    reload();
    connect(&SheetStore::instance(), &SheetStore::changed, this, [this] {
        const int before = int(std::accumulate(m_items.begin(), m_items.end(), qsizetype(0),
                                               [](qsizetype n, const Collection& c) { return n + c.sheetIds.size(); }));
        prune();
        const int after = int(std::accumulate(m_items.begin(), m_items.end(), qsizetype(0),
                                              [](qsizetype n, const Collection& c) { return n + c.sheetIds.size(); }));
        if (after != before) save();
        emit changed();
    });
}

void CollectionStore::reload() {
    m_items.clear();
    QFile f(filePath());
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonArray arr = QJsonDocument::fromJson(f.readAll()).array();
        for (const QJsonValue& v : arr) {
            const QJsonObject o = v.toObject();
            Collection c;
            c.id = o.value("id").toString();
            c.name = o.value("name").toString().simplified().left(60);
            c.created = QDateTime::fromString(o.value("created").toString(), Qt::ISODate);
            for (const QJsonValue& s : o.value("sheets").toArray())
                if (!c.sheetIds.contains(s.toString())) c.sheetIds << s.toString();
            if (!c.id.isEmpty() && !c.name.isEmpty()) m_items << c;
        }
    }
    prune();
    emit changed();
}

void CollectionStore::prune() {
    const auto& store = SheetStore::instance();
    for (Collection& c : m_items)
        c.sheetIds.erase(std::remove_if(c.sheetIds.begin(), c.sheetIds.end(),
                                        [&](const QString& id) { return !store.find(id); }), c.sheetIds.end());
}

bool CollectionStore::save() {
    QJsonArray arr;
    for (const Collection& c : m_items)
        arr.append(QJsonObject{{"id", c.id}, {"name", c.name}, {"created", c.created.toString(Qt::ISODate)},
                               {"sheets", QJsonArray::fromStringList(c.sheetIds)}});
    QSaveFile f(filePath());
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(arr).toJson(QJsonDocument::Indented));
    return f.commit();
}

namespace { constexpr const char* kImportsCleared = "collections/importsClearedAt"; }

QDateTime CollectionStore::recentImportsSince() const {
    const QDateTime window = QDateTime::currentDateTime().addDays(-kRecentImportDays);
    const QDateTime cleared = QDateTime::fromString(Paths::settings().value(kImportsCleared).toString(), Qt::ISODateWithMs);
    return cleared.isValid() ? std::max(window, cleared) : window;
}

int CollectionStore::clearRecentImports() {
    const int cleared = int(find(kRecentImports).sheetIds.size());
    Paths::settings().setValue(kImportsCleared, QDateTime::currentDateTime().toString(Qt::ISODateWithMs));
    emit changed();
    return cleared;
}

QVector<Collection> CollectionStore::all() const {
    QVector<Collection> out;
    const auto& sheets = SheetStore::instance().all();
    Collection fav{kFavorites, QStringLiteral("Favorites"), {}, {}, true};
    Collection imported{kRecentImports, QStringLiteral("Recently imported"), {}, {}, true};
    const QDateTime since = recentImportsSince();
    for (const SheetEntry& s : sheets) {
        if (s.favorite) fav.sheetIds << s.id;
        if (s.imported.isValid() && s.imported > since) imported.sheetIds << s.id;
    }
    out << fav << imported << m_items;
    return out;
}

Collection CollectionStore::find(const QString& id) const {
    for (const Collection& c : all())
        if (c.id == id) return c;
    return {};
}

QVector<Collection> CollectionStore::containing(const QString& sheetId) const {
    QVector<Collection> out;
    for (const Collection& c : m_items)
        if (c.sheetIds.contains(sheetId)) out << c;
    return out;
}

QString CollectionStore::uniqueName(const QString& base) const {
    auto taken = [this](const QString& n) {
        return std::any_of(m_items.begin(), m_items.end(), [&](const Collection& c) { return c.name.compare(n, Qt::CaseInsensitive) == 0; })
            || n.compare("Favorites", Qt::CaseInsensitive) == 0 || n.compare("Recently imported", Qt::CaseInsensitive) == 0;
    };
    const QString stem = base.simplified().isEmpty() ? QStringLiteral("New collection") : base.simplified().left(52);
    QString name = stem;
    for (int n = 2; taken(name); ++n) name = QStringLiteral("%1 (%2)").arg(stem).arg(n);
    return name;
}

QString CollectionStore::create(const QString& name, QString* error) {
    const QString clean = name.simplified();
    if (clean.isEmpty()) { if (error) *error = QStringLiteral("Give the collection a name"); return {}; }
    Collection c;
    c.id = QUuid::createUuid().toString(QUuid::Id128).left(10);
    c.name = uniqueName(clean);
    c.created = QDateTime::currentDateTime();
    m_items << c;
    if (!save()) { m_items.removeLast(); if (error) *error = QStringLiteral("Couldn't save collections"); return {}; }
    emit changed();
    return c.id;
}

bool CollectionStore::rename(const QString& id, const QString& name, QString* error) {
    const QString clean = name.simplified().left(60);
    if (clean.isEmpty()) { if (error) *error = QStringLiteral("Give the collection a name"); return false; }
    for (Collection& c : m_items) {
        if (c.id != id) continue;
        if (c.name == clean) return true;
        for (const Collection& other : m_items)
            if (other.id != id && other.name.compare(clean, Qt::CaseInsensitive) == 0) {
                if (error) *error = QStringLiteral("There's already a collection called “%1”").arg(clean);
                return false;
            }
        c.name = clean;
        save();
        emit changed();
        return true;
    }
    if (error) *error = QStringLiteral("Smart collections can't be renamed");
    return false;
}

bool CollectionStore::remove(const QString& id) {
    const auto before = m_items.size();
    m_items.erase(std::remove_if(m_items.begin(), m_items.end(), [&](const Collection& c) { return c.id == id; }), m_items.end());
    if (m_items.size() == before) return false;
    save();
    emit changed();
    return true;
}

bool CollectionStore::move(const QString& id, int newIndex) {
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items[i].id != id) continue;
        newIndex = std::clamp(newIndex, 0, int(m_items.size()) - 1);
        if (newIndex == i) return true;
        m_items.move(i, newIndex);
        save();
        emit changed();
        return true;
    }
    return false;
}

bool CollectionStore::addSheet(const QString& id, const QString& sheetId) {
    if (!SheetStore::instance().find(sheetId)) return false;
    if (id == kFavorites) return SheetStore::instance().setFavorite(sheetId, true);
    for (Collection& c : m_items) {
        if (c.id != id) continue;
        if (c.sheetIds.contains(sheetId)) return true;
        c.sheetIds << sheetId;
        save();
        emit changed();
        return true;
    }
    return false;
}

bool CollectionStore::removeSheet(const QString& id, const QString& sheetId) {
    if (id == kFavorites) return SheetStore::instance().setFavorite(sheetId, false);
    for (Collection& c : m_items) {
        if (c.id != id) continue;
        if (!c.sheetIds.removeOne(sheetId)) return false;
        save();
        emit changed();
        return true;
    }
    return false;
}

bool CollectionStore::contains(const QString& id, const QString& sheetId) const {
    return find(id).sheetIds.contains(sheetId);
}
