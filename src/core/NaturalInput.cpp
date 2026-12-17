#include "NaturalInput.h"
#include "Notation.h"

#include <algorithm>
#include <cmath>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace NaturalInput {

namespace {
#ifdef Q_OS_WIN
HKL foregroundLayout() {
    DWORD tid = 0;
    if (HWND fg = GetForegroundWindow()) tid = GetWindowThreadProcessId(fg, nullptr);
    return GetKeyboardLayout(tid);
}
#endif
// US keyboard: what the digit keys type with Shift.
[[maybe_unused]] const QString& shiftedDigits() {
    static const QString s = QStringLiteral(")!@#$%^&*(");
    return s;
}
} // namespace

QChar keyFor(quint32 vk, bool shift) {
#ifdef Q_OS_WIN
    const HKL hkl = foregroundLayout();
    BYTE state[256] = {};
    if (shift) state[VK_SHIFT] = 0x80;   // Shift only: Caps Lock never changes the note
    wchar_t buf[4] = {};
    const UINT scan = MapVirtualKeyExW(vk, MAPVK_VK_TO_VSC, hkl);
    // Flag 4: the keyboard's own state (dead keys) is left as it was.
    const int n = ToUnicodeEx(vk, scan, state, buf, 4, 4, hkl);
    if (n != 1) return {};
    const QChar c(buf[0]);
    return c.isPrint() && !c.isSpace() ? c : QChar();
#else
    if (vk >= 'A' && vk <= 'Z') return shift ? QChar(char16_t(vk)) : QChar(char16_t(vk)).toLower();
    if (vk >= '0' && vk <= '9') return shift ? shiftedDigits().at(int(vk - '0')) : QChar(char16_t(vk));
    return {};
#endif
}

QChar base(QChar key) {
    if (key.isLetter()) return key.toLower();
#ifdef Q_OS_WIN
    const SHORT r = VkKeyScanExW(wchar_t(key.unicode()), foregroundLayout());
    if (r != -1 && (HIBYTE(r) & 0x01) && !(HIBYTE(r) & 0x06)) {
        const QChar plain = keyFor(LOBYTE(r), false);
        if (!plain.isNull()) return plain;
    }
    return key;
#else
    const int d = int(shiftedDigits().indexOf(key));
    return d >= 0 ? QChar(char16_t('0' + d)) : key;
#endif
}

bool same(QChar a, QChar b, bool ignoreCase) {
    return a == b || (ignoreCase && base(a) == base(b));
}

int distance(QChar a, QChar b) {
    const int pa = Notation::pitchOf(a), pb = Notation::pitchOf(b);
    return pa < 0 || pb < 0 ? -1 : std::abs(pa - pb);
}

Result compare(const QString& expected, const QString& pressed, bool ignoreCase) {
    Result r;
    QString pool;   // pressed keys, each once
    for (const QChar c : pressed) if (!pool.contains(c)) pool += c;
    QString seen;
    for (const QChar e : expected) {
        if (seen.contains(e)) continue;
        seen += e;
        int at = int(pool.indexOf(e));
        if (at < 0 && ignoreCase)
            for (int i = 0; i < pool.size() && at < 0; ++i) if (base(pool[i]) == base(e)) at = i;
        if (at >= 0) {
            r.hit += e;
            pool.remove(at, 1);
            continue;
        }
        r.missing += e;
        if (!ignoreCase)
            for (const QChar p : pool) if (p != e && base(p) == base(e) && !r.wrongCase.contains(p)) r.wrongCase += p;
    }
    r.extra = pool;
    return r;
}

QString assist(const QString& expected, const Result& r, const AssistSettings& s, QString* standsFor) {
    Q_UNUSED(expected);
    if (standsFor) standsFor->clear();
    if (!s.enabled || r.missing.isEmpty()) return {};
    const int n = int(r.hit.size() + r.missing.size());
    if (n == 0) return {};
    if (n == 1 ? !s.notes : !s.chords) return {};
    // Keys nearly hit: a wrong key pressed within the tolerance of a missing one (any wrong key,
    // with anyKey or enforce) stands for it — the nearest one does.
    QString nearly, from, pool = r.extra;
    const int reach = s.anyKey || s.enforce ? Notation::keyCount() : s.tolerance;
    if ((s.missed || s.enforce) && reach > 0) {
        for (const QChar m : r.missing) {
            int best = -1, bestDistance = reach + 1;
            for (int i = 0; i < pool.size(); ++i) {
                const int d = distance(pool[i], m);
                if (d >= 1 && d < bestDistance) { best = i; bestDistance = d; }
            }
            if (best < 0) continue;
            nearly += m;
            from += pool[best];
            pool.remove(best, 1);
        }
    }
    QString untouched;
    for (const QChar m : r.missing) if (!nearly.contains(m)) untouched += m;
    if (s.enforce) {
        // Every wrong key put right; the keys nothing stands for, when partial chords are filled in.
        const QString play = nearly + (s.partial ? untouched : QString());
        if (play.isEmpty()) return {};
        if (standsFor) *standsFor = from + QString(play.size() - from.size(), QChar());
        return play;
    }
    // Without help for partial chords, only keys nearly hit are put right.
    if (!untouched.isEmpty() && !s.partial) return {};
    const int close = int(r.hit.size() + nearly.size());
    if (close == 0) return {};
    // Close enough: at least (100 − strength)% of the keys right or nearly right.
    if (close * 100 < (100 - std::clamp(s.strength, 10, 100)) * n) return {};
    const QString play = nearly + untouched;
    const int count = std::max(1, int(std::ceil(std::clamp(s.intensity, 25, 100) * play.size() / 100.0)));
    if (standsFor) {
        *standsFor = (from + QString(untouched.size(), QChar())).left(count);
    }
    return play.left(count);
}

// ------------------------------------------------------------ KeyGrouper
void KeyGrouper::press(const Press& p) {
    if (m_down.contains(p.vk)) return;   // held down (or auto-repeat): it already counted
    m_down.insert(p.vk);
    // A window that ran out before this press ends first.
    if ((m_open || m_tail) && p.at - m_start >= windowMs) {
        if (m_open) end(false);
        m_tail = false;
    }
    if (m_open) {
        m_keys.push_back(p);
        if (complete && complete(m_keys)) end(true);
        return;
    }
    if (m_tail) {
        if (!(startsNext && startsNext(p))) {
            if (absorbed) absorbed(p);
            return;
        }
        m_tail = false;
    }
    begin(p);
}

void KeyGrouper::begin(const Press& p) {
    m_keys = {p};
    m_start = p.at;
    m_open = true;
    m_tail = false;
    if (complete && complete(m_keys)) end(true);
}

void KeyGrouper::end(bool early) {
    const QVector<Press> keys = m_keys;
    m_keys.clear();
    m_open = false;
    m_tail = early;
    if (resolved) resolved(keys);
}

void KeyGrouper::expire(qint64 now) {
    if (m_open && now - m_start >= windowMs) end(false);
    else if (m_tail && now - m_start >= windowMs) m_tail = false;
}

qint64 KeyGrouper::deadline() const { return m_open || m_tail ? m_start + windowMs : -1; }

void KeyGrouper::reset() {
    m_keys.clear();
    m_open = false;
    m_tail = false;
}

} // namespace NaturalInput
