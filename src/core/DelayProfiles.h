#pragma once
#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QMap>
#include <QObject>
#include <QStringList>
#include <QVector>

struct NoteOverride {
    enum class Gap { Inherit, Offset, Fixed };
    Gap gapMode = Gap::Inherit;
    int gapMs = 0;
    int minMs = -1, maxMs = -1;
    int variationMs = -1;
    int pressMs = -1;
    int rollMs = -1;
    int runMs = -1;
    int holdMs = -1;
    int strikes = -1;
    int speedPercent = -1;
    int velocity = -1;
    QString group;

    bool isEmpty() const;
    QJsonObject toJson() const;
    static NoteOverride fromJson(const QJsonObject& o);
    bool operator==(const NoteOverride& o) const { return toJson() == o.toJson(); }
};

struct DelayGroup {
    QString name;
    NoteOverride settings;
};

struct DelayProfile {
    QString id, name;
    QHash<QString, NoteOverride> notes;
    QMap<QString, DelayGroup> groups;
    QDateTime modified;

    QJsonObject toJson() const;
    static DelayProfile fromJson(const QJsonObject& o);
    NoteOverride effective(const QString& noteId, bool* fromGroup = nullptr) const;
};

class DelayStore : public QObject {
    Q_OBJECT
public:
    static constexpr int kVersion = 1;
    static DelayStore& instance();

    const QVector<DelayProfile>& all() const { return m_items; }
    const DelayProfile* find(const QString& id) const;
    QString create(const QString& name);
    bool save(const DelayProfile& p);
    QString duplicate(const QString& id, const QString& name = {});
    bool rename(const QString& id, const QString& name, QString* error = nullptr);
    bool remove(const QString& id);
    QString uniqueName(const QString& base) const;
    static int matching(const DelayProfile& p, const QStringList& noteIds);

    bool exportProfile(const QString& id, const QString& path, QString* error = nullptr) const;
    QString importProfile(const QString& path, QString* error = nullptr);
    void reload();

signals:
    void changed();

private:
    DelayStore();
    bool write() const;
    QVector<DelayProfile> m_items;
};

struct Bookmark { QString id; QString name; QString noteId; int index = 0; };
struct SavedLoop { QString name; int first = 0, last = 0; int count = 0; };
struct NoteLabel {
    QString noteId; QString endNoteId; QString text; int index = 0, endIndex = -1;
    QString kind;
    QString manualHumanizer, autoHumanizer;
    bool section() const { return !endNoteId.isEmpty() && endIndex >= index; }
    static QStringList kinds() { return {"Intro", "Verse", "Chorus", "Bridge", "Outro"}; }
};
struct SheetState {
    QVector<Bookmark> bookmarks;
    QVector<SavedLoop> loops;
    int lastPosition = 0;
    QString manualDelays, autoDelays;
    QVector<NoteLabel> labels;
    double viewerZoom = 1.0;
    QJsonObject config;

    QJsonObject toJson() const;
    static SheetState fromJson(const QJsonObject& o);
};

class SheetStateStore : public QObject {
    Q_OBJECT
public:
    static constexpr int kVersion = 1;
    static SheetStateStore& instance();
    SheetState get(const QString& sheetId) const { return m_states.value(sheetId); }
    void set(const QString& sheetId, const SheetState& s);
    void forget(const QString& sheetId);
    void reload();
signals:
    void changed(const QString& sheetId);
private:
    SheetStateStore();
    bool write() const;
    QHash<QString, SheetState> m_states;
};
