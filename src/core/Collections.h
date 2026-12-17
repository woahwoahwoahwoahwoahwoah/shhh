#pragma once
#include <QDateTime>
#include <QObject>
#include <QStringList>
#include <QVector>

// A named group of sheets. Collections hold sheet ids only, so one sheet can sit
// in several collections without being copied.
struct Collection {
    QString id;
    QString name;
    QStringList sheetIds;   // in the user's order
    QDateTime created;
    bool smart = false;     // computed (Favorites, Recently imported): not editable
};

// User collections (collections.json) plus two smart ones that are always up to date.
class CollectionStore : public QObject {
    Q_OBJECT
public:
    static CollectionStore& instance();
    static constexpr const char* kFavorites = "smart:favorites";
    static constexpr const char* kRecentImports = "smart:imported";
    static constexpr int kRecentImportDays = 14;

    // Smart collections first, then the user's in their chosen order.
    QVector<Collection> all() const;
    const QVector<Collection>& userCollections() const { return m_items; }
    Collection find(const QString& id) const;           // id empty if not found
    QVector<Collection> containing(const QString& sheetId) const;   // user collections only

    QString create(const QString& name, QString* error = nullptr);
    bool rename(const QString& id, const QString& name, QString* error = nullptr);
    bool remove(const QString& id);
    bool move(const QString& id, int newIndex);          // reorder (index among user collections)
    bool addSheet(const QString& id, const QString& sheetId);
    bool removeSheet(const QString& id, const QString& sheetId);
    bool contains(const QString& id, const QString& sheetId) const;
    QString uniqueName(const QString& base) const;

    void reload();

signals:
    void changed();

private:
    CollectionStore();
    bool save();
    void prune();            // drop ids of sheets that no longer exist
    QVector<Collection> m_items;
};
