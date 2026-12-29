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
    QDateTime lastOpened;
    QDateTime imported;
    QString description;
    QString author;
    QStringList tags;
    bool favorite = false;
    bool keys88 = false;
    QString thumbnail;
    QJsonObject timing;
};

struct SheetMeta {
    QString name;
    QString description;
    QString author;
    QStringList tags;
};

struct SheetVersion {
    QString id;
    QDateTime savedAt;
    QString name;
    QString text;
    QString label;
};

struct ImportResult {
    QString file;
    bool ok = false;
    QString id;
    QString name;
    QString message;
    int removed = 0;
    bool renamed = false;
};

class SheetStore : public QObject {
    Q_OBJECT
public:
    enum class Format { Text, Shhh };

    static SheetStore& instance();
    static constexpr qint64 kMaxBytes = 512 * 1024;
    static constexpr qint64 kMaxFileBytes = 4 * 1024 * 1024;
    static constexpr int kMaxVersions = 30;
    static constexpr int kVersionGapSecs = 120;

    const QVector<SheetEntry>& all() const { return m_sheets; }
    const SheetEntry* find(const QString& id) const;
    const SheetEntry* findByName(const QString& name) const;

    QString create(const QString& name, const QString& text, QString* error = nullptr);
    bool update(const QString& id, const QString& name, const QString& text, QString* error = nullptr);
    bool rename(const QString& id, const QString& name, QString* error = nullptr);
    bool remove(const QString& id);
    QStringList removeMany(const QStringList& ids);
    QString uniqueName(const QString& base) const;

    bool setFavorite(const QString& id, bool on);
    bool setKeys88(const QString& id, bool on);
    bool setTiming(const QString& id, const QJsonObject& timing);
    bool markImported(const QString& id);
    bool setMeta(const QString& id, const SheetMeta& meta, QString* error = nullptr);
    bool setThumbnail(const QString& id, const QString& imagePath, QString* error = nullptr);
    bool clearThumbnail(const QString& id);
    void markOpened(const QString& id);

    QVector<SheetVersion> versions(const QString& id) const;
    bool saveVersion(const QString& id, const QString& label);
    bool restoreVersion(const QString& id, const QString& versionId, QString* error = nullptr);

    ImportResult importFile(const QString& path);
    ImportResult importContent(const QByteArray& bytes, bool json, const QString& label, const QString& baseName);
    QVector<ImportResult> importFiles(const QStringList& paths);
    static bool isImportable(const QString& path);
    bool exportSheet(const QString& id, const QString& path, Format format, QString* error = nullptr) const;
    static QByteArray toShhhJson(const SheetEntry& e);
    static QJsonObject settingsFor(const QString& id);
    static void applySettings(const QString& id, const QString& name, const QJsonObject& settings);

    static bool readText(const QString& path, QString* name, QString* text, QString* error, int* removed = nullptr);
    static bool writeText(const QString& path, const QString& text, QString* error);

    bool claimEdit(const QString& id, QObject* owner);
    void releaseEdit(const QString& id, QObject* owner);
    QObject* editor(const QString& id) const;

    void reload();
    bool changeFolder(const QString& folder, bool move, QString* error = nullptr, int* moved = nullptr);

    QStringList takeCleanedOnLoad() { QStringList l = m_cleaned; m_cleaned.clear(); return l; }

signals:
    void changed();

private:
    SheetStore();
    bool write(const SheetEntry& e, QString* error) const;
    QString pathFor(const QString& id) const;
    QString versionsDir(const QString& id) const;
    SheetEntry* findMutable(const QString& id);
    void commit(const SheetEntry& e);
    void pruneVersions(const QString& id) const;
    QVector<SheetEntry> m_sheets;
    QStringList m_cleaned;
    QHash<QString, QPointer<QObject>> m_editors;
};
