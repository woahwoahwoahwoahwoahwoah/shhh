#pragma once
#include <QDateTime>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVector>

struct PlaybackPreset;

// A configuration: every setting that decides how a sheet is played, as one JSON value —
// mode, speed, pitch, loop and start delay, the playback profile (with its values), both
// Humanizer profiles (with all their settings), the Key Repeater, and (for a whole
// configuration) the key bindings and the target window.
//
// Configurations are what the history keeps, what a sheet remembers, what two can be
// compared as, and what a preset is a short form of. Applying one goes through the same
// setters as the rest of shhh, so nothing can be applied that couldn't be set by hand.
namespace Config {
constexpr int kVersion = 1;
enum class Scope {
    Full,    // everything, key bindings and target window included (history, comparisons)
    Sheet,   // what belongs to playing one sheet: no key bindings, no target window
};
QJsonObject capture(Scope scope = Scope::Full);
// Applies a configuration; parts it doesn't hold are left as they are. Returns what
// couldn't be applied (and why); a profile that no longer exists is recreated from it.
QStringList apply(const QJsonObject& config);
QJsonObject fromPreset(const PlaybackPreset& p);   // a preset, as a configuration
QString hash(const QJsonObject& config);
bool isValid(const QJsonObject& config);

// Readable rows ("Playback · Speed · 120%"), in a stable order, for showing and comparing.
struct Row { QString group, label, value; };
QVector<Row> describe(const QJsonObject& config);
struct Difference { QString group, label, a, b; bool differs = false; };
QVector<Difference> compare(const QJsonObject& a, const QJsonObject& b);
QStringList changedLabels(const QJsonObject& before, const QJsonObject& after, int max = 3);   // "Speed", "Key hold time", …
} // namespace Config

struct ConfigSnapshot {
    QString id;
    QDateTime when;
    QString reason;          // "Speed, Automatic Configuration: Base delay" · "Restored" · "Saved by you"
    QJsonObject config;
    QString hash;
    bool pinned = false;     // kept when older snapshots are pruned
};

// Configurations over time, and the configuration of each sheet.
//
// History: a snapshot is kept a moment after the configuration changes (never one identical
// to another: an earlier identical one moves to the top), up to kMax; pinned ones stay.
// Restoring one applies it, so it becomes the newest.
//
// Per sheet: a sheet's own configuration (SheetState::config) is applied when the sheet is
// loaded into the Autoplayer. With "remember per sheet" on, changes are kept with the
// loaded sheet as they're made. Sheets new to the library start with the configured
// defaults (Preferences::newSheetDefaults).
class Configurations : public QObject {
    Q_OBJECT
public:
    static constexpr int kMax = 60;
    static constexpr int kFormatVersion = 1;
    static Configurations& instance();

    const QVector<ConfigSnapshot>& history() const { return m_items; }   // newest first
    const ConfigSnapshot* find(const QString& id) const;
    QString record(const QString& reason = {});   // a snapshot now; returns its id (or the identical one's)
    QStringList restore(const QString& id, bool* ok = nullptr);
    bool remove(const QString& id);
    bool setPinned(const QString& id, bool pinned);
    void clear();                                 // pinned snapshots stay
    void flush();                                 // a pending automatic snapshot is taken now
    int debounceMs = 1500;                        // tests shorten it

    // Per sheet
    bool sheetHasConfig(const QString& sheetId) const;
    bool saveForSheet(const QString& sheetId);    // the current configuration becomes the sheet's own
    bool forgetSheet(const QString& sheetId);
    QJsonObject defaultsForNewSheets() const;     // empty when new sheets start with nothing
    QString defaultsName() const;                 // "Nothing" · "The configuration at the time" · the preset's name

    void reload();

signals:
    void changed();                               // history changed
    void sheetConfigApplied(const QString& sheetName);

private:
    Configurations();
    bool write() const;
    void onConfigChanged();
    void onSheetChanged();
    void onLibraryChanged();
    void rememberForLoadedSheet();
    QVector<ConfigSnapshot> m_items;
    QTimer m_debounce, m_sheetSave;
    QString m_loadedSheet;
    QSet<QString> m_knownSheets;
    int m_applying = 0;
};
