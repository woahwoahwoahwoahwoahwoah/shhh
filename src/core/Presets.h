#pragma once
#include "Preferences.h"

#include <QDateTime>
#include <QJsonObject>
#include <QObject>
#include <QVector>

struct PlaybackPreset {
    QString id, name;
    Preferences::PlaybackMode mode = Preferences::PlaybackMode::Manual;
    int speed = 100;
    QString manualHumanizer, autoHumanizer;
    QString playbackProfile;
    int transpose = 0, octave = 0;
    bool loopSheet = false;
    int startDelaySec = 0;
    QString category;
    QDateTime modified;

    QJsonObject toJson() const;
    static PlaybackPreset fromJson(const QJsonObject& o);
    QString summary() const;
};

class PresetStore : public QObject {
    Q_OBJECT
public:
    static constexpr int kVersion = 1;
    static PresetStore& instance();

    const QVector<PlaybackPreset>& all() const { return m_items; }
    const PlaybackPreset* find(const QString& id) const;
    static PlaybackPreset capture(const QString& name = {});
    QString add(const PlaybackPreset& p);
    bool update(const PlaybackPreset& p);
    bool rename(const QString& id, const QString& name, QString* error = nullptr);
    bool remove(const QString& id);
    QString uniqueName(const QString& base) const;
    QStringList categories() const;
    bool setCategory(const QString& id, const QString& category);
    int renameCategory(const QString& from, const QString& to);
    QStringList apply(const QString& id);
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
