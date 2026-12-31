#include "PlaybackThread.h"
#include "FullSpeed.h"

#include <QMutex>
#include <QSemaphore>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <thread>

#ifdef Q_OS_WIN
#include <windows.h>
#include <mmsystem.h>
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
#endif

struct PlaybackThread::Private {
    std::mutex mutex;
    std::deque<std::function<void()>> posted;
    std::atomic<std::thread::id> id{};
    std::atomic<bool> highRes{false};

    struct Job { Tag tag; std::function<void()> work; };
    std::map<std::pair<qint64, quint64>, Job> due;
    quint64 order = 0;

#ifdef Q_OS_WIN
    HANDLE wake = nullptr, timer = nullptr;
    bool playing = false;
    std::unique_ptr<FullSpeed> fast;
    void signal() { SetEvent(wake); }
#else
    std::condition_variable condition;
    void signal() { condition.notify_one(); }
#endif

    void takePosted() {
        std::deque<std::function<void()>> work;
        {
            std::lock_guard lock(mutex);
            work.swap(posted);
        }
        for (auto& w : work) w();
    }
#ifdef Q_OS_WIN
    static void take(const MSG& msg) {
        const auto& heard = PlaybackThread::instance().hotkey;
        if (heard) heard(HIWORD(msg.lParam), LOWORD(msg.lParam), GetTickCount() - msg.time);
    }
#endif
    void doDue() {
        while (!due.empty() && due.begin()->first.first <= nowUs()) {
            auto job = std::move(due.begin()->second);
            due.erase(due.begin());
            job.work();
        }
    }
    void loop();
};

qint64 PlaybackThread::nowUs() {
    using namespace std::chrono;
    static const steady_clock::time_point start = steady_clock::now();
    return duration_cast<microseconds>(steady_clock::now() - start).count();
}

PlaybackThread& PlaybackThread::instance() {
    static PlaybackThread* t = new PlaybackThread;
    return *t;
}

PlaybackThread::PlaybackThread() : d(new Private) {
    nowUs();
#ifdef Q_OS_WIN
    d->wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    d->timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    d->highRes = d->timer != nullptr;
    if (!d->timer) d->timer = CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS);
#endif
    QSemaphore started;
    std::thread thread([this, &started] {
        d->id = std::this_thread::get_id();
#ifdef Q_OS_WIN
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
        MSG msg;
        PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
#endif
        started.release();
        d->loop();
    });
    thread.detach();
    started.acquire();
}

void PlaybackThread::Private::loop() {
    for (;;) {
        takePosted();
        doDue();
#ifdef Q_OS_WIN
        DWORD timeout = INFINITE;
        if (!due.empty()) {
            const qint64 wait = due.begin()->first.first - nowUs();
            if (wait <= 0) timeout = 0;
            else {
                LARGE_INTEGER t;
                t.QuadPart = -(wait * 10);
                if (!SetWaitableTimerEx(timer, &t, 0, nullptr, nullptr, nullptr, 0)) timeout = DWORD(std::max<qint64>(1, wait / 1000));
            }
        } else {
            CancelWaitableTimer(timer);
        }
        const HANDLE handles[] = {wake, timer};
        MsgWaitForMultipleObjectsEx(2, handles, timeout, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_HOTKEY && !msg.hwnd) { take(msg); continue; }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
#else
        std::unique_lock lock(mutex);
        auto ready = [this] { return !posted.empty(); };
        if (due.empty()) condition.wait(lock, ready);
        else condition.wait_for(lock, std::chrono::microseconds(std::max<qint64>(0, due.begin()->first.first - nowUs())), ready);
#endif
    }
}

bool PlaybackThread::onThread() const { return d->id.load() == std::this_thread::get_id(); }

void PlaybackThread::post(std::function<void()> work) {
    {
        std::lock_guard lock(d->mutex);
        d->posted.push_back(std::move(work));
    }
    d->signal();
}

void PlaybackThread::run(const std::function<void()>& work) {
    if (onThread()) { work(); return; }
    QSemaphore done;
    post([&] { work(); done.release(); });
    done.acquire();
}

void PlaybackThread::at(qint64 dueUs, Tag tag, std::function<void()> work) {
    Q_ASSERT(onThread());
    d->due.emplace(std::make_pair(dueUs, ++d->order), Private::Job{tag, std::move(work)});
}

void PlaybackThread::cancel(Tag tag) {
    Q_ASSERT(onThread());
    std::erase_if(d->due, [tag](const auto& e) { return e.second.tag == tag; });
}

bool PlaybackThread::highResolution() const { return d->highRes; }

void PlaybackThread::setPlaying(bool on) {
#ifdef Q_OS_WIN
    post([this, on] {
        if (d->playing == on) return;
        d->playing = on;
        d->fast = on ? std::make_unique<FullSpeed>(true) : nullptr;
        if (!d->highRes) { if (on) timeBeginPeriod(1); else timeEndPeriod(1); }
    });
#else
    Q_UNUSED(on);
#endif
}
