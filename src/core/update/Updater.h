#pragma once
#include "Arrival.h"

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVector>
#include <memory>

class QThread;

class Updater : public QObject {
    Q_OBJECT
public:
    static Updater& instance();
    static const Update::Installer* installer;
    static bool installs() { return installer != nullptr; }
    ~Updater() override;

    enum class State { None, Available, Downloading, Unpacking, Ready, Failed };
    State state() const { return m_state; }
    const Updates::Release& release() const { return m_release; }
    QString problem() const { return m_problem; }
    bool busy() const { return m_state == State::Downloading || m_state == State::Unpacking; }
    double part() const;
    QString progress() const;
    bool able(QString* why = nullptr);

    void watch();
    void look(Updates::Ask how);
    bool looking() const { return m_looking; }
    bool answered() const { return m_answered; }
    const Updates::Result& answer() const { return m_answer; }
    void take(const Updates::Result& r);

    void begin();
    void retry();
    void cancel();
    void skip();
    void setArrived(const Update::Arrived& a);
    const Update::Arrived& arrived() const { return m_arrived; }

    QString folder;

signals:
    void changed();
    void found();
    void ready();
    void failed();

private:
    Updater();
    void set(State s);
    void stop();
    void moved(State during, qint64 done, qint64 all);
    void finished(bool ok, const QString& why);
    QString zipPath() const;

    State m_state = State::None;
    Updates::Release m_release;
    Updates::Result m_answer;
    Update::Arrived m_arrived;
    QString m_problem;
    bool m_looking = false, m_answered = false, m_byHand = false, m_beginNext = false;
    qint64 m_done = 0, m_all = 0;
    struct Mark { qint64 at, done; };
    QVector<Mark> m_marks;
    QElapsedTimer m_clock;
    QTimer m_hourly;
    std::unique_ptr<Http::Cancel> m_cancel;
    QPointer<QThread> m_thread;
};
