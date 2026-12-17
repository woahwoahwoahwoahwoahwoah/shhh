#pragma once
#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QVector>

struct SheetEntry {
    QString id;
    QString name;
    QString text;
    QDateTime created;
    QDateTime modified;
    QDateTime lastOpened;      // loaded into the Autoplayer or opened in the library (invalid = never)
    QDateTime imported;        // set when the sheet came from a file (invalid = made in shhh)
    QString description;
    QString author;
    QStringList tags;
    bool favorite = false;
    QString thumbnail;         // absolute path to a PNG, or empty
    // Timing that came with the sheet (an imported MIDI file): note onsets, durations and
    // velocities, tied to this exact notation by a hash. Humanizing never changes it.
    QJsonObject timing;
};

// Editable details that aren't the notation itself.
struct SheetMeta {
    QString name;
    QString description;
    QString author;
    QStringList tags;
};

struct SheetVersion {
    QString id;          // file stem, sortable by time
    QDateTime savedAt;
    QString name;
    QString text;
    QString label;       // why it was kept, e.g. "Before restoring"
};

struct ImportResult {
    QString file;        // file name
    bool ok = false;
    QString id;          // new sheet
    QString name;        // final (unique) name
    QString message;     // error, or a note such as "renamed" / characters removed
    int removed = 0;     // unsupported characters dropped
    bool renamed = false;
};

// Local sheet library: one JSON file per sheet in %LOCALAPPDATA%\shhh\sheets,
// older versions in sheets\versions\<id>\, thumbnails in sheets\thumbs\.
// Every page reads sheets from here; changes are announced through changed().
class SheetStore : public QObject {
    Q_OBJECT
public:
    enum class Format { Text, Shhh };   // export / import formats (.txt, .json)

    static SheetStore& instance();
    static constexpr qint64 kMaxBytes = 512 * 1024;
    static constexpr int kMaxVersions = 30;
    static constexpr int kVersionGapSecs = 120;   // edits closer together share one snapshot

    const QVector<SheetEntry>& all() const { return m_sheets; }
    const SheetEntry* find(const QString& id) const;
    const SheetEntry* findByName(const QString& name) const;

    // Creates a sheet and returns its id (empty on failure). Text is cleaned of unsupported characters.
    QString create(const QString& name, const QString& text, QString* error = nullptr);
    // Saves notation. When the text changes, the previous text is kept as a version
    // (at most one snapshot per kVersionGapSecs, so auto-save doesn't flood history).
    bool update(const QString& id, const QString& name, const QString& text, QString* error = nullptr);
    bool rename(const QString& id, const QString& name, QString* error = nullptr);
    bool remove(const QString& id);
    // Deletes several at once (one change for the library); returns the ids that were deleted.
    QStringList removeMany(const QStringList& ids);
    QString uniqueName(const QString& base) const;

    bool setFavorite(const QString& id, bool on);
    bool setTiming(const QString& id, const QJsonObject& timing);
    bool markImported(const QString& id);       // counts as imported now (Recently imported)
    bool setMeta(const QString& id, const SheetMeta& meta, QString* error = nullptr);
    bool setThumbnail(const QString& id, const QString& imagePath, QString* error = nullptr);
    bool clearThumbnail(const QString& id);
    void markOpened(const QString& id);

    // Version history.
    QVector<SheetVersion> versions(const QString& id) const;           // newest first
    bool saveVersion(const QString& id, const QString& label);
    // Restores a version. The current text is kept as a version first, so nothing is lost.
    bool restoreVersion(const QString& id, const QString& versionId, QString* error = nullptr);

    // Import / export. Imports never replace an existing sheet: names are made unique.
    ImportResult importFile(const QString& path);
    // The same from content in hand (text dropped onto shhh): a shhh .json sheet's (json) or a
    // text sheet's bytes. `label` names where it came from in the result; `baseName` is the name
    // a text sheet (or a .json one without its own) gets.
    ImportResult importContent(const QByteArray& bytes, bool json, const QString& label, const QString& baseName);
    QVector<ImportResult> importFiles(const QStringList& paths);
    static bool isImportable(const QString& path);
    bool exportSheet(const QString& id, const QString& path, Format format, QString* error = nullptr) const;
    static QByteArray toShhhJson(const SheetEntry& e);   // includes settingsFor(e.id)
    // A sheet's note settings, sections, bookmarks, loops and configuration, as a .json sheet holds them.
    static QJsonObject settingsFor(const QString& id);
    static void applySettings(const QString& id, const QString& name, const QJsonObject& settings);

    // Reads and validates a .txt file and removes unsupported characters (`removed`
    // reports how many). Does not save anything.
    static bool readText(const QString& path, QString* name, QString* text, QString* error, int* removed = nullptr);
    static bool writeText(const QString& path, const QString& text, QString* error);

    // One editor at a time per sheet (main window, sheet windows): others open read-only.
    bool claimEdit(const QString& id, QObject* owner);
    void releaseEdit(const QString& id, QObject* owner);
    QObject* editor(const QString& id) const;

    void reload();
    // Your sheets in another folder. `move`: every sheet (its versions and picture too) is copied
    // there and checked, and only then removed from where it was; otherwise shhh uses the sheets
    // already in `folder` and leaves the old ones where they are. Empty `folder`: back to the
    // default (in the data folder). False (and `error`) when it can't be done: nothing changed.
    bool changeFolder(const QString& folder, bool move, QString* error = nullptr, int* moved = nullptr);

    // Sheets that were cleaned of unsupported characters while loading
    // (written back to disk). The UI shows them once and clears the list.
    QStringList takeCleanedOnLoad() { QStringList l = m_cleaned; m_cleaned.clear(); return l; }

signals:
    void changed();

private:
    SheetStore();
    bool write(const SheetEntry& e, QString* error) const;
    QString pathFor(const QString& id) const;
    QString versionsDir(const QString& id) const;
    SheetEntry* findMutable(const QString& id);
    void commit(const SheetEntry& e);   // replace in memory, keep order, announce
    void pruneVersions(const QString& id) const;
    QVector<SheetEntry> m_sheets;
    QStringList m_cleaned;
    QHash<QString, QPointer<QObject>> m_editors;
};
