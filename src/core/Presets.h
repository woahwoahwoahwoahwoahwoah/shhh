#pragma once
#include "Preferences.h"

#include <QDateTime>
#include <QJsonObject>
#include <QObject>
#include <QVector>

// A playback preset: a named combination of playback settings, switched in one step.
// It refers to Humanizer and playback profiles by id, so editing a profile changes every
// preset that uses it; a preset whose profile was deleted keeps the current one for that part.
struct PlaybackPreset {
    QString id, name;
    Preferences::PlaybackMode mode = Preferences::PlaybackMode::Manual;
    int speed = 100;                 // %
    QString manualHumanizer, autoHumanizer;   // Humanizer profile ids
    QString playbackProfile;         // key hold / strikes
    int transpose = 0, octave = 0;
    bool loopSheet = false;
    int startDelaySec = 0;
    QString category;                // a folder to organize presets in ("" = none)
    QDateTime modified;

    QJsonObject toJson() const;
    static PlaybackPreset fromJson(const QJsonObject& o);
    QString summary() const;         // "Automatic · 120% · Precision Timing · starts after 5 s"
};

class PresetStore : public QObject {
    Q_OBJECT
public:
    static constexpr int kVersion = 1;
    static PresetStore& instance();

    const QVector<PlaybackPreset>& all() const { return m_items; }
    const PlaybackPreset* find(const QString& id) const;
    // The settings in effect right now, as a preset (not stored).
    static PlaybackPreset capture(const QString& name = {});
    QString add(const PlaybackPreset& p);              // returns the new id
    bool update(const PlaybackPreset& p);              // replaces the one with the same id
    bool rename(const QString& id, const QString& name, QString* error = nullptr);
    bool remove(const QString& id);
    QString uniqueName(const QString& base) const;
    // Categories (folders): presets are filed in one, renamed together, or taken out.
    QStringList categories() const;                    // in use, sorted
    bool setCategory(const QString& id, const QString& category);
    int renameCategory(const QString& from, const QString& to);   // returns how many presets moved
    // Switch to a preset. Returns the parts that couldn't be applied (a deleted profile).
    QStringList apply(const QString& id);
    // The preset whose settings are all in effect right now, if any.
    QString matching() const;
    static bool matches(const PlaybackPreset& p);
    void reload();

signals:
    void changed();

private:
    PresetStore();
    bool write() const;
    QVector<PlaybackPreset> m_items;
};
