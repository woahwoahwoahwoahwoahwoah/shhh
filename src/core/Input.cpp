#include "Input.h"
#include "MidiDevices.h"
#include "Notation.h"
#include "PlaybackThread.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QThread>
#include <algorithm>
#include <vector>

#ifdef Q_OS_WIN
#include <windows.h>
#include <dwmapi.h>
#endif

namespace Windows {

QString processName(quint32 pid) {
#ifdef Q_OS_WIN
    static QMutex mutex;
    QMutexLocker lock(&mutex);
    static QHash<quint32, QString> cache;
    if (auto it = cache.constFind(pid); it != cache.constEnd()) return *it;
    QString name;
    if (HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        wchar_t buf[MAX_PATH * 2];
        DWORD size = DWORD(sizeof(buf) / sizeof(buf[0]));
        if (QueryFullProcessImageNameW(h, 0, buf, &size))
            name = QFileInfo(QString::fromWCharArray(buf, int(size))).fileName();
        CloseHandle(h);
    }
    if (cache.size() > 512) cache.clear();
    cache.insert(pid, name);
    return name;
#else
    Q_UNUSED(pid);
    return {};
#endif
}

#ifdef Q_OS_WIN
static WindowInfo describe(HWND hwnd) {
    WindowInfo w;
    w.handle = reinterpret_cast<quintptr>(hwnd);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    w.pid = pid;
    wchar_t title[256];
    const int len = GetWindowTextW(hwnd, title, 256);
    w.title = QString::fromWCharArray(title, len);
    w.exe = processName(pid);
    return w;
}

static BOOL CALLBACK collect(HWND hwnd, LPARAM lp) {
    auto* out = reinterpret_cast<QVector<WindowInfo>*>(lp);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == GetCurrentProcessId()) return TRUE;
    if (!IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER) || GetWindowTextLengthW(hwnd) == 0) return TRUE;
    if (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) return TRUE;
    WindowInfo w = describe(hwnd);
    if (w.exe.isEmpty() || w.exe.compare("explorer.exe", Qt::CaseInsensitive) == 0
        || w.exe.compare("TextInputHost.exe", Qt::CaseInsensitive) == 0
        || w.exe.compare("ApplicationFrameHost.exe", Qt::CaseInsensitive) == 0)
        return TRUE;
    out->push_back(w);
    return TRUE;
}
#endif

QVector<WindowInfo> list() {
    QVector<WindowInfo> out;
#ifdef Q_OS_WIN
    EnumWindows(collect, reinterpret_cast<LPARAM>(&out));
#endif
    return out;
}

WindowInfo foreground() {
#ifdef Q_OS_WIN
    if (HWND h = GetForegroundWindow()) return describe(h);
#endif
    return {};
}

QString foregroundExe() {
#ifdef Q_OS_WIN
    DWORD pid = 0;
    if (HWND h = GetForegroundWindow()) GetWindowThreadProcessId(h, &pid);
    return pid ? processName(pid) : QString();
#else
    return {};
#endif
}

bool foregroundIsSelf() {
#ifdef Q_OS_WIN
    DWORD pid = 0;
    if (HWND h = GetForegroundWindow()) GetWindowThreadProcessId(h, &pid);
    return pid == GetCurrentProcessId();
#else
    return false;
#endif
}

#ifdef Q_OS_WIN
static bool canTakeFocus(HWND h) {
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid == GetCurrentProcessId() || !IsWindowVisible(h) || IsIconic(h) || !IsWindowEnabled(h)) return false;
    if (GetWindowLongPtrW(h, GWL_EXSTYLE) & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT)) return false;
    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) return false;
    RECT r{};
    if (!GetWindowRect(h, &r) || r.right - r.left < 32 || r.bottom - r.top < 32) return false;
    wchar_t name[64] = {};
    GetClassNameW(h, name, 64);
    const QString kind = QString::fromWCharArray(name);
    return kind != QLatin1String("Progman") && kind != QLatin1String("WorkerW") && kind != QLatin1String("Shell_TrayWnd");
}
#endif

#ifdef Q_OS_WIN
namespace {
constexpr int kFronts = 12;
QVector<HWND> g_fronts;
HWINEVENTHOOK g_frontHook = nullptr;

void noteFront(HWND h) {
    DWORD pid = 0;
    if (h) GetWindowThreadProcessId(h, &pid);
    if (!pid || pid == GetCurrentProcessId()) return;
    g_fronts.removeAll(h);
    g_fronts.prepend(h);
    if (g_fronts.size() > kFronts) g_fronts.resize(kFronts);
}

void CALLBACK frontMoved(HWINEVENTHOOK, DWORD, HWND h, LONG object, LONG, DWORD, DWORD) {
    if (object == OBJID_WINDOW) noteFront(h);
}
}
#endif

void watchFront() {
#ifdef Q_OS_WIN
    if (g_frontHook) return;
    noteFront(GetForegroundWindow());
    g_frontHook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, frontMoved, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
#endif
}

WindowInfo behind(quintptr self, const QString& preferExe) {
#ifdef Q_OS_WIN
    for (const HWND h : std::as_const(g_fronts)) {
        if (!canTakeFocus(h)) continue;
        const WindowInfo w = describe(h);
        if (preferExe.isEmpty() || w.exe.compare(preferExe, Qt::CaseInsensitive) == 0) return w;
    }
    HWND first = nullptr;
    int seen = 0;
    for (HWND h = GetWindow(reinterpret_cast<HWND>(self), GW_HWNDNEXT); h && seen < 4000; h = GetWindow(h, GW_HWNDNEXT), ++seen) {
        if (!canTakeFocus(h)) continue;
        if (!first) first = h;
        if (preferExe.isEmpty()) break;
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (processName(pid).compare(preferExe, Qt::CaseInsensitive) == 0) return describe(h);
    }
    if (first) return describe(first);
#else
    Q_UNUSED(self);
    Q_UNUSED(preferExe);
#endif
    return {};
}

bool handBack(quintptr self, const QString& preferExe) {
#ifdef Q_OS_WIN
    const bool own = foregroundIsSelf();
    if (!own && (preferExe.isEmpty() || foregroundExe().compare(preferExe, Qt::CaseInsensitive) == 0)) return false;
    const WindowInfo w = behind(self, preferExe);
    if (!w.handle || (!own && w.exe.compare(preferExe, Qt::CaseInsensitive) != 0)) return false;
    if (!SetForegroundWindow(reinterpret_cast<HWND>(w.handle))) return false;
    for (int i = 0; i < 20 && (own ? foregroundIsSelf() : GetForegroundWindow() != reinterpret_cast<HWND>(w.handle)); ++i) Sleep(5);
    return !foregroundIsSelf();
#else
    Q_UNUSED(self);
    Q_UNUSED(preferExe);
    return false;
#endif
}

}

namespace {
constexpr ULONG_PTR kOwnInput = 0x53484848;
}

qint64 KeyListener::nowMs() { return PlaybackThread::nowUs() / 1000; }

#ifdef Q_OS_WIN
namespace {
constexpr int kHotkeyIds = 0x5000, kCombinations = 8;
constexpr quint8 kAlone = 1, kAll = 0xFF, kNeeded = kAlone | 1 << MOD_SHIFT | 1 << MOD_CONTROL;
constexpr qint64 kHeldUs = 4000, kFrontUs = 200000, kAgainMs = 2000;
HHOOK g_hook = nullptr;
HWINEVENTHOOK g_frontWatch = nullptr;
HWND g_front = nullptr;
bool g_kept = false, g_leaving = false;
quint32 g_refused = 0;
qint64 g_refusedAt = 0;
QHash<quint32, bool> g_held;
QHash<quint32, quint8> g_hotkeys;
QSet<quint32> g_swallowed, g_heldBefore;

bool isDown(quint32 vk) { return (GetAsyncKeyState(int(vk)) & 0x8000) != 0; }
bool sendKey(quint32 vk, bool up);

quint32 heldModifiers() {
    auto down = [](std::initializer_list<quint32> vks) {
        for (quint32 vk : vks) if (g_held.value(vk, false)) return true;
        return false;
    };
    quint32 m = 0;
    if (down({VK_SHIFT, VK_LSHIFT, VK_RSHIFT})) m |= 1;
    if (down({VK_CONTROL, VK_LCONTROL, VK_RCONTROL})) m |= 2;
    if (down({VK_MENU, VK_LMENU, VK_RMENU})) m |= 4;
    if (down({VK_LWIN, VK_RWIN})) m |= 8;
    return m;
}
}

struct HookAccess {
    static LRESULT CALLBACK proc(int code, WPARAM wp, LPARAM lp) {
        if (code == HC_ACTION) {
            const auto* k = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lp);
            KeyListener& l = KeyListener::instance();
            const bool injected = (k->flags & LLKHF_INJECTED) != 0;
            if (k->dwExtraInfo != kOwnInput && (!injected || l.acceptInjected)) {
                const quint32 vk = k->vkCode;
                const bool down = wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN;
                const bool up = wp == WM_KEYUP || wp == WM_SYSKEYUP;
                const quint32 mods = heldModifiers();
                const bool repeat = down && g_held.value(vk, false);
                if (down || up) {
                    g_held[vk] = down;
                    const DWORD ago = GetTickCount() - k->time;
                    const qint64 at = KeyListener::nowMs() - (ago < 2000 ? qint64(ago) : 0);
                    const bool consumed = l.consume && l.consume(vk, mods, down, repeat);
                    if (l.act) l.act(vk, down, repeat);
                    l.report({vk, mods, down, repeat, consumed, at});
                    if (up && g_leaving) PlaybackThread::instance().post([] { refresh(); });
                    const bool swallowed = consumed && !(up && g_heldBefore.remove(vk));
                    if (down && swallowed) g_swallowed.insert(vk);
                    if (up) g_swallowed.remove(vk);
                    if (swallowed) return 1;
                }
            }
        }
        return CallNextHookEx(g_hook, code, wp, lp);
    }

    static void CALLBACK frontMoved(HWINEVENTHOOK, DWORD, HWND, LONG object, LONG, DWORD, DWORD) {
        if (object == OBJID_WINDOW) refresh();
    }

    static void refresh() {
        KeyListener& l = KeyListener::instance();
        const KeyListener::Wanted w = l.wanted ? l.wanted() : KeyListener::Wanted{};
        const bool all = w.everything || g_kept;
        g_front = GetForegroundWindow();
        g_leaving = false;
        if (!all && g_hook && anyHeld()) {
            g_leaving = true;
            watch();
            return;
        }
        const bool refused = !all && !takeHotkeys(w);
        if ((all || refused) && !g_hook) hook();
        else if (!all && !refused && g_hook) unhook();
        if (g_hook) dropHotkeys();
        l.m_instead = g_hook && !all;
        l.m_installed = g_hook != nullptr;
        const bool follow = w.withModifiers && !all;
        if (follow && !g_frontWatch)
            g_frontWatch = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, frontMoved, 0, 0, WINEVENT_OUTOFCONTEXT);
        else if (!follow && g_frontWatch) {
            UnhookWinEvent(g_frontWatch);
            g_frontWatch = nullptr;
        }
        watch();
    }

    static void hook() {
        const QList<quint32> pressed = g_held.keys(true);
        g_held.clear();
        for (const quint32 vk : {VK_LSHIFT, VK_RSHIFT, VK_LCONTROL, VK_RCONTROL, VK_LMENU, VK_RMENU, VK_LWIN, VK_RWIN})
            if (isDown(vk)) g_held[vk] = true;
        for (const quint32 vk : pressed) {
            if (!isDown(vk)) { released(vk); continue; }
            g_held[vk] = true;
            g_heldBefore.insert(vk);
        }
        g_hook = SetWindowsHookExW(WH_KEYBOARD_LL, proc, GetModuleHandleW(nullptr), 0);
    }

    static void unhook() {
        UnhookWindowsHookEx(g_hook);
        g_hook = nullptr;
        g_held.clear();
        g_swallowed.clear();
        g_heldBefore.clear();
    }

    static bool anyHeld() {
        for (auto it = g_held.cbegin(); it != g_held.cend(); ++it)
            if (it.value() && (g_swallowed.contains(it.key()) || isDown(it.key()))) return true;
        return false;
    }

    static bool takeHotkeys(const KeyListener::Wanted& w) {
        if (g_hook && w.keys.contains(g_refused) && KeyListener::nowMs() - g_refusedAt < kAgainMs) return false;
        g_refused = 0;
        const quint8 combinations = w.withModifiers ? kAll : kAlone;
        const QList<quint32> before = g_hotkeys.keys();
        for (const quint32 vk : before) dropHotkey(vk, w.keys.contains(vk) ? combinations : 0);
        for (const quint32 vk : w.keys) {
            if (g_held.value(vk) && !g_hook) continue;
            if (vk != VK_F12 && takeHotkey(vk, combinations)) continue;
            g_refused = vk;
            g_refusedAt = KeyListener::nowMs();
            return false;
        }
        return true;
    }

    static int hotkeyId(quint32 vk, int mods) { return kHotkeyIds + int(vk) * kCombinations + mods; }

    static bool takeHotkey(quint32 vk, quint8 combinations) {
        quint8& taken = g_hotkeys[vk];
        for (int mods = 0; mods < kCombinations; ++mods) {
            const quint8 one = quint8(1 << mods);
            if ((combinations & one) && !(taken & one) && RegisterHotKey(nullptr, hotkeyId(vk, mods), UINT(mods) | MOD_NOREPEAT, vk)) taken |= one;
        }
        return !(combinations & kNeeded & ~taken);
    }

    static void dropHotkey(quint32 vk, quint8 keep = 0) {
        const auto it = g_hotkeys.find(vk);
        if (it == g_hotkeys.end()) return;
        for (int mods = 0; mods < kCombinations; ++mods) {
            const quint8 one = quint8(1 << mods);
            if (!(it.value() & one) || (keep & one)) continue;
            UnregisterHotKey(nullptr, hotkeyId(vk, mods));
            it.value() &= quint8(~one);
        }
        if (!it.value()) g_hotkeys.erase(it);
    }

    static void dropHotkeys() {
        const QList<quint32> all = g_hotkeys.keys();
        for (const quint32 vk : all) dropHotkey(vk);
    }

    static void hotkey(quint32 vk, quint32 mods, quint32 ago) {
        if (g_hook || !g_hotkeys.contains(vk) || g_held.value(vk)) return;
        KeyListener& l = KeyListener::instance();
        const quint32 held = (mods & MOD_SHIFT ? 1 : 0) | (mods & MOD_CONTROL ? 2 : 0) | (mods & MOD_ALT ? 4 : 0);
        g_held[vk] = true;
        const bool consumed = l.consume && l.consume(vk, held, true, false);
        if (l.act) l.act(vk, true, false);
        l.report({vk, held, true, false, consumed, KeyListener::nowMs() - (ago < 2000 ? qint64(ago) : 0)});
        if (!consumed) passOn(vk);
        watch();
    }

    static void passOn(quint32 vk) {
        dropHotkey(vk);
        const bool held = isDown(vk);
        sendKey(vk, false);
        if (!held) sendKey(vk, true);
    }

    static void released(quint32 vk) {
        KeyListener& l = KeyListener::instance();
        g_held[vk] = false;
        const bool consumed = l.consume && l.consume(vk, 0, false, false);
        if (l.act) l.act(vk, false, false);
        l.report({vk, 0, false, false, consumed, KeyListener::nowMs()});
    }

    static void watch() {
        auto& thread = PlaybackThread::instance();
        thread.cancel(PlaybackThread::Keys);
        const bool held = !g_hook && !g_held.keys(true).isEmpty(), instead = KeyListener::instance().m_instead;
        if (!held && !g_leaving && !g_frontWatch && !instead) return;
        thread.at(PlaybackThread::nowUs() + (held ? kHeldUs : g_leaving || g_frontWatch ? kFrontUs : kAgainMs * 1000), PlaybackThread::Keys, [] {
            bool changed = g_leaving || KeyListener::instance().m_instead || (g_frontWatch && GetForegroundWindow() != g_front);
            if (!g_hook) {
                const QList<quint32> pressed = g_held.keys(true);
                for (const quint32 vk : pressed) {
                    if (isDown(vk)) continue;
                    released(vk);
                    changed = true;
                }
            }
            if (changed) refresh();
            else watch();
        });
    }
};
#endif

KeyListener& KeyListener::instance() {
    static KeyListener l;
    return l;
}

void KeyListener::report(const Event& e) {
    bool first;
    {
        QMutexLocker lock(&m_mutex);
        first = m_events.isEmpty();
        m_events << e;
    }
    if (first) QMetaObject::invokeMethod(this, &KeyListener::deliver, Qt::QueuedConnection);
}

void KeyListener::deliver() {
    for (;;) {
        Event e;
        {
            QMutexLocker lock(&m_mutex);
            if (m_events.isEmpty()) return;
            e = m_events.takeFirst();
            if (!m_events.isEmpty()) QMetaObject::invokeMethod(this, &KeyListener::deliver, Qt::QueuedConnection);
        }
        if (e.down) emit pressed(e.vk, e.repeat, e.mods, e.at);
        else emit released(e.vk);
        emit keyEvent(e.vk, e.mods, e.down, e.repeat, e.consumed, e.at);
    }
}

void KeyListener::refresh() {
#ifdef Q_OS_WIN
    PlaybackThread::instance().run([] {
        auto& heard = PlaybackThread::instance().hotkey;
        if (!heard) heard = HookAccess::hotkey;
        HookAccess::refresh();
    });
#endif
}

void KeyListener::keepInstalled(const QString& reason, bool on) {
    if (on) m_keep.insert(reason);
    else m_keep.remove(reason);
#ifdef Q_OS_WIN
    PlaybackThread::instance().run([kept = !m_keep.isEmpty()] { g_kept = kept; });
#endif
    refresh();
}

bool KeyListener::canHook() {
#ifdef Q_OS_WIN
    if (m_installed) return true;
    HHOOK h = nullptr;
    PlaybackThread::instance().run([&h] {
        h = SetWindowsHookExW(WH_KEYBOARD_LL, HookAccess::proc, GetModuleHandleW(nullptr), 0);
        if (h) UnhookWindowsHookEx(h);
    });
    return h != nullptr;
#else
    return false;
#endif
}

QList<quint32> KeyListener::hotkeys() const {
    QList<quint32> keys;
#ifdef Q_OS_WIN
    PlaybackThread::instance().run([&keys] { keys = g_hotkeys.keys(); });
    std::sort(keys.begin(), keys.end());
#endif
    return keys;
}

bool KeyListener::insteadOfHotkeys() const { return m_instead; }
bool KeyListener::installed() const { return m_installed; }

KeySender& KeySender::instance() {
    static KeySender s;
    return s;
}

#ifdef Q_OS_WIN
namespace {
INPUT scanInput(WORD scan, bool up) {
    INPUT in{};
    in.type = INPUT_KEYBOARD;
    in.ki.wScan = scan;
    in.ki.dwFlags = KEYEVENTF_SCANCODE | (up ? KEYEVENTF_KEYUP : 0);
    in.ki.dwExtraInfo = kOwnInput;
    return in;
}
}
#endif

KeySender::~KeySender() {
    PlaybackThread::instance().run([] { PlaybackThread::instance().cancel(PlaybackThread::Release); });
}

void KeySender::report(Event::Kind kind, const QString& keys) {
    bool first;
    {
        QMutexLocker lock(&m_mutex);
        first = m_events.isEmpty();
        m_events << Event{kind, keys, PlaybackThread::nowUs()};
    }
    if (first) QMetaObject::invokeMethod(this, &KeySender::deliver, Qt::QueuedConnection);
}

void KeySender::deliver() {
    for (;;) {
        QVector<Event> events;
        {
            QMutexLocker lock(&m_mutex);
            events.swap(m_events);
        }
        if (events.isEmpty()) return;
        for (const Event& e : std::as_const(events)) {
            switch (e.kind) {
            case Event::Down: emit pressedKeys(e.keys, e.atUs / 1000); break;
            case Event::Up: for (const QChar c : e.keys) emit releasedKey(c, e.atUs / 1000); break;
            case Event::Sent: sent << e.keys; sentAt << e.atUs; break;
            case Event::Pedal:
                pedalLog << e.keys;
                emit pedalMoved(e.keys == QLatin1String("down"));
                break;
            }
        }
    }
}

int KeySender::press(const QString& keys, int holdMs, quint64* generation, const QVector<int>& each,
                     const QVector<int>& notes, const QVector<int>& velocities, bool realKeys) {
    auto& thread = PlaybackThread::instance();
    if (thread.onThread()) return pressNow(keys, holdMs, generation, each, notes, velocities, realKeys);
    int n = 0;
    thread.run([&] { n = pressNow(keys, holdMs, generation, each, notes, velocities, realKeys); });
    if (QThread::currentThread() == this->thread()) deliver();
    return n;
}

int KeySender::waitFor(int key, int holdMs, const QVector<int>& each) {
    return holdMs < 0 ? kHeldLimitMs : std::max(1, each.value(key, holdMs));
}

void KeySender::sound(const QString& keys, int holdMs, quint64 generation, const QVector<int>& each, const QVector<int>& notes,
                      const QVector<int>& velocities, qint64 now) {
    MidiDevices* const made = MidiDevices::made();
    if (!made || !made->outputConnected()) return;
    MidiDevices& midi = *made;
    const int live = midi.strike(now);
    QHash<QChar, int> held;
    for (int i = 0; i < keys.size(); ++i) {
        const int pitch = Notation::pitchOf(keys[i]);
        const int note = notes.value(i, -1) >= 0 ? notes[i] : pitch >= 0 ? Notation::kMidiOffset + pitch : -1;
        if (note < 0 || note > 127) continue;
        const int velocity = velocities.value(i, -1) > 0 ? velocities[i] : live;
        midi.press(note, velocity, generation, now + waitFor(i, holdMs, each) * 1000LL);
        if (holdMs < 0) held.insert(keys[i], note);
    }
    if (!held.isEmpty()) m_heldNotes.insert(generation, held);
}

int KeySender::pressNow(const QString& keys, int holdMs, quint64* generation, const QVector<int>& each,
                        const QVector<int>& notes, const QVector<int>& velocities, bool realKeys) {
    const qint64 now = PlaybackThread::nowUs();
    const MidiDevices* const midi = MidiDevices::made();
    if (simulate || (!realKeys && midi && midi->keysOff())) {
        if (keys.isEmpty()) return 0;
        if (simulate) report(Event::Sent, keys);
        const quint64 gen = ++m_generation;
        if (generation) *generation = gen;
        QString struck;
        for (int i = 0; i < keys.size(); ++i) {
            const QChar ch = keys[i];
            const qint64 due = now + waitFor(i, holdMs, each) * 1000LL;
            if (m_simDown.contains(ch)) {
                if (noDoubles) {
                    if (due > m_simUntil.value(ch)) {
                        m_simDown.insert(ch, gen);
                        m_simUntil.insert(ch, due);
                        PlaybackThread::instance().at(due, PlaybackThread::Release, [this, ch, gen] {
                            if (m_simDown.value(ch) != gen) return;
                            m_simDown.remove(ch);
                            counted();
                            report(Event::Up, ch);
                        });
                    }
                    continue;
                }
                report(Event::Up, ch);
            }
            m_simDown.insert(ch, gen);
            m_simUntil.insert(ch, due);
            struck += ch;
            PlaybackThread::instance().at(due, PlaybackThread::Release, [this, ch, gen] {
                if (m_simDown.value(ch) != gen) return;
                m_simDown.remove(ch);
                counted();
                report(Event::Up, ch);
            });
        }
        counted();
        if (!struck.isEmpty()) report(Event::Down, struck);
        sound(keys, holdMs, gen, each, notes, velocities, now);
        return int(keys.size());
    }
#ifdef Q_OS_WIN
    DWORD tid = 0;
    if (HWND fg = GetForegroundWindow()) tid = GetWindowThreadProcessId(fg, nullptr);
    const HKL hkl = GetKeyboardLayout(tid);
    const WORD shiftScan = WORD(MapVirtualKeyExW(VK_LSHIFT, MAPVK_VK_TO_VSC, hkl));

    std::vector<INPUT> inputs;
    std::vector<WORD> pressed;
    QHash<WORD, int> waits;
    QString chars;
    QList<QChar> restruck;
    QVector<QPair<WORD, qint64>> kept;
    int doubled = 0;
    const bool shiftHeld = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
    for (int i = 0; i < keys.size(); ++i) {
        const QChar ch = keys[i];
        const SHORT scanResult = VkKeyScanExW(wchar_t(ch.unicode()), hkl);
        if (scanResult == -1) continue;
        const BYTE vk = LOBYTE(scanResult);
        const BYTE mods = HIBYTE(scanResult);
        if (mods & 0x06) continue;
        const WORD scan = WORD(MapVirtualKeyExW(vk, MAPVK_VK_TO_VSC, hkl));
        if (!scan) continue;
        if (noDoubles && m_down.contains(scan) && m_downChar.value(scan) == ch) {
            const qint64 due = now + waitFor(i, holdMs, each) * 1000LL;
            if (due > m_downUntil.value(scan)) kept.push_back({scan, due});
            ++doubled;
            continue;
        }
        if (m_down.contains(scan)) {
            inputs.push_back(scanInput(scan, true));
            restruck << m_downChar.value(scan, ch);
        }
        const bool shift = (mods & 0x01) != 0;
        if (shift && !shiftHeld) inputs.push_back(scanInput(shiftScan, false));
        if (!shift && shiftHeld) inputs.push_back(scanInput(shiftScan, true));
        inputs.push_back(scanInput(scan, false));
        if (shift && !shiftHeld) inputs.push_back(scanInput(shiftScan, true));
        if (!shift && shiftHeld) inputs.push_back(scanInput(shiftScan, false));
        pressed.push_back(scan);
        waits[scan] = std::max(waits.value(scan), waitFor(i, holdMs, each));
        chars += ch;
    }
    if (inputs.empty() && !doubled) return 0;
    if (!inputs.empty() && SendInput(UINT(inputs.size()), inputs.data(), sizeof(INPUT)) != inputs.size()) return 0;
    const quint64 gen = ++m_generation;
    if (generation) *generation = gen;
    for (int i = 0; i < int(pressed.size()); ++i) {
        const WORD scan = pressed[i];
        m_down.insert(scan, gen);
        m_downChar.insert(scan, chars[i]);
        const qint64 due = now + waits.value(scan) * 1000LL;
        m_downUntil.insert(scan, due);
        PlaybackThread::instance().at(due, PlaybackThread::Release, [this, scan, gen] { release(scan, gen); });
    }
    for (const auto& [scan, due] : kept) {
        m_down.insert(scan, gen);
        m_downUntil.insert(scan, due);
        PlaybackThread::instance().at(due, PlaybackThread::Release, [this, scan = scan, gen] { release(scan, gen); });
    }
    counted();
    for (QChar c : restruck) report(Event::Up, c);
    if (!chars.isEmpty()) report(Event::Down, chars);
    sound(keys, holdMs, gen, each, notes, velocities, now);
    return int(pressed.size()) + doubled;
#else
    Q_UNUSED(keys);
    Q_UNUSED(holdMs);
    Q_UNUSED(generation);
    return 0;
#endif
}

void KeySender::liftKey(quint16 scan) {
#ifdef Q_OS_WIN
    const QChar ch = m_downChar.take(scan);
    m_down.remove(scan);
    m_downUntil.remove(scan);
    INPUT up = scanInput(scan, true);
    SendInput(1, &up, sizeof(INPUT));
    counted();
    if (!ch.isNull()) report(Event::Up, ch);
#else
    Q_UNUSED(scan);
#endif
}

void KeySender::releaseHeld(quint64 generation, const QString& only) {
    auto& thread = PlaybackThread::instance();
    if (thread.onThread()) { releaseHeldNow(generation, only); return; }
    thread.run([&] { releaseHeldNow(generation, only); });
    if (QThread::currentThread() == this->thread()) deliver();
}

void KeySender::releaseHeldNow(quint64 generation, const QString& only) {
    auto meant = [&](QChar c) { return only.isEmpty() || only.contains(c); };
    if (auto held = m_heldNotes.find(generation); held != m_heldNotes.end()) {
        MidiDevices* const midi = MidiDevices::made();
        for (auto it = held->begin(); it != held->end();) {
            if (!meant(it.key())) { ++it; continue; }
            if (midi) midi->release(it.value(), generation);
            it = held->erase(it);
        }
        if (held->isEmpty()) m_heldNotes.erase(held);
    }
    QList<QChar> simUp;
    for (auto it = m_simDown.cbegin(); it != m_simDown.cend(); ++it) if (it.value() == generation && meant(it.key())) simUp << it.key();
    for (QChar c : simUp) { m_simDown.remove(c); m_simUntil.remove(c); report(Event::Up, c); }
    QList<quint16> ups;
    for (auto it = m_down.cbegin(); it != m_down.cend(); ++it) if (it.value() == generation && meant(m_downChar.value(it.key()))) ups << it.key();
    for (quint16 scan : ups) liftKey(scan);
    counted();
}

void KeySender::release(quint16 scan, quint64 generation) {
    auto it = m_down.find(scan);
    if (it == m_down.end() || it.value() != generation) return;
    liftKey(scan);
}

#ifdef Q_OS_WIN
namespace {
constexpr qint64 kOwedForUs = 600 * 1000000LL, kSettleUs = 30000, kTapBackUs = 30 * 1000000LL;

bool extendedKey(quint32 vk) {
    switch (vk) {
    case VK_LEFT: case VK_UP: case VK_RIGHT: case VK_DOWN: case VK_PRIOR: case VK_NEXT: case VK_HOME: case VK_END:
    case VK_INSERT: case VK_DELETE: case VK_DIVIDE: case VK_NUMLOCK: case VK_RCONTROL: case VK_RMENU: case VK_LWIN:
    case VK_RWIN: case VK_APPS: case VK_SNAPSHOT:
        return true;
    default:
        return false;
    }
}

bool sendKey(quint32 vk, bool up) {
    DWORD tid = 0;
    if (HWND fg = GetForegroundWindow()) tid = GetWindowThreadProcessId(fg, nullptr);
    const UINT scan = MapVirtualKeyExW(vk, MAPVK_VK_TO_VSC_EX, GetKeyboardLayout(tid));
    INPUT in = scanInput(WORD(scan & 0xFF), up);
    if (!(scan & 0xFF) || (scan & 0xFF00) == 0xE100) {
        in.ki.dwFlags = up ? KEYEVENTF_KEYUP : 0;
        in.ki.wVk = WORD(vk);
    }
    if ((scan & 0xFF00) == 0xE000 || extendedKey(vk)) in.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
    return SendInput(1, &in, sizeof(INPUT)) == 1;
}
}
#endif

bool KeySender::pedalSounds() const {
    const MidiDevices* const midi = MidiDevices::made();
    return !simulate && !(midi && midi->keysOff());
}

bool KeySender::sendPedal(bool up) {
#ifdef Q_OS_WIN
    const quintptr front = reinterpret_cast<quintptr>(GetForegroundWindow());
    if (!up) {
        if (m_owedWindow == front) {
            sendKey(m_owedKey, true);
            m_owedWindow = 0;
        }
        if (!sendKey(m_pedalVk, false)) return false;
        m_pedalSent = m_pedalVk;
        m_pedalWindow = front;
        m_pedalSentUs = PlaybackThread::nowUs();
        return true;
    }
    const bool done = sendKey(m_pedalSent, true);
    if (m_pedalWindow != front && IsWindow(reinterpret_cast<HWND>(m_pedalWindow))) {
        m_owedWindow = m_pedalWindow;
        m_owedKey = m_pedalSent;
        m_owedUntilUs = PlaybackThread::nowUs() + kOwedForUs;
    }
    m_pedalSent = 0;
    m_pedalWindow = 0;
    return done;
#else
    Q_UNUSED(up);
    return false;
#endif
}

bool KeySender::pedalOwed() const {
    if (m_owedWindow || m_tapVk) return true;
    const qint64 now = PlaybackThread::nowUs();
    return std::any_of(m_tapped.cbegin(), m_tapped.cend(), [now](const Tapped& t) { return now < t.untilUs; });
}

bool KeySender::tapKey(quint32 vk, bool up) {
    if (testTap) { testTap(vk, up); return true; }
#ifdef Q_OS_WIN
    return sendKey(vk, up);
#else
    return false;
#endif
}

void KeySender::endTap() {
    if (!m_tapVk) return;
    tapKey(std::exchange(m_tapVk, 0), true);
    m_tapUs = PlaybackThread::nowUs();
}

void KeySender::settleTaps(bool targetInFront) {
#ifdef Q_OS_WIN
    if (!m_pedalTaps && m_tapped.isEmpty() && !m_tapVk) return;
    const qint64 now = PlaybackThread::nowUs(), rest = kTapMs * 1000LL;
    const quintptr front = testFront ? testFront() : reinterpret_cast<quintptr>(GetForegroundWindow());
    if (targetInFront && m_pedalVk) m_tapWindow = front;
    const auto soon = [this, rest](qint64 from) {
        if (std::exchange(m_tapSoon, true)) return;
        PlaybackThread::instance().at(from + rest, PlaybackThread::Release, [this] { m_tapSoon = false; settleTaps(false); });
    };
    if (m_tapUs && now < m_tapUs + rest) return soon(m_tapUs);
    if (m_tapVk) {
        endTap();
        return soon(m_tapUs);
    }
    if (!testFront) m_tapped.removeIf([](const auto& it) { return !IsWindow(reinterpret_cast<HWND>(it.key())); });
    if (!front) return;
    const bool want = m_pedalVk && m_pedalTaps && (testFront || pedalSounds());
    const auto on = m_tapped.find(front);
    if (want && on != m_tapped.end() && on->vk == m_pedalVk) {
        on->untilUs = now + kTapBackUs;
        return;
    }
    if (on == m_tapped.end() ? !want || front != m_tapWindow : !want && now >= on->untilUs) return;
    const quint32 vk = on == m_tapped.end() ? m_pedalVk : on->vk;
    if (!tapKey(vk, false)) return;
    if (on == m_tapped.end()) m_tapped.insert(front, {vk, now + kTapBackUs});
    else m_tapped.erase(on);
    m_tapVk = vk;
    m_tapUs = now;
    soon(now);
#endif
}

void KeySender::liftPedal() {
    if (!m_pedalVk) return;
    if (m_pedalSent) sendPedal(true);
    m_pedalVk = 0;
    pedalHeld = false;
    report(Event::Pedal, QStringLiteral("up"));
}

void KeySender::setPedal(quint32 vk, bool taps) {
    auto& thread = PlaybackThread::instance();
    if (!thread.onThread()) {
        thread.run([this, vk, taps] { setPedal(vk, taps); });
        if (QThread::currentThread() == this->thread()) deliver();
        return;
    }
    if (vk == m_pedalVk && (!vk || taps == m_pedalTaps)) return;
    liftPedal();
    if (!vk) return settleTaps(false);
    m_pedalVk = vk;
    m_pedalTaps = taps;
    pedalHeld = true;
    settleTaps(true);
    if (!taps && pedalSounds()) sendPedal(false);
    report(Event::Pedal, QStringLiteral("down"));
}

void KeySender::keepPedal() {
    Q_ASSERT(PlaybackThread::instance().onThread());
    settleTaps(true);
#ifdef Q_OS_WIN
    const HWND front = GetForegroundWindow();
    if (m_owedWindow) {
        if (reinterpret_cast<quintptr>(front) == m_owedWindow) {
            if (m_pedalSent != m_owedKey) sendKey(m_owedKey, true);
            m_owedWindow = 0;
        } else if (PlaybackThread::nowUs() > m_owedUntilUs || !IsWindow(reinterpret_cast<HWND>(m_owedWindow))) {
            m_owedWindow = 0;
        }
    }
    if (!m_pedalVk || m_pedalTaps || !front) return;
    if (!pedalSounds()) {
        if (m_pedalSent) sendPedal(true);
        return;
    }
    const bool moved = reinterpret_cast<quintptr>(front) != m_pedalWindow;
    if (m_pedalSent && !moved && (PlaybackThread::nowUs() - m_pedalSentUs < kSettleUs || (GetAsyncKeyState(int(m_pedalVk)) & 0x8000))) return;
    if (m_pedalSent && moved) sendPedal(true);
    sendPedal(false);
#endif
}

void KeySender::releaseAll() {
    auto& thread = PlaybackThread::instance();
    if (!thread.onThread()) {
        thread.run([this] { releaseAll(); });
        if (QThread::currentThread() == this->thread()) deliver();
        return;
    }
    setPedal(0);
    endTap();
    releaseNotes();
}

void KeySender::releaseNotes() {
    Q_ASSERT(PlaybackThread::instance().onThread());
    const QList<QChar> sim = m_simDown.keys();
    m_simDown.clear();
    m_simUntil.clear();
    for (QChar c : sim) report(Event::Up, c);
    const QList<quint16> ups = m_down.keys();
    for (quint16 scan : ups) liftKey(scan);
    m_heldNotes.clear();
    if (MidiDevices* midi = MidiDevices::made()) midi->releaseAll();
    counted();
}
