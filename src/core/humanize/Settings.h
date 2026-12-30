#pragma once
#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QVector>
#include <functional>

namespace Humanize {

enum class Decide { ForPiece, WhenSure };

struct PedalSettings {
    bool on = true;
    int amount = 100;
    int timingMs = 0;
    int shortestMs = 60;
    int steadiness = 0;
    Decide decide = Decide::ForPiece;
    static constexpr int kAmountMin = 10, kAmountMax = 200, kTiming = 150, kShortest = 500;
    bool operator==(const PedalSettings&) const = default;
};

struct VelocitySettings {
    bool on = true;
    int strength = 100;
    int contrast = 100;
    int loudness = 0;
    int smoothing = 0;
    bool evenChords = false;
    int softest = 1, loudest = 127;
    static constexpr int kContrast = 200, kLoudness = 40;
    bool operator==(const VelocitySettings&) const = default;
};

struct RandomSettings {
    struct Drift {
        bool on = true;
        int amountMs = 20;
        int stepMs = 1000;
        int seed = 0;
        bool operator==(const Drift&) const = default;
    };
    struct Starts {
        bool on = true;
        int amountMs = 8;
        int shiftMs = 0;
        int seed = 0;
        bool operator==(const Starts&) const = default;
    };
    struct Durations {
        bool on = true;
        int amountMs = 15;
        int shiftMs = 0;
        int scale = 100;
        int seed = 0;
        bool operator==(const Durations&) const = default;
    };
    bool on = true;
    Drift drift;
    Starts starts;
    Durations durations;
    int power = 10;
    int gapMs = 0;
    bool legato = false;
    bool samePitch = true;
    static constexpr int kMost = 125, kStepMin = 250, kStepMax = 8000, kSeeds = 100, kPowerMax = 40;
    bool any() const { return on && (drift.on || starts.on || durations.on); }
    bool operator==(const RandomSettings&) const = default;
};

struct Settings {
    PedalSettings pedal;
    VelocitySettings velocity;
    RandomSettings random;
    int pianist = 6;

    bool ai() const { return pedal.on || velocity.on; }
    bool any() const { return ai() || random.any(); }
    QStringList parts() const;
    QStringList partNames() const;
    static QStringList namesOf(const QStringList& parts);
    static QString joined(const QStringList& names);
    int beyondBasic() const { return beyond(true) + beyond(false); }
    int beyondAdvanced() const { return beyond(false); }
    QJsonObject toJson() const;
    static Settings fromJson(const QJsonObject& o);
    bool operator==(const Settings&) const = default;

private:
    int beyond(bool advanced) const;
};

class SettingsStore : public QObject {
    Q_OBJECT
public:
    enum class Level { Basic, Advanced, Expert };
    static SettingsStore& instance();
    const Settings& now() const { return m_now; }
    void set(const Settings& s);
    void change(const std::function<void(Settings&)>& how);
    Level level() const { return m_level; }
    void setLevel(Level level);
    bool everySheet() const { return m_everySheet; }
    void setEverySheet(bool on);
    void reload();

signals:
    void changed();

private:
    SettingsStore() { reload(); }
    Settings m_now;
    Level m_level = Level::Basic;
    bool m_everySheet = false;
};

struct Saved {
    QString id, name;
    Settings settings;
};

class ConfigStore : public QObject {
    Q_OBJECT
public:
    static ConfigStore& instance();
    static QString defaultName() { return QStringLiteral("Default"); }
    const QVector<Saved>& all() const { return m_all; }
    const Saved* find(const QString& id) const;
    QString loaded() const { return m_loaded; }
    QString loadedName() const;
    bool changed() const;
    bool load(const QString& id);
    void follow(const QString& id);
    QString save(const QString& name);
    bool update();
    bool rename(const QString& id, const QString& name, QString* error = nullptr);
    bool remove(const QString& id);
    bool writeTo(const QString& path, QString* error = nullptr) const;
    QString readFrom(const QString& path, QString* error = nullptr);
    QString uniqueName(const QString& base) const;
    void reload();

signals:
    void listChanged();

private:
    ConfigStore() { reload(); }
    void keep();
    QString add(const QString& name, const Settings& s);
    bool taken(const QString& name, const QString& except = {}) const;
    QVector<Saved> m_all;
    QString m_loaded;
};

}
