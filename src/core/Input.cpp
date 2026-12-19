#include "Input.h"
#include "MidiDevices.h"
#include "Notation.h"
#include "PlaybackThread.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QThread>
#include <vector>

#ifdef Q_OS_WIN
#include <windows.h>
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

bool isWindow(quintptr handle) {
#ifdef Q_OS_WIN
    return handle && IsWindow(reinterpret_cast<HWND>(handle));
#else
    Q_UNUSED(handle);
    return false;
#endif
}

quintptr findTarget(const QString& exe, const QString& title, quintptr prefer) {
#ifdef Q_OS_WIN
    if (exe.isEmpty()) return 0;
    if (prefer && IsWindow(reinterpret_cast<HWND>(prefer))) {
        DWORD pid = 0;
        GetWindowThreadProcessId(reinterpret_cast<HWND>(prefer), &pid);
        if (pid && processName(pid).compare(exe, Qt::CaseInsensitive) == 0) return prefer;
    }
    quintptr byExe = 0;
    for (const WindowInfo& w : list()) {
        if (w.exe.compare(exe, Qt::CaseInsensitive) != 0) continue;
        if (!title.isEmpty() && w.title == title) return w.handle;
        if (!byExe) byExe = w.handle;
    }
    return byExe;
#else
    Q_UNUSED(exe);
    Q_UNUSED(title);
    Q_UNUSED(prefer);
    return 0;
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

}

namespace {
constexpr ULONG_PTR kOwnInput = 0x53484848;
}

qint64 KeyListener::nowMs() { return PlaybackThread::nowUs() / 1000; }

#ifdef Q_OS_WIN
namespace {
HHOOK g_hook = nullptr;
QHash<quint32, bool> g_held;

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
                    if (consumed) return 1;
                }
            }
        }
        return CallNextHookEx(g_hook, code, wp, lp);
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

bool KeyListener::install() {
#ifdef Q_OS_WIN
    if (m_installed) return true;
    PlaybackThread::instance().run([this] {
    if (!g_hook) {
        g_held.clear();
        for (const int vk : {VK_LSHIFT, VK_RSHIFT, VK_LCONTROL, VK_RCONTROL, VK_LMENU, VK_RMENU, VK_LWIN, VK_RWIN})
            if (GetAsyncKeyState(vk) & 0x8000) g_held[quint32(vk)] = true;
    }
    if (!g_hook) g_hook = SetWindowsHookExW(WH_KEYBOARD_LL, HookAccess::proc, GetModuleHandleW(nullptr), 0);
    m_installed = g_hook != nullptr;
    });
    return m_installed;
#else
    return false;
#endif
}

void KeyListener::keepInstalled(const QString& reason, bool on) {
    if (on) {
        m_keep.insert(reason);
        install();
    } else {
        m_keep.remove(reason);
    }
}

void KeyListener::uninstall() {
    if (!m_keep.isEmpty()) return;
#ifdef Q_OS_WIN
    if (!m_installed) return;
    PlaybackThread::instance().run([this] {
        if (g_hook) UnhookWindowsHookEx(g_hook);
        g_hook = nullptr;
        m_installed = false;
    });
#endif
}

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
        m_events << Event{kind, keys, PlaybackThread::nowUs(), m_window};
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
            case Event::Sent: sent << e.keys; sentTo << e.to; sentAt << e.atUs; break;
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

QString KeySender::lastError() const {
    QString e;
    PlaybackThread::instance().run([&] { e = m_lastError; });
    return e;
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
    m_lastError.clear();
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
    if (m_window) return postPress(keys, holdMs, generation, each, notes, velocities);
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
        if (noDoubles && m_down.contains(scan) && !m_downIn.value(scan) && m_downChar.value(scan) == ch) {
            const qint64 due = now + waitFor(i, holdMs, each) * 1000LL;
            if (due > m_downUntil.value(scan)) kept.push_back({scan, due});
            ++doubled;
            continue;
        }
        if (m_down.contains(scan)) {
            if (m_downIn.value(scan)) liftKey(scan);
            else { inputs.push_back(scanInput(scan, true)); restruck << m_downChar.value(scan, ch); }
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
        m_downIn.remove(scan);
        m_downVk.remove(scan);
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

int KeySender::postPress(const QString& keys, int holdMs, quint64* generation, const QVector<int>& each,
                         const QVector<int>& notes, const QVector<int>& velocities) {
#ifdef Q_OS_WIN
    const qint64 now = PlaybackThread::nowUs();
    const HWND w = reinterpret_cast<HWND>(m_window.load());
    if (!IsWindow(w)) { m_lastError = QStringLiteral("the window was closed"); return 0; }
    const HKL hkl = GetKeyboardLayout(GetWindowThreadProcessId(w, nullptr));
    QVector<QPair<WORD, BYTE>> pressed;
    QHash<WORD, int> waits;
    QString chars;
    QVector<QPair<WORD, qint64>> kept;
    int doubled = 0;
    for (int i = 0; i < keys.size(); ++i) {
        const QChar ch = keys[i];
        const SHORT scanResult = VkKeyScanExW(wchar_t(ch.unicode()), hkl);
        if (scanResult == -1) continue;
        const BYTE vk = LOBYTE(scanResult);
        if (HIBYTE(scanResult) & 0x06) continue;
        const WORD scan = WORD(MapVirtualKeyExW(vk, MAPVK_VK_TO_VSC, hkl));
        if (!scan) continue;
        if (noDoubles && m_down.contains(scan) && m_downIn.value(scan) == m_window && m_downChar.value(scan) == ch) {
            const qint64 due = now + waitFor(i, holdMs, each) * 1000LL;
            if (due > m_downUntil.value(scan)) kept.push_back({scan, due});
            ++doubled;
            continue;
        }
        if (m_down.contains(scan)) liftKey(scan);
        const LPARAM down = 1 | (LPARAM(scan) << 16);
        const bool shifted = (HIBYTE(scanResult) & 0x01) != 0;
        const WORD shiftScan = WORD(MapVirtualKeyExW(VK_SHIFT, MAPVK_VK_TO_VSC, hkl));
        const LPARAM shiftDown = 1 | (LPARAM(shiftScan) << 16), shiftUp = shiftDown | (1LL << 30) | (1LL << 31);
        const bool posted = shifted ? PostMessageW(w, WM_KEYDOWN, VK_SHIFT, shiftDown) && PostMessageW(w, WM_CHAR, WPARAM(ch.unicode()), down)
                                          && PostMessageW(w, WM_KEYUP, VK_SHIFT, shiftUp)
                                    : PostMessageW(w, WM_KEYDOWN, vk, down);
        if (!posted) {
            const DWORD err = GetLastError();
            m_lastError = err == ERROR_ACCESS_DENIED
                ? QStringLiteral("Windows won't let shhh send keys to it (it runs as administrator — run shhh as administrator too, or keep it in front)")
                : QStringLiteral("Windows refused the keys (error %1)").arg(err);
            break;
        }
        pressed.push_back({scan, shifted ? BYTE(0) : vk});
        waits[scan] = std::max(waits.value(scan), waitFor(i, holdMs, each));
        chars += ch;
    }
    if (pressed.isEmpty() && !doubled) return 0;
    const quint64 gen = ++m_generation;
    if (generation) *generation = gen;
    for (const auto& [scan, due] : kept) {
        m_down.insert(scan, gen);
        m_downUntil.insert(scan, due);
        PlaybackThread::instance().at(due, PlaybackThread::Release, [this, scan = scan, gen] { release(scan, gen); });
    }
    for (int i = 0; i < pressed.size(); ++i) {
        const auto [scan, vk] = pressed[i];
        m_down.insert(scan, gen);
        m_downIn.insert(scan, m_window);
        m_downVk.insert(scan, vk);
        m_downChar.insert(scan, chars[i]);
        const qint64 due = now + waits.value(scan) * 1000LL;
        m_downUntil.insert(scan, due);
        PlaybackThread::instance().at(due, PlaybackThread::Release, [this, scan, gen] { release(scan, gen); });
    }
    counted();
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
    const quintptr in = m_downIn.take(scan);
    const quint8 vk = m_downVk.take(scan);
    const QChar ch = m_downChar.take(scan);
    m_down.remove(scan);
    m_downUntil.remove(scan);
    if (in) {
        if (vk && IsWindow(reinterpret_cast<HWND>(in)))
            PostMessageW(reinterpret_cast<HWND>(in), WM_KEYUP, vk, LPARAM(1 | (LPARAM(scan) << 16) | (1LL << 30) | (1LL << 31)));
    } else {
        INPUT up = scanInput(scan, true);
        SendInput(1, &up, sizeof(INPUT));
    }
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

void KeySender::releaseAll() {
    auto& thread = PlaybackThread::instance();
    if (!thread.onThread()) {
        thread.run([this] { releaseAll(); });
        if (QThread::currentThread() == this->thread()) deliver();
        return;
    }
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
