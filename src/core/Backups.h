#pragma once
#include <QDateTime>
#include <QObject>
#include <QVector>

struct BackupInfo {
    QString path;
    QDateTime created;
    QString reason;
    QString appVersion;
    int sheets = 0, collections = 0, themes = 0, sessions = 0;
    qint64 bytes = 0;
    bool valid = false;
    bool everything = false;
    QString problem;
    bool automatic() const { return reason == QStringLiteral("Automatic"); }
};

class Backups : public QObject {
    Q_OBJECT
public:
    enum class Frequency { Off, Daily, Weekly };
    static Backups& instance();
    static constexpr int kKeepAutomatic = 10;

    QString location() const;
    bool setLocation(const QString& dir, QString* error = nullptr);
    Frequency frequency() const;
    void setFrequency(Frequency f);
    QDateTime lastAutomatic() const;

    QVector<BackupInfo> list() const;
    static BackupInfo inspect(const QString& path);
    QString create(const QString& reason, QString* error = nullptr);
    bool restore(const QString& path, QString* error = nullptr, QString* safetyBackup = nullptr);
    static bool finishRestore();
    bool remove(const QString& path, QString* error = nullptr);
    bool maybeAutoBackup();

signals:
    void changed();

private:
    Backups() = default;
    void pruneAutomatic();
};
