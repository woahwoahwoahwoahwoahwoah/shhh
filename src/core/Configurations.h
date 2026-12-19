#pragma once
#include <QDateTime>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVector>

struct PlaybackPreset;

namespace Config {
constexpr int kVersion = 1;
enum class Scope {
    Full,
    Sheet,
};
QJsonObject capture(Scope scope = Scope::Full);
QStringList apply(const QJsonObject& config);
QJsonObject fromPreset(const PlaybackPreset& p);
QString hash(const QJsonObject& config);
bool isValid(const QJsonObject& config);

struct Row { QString group, label, value; };
QVector<Row> describe(const QJsonObject& config);
struct Difference { QString group, label, a, b; bool differs = false; };
QVector<Difference> compare(const QJsonObject& a, const QJsonObject& b);
QStringList changedLabels(const QJsonObject& before, const QJsonObject& after, int max = 3);
}

struct ConfigSnapshot {
    QString id;
    QDateTime when;
    QString reason;
    QJsonObject config;
    QString hash;
    bool pinned = false;
};

class Configurations : public QObject {
    Q_OBJECT
public:
    static constexpr int kMax = 60;
    static constexpr int kFormatVersion = 1;
    static Configurations& instance();

    const QVector<ConfigSnapshot>& history() const { return m_items; }
    const ConfigSnapshot* find(const QString& id) const;
    QString record(const QString& reason = {});
    QStringList restore(const QString& id, bool* ok = nullptr);
    bool remove(const QString& id);
    bool setPinned(const QString& id, bool pinned);
    void clear();
    void flush();
    int debounceMs = 1500;

    bool sheetHasConfig(const QString& sheetId) const;
    bool saveForSheet(const QString& sheetId);
    bool forgetSheet(const QString& sheetId);
    QJsonObject defaultsForNewSheets() const;
    QString defaultsName() const;

    void reload();

signals:
    void changed();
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
