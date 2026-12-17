#include "Decoder.h"
#include "Transcription.h"

#include <QAudioBuffer>
#include <QAudioDecoder>
#include <QAudioFormat>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QTimer>
#include <QUrl>
#include <cmath>
#include <vector>

#ifdef Q_OS_WIN
#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#endif

namespace Audio {

QStringList mediaExtensions() {
    return {"mp3", "wav", "flac", "m4a", "aac", "ogg", "oga", "opus", "wma", "aif", "aiff", "alac",
            "mp4", "m4v", "mov", "mkv", "webm", "avi", "wmv", "3gp", "mpg", "mpeg"};
}

bool isVideoExtension(const QString& suffix) {
    static const QStringList video = {"mp4", "m4v", "mov", "mkv", "webm", "avi", "wmv", "3gp", "mpg", "mpeg"};
    return video.contains(suffix.toLower());
}

QString mediaFilter() {
    QStringList all, audio, video;
    for (const QString& e : mediaExtensions()) {
        all << QStringLiteral("*.") + e;
        (isVideoExtension(e) ? video : audio) << QStringLiteral("*.") + e;
    }
    return QStringLiteral("Audio and video (%1);;Audio (%2);;Video (%3);;All files (*)").arg(all.join(' '), audio.join(' '), video.join(' '));
}

namespace {
// Any decoded sound to one rate: channels mixed to mono (or two kept, when asked to), then
// resampled with a windowed-sinc filter (from a table of 512 phases) that keeps what the lower
// rate can hold and lets nothing fold back. At that rate already, the samples pass through.
class Converter {
public:
    explicit Converter(int to = kSampleRate, bool stereo = false) : m_to(to), m_stereo(stereo) {}
    int channels() const { return m_channels; }   // out of it: 1, or 2 when asked to and there are two
    void push(const float* interleaved, qint64 frames, int channels, int rate, std::vector<float>* out) {
        if (frames <= 0 || channels <= 0 || rate <= 0) return;
        if (!m_channels) m_channels = m_stereo && channels == 2 ? 2 : 1;
        if (rate != m_rate) start(rate);
        const size_t at = m_in.size();
        m_in.resize(at + size_t(frames) * m_channels);
        if (m_channels == 2 && channels == 2) {
            std::copy(interleaved, interleaved + frames * 2, m_in.begin() + at);
        } else {
            for (qint64 i = 0; i < frames; ++i) {
                float sum = 0;
                for (int c = 0; c < channels; ++c) sum += interleaved[i * channels + c];
                for (int c = 0; c < m_channels; ++c) m_in[at + size_t(i * m_channels + c)] = sum / channels;
            }
        }
        produce(out, false);
    }
    // Silence where the file has none (a gap in its timestamps), so what follows keeps its time.
    void silence(qint64 frames, std::vector<float>* out) {
        if (frames <= 0 || m_rate <= 0) return;
        m_in.insert(m_in.end(), size_t(frames) * std::max(1, m_channels), 0.f);
        produce(out, false);
    }
    void flush(std::vector<float>* out) {
        if (m_rate <= 0) return;
        produce(out, true);
    }
    int rate() const { return m_rate; }

private:
    static constexpr int kPhases = 512;
    void start(int rate) {
        m_rate = rate;
        m_in.clear();
        m_base = 0;
        m_pos = 0;
        m_same = rate == m_to;
        m_step = double(rate) / m_to;
        m_cutoff = std::min(1.0, double(m_to) / rate) * 0.94;
        m_half = int(std::ceil(12.0 / m_cutoff));
        constexpr double pi = 3.14159265358979323846;
        const int taps = 2 * m_half;
        m_table.assign(size_t(kPhases) * taps, 0.f);
        for (int ph = 0; ph < kPhases; ++ph) {
            const double frac = double(ph) / kPhases;
            double sum = 0;
            for (int k = -m_half; k < m_half; ++k) {
                const double x = frac + k;   // from the tap to the output point, in input samples
                const double sinc = std::abs(x) < 1e-9 ? 1.0 : std::sin(pi * m_cutoff * x) / (pi * m_cutoff * x);
                const double w = 0.5 + 0.5 * std::cos(pi * x / (m_half + 1));
                const double v = std::abs(x) < m_half + 1 ? sinc * w : 0.0;
                m_table[size_t(ph) * taps + size_t(k + m_half)] = float(v);
                sum += v;
            }
            for (int k = 0; k < taps; ++k) m_table[size_t(ph) * taps + k] = float(m_table[size_t(ph) * taps + k] / sum);
        }
    }
    void produce(std::vector<float>* out, bool final) {
        const int channels = std::max(1, m_channels);
        if (m_same) {
            out->insert(out->end(), m_in.begin(), m_in.end());
            m_base += qint64(m_in.size()) / channels;
            m_in.clear();
            return;
        }
        const int taps = 2 * m_half;
        const qint64 size = qint64(m_in.size()) / channels;
        while (true) {
            const double p = m_pos - double(m_base);
            qint64 center = qint64(std::floor(p));
            int phase = int(std::lround((p - double(center)) * kPhases));
            if (phase == kPhases) { phase = 0; ++center; }
            if (center + m_half >= size && !(final && center < size)) break;
            // Output = Σ in[center - k] · table[k] for k in [-half, half).
            const float* row = m_table.data() + size_t(phase) * taps;
            for (int c = 0; c < channels; ++c) {
                double sum = 0;
                for (int k = -m_half; k < m_half; ++k) {
                    const qint64 i = center - k;
                    if (i >= 0 && i < size) sum += m_in[size_t(i * channels + c)] * row[k + m_half];
                }
                out->push_back(float(sum));
            }
            m_pos += m_step;
        }
        // What no later output needs goes (now and then, all at once).
        const qint64 keepFrom = qint64(std::floor(m_pos - double(m_base))) - m_half - 1;
        if (keepFrom > 65536) {
            m_in.erase(m_in.begin(), m_in.begin() + keepFrom * channels);
            m_base += keepFrom;
        }
    }
    int m_to = kSampleRate;
    bool m_stereo = false;
    int m_channels = 0;          // out of it (0: nothing came yet)
    int m_rate = 0;
    bool m_same = false;
    std::vector<float> m_in;
    std::vector<float> m_table;
    qint64 m_base = 0;           // the input sample m_in starts at
    double m_pos = 0;            // the next output sample, in input samples
    double m_step = 1;
    double m_cutoff = 1;
    int m_half = 12;
};

QString decoderError(QAudioDecoder::Error e, const QString& detail) {
    switch (e) {
    case QAudioDecoder::ResourceError: return QStringLiteral("The file couldn't be opened");
    case QAudioDecoder::FormatError: return QStringLiteral("This file's sound can't be read (an unknown or damaged format)");
    case QAudioDecoder::AccessDeniedError: return QStringLiteral("shhh isn't allowed to read this file");
    case QAudioDecoder::NotSupportedError: return QStringLiteral("Sound in this format can't be decoded on this PC");
    case QAudioDecoder::NoError: break;
    }
    return detail.isEmpty() ? QStringLiteral("The file couldn't be read") : detail;
}

enum class Outcome { Done, Unsupported, Failed, Cancelled, Stopped };

#ifdef Q_OS_WIN
template <typename T> struct Com {
    T* p = nullptr;
    ~Com() { if (p) p->Release(); }
    T** operator&() { return &p; }
    T* operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
};

// Windows' own decoders (Media Foundation): MP3, AAC and M4A, the sound of MP4, MOV and WMV
// videos, WMA, WAV, FLAC, ALAC… — only the sound is read, whatever else the file holds
// (cover pictures, video).
Outcome decodeWindows(const QString& path, const SampleSink& sink, const WideSink& wide, const std::atomic_bool* cancel, SourceInfo* got, QString* why,
                      const std::function<void(qint64, qint64)>& progress) {
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    struct CoGuard { bool owned; ~CoGuard() { if (owned) CoUninitialize(); } } coGuard{SUCCEEDED(co)};
    if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET))) return Outcome::Unsupported;
    struct MfGuard { ~MfGuard() { MFShutdown(); } } mfGuard;
    Com<IMFSourceReader> reader;
    const std::wstring url = QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath()).toStdWString();
    if (FAILED(MFCreateSourceReaderFromURL(url.c_str(), nullptr, &reader))) return Outcome::Unsupported;
    reader->SetStreamSelection(DWORD(MF_SOURCE_READER_ALL_STREAMS), FALSE);
    if (FAILED(reader->SetStreamSelection(DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM), TRUE))) {
        *why = QStringLiteral("There's no sound in this file");
        return Outcome::Failed;
    }
    {
        Com<IMFMediaType> want;
        if (FAILED(MFCreateMediaType(&want))) return Outcome::Unsupported;
        want->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        want->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
        if (FAILED(reader->SetCurrentMediaType(DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr, want.p))) return Outcome::Unsupported;
    }
    int channels = 0, rate = 0;
    auto readFormat = [&] {
        Com<IMFMediaType> type;
        if (FAILED(reader->GetCurrentMediaType(DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM), &type))) return false;
        GUID subtype{};
        UINT32 ch = 0, hz = 0, bits = 0;
        type->GetGUID(MF_MT_SUBTYPE, &subtype);
        type->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &ch);
        type->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &hz);
        type->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, &bits);
        if (subtype != MFAudioFormat_Float || bits != 32 || ch == 0 || hz == 0) return false;
        channels = int(ch);
        rate = int(hz);
        return true;
    };
    if (!readFormat()) return Outcome::Unsupported;
    {
        PROPVARIANT var;
        PropVariantInit(&var);
        if (SUCCEEDED(reader->GetPresentationAttribute(DWORD(MF_SOURCE_READER_MEDIASOURCE), MF_PD_DURATION, &var)) && var.vt == VT_UI8)
            got->durationMs = qint64(var.uhVal.QuadPart / 10000);
        PropVariantClear(&var);
    }
    got->decoder = QStringLiteral("Windows");
    got->converted = !(rate == kSampleRate && channels == 1);
    Converter converter, wideConverter(wide.rate, true);
    std::vector<float> out, wideOut;
    qint64 inputFrames = 0;   // read so far, at the file's own rate
    auto deliver = [&] {
        if (!out.empty()) {
            got->samples += qint64(out.size());
            const bool more = sink(out.data(), qint64(out.size()));
            out.clear();
            if (!more) return false;
        }
        if (!wideOut.empty()) {
            const bool more = wide.sink(wideOut.data(), qint64(wideOut.size()) / wideConverter.channels(), wideConverter.channels());
            wideOut.clear();
            return more;
        }
        return true;
    };
    while (true) {
        if (cancel && *cancel) return Outcome::Cancelled;
        DWORD stream = 0, flags = 0;
        LONGLONG timestamp = 0;
        Com<IMFSample> sample;
        const HRESULT hr = reader->ReadSample(DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM), 0, &stream, &flags, &timestamp, &sample);
        if (FAILED(hr)) {
            *why = QStringLiteral("The sound couldn't be decoded past %1 (Windows error 0x%2)")
                       .arg(QStringLiteral("%1:%2").arg(inputFrames / std::max(1, rate) / 60).arg((inputFrames / std::max(1, rate)) % 60, 2, 10, QLatin1Char('0')))
                       .arg(quint32(hr), 8, 16, QLatin1Char('0'));
            return Outcome::Failed;
        }
        if ((flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) && !readFormat()) {
            *why = QStringLiteral("The sound changed to a format that can't be read");
            return Outcome::Failed;
        }
        if (flags & MF_SOURCE_READERF_ERROR) {
            *why = QStringLiteral("The file stopped being readable partway");
            return Outcome::Failed;
        }
        if (sample) {
            // A gap in the file's timestamps: kept as silence, so what follows keeps its time.
            const qint64 due = qint64(std::llround(double(timestamp) * rate / 1e7));
            if (due - inputFrames > rate / 50) {
                converter.silence(due - inputFrames, &out);
                if (wide.sink) wideConverter.silence(due - inputFrames, &wideOut);
                inputFrames = due;
            }
            Com<IMFMediaBuffer> buffer;
            if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buffer))) {
                BYTE* data = nullptr;
                DWORD length = 0;
                if (SUCCEEDED(buffer->Lock(&data, nullptr, &length))) {
                    const qint64 frames = qint64(length) / (4 * channels);
                    converter.push(reinterpret_cast<const float*>(data), frames, channels, rate, &out);
                    if (wide.sink) wideConverter.push(reinterpret_cast<const float*>(data), frames, channels, rate, &wideOut);
                    inputFrames += frames;
                    buffer->Unlock();
                }
            }
            if (!deliver()) return Outcome::Stopped;
            if (progress) progress(qint64(timestamp / 10000), got->durationMs);
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
    }
    converter.flush(&out);
    if (wide.sink) wideConverter.flush(&wideOut);
    if (!deliver()) return Outcome::Stopped;
    if (progress && got->durationMs > 0) progress(got->durationMs, got->durationMs);
    return Outcome::Done;
}
#endif

// Qt Multimedia's decoders (FFmpeg): whatever Windows can't read (OGG, Opus, WebM…). Watched:
// a decoder that stops giving sound without finishing is stopped, and said so.
Outcome decodeQt(const QString& path, const SampleSink& sink, const WideSink& wide, const std::atomic_bool* cancel, SourceInfo* got, QString* why,
                 const std::function<void(qint64, qint64)>& progress) {
    QAudioDecoder decoder;
    if (!decoder.isSupported()) { *why = QStringLiteral("Sound in this format can't be decoded on this PC"); return Outcome::Failed; }
    QAudioFormat want;
    // (For the wide sink too, its rate: the narrow one is made from it here.)
    want.setSampleRate(wide.sink ? wide.rate : kSampleRate);
    want.setChannelCount(wide.sink ? 2 : 1);
    want.setSampleFormat(QAudioFormat::Float);
    decoder.setAudioFormat(want);
    decoder.setSource(QUrl::fromLocalFile(QFileInfo(path).absoluteFilePath()));
    got->decoder = QStringLiteral("FFmpeg");

    QEventLoop loop;
    Converter converter, wideConverter(wide.rate, true);
    std::vector<float> converted, interleaved, wideOut;
    Outcome outcome = Outcome::Done;
    bool finished = false;
    QElapsedTimer lastSound;
    lastSound.start();
    auto stop = [&](Outcome o) {
        outcome = o;
        decoder.stop();
        loop.quit();
    };
    auto deliver = [&](const float* p, qint64 n) {
        if (n > 0) {
            got->samples += n;
            if (!sink(p, n)) return false;
        }
        if (wideOut.empty()) return true;
        const bool more = wide.sink(wideOut.data(), qint64(wideOut.size()) / wideConverter.channels(), wideConverter.channels());
        wideOut.clear();
        return more;
    };
    QObject::connect(&decoder, &QAudioDecoder::bufferReady, &loop, [&] {
        while (outcome == Outcome::Done && decoder.bufferAvailable()) {
            const QAudioBuffer b = decoder.read();
            if (!b.isValid() || b.frameCount() <= 0) continue;
            lastSound.restart();
            const QAudioFormat f = b.format();
            bool more;
            if (!wide.sink && f.sampleFormat() == QAudioFormat::Float && f.channelCount() == 1 && f.sampleRate() == kSampleRate) {
                more = deliver(b.constData<float>(), b.frameCount());
            } else {
                got->converted = true;
                const int channels = std::max(1, f.channelCount());
                const int bytes = f.bytesPerSample();
                if (bytes <= 0) continue;
                const auto* data = static_cast<const char*>(b.constData<void>());
                interleaved.resize(size_t(b.frameCount()) * channels);
                for (qint64 i = 0; i < b.frameCount() * channels; ++i) interleaved[size_t(i)] = f.normalizedSampleValue(data + i * bytes);
                converted.clear();
                converter.push(interleaved.data(), b.frameCount(), channels, f.sampleRate(), &converted);
                if (wide.sink) wideConverter.push(interleaved.data(), b.frameCount(), channels, f.sampleRate(), &wideOut);
                more = deliver(converted.data(), qint64(converted.size()));
            }
            lastSound.restart();   // (hearing a piece can take a while: that isn't the decoder going quiet)
            if (got->durationMs < 0 && decoder.duration() > 0) got->durationMs = decoder.duration();
            if (progress) progress(decoder.position(), decoder.duration());
            if (!more) { stop(Outcome::Stopped); return; }
            if (cancel && *cancel) { stop(Outcome::Cancelled); return; }
        }
    });
    QObject::connect(&decoder, &QAudioDecoder::durationChanged, &loop, [&](qint64 ms) {
        if (ms > 0) got->durationMs = ms;
        if (progress) progress(decoder.position(), ms);
    });
    QObject::connect(&decoder, &QAudioDecoder::finished, &loop, [&] {
        finished = true;
        if (got->converted) {
            converted.clear();
            converter.flush(&converted);
            if (wide.sink) wideConverter.flush(&wideOut);
            deliver(converted.data(), qint64(converted.size()));
        }
        loop.quit();
    });
    QObject::connect(&decoder, qOverload<QAudioDecoder::Error>(&QAudioDecoder::error), &loop, [&](QAudioDecoder::Error e) {
        *why = decoderError(e, decoder.errorString());
        outcome = Outcome::Failed;
        loop.quit();
    });
    QTimer watch;   // cancelling works even while nothing comes; a decoder that went quiet is stopped
    watch.setInterval(100);
    QObject::connect(&watch, &QTimer::timeout, &loop, [&] {
        if (cancel && *cancel) { stop(Outcome::Cancelled); return; }
        if (lastSound.elapsed() > 20000) {
            *why = got->samples > 0 ? QStringLiteral("The decoder stopped giving sound partway through, and didn't recover")
                                    : QStringLiteral("The decoder couldn't get any sound out of this file");
            stop(Outcome::Failed);
        }
    });
    watch.start();
    decoder.start();
    if (decoder.error() != QAudioDecoder::NoError) { *why = decoderError(decoder.error(), decoder.errorString()); return Outcome::Failed; }
    loop.exec();
    watch.stop();
    decoder.stop();
    if (outcome == Outcome::Done && !finished) outcome = Outcome::Failed;
    return outcome;
}
} // namespace

bool decode(const QString& path, const SampleSink& sink, const std::atomic_bool* cancel, SourceInfo* info, QString* error,
            const std::function<void(qint64, qint64)>& progress) {
    return decode(path, sink, WideSink{}, cancel, info, error, progress);
}

bool decode(const QString& path, const SampleSink& sink, const WideSink& wide, const std::atomic_bool* cancel, SourceInfo* info, QString* error,
            const std::function<void(qint64, qint64)>& progress) {
    auto fail = [&](const QString& m) { if (error) *error = m; return false; };
    const QFileInfo fi(path);
    if (!fi.isFile()) return fail(QStringLiteral("%1 isn't there").arg(fi.fileName()));
    SourceInfo got;
    QString why;
    Outcome o = Outcome::Unsupported;
#ifdef Q_OS_WIN
    o = decodeWindows(path, sink, wide, cancel, &got, &why, progress);
    if (o == Outcome::Unsupported && got.samples == 0) got = SourceInfo{};
#endif
    if (o == Outcome::Unsupported) o = decodeQt(path, sink, wide, cancel, &got, &why, progress);
    if (info) *info = got;
    switch (o) {
    case Outcome::Done: break;
    case Outcome::Cancelled: return fail(QStringLiteral("Cancelled"));
    case Outcome::Stopped: return fail(QStringLiteral("Stopped"));
    case Outcome::Unsupported:
    case Outcome::Failed: return fail(why.isEmpty() ? QStringLiteral("The file's sound couldn't be read") : why);
    }
    if (got.samples == 0) return fail(QStringLiteral("There's no sound in this file that can be read"));
    return true;
}

} // namespace Audio
