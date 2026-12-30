#pragma once
#include "Humanize.h"

#include <QObject>
#include <atomic>
#include <memory>
#include <optional>

class QThread;

namespace Humanize {

enum class End { Done, Stopped, Failed };

class Studio : public QObject {
    Q_OBJECT
public:
    static Studio& instance();
    ~Studio() override;

    bool running() const { return m_thread != nullptr; }
    Stage stage() const { return m_stage; }
    double progress() const { return m_progress; }
    const QVector<Stage>& stages() const { return m_stages; }

    bool canStart(QString* why = nullptr) const;
    bool start(QString* why = nullptr);
    void cancel();
    bool restore(QString* why = nullptr);

    bool loaded() const;
    bool humanized() const { return m_origin.humanized; }
    const QStringList& parts() const { return m_origin.parts; }
    bool upToDate() const;
    QString statusText() const;
    bool playedByPerson() const;
    bool setBack() const;

    const Score& original() const;
    const Score& current() const;
    const Changes& changes() const;

    enum class Silent { No, NaturalMode, SustainOff, SustainAlways, VelocityOff, VelocityElsewhere, NoOutput };
    static Silent pedalSilent();
    static Silent velocitySilent();
    static bool timingSilent();

signals:
    void changed();
    void sheetChanged();
    void finished(Humanize::End end, const QString& message);

private:
    Studio();
    struct Loaded {
        QString id, name, text;
        QJsonObject timing, pace;
        bool draft = false;
        bool operator==(const Loaded&) const = default;
    };
    static Loaded loadedNow();
    void look();
    void byItself();
    bool run(bool own, QString* why);
    void setBack(const QString& id, bool on);
    void read() const;
    void moved(Stage stage, double part);
    void done(const Result& r);
    void letGo();
    bool put(const QJsonObject& timing, QString* why);

    QThread* m_thread = nullptr;
    std::shared_ptr<std::atomic_bool> m_cancel;
    std::unique_ptr<Pianist> m_pianist;
    Stage m_stage = Stage::Preparing;
    double m_progress = -1;
    QVector<Stage> m_stages;
    Loaded m_work, m_seen;
    Origin m_origin;
    bool m_putting = false;
    bool m_due = false, m_own = false, m_every = false;
    QString m_problem;
    mutable std::optional<bool> m_person;
    mutable bool m_read = false;
    mutable Score m_now, m_before;
    mutable QJsonObject m_original;
    mutable Changes m_changes;
};

}
