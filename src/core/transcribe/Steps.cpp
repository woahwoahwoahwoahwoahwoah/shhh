#include "Steps.h"
#include "core/FullSpeed.h"

#include <QThread>
#include <algorithm>

namespace Transcribe {

Steps::Steps(const QVector<StepInfo>& steps, const QString& threadName, QObject* parent)
    : QObject(parent), m_steps(steps), m_threadName(threadName) {
    m_states.fill(StageState::Pending, steps.size());
    m_parts.fill(0, steps.size());
    for (int i = 0; i < steps.size(); ++i) m_details << QString();
}

Steps::~Steps() { stop(); }

void Steps::stop() {
    m_cancel = true;
    if (!m_thread) return;
    m_thread->wait();
    delete m_thread;
    m_thread = nullptr;
}

StageState Steps::state(int s) const { QMutexLocker l(&m_lock); return m_states.value(s, StageState::Pending); }
QString Steps::detail(int s) const { QMutexLocker l(&m_lock); return m_details.value(s); }
QString Steps::error() const { QMutexLocker l(&m_lock); return m_error; }

double Steps::progress() const {
    QMutexLocker l(&m_lock);
    double done = 0, all = 0;
    for (int i = 0; i < m_steps.size(); ++i) {
        all += m_steps[i].weight;
        if (m_states[i] == StageState::Done || m_states[i] == StageState::Skipped) done += m_steps[i].weight;
        else if (m_states[i] == StageState::Running) done += m_steps[i].weight * m_parts[i];
    }
    return all > 0 ? std::clamp(done / all, 0.0, 1.0) : 0.0;
}

void Steps::set(int s, StageState st, const QString& detail) {
    {
        QMutexLocker l(&m_lock);
        m_states[s] = st;
        m_details[s] = detail;
        if (st == StageState::Running) m_parts[s] = 0;
    }
    notify(true);
}

void Steps::part(int s, double done, const QString& detail) {
    {
        QMutexLocker l(&m_lock);
        m_parts[s] = std::clamp(done, 0.0, 1.0);
        m_details[s] = detail;
    }
    notify();
}

void Steps::fail(int s, const QString& why) {
    {
        QMutexLocker l(&m_lock);
        m_states[s] = StageState::Failed;
        m_details[s] = why;
        m_error = why;
    }
    notify(true);
}

void Steps::setError(const QString& why) {
    QMutexLocker l(&m_lock);
    m_error = why;
}

void Steps::notify(bool now) {
    if (!now && m_lastNotify.isValid() && m_lastNotify.elapsed() < 100) return;
    m_lastNotify.start();
    QMetaObject::invokeMethod(this, [this] { emit changed(); }, Qt::QueuedConnection);
}

void Steps::launch(bool gently) {
    for (int i = 0; i < m_steps.size(); ++i) {
        m_states[i] = StageState::Pending;
        m_details[i].clear();
        m_parts[i] = 0;
    }
    m_error.clear();
    m_cancel = false;
    m_ok = false;
    m_running = true;
    m_elapsed = 0;
    m_clock.start();
    m_thread = QThread::create([this] {
        const FullSpeed fast;
        work();
    });
    m_thread->setObjectName(m_threadName);
    connect(m_thread, &QThread::finished, this, &Steps::complete, Qt::QueuedConnection);
    m_thread->start(gently ? QThread::LowPriority : QThread::InheritPriority);
}

void Steps::complete() {
    if (m_thread) {
        m_thread->wait();
        delete m_thread;
        m_thread = nullptr;
    }
    m_elapsed = m_clock.isValid() ? m_clock.elapsed() : 0;
    m_running = false;
    ended();
    emit changed();
    emit finished(m_ok);
}

}
