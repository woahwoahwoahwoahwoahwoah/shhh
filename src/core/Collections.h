#pragma once
#include <QDateTime>
#include <QObject>
#include <QStringList>
#include <QVector>

struct Collection {
    QString id;
    QString name;
    QStringList sheetIds;
    QDateTime created;
    bool smart = false;
};

class CollectionStore : public QObject {
    Q_OBJECT
public:
    static CollectionStore& instance();
    static constexpr const char* kFavorites = "smart:favorites";
    static constexpr const char* kRecentImports = "smart:imported";
    static constexpr int kRecentImportDays = 14;
    QDateTime recentImportsSince() const;
    int clearRecentImports();

    QVector<Collection> all() const;
    const QVector<Collection>& userCollections() const { return m_items; }
    Collection find(const QString& id) const;
    QVector<Collection> containing(const QString& sheetId) const;

    QString create(const QString& name, QString* error = nullptr);
    bool rename(const QString& id, const QString& name, QString* error = nullptr);
    bool remove(const QString& id);
    bool move(const QString& id, int newIndex);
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
    void prune();
    QVector<Collection> m_items;
};
