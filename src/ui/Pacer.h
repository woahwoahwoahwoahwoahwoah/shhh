#pragma once
#include "core/Autoplayer.h"

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>
#include <algorithm>
#include <functional>

class Pacer : public QObject {
public:
    Pacer(QObject* parent, std::function<void()> work, int everyMs = 33) : QObject(parent), m_work(std::move(work)), m_everyMs(everyMs), m_waitMs(everyMs) {
        m_timer.setSingleShot(true);
        m_timer.setTimerType(Qt::PreciseTimer);
        connect(&m_timer, &QTimer::timeout, this, &Pacer::run);
    }
    void ask(bool atOnce = false) {
        if (!atOnce && m_timer.isActive()) return;
        const qint64 since = m_last.isValid() ? m_last.elapsed() : m_waitMs;
        if (atOnce || since >= m_waitMs) run();
        else m_timer.start(int(m_waitMs - since));
    }
    void settle() { if (m_timer.isActive()) run(); }

    static Pacer* onNotes(QObject* owner, std::function<void()> work, int everyMs = 33) {
        auto* pacer = new Pacer(owner, std::move(work), everyMs);
        auto& ap = Autoplayer::instance();
        connect(&ap, &Autoplayer::progressChanged, pacer, [pacer] { pacer->ask(!Autoplayer::instance().active()); });
        connect(&ap, &Autoplayer::stateChanged, pacer, &Pacer::settle);
        return pacer;
    }
private:
    void run() {
        m_timer.stop();
        QElapsedTimer cost;
        cost.start();
        m_work();
        m_waitMs = std::clamp(int(cost.elapsed()) * 4, m_everyMs, std::max(m_everyMs, 250));
        m_last.start();
    }
    std::function<void()> m_work;
    QTimer m_timer;
    QElapsedTimer m_last;
    int m_everyMs, m_waitMs;
};
