#include "FullSpeed.h"

#include <QtGlobal>
#include <mutex>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {
std::mutex g_lock;
int g_users = 0, g_exact = 0;

void tell() {
#ifdef Q_OS_WIN
    struct { ULONG Version, ControlMask, StateMask; } state{1, (g_users ? 0x1u : 0u) | (g_exact ? 0x4u : 0u), 0};
    SetProcessInformation(GetCurrentProcess(), PROCESS_INFORMATION_CLASS(4), &state, sizeof state);
#endif
}
}

FullSpeed::FullSpeed(bool exactTimer) : m_exactTimer(exactTimer) {
    const std::lock_guard l(g_lock);
    ++g_users;
    if (exactTimer) ++g_exact;
    tell();
}

FullSpeed::~FullSpeed() {
    const std::lock_guard l(g_lock);
    --g_users;
    if (m_exactTimer) --g_exact;
    tell();
}

bool FullSpeed::on() { const std::lock_guard l(g_lock); return g_users > 0; }
bool FullSpeed::exactTimer() { const std::lock_guard l(g_lock); return g_exact > 0; }
