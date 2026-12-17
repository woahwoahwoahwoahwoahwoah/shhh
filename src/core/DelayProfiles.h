#pragma once
#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QMap>
#include <QObject>
#include <QStringList>
#include <QVector>

// Settings for one note (or a group of notes) that take precedence over the Humanizer.
// Fields left at their "inherit" value fall through to the note's group, then to the
// Humanizer. See Timing::resolve for the full order.
struct NoteOverride {
    enum class Gap { Inherit, Offset, Fixed };
    Gap gapMode = Gap::Inherit;  // automatic: the delay before this note
    int gapMs = 0;
    int minMs = -1, maxMs = -1;  // automatic: clamp for this note (-1 = inherit)
    int variationMs = -1;        // ± random for this note (-1 = inherit, 0 = exact)
    int pressMs = -1;            // manual: delay after the trigger (-1 = inherit)
    int rollMs = -1;             // chords: fixed gap between keys (-1 = inherit)
    int runMs = -1;              // runs: fixed spacing (-1 = inherit)
    int holdMs = -1;             // how long the note's keys stay down (-1 = the playback profile's)
    int strikes = -1;            // how many times the note is struck (-1 = the playback profile's)
    int speedPercent = -1;       // this note's speed: its gap and the times inside it (-1 = as the rest)
    QString group;               // member of this group (notes only)

    bool isEmpty() const;
    QJsonObject toJson() const;
    static NoteOverride fromJson(const QJsonObject& o);
    bool operator==(const NoteOverride& o) const { return toJson() == o.toJson(); }
};

struct DelayGroup {
    QString name;
    NoteOverride settings;       // applied to every member that doesn't set its own
};

// A named set of per-note settings. Notes are matched by their identifier — the note's
// text plus which occurrence of that text it is ("[tu]#3" is the third [tu] in the
// sheet) — never by position alone, so a profile applied to another sheet only reaches
// notes that really are the same, and unmatched entries are reported.
struct DelayProfile {
    QString id, name;
    QHash<QString, NoteOverride> notes;
    QMap<QString, DelayGroup> groups;
    QDateTime modified;

    QJsonObject toJson() const;
    static DelayProfile fromJson(const QJsonObject& o);
    // Effective override for a note: its own settings over its group's.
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
    bool save(const DelayProfile& p);            // replaces the stored profile with the same id
    QString duplicate(const QString& id, const QString& name = {});
    bool rename(const QString& id, const QString& name, QString* error = nullptr);
    bool remove(const QString& id);
    QString uniqueName(const QString& base) const;
    // How many of the profile's note settings match notes in `noteIds`.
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

// Things remembered per sheet, kept apart from the sheet file so the notation and its
// "modified" date are never touched: bookmarks, saved loops, the last position, and
// which delay profile each playback mode uses.
struct Bookmark { QString id; QString name; QString noteId; int index = 0; };
struct SavedLoop { QString name; int first = 0, last = 0; int count = 0; };   // count 0 = endless
// A label on one note, or on a section (from noteId to endNoteId). A section can be
// marked as a kind (Intro, Verse, …) and can use Humanizer profiles of its own.
struct NoteLabel {
    QString noteId; QString endNoteId; QString text; int index = 0, endIndex = -1;
    QString kind;                          // "", or one of kinds()
    QString manualHumanizer, autoHumanizer;   // profile ids; empty = the sheet's
    bool section() const { return !endNoteId.isEmpty() && endIndex >= index; }
    static QStringList kinds() { return {"Intro", "Verse", "Chorus", "Bridge", "Outro"}; }
};
struct SheetState {
    QVector<Bookmark> bookmarks;
    QVector<SavedLoop> loops;
    int lastPosition = 0;
    QString manualDelays, autoDelays;   // delay profile ids
    QVector<NoteLabel> labels;
    double viewerZoom = 1.0;
    // The sheet's own configuration (see core/Configurations.h): applied when the sheet is
    // loaded into the Autoplayer. Empty = the sheet uses whatever is set.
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
