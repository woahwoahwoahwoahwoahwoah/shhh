#pragma once
#include "Job.h"

#include <QElapsedTimer>
#include <QMutex>
#include <QObject>
#include <QVector>
#include <atomic>

class QThread;

namespace Transcribe {

class Steps : public QObject {
    Q_OBJECT
public:
    struct StepInfo { QString title; double weight; };
    ~Steps() override;

    void cancel() { m_cancel = true; }
    bool running() const { return m_running; }
    bool succeeded() const { return m_ok; }

    int steps() const { return int(m_steps.size()); }
    QString title(int step) const { return m_steps.value(step).title; }
    StageState state(int step) const;
    QString detail(int step) const;
    double progress() const;
    QString error() const;
    qint64 elapsedMs() const { return m_clock.isValid() ? (m_running ? m_clock.elapsed() : m_elapsed) : 0; }

signals:
    void changed();
    void finished(bool ok);

protected:
    Steps(const QVector<StepInfo>& steps, const QString& threadName, QObject* parent);
    void stop();
    bool idle() const { return !m_running && !m_thread; }
    void launch(bool gently = true);
    virtual void work() = 0;
    virtual void ended() {}
    void set(int step, StageState st, const QString& detail = {});
    void part(int step, double done, const QString& detail);
    void fail(int step, const QString& why);
    void setError(const QString& why);
    void notify(bool now = false);

    std::atomic_bool m_cancel{false};
    bool m_ok = false;
    mutable QMutex m_lock;

private:
    void complete();
    const QVector<StepInfo> m_steps;
    const QString m_threadName;
    QVector<StageState> m_states;
    QStringList m_details;
    QVector<double> m_parts;
    QString m_error;
    std::atomic_bool m_running{false};
    QThread* m_thread = nullptr;
    QElapsedTimer m_clock;
    qint64 m_elapsed = 0;
    QElapsedTimer m_lastNotify;
};

}
