#include "VideoFile.h"

#include <QDir>
#include <QFileInfo>
#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef Q_OS_WIN
#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#endif

namespace Video {

QImage Picture::image() const {
    if (isNull()) return {};
    return QImage(pixels.data(), width, height, stride(), QImage::Format_RGBX8888).copy();
}

#ifdef Q_OS_WIN
namespace {
template <typename T> struct Com {
    T* p = nullptr;
    Com() = default;
    Com(const Com&) = delete;
    Com& operator=(const Com&) = delete;
    ~Com() { reset(); }
    void reset() { if (p) p->Release(); p = nullptr; }
    T** operator&() { return &p; }
    T* operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
};

QString codecName(const GUID& g) {
    if (g == MFVideoFormat_H264) return QStringLiteral("H.264");
    if (g == MFVideoFormat_HEVC) return QStringLiteral("H.265");
    char c[5]{};
    std::memcpy(c, &g.Data1, 4);
    const QString four = QString::fromLatin1(c).trimmed();
    if (four == QLatin1String("VP90")) return QStringLiteral("VP9");
    if (four == QLatin1String("VP80")) return QStringLiteral("VP8");
    if (four == QLatin1String("AV01")) return QStringLiteral("AV1");
    if (four.startsWith(QLatin1String("WMV")) || four == QLatin1String("WVC1")) return QStringLiteral("WMV");
    if (four.startsWith(QLatin1String("M4S")) || four.startsWith(QLatin1String("MP4"))) return QStringLiteral("MPEG-4");
    return four;
}

constexpr DWORD kVideo = DWORD(MF_SOURCE_READER_FIRST_VIDEO_STREAM);

// Brightness and color of NV12 to red, green and blue, in 16.16.
struct Matrix { int y, rv, gu, gv, bu, floor; };
Matrix matrixFor(bool hd, bool full) {
    const double kr = hd ? 0.2126 : 0.299, kb = hd ? 0.0722 : 0.114, kg = 1 - kr - kb;
    const double ys = full ? 1.0 : 255.0 / 219.0, cs = full ? 1.0 : 255.0 / 224.0;
    const auto f = [](double v) { return int(std::lround(v * 65536)); };
    return {f(ys), f(cs * 2 * (1 - kr)), f(-cs * 2 * (1 - kb) * kb / kg), f(-cs * 2 * (1 - kr) * kr / kg), f(cs * 2 * (1 - kb)), full ? 0 : 16};
}
std::uint8_t clip(int v) { return std::uint8_t(v < 0 ? 0 : v > 255 ? 255 : v); }
} // namespace

struct File::Reader {
    bool com = false, mf = false;
    Com<IMFSourceReader> reader;
    int width = 0, height = 0, codedHeight = 0, left = 0, top = 0;
    int stride = 0;
    double fps = 0, seconds = 0;
    QString format;
    Matrix matrix{};
    qint64 base = -1;        // the first picture's own time
    bool ended = false;

    ~Reader() {
        reader.reset();
        if (mf) MFShutdown();
        if (com) CoUninitialize();
    }

    bool readType() {
        Com<IMFMediaType> type;
        if (FAILED(reader->GetCurrentMediaType(kVideo, &type))) return false;
        UINT32 w = 0, h = 0;
        if (FAILED(MFGetAttributeSize(type.p, MF_MT_FRAME_SIZE, &w, &h)) || !w || !h) return false;
        // What's shown can be less than what's stored (1080 rows of 1088).
        left = top = 0;
        width = int(w);
        height = codedHeight = int(h);
        MFVideoArea area{};
        if (SUCCEEDED(type->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, reinterpret_cast<UINT8*>(&area), sizeof area, nullptr)) && area.Area.cx > 0 && area.Area.cy > 0
            && area.OffsetX.value >= 0 && area.OffsetY.value >= 0 && area.OffsetX.value + area.Area.cx <= LONG(w) && area.OffsetY.value + area.Area.cy <= LONG(h)) {
            left = area.OffsetX.value;
            top = area.OffsetY.value;
            width = int(area.Area.cx);
            height = int(area.Area.cy);
        }
        UINT32 s = 0;
        stride = SUCCEEDED(type->GetUINT32(MF_MT_DEFAULT_STRIDE, &s)) && INT32(s) > 0 ? int(s) : int(w);
        UINT32 num = 0, den = 0;
        if (SUCCEEDED(MFGetAttributeRatio(type.p, MF_MT_FRAME_RATE, &num, &den)) && num && den) fps = double(num) / den;
        const UINT32 m = MFGetAttributeUINT32(type.p, MF_MT_YUV_MATRIX, MFVideoTransferMatrix_Unknown);
        const UINT32 range = MFGetAttributeUINT32(type.p, MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_Unknown);
        const bool hd = m == MFVideoTransferMatrix_BT709 || (m != MFVideoTransferMatrix_BT601 && h >= 720);
        matrix = matrixFor(hd, range == MFNominalRange_0_255);
        return true;
    }

    void convert(const BYTE* data, int pitch, int rows, Picture* out, int from, int to) const {
        const BYTE* chroma = data + size_t(pitch) * size_t(rows);
        const Matrix& m = matrix;
        for (int y = from; y < to; ++y) {
            const BYTE* ly = data + size_t(pitch) * size_t(y + top) + left;
            const BYTE* uv = chroma + size_t(pitch) * size_t((y + top) / 2) + (left & ~1);
            std::uint8_t* p = out->pixels.data() + size_t(y) * size_t(out->stride());
            for (int x = 0; x < width; ++x, p += 4) {
                const int l = (int(ly[x]) - m.floor) * m.y + 32768;
                const int c = ((x + (left & 1)) & ~1);
                const int u = int(uv[c]) - 128, v = int(uv[c + 1]) - 128;
                p[0] = clip((l + m.rv * v) >> 16);
                p[1] = clip((l + m.gu * u + m.gv * v) >> 16);
                p[2] = clip((l + m.bu * u) >> 16);
                p[3] = 255;
            }
        }
    }

    // 1: a picture; 0: the end; -1: an error. Without `out` the picture is only counted off.
    int read(Picture* out, int from, int to, double notBefore, QString* error) { return read(out, {qMakePair(from, to)}, notBefore, error); }
    int read(Picture* out, const QVector<QPair<int, int>>& rows, double notBefore, QString* error) {
        while (!ended) {
            DWORD stream = 0, flags = 0;
            LONGLONG stamp = 0;
            Com<IMFSample> sample;
            const HRESULT hr = reader->ReadSample(kVideo, 0, &stream, &flags, &stamp, &sample);
            if (FAILED(hr) || (flags & MF_SOURCE_READERF_ERROR)) {
                if (error) *error = QStringLiteral("The video couldn't be decoded past here (Windows error 0x%1)").arg(quint32(hr), 8, 16, QLatin1Char('0'));
                return -1;
            }
            if ((flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) && !readType()) {
                if (error) *error = QStringLiteral("The video changed to a format that can't be read");
                return -1;
            }
            if (flags & MF_SOURCE_READERF_ENDOFSTREAM) ended = true;
            if (!sample) continue;
            if (base < 0) base = stamp;
            const double time = std::max(0.0, double(stamp - base) / 1e7);
            if (time < notBefore) continue;
            Com<IMFMediaBuffer> buffer;
            if (FAILED(sample->ConvertToContiguousBuffer(&buffer))) continue;
            out->width = width;
            out->height = height;
            out->time = time;
            out->top = height;
            out->bottom = 0;
            out->pixels.resize(size_t(width) * size_t(height) * 4);
            BYTE* data = nullptr;
            DWORD length = 0;
            if (FAILED(buffer->Lock(&data, nullptr, &length))) continue;
            const bool whole = length >= DWORD(stride) * DWORD(codedHeight) * 3 / 2;
            for (const auto& [from, to] : rows) {
                if (!whole) break;
                const int a = std::clamp(from, 0, height), b = to < 0 ? height : std::clamp(to, a, height);
                convert(data, stride, codedHeight, out, a, b);
                out->top = std::min(out->top, a);
                out->bottom = std::max(out->bottom, b);
            }
            buffer->Unlock();
            if (!whole) {
                if (error) *error = QStringLiteral("The video's pictures aren't in a form that can be read");
                return -1;
            }
            return 1;
        }
        return 0;
    }
};

File::File() = default;
File::~File() = default;

bool File::open(const QString& path, QString* error) {
    auto fail = [&](const QString& m) { d.reset(); if (error) *error = m; return false; };
    const QFileInfo fi(path);
    if (!fi.isFile()) return fail(QStringLiteral("%1 isn't there").arg(fi.fileName()));
    d = std::make_unique<Reader>();
    d->com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET))) return fail(QStringLiteral("Windows' video decoders couldn't be started (Windows N editions need the Media Feature Pack)"));
    d->mf = true;
    Com<IMFAttributes> options;
    if (SUCCEEDED(MFCreateAttributes(&options, 2))) {
        options->SetUINT32(MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING, TRUE);   // (10-bit video and the like to NV12)
        options->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
    }
    const std::wstring url = QDir::toNativeSeparators(fi.absoluteFilePath()).toStdWString();
    if (FAILED(MFCreateSourceReaderFromURL(url.c_str(), options.p, &d->reader)))
        return fail(QStringLiteral("%1 can't be opened as a video: it's damaged, or in a format Windows can't read. An MP4 (H.264) always works.").arg(fi.fileName()));
    d->reader->SetStreamSelection(DWORD(MF_SOURCE_READER_ALL_STREAMS), FALSE);
    if (FAILED(d->reader->SetStreamSelection(kVideo, TRUE))) return fail(QStringLiteral("There's no picture in %1, only sound: Audio Reader reads those.").arg(fi.fileName()));
    Com<IMFMediaType> native;
    if (SUCCEEDED(d->reader->GetNativeMediaType(kVideo, 0, &native))) {
        GUID sub{};
        if (SUCCEEDED(native->GetGUID(MF_MT_SUBTYPE, &sub))) d->format = codecName(sub);
    }
    Com<IMFMediaType> want;
    if (FAILED(MFCreateMediaType(&want))) return fail(QStringLiteral("Windows' video decoders couldn't be started"));
    want->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    want->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
    if (FAILED(d->reader->SetCurrentMediaType(kVideo, nullptr, want.p)) || !d->readType())
        return fail(QStringLiteral("Windows has no decoder for this video (%1). Convert it to MP4 (H.264), or add the codec from the Microsoft Store.")
                        .arg(d->format.isEmpty() ? QStringLiteral("an unknown format") : d->format));
    PROPVARIANT var;
    PropVariantInit(&var);
    if (SUCCEEDED(d->reader->GetPresentationAttribute(DWORD(MF_SOURCE_READER_MEDIASOURCE), MF_PD_DURATION, &var)) && var.vt == VT_UI8) d->seconds = double(var.uhVal.QuadPart) / 1e7;
    PropVariantClear(&var);
    return true;
}

bool File::next(Picture* out, int top, int bottom, QString* error) {
    if (error) error->clear();
    return d && d->read(out, top, bottom, -1, error) == 1;
}

bool File::nextRows(Picture* out, const QVector<QPair<int, int>>& rows, QString* error) {
    if (error) error->clear();
    return d && d->read(out, rows, -1, error) == 1;
}

bool File::seek(double seconds) {
    if (!d || !d->reader) return false;
    PROPVARIANT to;
    PropVariantInit(&to);
    to.vt = VT_I8;
    to.hVal.QuadPart = LONGLONG(std::max(0.0, seconds) * 1e7) + std::max<qint64>(0, d->base);
    const bool ok = SUCCEEDED(d->reader->SetCurrentPosition(GUID_NULL, to));
    PropVariantClear(&to);
    if (ok) d->ended = false;
    return ok;
}

bool File::at(double seconds, Picture* out, QString* error) {
    if (error) error->clear();
    if (!d) return false;
    if (d->base < 0) {   // the first picture's time, which the others are counted from
        Picture first;
        if (d->read(&first, 0, 0, -1, error) != 1) return false;
    }
    // (Half a picture early: the one on screen then, not the one after.)
    const double half = 0.5 / (d->fps > 0 ? d->fps : 30);
    if (!seek(seconds)) return false;
    if (d->read(out, 0, -1, seconds - half, error) == 1) return true;
    // Past the last picture: the last one there is.
    if (error && !error->isEmpty()) return false;
    for (double back = 0.25; back <= 4; back *= 2) {
        if (!seek(std::max(0.0, seconds - back))) return false;
        bool any = false;
        while (d->read(out, 0, -1, -1, nullptr) == 1) any = true;
        if (any) return true;
    }
    return false;
}

bool File::ahead(double seconds, Picture* out, QString* error) {
    if (error) error->clear();
    return d && d->read(out, 0, -1, seconds - 0.5 / (d->fps > 0 ? d->fps : 30), error) == 1;
}

#else
struct File::Reader {
    int width = 0, height = 0;
    double fps = 0, seconds = 0;
    QString format;
};
File::File() = default;
File::~File() = default;
bool File::open(const QString&, QString* error) { if (error) *error = QStringLiteral("Videos are read with Windows' decoders"); return false; }
bool File::next(Picture*, int, int, QString*) { return false; }
bool File::nextRows(Picture*, const QVector<QPair<int, int>>&, QString*) { return false; }
bool File::seek(double) { return false; }
bool File::at(double, Picture*, QString*) { return false; }
bool File::ahead(double, Picture*, QString*) { return false; }
#endif

void File::close() { d.reset(); }
bool File::isOpen() const { return d != nullptr; }
int File::width() const { return d ? d->width : 0; }
int File::height() const { return d ? d->height : 0; }
double File::fps() const { return d ? d->fps : 0; }
double File::seconds() const { return d ? d->seconds : 0; }
QString File::format() const { return d ? d->format : QString(); }

} // namespace Video
