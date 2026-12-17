#pragma once
// Small helpers for calling the Windows runtime (WinRT) from MinGW, by its binary interface:
// shared by the PDF reader (Pdf.cpp) and text recognition (Ocr.cpp).
//
// Interfaces declared by hand must live in a named namespace, never an anonymous one: there the
// compiler takes an abstract interface for the whole class tree and turns calls into pure
// virtual calls.
#ifdef _WIN32
#include <windows.h>
#include <asyncinfo.h>
#include <roapi.h>
#include <winstring.h>

#include <QString>
#include <thread>

namespace Transcribe::WinRt {

template <typename T> void release(T*& p) {
    if (p) { p->Release(); p = nullptr; }
}

// Waits for an asynchronous Windows operation on this thread.
template <typename T> HRESULT waitFor(T* op) {
    if (!op) return E_POINTER;
    IAsyncInfo* info = nullptr;
    HRESULT hr = op->QueryInterface(__uuidof(IAsyncInfo), reinterpret_cast<void**>(&info));
    if (FAILED(hr)) return hr;
    AsyncStatus st = Started;
    while (SUCCEEDED(info->get_Status(&st)) && st == Started) Sleep(1);
    HRESULT err = S_OK;
    if (st != Completed) info->get_ErrorCode(&err);
    info->Release();
    return st == Completed ? S_OK : (FAILED(err) ? err : E_FAIL);
}

inline HSTRING hstring(const wchar_t* s) {
    HSTRING h = nullptr;
    WindowsCreateString(s, UINT32(wcslen(s)), &h);
    return h;
}

inline QString toQString(HSTRING h) {
    UINT32 n = 0;
    const wchar_t* raw = WindowsGetStringRawBuffer(h, &n);
    return raw ? QString::fromWCharArray(raw, int(n)) : QString();
}

// The objects live in the multithreaded apartment. A thread already in it (shhh's worker threads)
// calls them directly; any other (the UI thread is single-threaded, for drag and drop and the
// clipboard) runs the call on a short-lived helper thread and waits for it. Inside `f`: Windows
// calls and plain data only (Qt objects made on a thread that's about to end would outlive it).
template <typename F> void inMta(F&& f) {
    APTTYPE type;
    APTTYPEQUALIFIER qualifier;
    if (SUCCEEDED(CoGetApartmentType(&type, &qualifier)) && type == APTTYPE_MTA) { f(); return; }
    std::thread helper([&] {
        const HRESULT init = RoInitialize(RO_INIT_MULTITHREADED);
        f();
        if (SUCCEEDED(init)) RoUninitialize();
    });
    helper.join();
}

// Keeps the multithreaded apartment (and so the objects in it) alive while it exists.
class MtaUsage {
public:
    MtaUsage() { CoIncrementMTAUsage(&m_cookie); }
    ~MtaUsage() { if (m_cookie) CoDecrementMTAUsage(m_cookie); }
    MtaUsage(const MtaUsage&) = delete;
    MtaUsage& operator=(const MtaUsage&) = delete;
private:
    CO_MTA_USAGE_COOKIE m_cookie = nullptr;
};

// With none of its objects left: lets Windows unload the runtime libraries used, now rather than
// at exit (where their clean-up can crash in a graphics driver whose threads are gone by then).
inline void freeUnusedLibraries() {
    MtaUsage mta;
    inMta([] {
        for (int i = 0; i < 2; ++i) CoFreeUnusedLibrariesEx(0, 0);
    });
}

} // namespace Transcribe::WinRt
#endif
