#pragma once
#include <QDate>
#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QVector>

// The Sheet Library: ready-made sheets to discover, kept apart from your own sheets and
// collections. It's built from packs — versioned JSON files — so it grows by adding packs
// rather than by changing shhh:
//
//   {"format": "shhh-library", "version": 1, "id": "my-pack", "name": "My pack",
//    "author": "…", "description": "…",
//    "sheets": [{"id": "ode", "title": "Ode to Joy", "composer": "Ludwig van Beethoven",
//                "category": "Classical", "genre": "Symphony", "difficulty": "Beginner",
//                "added": "2026-12-01", "popularity": 90, "tags": ["…"],
//                "license": "Public domain", "notation": "u u i o | …"}]}
//
// One pack is built in (public-domain and traditional pieces, and originals); more are
// added from files (Library → Add pack) and kept in %LOCALAPPDATA%\shhh\library\. Every
// sheet is checked with the sheet parser before it's shown: sheets with notation errors,
// no notes or missing titles are left out and reported with their pack.
struct CatalogSheet {
    QString id;                 // "<pack id>/<sheet id>"
    QString title, composer, category, genre, difficulty, description, license;
    QStringList tags;
    QString notation;
    QDate added;
    int popularity = 0;         // 0–100, from the pack
    QString packId, packName;
    // Worked out from the notation:
    int notes = 0, keys = 0;
    qint64 durationMs = 0;      // as the default Automatic Humanizer plays it
    int level = 0;              // 0 Beginner … 3 Advanced
};

struct CatalogPack {
    QString id, name, author, description, path;
    int version = 1;
    bool builtin = false;
    int sheets = 0;
    QStringList problems;       // sheets that were left out, and why
};

class SheetCatalog : public QObject {
    Q_OBJECT
public:
    static SheetCatalog& instance();
    static constexpr int kVersion = 1;
    static QStringList categories();     // Classical, Video Game Music, Anime, Pop, Other
    static QStringList levels();          // Beginner, Easy, Intermediate, Advanced
    static QString builtinPackJson();

    const QVector<CatalogSheet>& sheets() const { return m_sheets; }
    const QVector<CatalogPack>& packs() const { return m_packs; }
    const CatalogSheet* find(const QString& id) const;
    bool isPopular(const CatalogSheet& s) const;      // among the most played of the library
    bool isRecent(const CatalogSheet& s) const;       // added lately

    // Reads a pack; sheets that don't pass are left out and listed in pack->problems.
    static bool parsePack(const QJsonObject& root, bool builtin, CatalogPack* pack, QVector<CatalogSheet>* sheets, QString* error);
    QString importPack(const QString& path, QString* error = nullptr);   // returns the pack id
    bool removePack(const QString& packId);
    void reload();

    // Your library: a catalog sheet becomes one of your sheets (title, composer as author, tags).
    QString addToMySheets(const QString& catalogId, QString* error = nullptr);
    QString mySheetFor(const QString& catalogId) const;   // the sheet it became, if it's in your library

signals:
    void changed();

private:
    SheetCatalog();
    QString folder() const;
    QVector<CatalogSheet> m_sheets;
    QVector<CatalogPack> m_packs;
};
