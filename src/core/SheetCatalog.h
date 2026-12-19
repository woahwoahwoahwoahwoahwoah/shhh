#pragma once
#include <QDate>
#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QVector>

struct CatalogSheet {
    QString id;
    QString title, composer, category, genre, difficulty, description, license;
    QStringList tags;
    QString notation;
    QDate added;
    int popularity = 0;
    QString packId, packName;
    int notes = 0, keys = 0;
    qint64 durationMs = 0;
    int level = 0;
};

struct CatalogPack {
    QString id, name, author, description, path;
    int version = 1;
    bool builtin = false;
    int sheets = 0;
    QStringList problems;
};

class SheetCatalog : public QObject {
    Q_OBJECT
public:
    static SheetCatalog& instance();
    static constexpr int kVersion = 1;
    static QStringList categories();
    static QStringList levels();
    static QString builtinPackJson();

    const QVector<CatalogSheet>& sheets() const { return m_sheets; }
    const QVector<CatalogPack>& packs() const { return m_packs; }
    const CatalogSheet* find(const QString& id) const;
    bool isPopular(const CatalogSheet& s) const;
    bool isRecent(const CatalogSheet& s) const;

    static bool parsePack(const QJsonObject& root, bool builtin, CatalogPack* pack, QVector<CatalogSheet>* sheets, QString* error);
    QString importPack(const QString& path, QString* error = nullptr);
    bool removePack(const QString& packId);
    void reload();

    QString addToMySheets(const QString& catalogId, QString* error = nullptr);
    QString mySheetFor(const QString& catalogId) const;

signals:
    void changed();

private:
    SheetCatalog();
    QString folder() const;
    QVector<CatalogSheet> m_sheets;
    QVector<CatalogPack> m_packs;
};
