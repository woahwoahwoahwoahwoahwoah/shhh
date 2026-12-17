#include "SoundListener.h"
#include "SoundSink.h"

#include <QElapsedTimer>
#include <QFile>
#include <QThread>

#ifdef Q_OS_WIN
#include <windows.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#endif

namespace Audio {

SoundListener::SoundListener(QObject* parent) : QObject(parent) {}

SoundListener::~SoundListener() { cancel(); }

bool SoundListener::start(const QString& path, QString* error) {
    if (running()) { if (error) *error = QStringLiteral("shhh is listening already"); return false; }
    if (m_thread) { m_thread->wait(); delete m_thread; m_thread = nullptr; }
    m_path = path;
    ++m_run;
    m_stop = m_keep = m_again = false;
    m_seconds = m_level = m_quiet = 0;
    { QMutexLocker l(&m_lock); m_error.clear(); }
    m_state = int(State::Waiting);
    m_thread = QThread::create([this] { work(); });
    m_thread->setObjectName(QStringLiteral("shhh sound listener"));
    m_thread->start();
    emit changed();
    return true;
}

void SoundListener::startOver() { if (running()) m_again = true; }

void SoundListener::finish() {
    if (!running()) return;
    m_keep = true;
    m_stop = true;
}

void SoundListener::cancel() {
    const bool was = running();
    m_keep = false;
    m_stop = true;
    if (m_thread) {
        m_thread->wait();
        delete m_thread;
        m_thread = nullptr;
    }
    if (was) {
        QFile::remove(m_path);
        m_state = int(State::Idle);
        emit changed();
    }
}

// From the listening thread: the last thing it does.
void SoundListener::end(bool ok, const QString& error) {
    { QMutexLocker l(&m_lock); m_error = error; }
    if (!ok) QFile::remove(m_path);
    m_level = 0;
    QMetaObject::invokeMethod(this, [this, ok, run = m_run.load()] {
        if (run != m_run || !running()) return;   // cancelled meanwhile
        m_state = int(ok ? State::Done : State::Failed);
        emit changed();
        emit finished(ok);
    }, Qt::QueuedConnection);
}

#ifdef Q_OS_WIN
namespace {
template <class T> struct Com {
    T* p = nullptr;
    ~Com() { if (p) p->Release(); }
    T** operator&() { return &p; }
    T* operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
};

SoundFormat formatOf(const WAVEFORMATEX* f) {
    SoundFormat s;
    s.rate = int(f->nSamplesPerSec);
    s.channels = f->nChannels;
    s.bytes = f->wBitsPerSample / 8;
    WORD tag = f->wFormatTag;
    if (tag == WAVE_FORMAT_EXTENSIBLE && f->cbSize >= 22) {
        // The sub-format's first two bytes are the plain format's tag.
        const auto* guid = reinterpret_cast<const uchar*>(f) + sizeof(WAVEFORMATEX) + 6;
        tag = WORD(guid[0] | (guid[1] << 8));
    }
    s.real = tag == 3;   // WAVE_FORMAT_IEEE_FLOAT
    return s;
}
} // namespace

void SoundListener::work() {
    const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    struct Uninit { bool on; ~Uninit() { if (on) CoUninitialize(); } } uninit{SUCCEEDED(init)};
    Com<IMMDeviceEnumerator> devices;
    Com<IMMDevice> device;
    Com<IAudioClient> client;
    Com<IAudioCaptureClient> capture;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&devices));
    if (SUCCEEDED(hr)) hr = devices->GetDefaultAudioEndpoint(eRender, eConsole, &device);
    if (FAILED(hr)) return end(false, QStringLiteral("This PC has no sound output right now, so there's nothing to listen to. Connect speakers or headphones and try again"));
    hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&client));
    WAVEFORMATEX* mix = nullptr;
    if (SUCCEEDED(hr)) hr = client->GetMixFormat(&mix);
    SoundFormat format;
    if (SUCCEEDED(hr)) {
        format = formatOf(mix);
        hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 5000000 /* half a second */, 0, mix, nullptr);
        CoTaskMemFree(mix);
    }
    if (SUCCEEDED(hr)) hr = client->GetService(__uuidof(IAudioCaptureClient), reinterpret_cast<void**>(&capture));
    if (FAILED(hr) || !format.valid())
        return end(false, hr == AUDCLNT_E_DEVICE_IN_USE
                       ? QStringLiteral("Another app has the sound output to itself (exclusive mode). Close it and try again")
                       : QStringLiteral("Windows didn't let shhh listen to the PC's sound (code 0x%1)").arg(quint32(hr), 8, 16, QLatin1Char('0')));
    SoundSink sink(m_path, format, kThreshold);
    if (!sink.open()) return end(false, QStringLiteral("The recording couldn't be written in shhh's data folder: %1").arg(sink.error()));
    hr = client->Start();
    QElapsedTimer sinceSound;
    sinceSound.start();
    QString problem;
    while (SUCCEEDED(hr) && !m_stop) {
        if (m_again.exchange(false)) {
            sink.startOver();
            sinceSound.restart();
            m_seconds = 0;
            m_quiet = 0;
            m_state = int(State::Waiting);
            QMetaObject::invokeMethod(this, &SoundListener::changed, Qt::QueuedConnection);
        }
        UINT32 packet = 0;
        bool any = false;
        while (SUCCEEDED(hr = capture->GetNextPacketSize(&packet)) && packet > 0) {
            BYTE* data = nullptr;
            UINT32 frames = 0;
            DWORD flags = 0;
            if (FAILED(hr = capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) break;
            const bool loud = sink.add((flags & AUDCLNT_BUFFERFLAGS_SILENT) ? nullptr : data, frames);
            capture->ReleaseBuffer(frames);
            any = true;
            if (loud) sinceSound.restart();
        }
        if (FAILED(hr)) break;
        m_level = any ? std::max(sink.takePeak(), m_level.load() * 0.8) : m_level.load() * 0.8;
        m_seconds = sink.seconds();
        m_quiet = sinceSound.elapsed() / 1000.0;
        if (sink.started() && state() == State::Waiting) {
            m_state = int(State::Hearing);
            QMetaObject::invokeMethod(this, &SoundListener::changed, Qt::QueuedConnection);
        }
        if (!sink.error().isEmpty()) { problem = QStringLiteral("The recording couldn't be written: %1").arg(sink.error()); break; }
        if (sink.started() && sink.heard() >= kLeast && m_quiet >= kEndQuiet) { m_keep = true; break; }   // it's over
        if (sink.seconds() >= kLongest) { m_keep = true; break; }
        if (!any) Sleep(12);
    }
    client->Stop();
    if (FAILED(hr) && problem.isEmpty())
        problem = hr == AUDCLNT_E_DEVICE_INVALIDATED
                      ? QStringLiteral("The PC's sound output changed while shhh was listening (headphones plugged in or out, perhaps). Listen again from the start")
                      : QStringLiteral("Listening stopped: Windows reported a problem with the sound output (code 0x%1)").arg(quint32(hr), 8, 16, QLatin1Char('0'));
    const double heard = sink.heard();
    const bool closed = sink.close();
    m_seconds = sink.seconds();
    if (!m_keep && problem.isEmpty()) return;   // cancelled: cancel() cleans up
    if (problem.isEmpty() && !closed) problem = QStringLiteral("The recording couldn't be written: %1").arg(sink.error());
    if (problem.isEmpty() && heard < kLeast)
        problem = QStringLiteral("No sound was heard. Check that the video was playing, its volume wasn't muted, and that it played through this PC's main output");
    end(problem.isEmpty(), problem);
}
#else
void SoundListener::work() { end(false, QStringLiteral("Listening to the PC's sound works on Windows only")); }
#endif

} // namespace Audio
