#pragma once
#include <QDateTime>
#include <QObject>
#include <QVector>

// What a backup holds, read from its header without restoring anything.
struct BackupInfo {
    QString path;
    QDateTime created;
    QString reason;        // "Manual", "Automatic", "Before restoring"
    QString appVersion;
    int sheets = 0, collections = 0, themes = 0, sessions = 0;
    qint64 bytes = 0;
    bool valid = false;
    QString problem;       // why it can't be restored
    bool automatic() const { return reason == QStringLiteral("Automatic"); }
};

// Backups: one self-contained .shhhbackup file (JSON) with every sheet and its details,
// collections, custom themes, playback history and settings (which include key bindings,
// playback profiles and dashboard layout). Version history is not included.
class Backups : public QObject {
    Q_OBJECT
public:
    enum class Frequency { Off, Daily, Weekly };
    static Backups& instance();
    static constexpr int kKeepAutomatic = 10;   // older automatic backups are removed; manual ones never are

    QString location() const;
    bool setLocation(const QString& dir, QString* error = nullptr);
    Frequency frequency() const;
    void setFrequency(Frequency f);
    QDateTime lastAutomatic() const;

    QVector<BackupInfo> list() const;                       // newest first
    static BackupInfo inspect(const QString& path);         // validates without restoring
    QString create(const QString& reason, QString* error = nullptr);   // returns the file path
    // Replaces sheets, collections, themes, history and settings with the backup's.
    // Validates first and makes a "Before restoring" backup, so nothing is lost.
    // shhh must restart afterwards to load what was restored.
    bool restore(const QString& path, QString* error = nullptr, QString* safetyBackup = nullptr);
    bool remove(const QString& path, QString* error = nullptr);
    bool maybeAutoBackup();                                  // makes one if it's due

signals:
    void changed();

private:
    Backups() = default;
    void pruneAutomatic();
};
