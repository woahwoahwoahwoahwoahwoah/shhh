#include "Internal.h"

#include <condition_variable>
#include <map>
#include <mutex>
#include <thread>

#include <malloc.h>
#include <windows.h>

namespace at {

void unavailable(const char* what) { throw std::runtime_error(std::string("Only training needs this, and shhh only reads: ") + what); }
void failed(const std::string& what) { throw std::runtime_error(what); }

// ------------------------------------------------------------------ the kernels in use
namespace kernels {
bool hasAvx2() {
    static const bool has = __builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma");
    return has;
}
namespace { std::atomic<const Kernels*> g_use{nullptr}; }
const Kernels& current() {
    const Kernels* k = g_use.load(std::memory_order_relaxed);
    if (!k) g_use = k = hasAvx2() ? &avx2 : &plain;
    return *k;
}
void useAvx2(bool on) { g_use = on && hasAvx2() ? &avx2 : &plain; }
} // namespace kernels
bool Session::fast() { return &kernels::current() == &kernels::avx2; }
void Session::useFast(bool on) { kernels::useAvx2(on); }

// ------------------------------------------------------------------ memory
// Blocks let go are kept for the next tensor of about that size: getting 50 MB from Windows afresh
// for each step of the network would cost more than many of the steps.
namespace {
struct Memory {
    std::mutex lock;
    std::multimap<size_t, void*> spare;
    size_t kept = 0;
    int sessions = 0;
    static constexpr size_t kMost = size_t(320) << 20;

    static size_t rounded(size_t bytes) {
        const size_t step = bytes < (1u << 20) ? 64 : 1u << 16;
        return (std::max<size_t>(bytes, 64) + step - 1) / step * step;
    }
    void* take(size_t bytes, size_t* capacity) {
        const size_t want = rounded(bytes);
        if (want >= 4096) {
            std::lock_guard l(lock);
            const auto it = spare.lower_bound(want);
            if (it != spare.end() && it->first <= want + want / 2) {
                void* p = it->second;
                *capacity = it->first;
                kept -= it->first;
                spare.erase(it);
                return p;
            }
        }
        void* p = _aligned_malloc(want, 64);
        if (!p) { letGo(); p = _aligned_malloc(want, 64); }
        if (!p) throw std::bad_alloc();
        *capacity = want;
        return p;
    }
    void give(void* p, size_t capacity) {
        {
            std::lock_guard l(lock);
            if (sessions > 0 && capacity >= 4096 && kept + capacity <= kMost) {
                spare.emplace(capacity, p);
                kept += capacity;
                return;
            }
        }
        _aligned_free(p);
    }
    void letGo() {
        std::lock_guard l(lock);
        for (auto& [size, p] : spare) _aligned_free(p);
        spare.clear();
        kept = 0;
    }
};
Memory& memory() { static Memory m; return m; }
} // namespace

Storage::Storage(size_t bytes) { data = memory().take(bytes, &capacity); }
Storage::~Storage() { if (own) memory().give(data, capacity); }

// ------------------------------------------------------------------ the cores
namespace {
class Workers {
public:
    explicit Workers(int count) {
        for (int i = 1; i < count; ++i)
            m_threads.emplace_back([this] {
                SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
                work();
            });
    }
    ~Workers() {
        {
            std::lock_guard l(m_lock);
            m_quit = true;
        }
        m_wake.notify_all();
        for (std::thread& t : m_threads) t.join();
    }
    int count() const { return int(m_threads.size()) + 1; }
    void run(int64_t tasks, const std::function<void(int64_t)>& fn) {
        {
            std::lock_guard l(m_lock);
            m_fn = &fn;
            m_tasks = tasks;
            m_next = 0;
            m_busy = int(m_threads.size());
            m_error = nullptr;
            ++m_round;
        }
        m_wake.notify_all();
        take();
        std::unique_lock l(m_lock);
        m_done.wait(l, [this] { return m_busy == 0; });
        m_fn = nullptr;
        if (m_error) std::rethrow_exception(std::exchange(m_error, nullptr));
    }
private:
    void take() {
        try {
            for (int64_t i; (i = m_next.fetch_add(1)) < m_tasks;) (*m_fn)(i);
        } catch (...) {
            std::lock_guard l(m_lock);
            if (!m_error) m_error = std::current_exception();
            m_next = m_tasks;
        }
    }
    void work() {
        uint64_t seen = 0;
        for (;;) {
            {
                std::unique_lock l(m_lock);
                m_wake.wait(l, [&] { return m_quit || m_round != seen; });
                if (m_quit) return;
                seen = m_round;
            }
            take();
            std::lock_guard l(m_lock);
            if (--m_busy == 0) m_done.notify_one();
        }
    }
    std::vector<std::thread> m_threads;
    std::mutex m_lock;
    std::condition_variable m_wake, m_done;
    const std::function<void(int64_t)>* m_fn = nullptr;
    int64_t m_tasks = 0;
    std::atomic<int64_t> m_next{0};
    int m_busy = 0;
    uint64_t m_round = 0;
    bool m_quit = false;
    std::exception_ptr m_error;
};

// One session a thread: what it runs belongs to it alone.
thread_local Workers* t_workers = nullptr;
thread_local const std::atomic_bool* t_stop = nullptr;
} // namespace

void checkStop() { if (t_stop && t_stop->load(std::memory_order_relaxed)) throw Interrupted(); }

void parallel(int64_t tasks, const std::function<void(int64_t)>& fn) {
    checkStop();
    if (tasks > 1 && t_workers && t_workers->count() > 1) {
        Workers* w = std::exchange(t_workers, nullptr);      // (what a task calls runs on its own thread)
        struct Back { Workers* w; ~Back() { t_workers = w; } } back{w};
        w->run(tasks, fn);
    } else {
        for (int64_t i = 0; i < tasks; ++i) fn(i);
    }
}

float* scratch(int which, size_t floats) {
    struct Room { std::shared_ptr<Storage> s; size_t floats = 0; };
    thread_local Room rooms[3];
    Room& r = rooms[which];
    if (r.floats < floats) {
        r.s.reset();
        r.s = std::make_shared<Storage>(floats * sizeof(float));
        r.floats = floats;
    }
    return static_cast<float*>(r.s->data);
}

int Session::cores() {
    // Every thread the processor runs at once: the two of a core get a little more done than one, and
    // a good deal more while other programs are busy. (They're below shhh's own, so it stays quick.)
    static const int n = std::clamp(int(std::thread::hardware_concurrency()), 1, 32);
    return n;
}

Session::Session(const std::atomic_bool* stop, int threads) {
    if (t_workers) failed("There's a session on this thread already");
    t_workers = new Workers(threads > 0 ? threads : cores());
    t_stop = stop;
    std::lock_guard l(memory().lock);
    ++memory().sessions;
}

Session::~Session() {
    delete std::exchange(t_workers, nullptr);
    t_stop = nullptr;
    bool last;
    {
        std::lock_guard l(memory().lock);
        last = --memory().sessions == 0;
    }
    if (last) memory().letGo();
}

} // namespace at
