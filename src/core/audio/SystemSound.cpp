#include "SystemSound.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <algorithm>
#include <atomic>
#include <cstring>

#ifdef Q_OS_WIN
#include <windows.h>
#include <objidl.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#ifndef AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM
#define AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM 0x80000000
#endif
#ifndef AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY
#define AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY 0x08000000
#endif
#endif

namespace Audio {

#ifdef Q_OS_WIN
namespace {
constexpr REFERENCE_TIME kSecond = 10000000;
constexpr qint64 kGap = kSecond / 50;
constexpr qint64 kQuiet = kSecond / 12;
constexpr qint64 kLongestGap = 5 * kSecond;
constexpr qint64 kMostLag = kSecond / 2;

struct LoopbackParams {
    int type;
    DWORD process;
    int mode;
};
constexpr int kProcessLoopback = 1;
constexpr int kLeaveOut = 1;

template <typename T> void drop(T*& p) {
    if (p) p->Release();
    p = nullptr;
}

class Activation final : public IActivateAudioInterfaceCompletionHandler, public IAgileObject {
public:
    Activation() : m_done(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {}
    HANDLE done() const { return m_done; }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG left = --m_refs;
        if (!left) delete this;
        return left;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (id == __uuidof(IUnknown) || id == __uuidof(IActivateAudioInterfaceCompletionHandler)) *out = static_cast<IActivateAudioInterfaceCompletionHandler*>(this);
        else if (id == __uuidof(IAgileObject)) *out = static_cast<IAgileObject*>(this);
        else {
            *out = nullptr;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE ActivateCompleted(IActivateAudioInterfaceAsyncOperation*) override {
        SetEvent(m_done);
        return S_OK;
    }
private:
    ~Activation() { CloseHandle(m_done); }
    std::atomic<ULONG> m_refs{1};
    HANDLE m_done;
};

qint64 now() {
    static const qint64 perSecond = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return f.QuadPart;
    }();
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return c.QuadPart / perSecond * kSecond + c.QuadPart % perSecond * kSecond / perSecond;
}

WAVEFORMATEX wanted() {
    WAVEFORMATEX f{};
    f.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
    f.nChannels = 2;
    f.nSamplesPerSec = SoundSource::kRate;
    f.wBitsPerSample = 32;
    f.nBlockAlign = 8;
    f.nAvgBytesPerSec = f.nSamplesPerSec * f.nBlockAlign;
    return f;
}

class Loopback final : public SoundSource {
public:
    ~Loopback() override { close(); }

    bool open(QString* error) override {
        if (!m_com) m_com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        const HRESULT hr = start();
        if (SUCCEEDED(hr)) return true;
        release();
        *error = hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND) ? QStringLiteral("Windows has no speakers or headphones to listen to. Connect some and try again.")
                                                          : QStringLiteral("Windows didn't let shhh hear the sound (error %1). Try again.").arg(quint32(hr), 8, 16, QLatin1Char('0'));
        return false;
    }

    bool read(std::vector<float>* stereo, int waitMs, QString* error) override {
        QElapsedTimer clock;
        clock.start();
        const size_t had = stereo->size();
        while (true) {
            const HRESULT hr = m_capture ? take(stereo) : AUDCLNT_E_DEVICE_INVALIDATED;
            if (FAILED(hr) || moved()) {
                release();
                if (FAILED(start())) {
                    release();
                    if (!m_lost.isValid()) m_lost.start();
                    if (m_lost.elapsed() > 15000) {
                        *error = QStringLiteral("The sound device is gone. Connect it and start listening again.");
                        return false;
                    }
                    Sleep(200);
                } else {
                    m_lost.invalidate();
                    ++m_trouble.reopened;
                }
            }
            if (stereo->size() > had || clock.elapsed() >= waitMs) break;
            Sleep(8);
        }
        const qint64 quiet = now() - m_lag - m_next;
        if (stereo->size() == had && quiet > kQuiet) {
            hush(stereo, quiet - kQuiet / 2);
            m_starved = true;
        }
        return true;
    }

    Trouble trouble() const override { return m_trouble; }

    void close() override {
        release();
        if (m_com) CoUninitialize();
        m_com = false;
    }

private:
    HRESULT start() {
        m_next = now();
        m_lag = 0;
        m_starved = true;
        HRESULT hr = overDevice();
        if (FAILED(hr) && hr != HRESULT_FROM_WIN32(ERROR_NOT_FOUND)) {
            release();
            hr = overProcesses();
        }
        if (FAILED(hr)) return hr;
        hr = m_client->GetService(__uuidof(IAudioCaptureClient), reinterpret_cast<void**>(&m_capture));
        if (SUCCEEDED(hr)) hr = m_client->Start();
        m_checked.start();
        return hr;
    }

    HRESULT overProcesses() {
        using Activate = HRESULT(STDAPICALLTYPE*)(LPCWSTR, REFIID, PROPVARIANT*, IActivateAudioInterfaceCompletionHandler*, IActivateAudioInterfaceAsyncOperation**);
        static const auto activate = reinterpret_cast<Activate>(reinterpret_cast<void (*)()>(GetProcAddress(LoadLibraryW(L"mmdevapi.dll"), "ActivateAudioInterfaceAsync")));
        if (!activate) return E_NOTIMPL;
        LoopbackParams params{kProcessLoopback, GetCurrentProcessId(), kLeaveOut};
        PROPVARIANT v{};
        v.vt = VT_BLOB;
        v.blob.cbSize = sizeof params;
        v.blob.pBlobData = reinterpret_cast<BYTE*>(&params);
        auto* waiting = new Activation;
        IActivateAudioInterfaceAsyncOperation* op = nullptr;
        HRESULT hr = activate(L"VAD\\Process_Loopback", __uuidof(IAudioClient), &v, waiting, &op);
        if (SUCCEEDED(hr)) hr = WaitForSingleObject(waiting->done(), 5000) == WAIT_OBJECT_0 ? S_OK : HRESULT_FROM_WIN32(ERROR_TIMEOUT);
        if (SUCCEEDED(hr)) {
            HRESULT result = E_FAIL;
            IUnknown* got = nullptr;
            hr = op->GetActivateResult(&result, &got);
            if (SUCCEEDED(hr)) hr = result;
            if (SUCCEEDED(hr) && got) hr = got->QueryInterface(__uuidof(IAudioClient), reinterpret_cast<void**>(&m_client));
            drop(got);
        }
        drop(op);
        drop(waiting);
        if (FAILED(hr)) return hr;
        WAVEFORMATEX format = wanted();
        m_device.clear();
        return m_client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, kSecond, 0, &format, nullptr);
    }

    HRESULT overDevice() {
        IMMDevice* device = nullptr;
        HRESULT hr = speakers(&device);
        if (SUCCEEDED(hr)) {
            m_device = nameOf(device);
            hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&m_client));
        }
        drop(device);
        if (FAILED(hr)) return hr;
        WAVEFORMATEX format = wanted();
        return m_client->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                    DWORD(AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY),
                                    kSecond, 0, &format, nullptr);
    }

    HRESULT speakers(IMMDevice** out) {
        HRESULT hr = S_OK;
        if (!m_devices)
            hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&m_devices));
        return SUCCEEDED(hr) ? m_devices->GetDefaultAudioEndpoint(eRender, eConsole, out) : hr;
    }

    static QString nameOf(IMMDevice* device) {
        LPWSTR id = nullptr;
        QString name;
        if (device && SUCCEEDED(device->GetId(&id))) name = QString::fromWCharArray(id);
        CoTaskMemFree(id);
        return name;
    }

    bool moved() {
        if (m_device.isEmpty() || m_checked.elapsed() < 1000) return false;
        m_checked.start();
        IMMDevice* device = nullptr;
        const bool other = SUCCEEDED(speakers(&device)) && nameOf(device) != m_device;
        drop(device);
        return other;
    }

    HRESULT take(std::vector<float>* stereo) {
        while (true) {
            UINT32 frames = 0;
            HRESULT hr = m_capture->GetNextPacketSize(&frames);
            if (FAILED(hr) || !frames) return hr;
            BYTE* data = nullptr;
            DWORD flags = 0;
            UINT64 at = 0;
            hr = m_capture->GetBuffer(&data, &frames, &flags, nullptr, &at);
            if (FAILED(hr)) return hr;
            if (hr == AUDCLNT_S_BUFFER_EMPTY) return S_OK;
            const qint64 length = qint64(frames) * kSecond / kRate;
            const bool timed = !(flags & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR) && at > 0, broken = flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY;
            const qint64 missing = timed ? qint64(at) - m_next : 0;
            if (broken && !m_starved) ++m_trouble.breaks;
            if (missing > kGap && (broken || m_starved || missing > kQuiet)) {
                if (!m_starved) {
                    ++m_trouble.gaps;
                    m_trouble.filled += double(missing) / kSecond;
                }
                hush(stereo, missing);
            }
            m_starved = false;
            if (timed) m_lag = std::clamp(std::max(m_lag - kSecond / 20000, now() - qint64(at) - length), qint64(0), kMostLag);
            m_trouble.lag = std::max(m_trouble.lag, double(m_lag) / kSecond);
            const size_t end = stereo->size();
            stereo->resize(end + size_t(frames) * 2);
            if (flags & AUDCLNT_BUFFERFLAGS_SILENT) std::fill(stereo->begin() + qptrdiff(end), stereo->end(), 0.f);
            else std::memcpy(stereo->data() + end, data, size_t(frames) * 2 * sizeof(float));
            m_next = (timed ? qint64(at) : m_next) + length;
            hr = m_capture->ReleaseBuffer(frames);
            if (FAILED(hr)) return hr;
        }
    }

    void hush(std::vector<float>* stereo, qint64 length) {
        const qint64 shown = std::min(length, kLongestGap);
        stereo->insert(stereo->end(), size_t(shown * kRate / kSecond) * 2, 0.f);
        m_next += length;
    }

    void release() {
        if (m_client) m_client->Stop();
        drop(m_capture);
        drop(m_client);
        drop(m_devices);
    }

    bool m_com = false;
    IAudioClient* m_client = nullptr;
    IAudioCaptureClient* m_capture = nullptr;
    IMMDeviceEnumerator* m_devices = nullptr;
    QString m_device;
    qint64 m_next = 0, m_lag = 0;
    bool m_starved = true;
    Trouble m_trouble;
    QElapsedTimer m_checked, m_lost;
};
}

std::unique_ptr<SoundSource> systemSound() { return std::make_unique<Loopback>(); }
#else
std::unique_ptr<SoundSource> systemSound() { return nullptr; }
#endif

}
