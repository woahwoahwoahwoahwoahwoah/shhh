#include "Ocr.h"

#include <algorithm>
#include <cstring>

#ifdef Q_OS_WIN
#include "WinRt.h"
#include <inspectable.h>

namespace Transcribe {

// Windows.Media.Ocr, Windows.Graphics.Imaging.SoftwareBitmap and Windows.Storage.Streams.Buffer,
// declared by hand from their binary interfaces (MinGW has no headers for them): ids and method
// order as Windows' own metadata gives them. Only what shhh calls is used; the methods before
// them keep each table in order. In a named namespace: see WinRt.h.
namespace OcrAbi {
struct WinRect { float X, Y, Width, Height; };

MIDL_INTERFACE("3c2a477a-5cd9-3525-ba2a-23d1e0a68a1d")
IOcrWord : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_BoundingRect(WinRect* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Text(HSTRING* value) = 0;
};

// IVectorView<T>: only its layout is used (never asked for by id).
template <typename T> struct IVectorViewOf : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE GetAt(UINT32 index, T** item) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Size(UINT32* size) = 0;
    virtual HRESULT STDMETHODCALLTYPE IndexOf(T* item, UINT32* index, boolean* found) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetMany(UINT32 start, UINT32 capacity, T** items, UINT32* actual) = 0;
};

MIDL_INTERFACE("0043a16f-e31f-3a24-899c-d444bd088124")
IOcrLine : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_Words(IVectorViewOf<IOcrWord>** value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Text(HSTRING* value) = 0;
};

MIDL_INTERFACE("9bd235b2-175b-3d6a-92e2-388c206e2f63")
IOcrResult : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_Lines(IVectorViewOf<IOcrLine>** value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_TextAngle(IInspectable** value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Text(HSTRING* value) = 0;
};

// IAsyncOperation<OcrResult>: its own methods after IInspectable's.
struct IAsyncOpOcrResult : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE put_Completed(void* handler) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Completed(void** handler) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetResults(IOcrResult** result) = 0;
};

MIDL_INTERFACE("5a14bc41-5b76-3140-b680-8825562683ac")
IOcrEngine : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE RecognizeAsync(IInspectable* bitmap, IAsyncOpOcrResult** op) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_RecognizerLanguage(IInspectable** value) = 0;
};

MIDL_INTERFACE("5bffa85a-3384-3540-9940-699120d428a8")
IOcrEngineStatics : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_MaxImageDimension(UINT32* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_AvailableRecognizerLanguages(IInspectable** value) = 0;
    virtual HRESULT STDMETHODCALLTYPE IsLanguageSupported(IInspectable* language, boolean* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE TryCreateFromLanguage(IInspectable* language, IOcrEngine** engine) = 0;
    virtual HRESULT STDMETHODCALLTYPE TryCreateFromUserProfileLanguages(IOcrEngine** engine) = 0;
};

MIDL_INTERFACE("df0385db-672f-4a9d-806e-c2442f343e86")
ISoftwareBitmapStatics : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE Copy(IInspectable* source, IInspectable** value) = 0;
    virtual HRESULT STDMETHODCALLTYPE Convert(IInspectable* source, INT32 format, IInspectable** value) = 0;
    virtual HRESULT STDMETHODCALLTYPE ConvertWithAlpha(IInspectable* source, INT32 format, INT32 alpha, IInspectable** value) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateCopyFromBuffer(IInspectable* buffer, INT32 format, INT32 width, INT32 height, IInspectable** value) = 0;
};

MIDL_INTERFACE("905a0fe0-bc53-11df-8c49-001e4fc686da")
IBufferAbi : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_Capacity(UINT32* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Length(UINT32* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_Length(UINT32 value) = 0;
};

MIDL_INTERFACE("71af914d-c10f-484b-bc50-14bc623b3a27")
IBufferFactoryAbi : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE Create(UINT32 capacity, IBufferAbi** value) = 0;
};

// A buffer's bytes (a classic COM interface).
MIDL_INTERFACE("905a0fef-bc53-11df-8c49-001e4fc686da")
IBufferByteAccessAbi : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE Buffer(BYTE** value) = 0;
};

const IID kIOcrEngineStatics = {0x5bffa85a, 0x3384, 0x3540, {0x99, 0x40, 0x69, 0x91, 0x20, 0xd4, 0x28, 0xa8}};
const IID kISoftwareBitmapStatics = {0xdf0385db, 0x672f, 0x4a9d, {0x80, 0x6e, 0xc2, 0x44, 0x2f, 0x34, 0x3e, 0x86}};
const IID kIBufferFactory = {0x71af914d, 0xc10f, 0x484b, {0xbc, 0x50, 0x14, 0xbc, 0x62, 0x3b, 0x3a, 0x27}};
const IID kIBufferByteAccess = {0x905a0fef, 0xbc53, 0x11df, {0x8c, 0x49, 0x00, 0x1e, 0x4f, 0xc6, 0x86, 0xda}};
constexpr INT32 kBgra8 = 87;   // BitmapPixelFormat::Bgra8
} // namespace OcrAbi

namespace {
using namespace OcrAbi;
using namespace WinRt;

template <typename I> HRESULT factory(const wchar_t* cls, const IID& iid, I** out) {
    HSTRING name = hstring(cls);
    const HRESULT hr = RoGetActivationFactory(name, iid, reinterpret_cast<void**>(out));
    WindowsDeleteString(name);
    return hr;
}

QString noRecognizer() {
    return QStringLiteral("Windows has no text recognition for the languages it's set up for (Settings › Time & language › "
                          "Language: add English with its optical character recognition)");
}

// In the apartment: Windows calls and plain data only.
QString checkHere() {
    IOcrEngineStatics* statics = nullptr;
    if (FAILED(factory(L"Windows.Media.Ocr.OcrEngine", kIOcrEngineStatics, &statics)) || !statics)
        return QStringLiteral("This version of Windows can't recognize text");
    IOcrEngine* engine = nullptr;
    statics->TryCreateFromUserProfileLanguages(&engine);
    statics->Release();
    if (!engine) return noRecognizer();
    engine->Release();
    return {};
}

QString recognizeHere(const uchar* bgra, int width, int height, int stride, QVector<TextLine>* out) {
    IOcrEngineStatics* statics = nullptr;
    if (FAILED(factory(L"Windows.Media.Ocr.OcrEngine", kIOcrEngineStatics, &statics)) || !statics)
        return QStringLiteral("This version of Windows can't recognize text");
    IOcrEngine* engine = nullptr;
    statics->TryCreateFromUserProfileLanguages(&engine);
    release(statics);
    if (!engine) return noRecognizer();

    // The image as a bitmap Windows can read: a buffer of its pixels (blue, green, red, alpha).
    QString error;
    IBufferFactoryAbi* buffers = nullptr;
    IBufferAbi* buffer = nullptr;
    IBufferByteAccessAbi* bytes = nullptr;
    ISoftwareBitmapStatics* bitmaps = nullptr;
    IInspectable* bitmap = nullptr;
    IAsyncOpOcrResult* op = nullptr;
    IOcrResult* result = nullptr;
    IVectorViewOf<IOcrLine>* lines = nullptr;
    const UINT32 size = UINT32(width) * UINT32(height) * 4;
    HRESULT hr = factory(L"Windows.Storage.Streams.Buffer", kIBufferFactory, &buffers);
    if (SUCCEEDED(hr)) hr = buffers->Create(size, &buffer);
    if (SUCCEEDED(hr)) hr = buffer->put_Length(size);
    if (SUCCEEDED(hr)) hr = buffer->QueryInterface(kIBufferByteAccess, reinterpret_cast<void**>(&bytes));
    BYTE* data = nullptr;
    if (SUCCEEDED(hr)) hr = bytes->Buffer(&data);
    if (SUCCEEDED(hr) && data)
        for (int y = 0; y < height; ++y) std::memcpy(data + size_t(y) * size_t(width) * 4, bgra + size_t(y) * size_t(stride), size_t(width) * 4);
    if (SUCCEEDED(hr)) hr = factory(L"Windows.Graphics.Imaging.SoftwareBitmap", kISoftwareBitmapStatics, &bitmaps);
    if (SUCCEEDED(hr)) hr = bitmaps->CreateCopyFromBuffer(buffer, kBgra8, width, height, &bitmap);
    if (SUCCEEDED(hr)) hr = engine->RecognizeAsync(bitmap, &op);
    if (SUCCEEDED(hr)) hr = waitFor(op);
    if (SUCCEEDED(hr)) hr = op->GetResults(&result);
    if (SUCCEEDED(hr) && result) hr = result->get_Lines(&lines);
    UINT32 count = 0;
    if (SUCCEEDED(hr) && lines) lines->get_Size(&count);
    for (UINT32 i = 0; SUCCEEDED(hr) && i < count; ++i) {
        IOcrLine* line = nullptr;
        if (FAILED(lines->GetAt(i, &line)) || !line) continue;
        TextLine tl;
        HSTRING text = nullptr;
        if (SUCCEEDED(line->get_Text(&text))) { tl.text = toQString(text); WindowsDeleteString(text); }
        IVectorViewOf<IOcrWord>* words = nullptr;
        UINT32 n = 0;
        if (SUCCEEDED(line->get_Words(&words)) && words) words->get_Size(&n);
        for (UINT32 k = 0; k < n; ++k) {
            IOcrWord* word = nullptr;
            if (FAILED(words->GetAt(k, &word)) || !word) continue;
            TextWord tw;
            HSTRING wt = nullptr;
            if (SUCCEEDED(word->get_Text(&wt))) { tw.text = toQString(wt); WindowsDeleteString(wt); }
            WinRect r{};
            word->get_BoundingRect(&r);
            tw.box = QRectF(r.X, r.Y, r.Width, r.Height);
            tl.box = tl.box.isNull() ? tw.box : tl.box.united(tw.box);
            tl.words << tw;
            word->Release();
        }
        release(words);
        line->Release();
        *out << tl;
    }
    if (FAILED(hr)) error = QStringLiteral("Text on the page couldn't be read (error %1)").arg(quint32(hr), 8, 16, QLatin1Char('0'));
    release(lines);
    release(result);
    release(op);
    release(bitmap);
    release(bitmaps);
    release(bytes);
    release(buffer);
    release(buffers);
    release(engine);
    return error;
}
} // namespace

bool textRecognitionAvailable(QString* why) {
    MtaUsage mta;
    QString problem;
    inMta([&] { problem = checkHere(); });
    if (!problem.isEmpty() && why) *why = problem;
    return problem.isEmpty();
}

QVector<TextLine> recognizeText(const QImage& image, QString* error) {
    if (image.isNull()) return {};
    // No more than the recognizer takes on a side (10000 pixels).
    QImage img = image.convertToFormat(QImage::Format_RGB32);
    double scale = 1.0;
    const int longest = std::max(img.width(), img.height());
    if (longest > 9600) {
        scale = 9600.0 / longest;
        img = img.scaled(int(img.width() * scale), int(img.height() * scale), Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    QVector<TextLine> lines;
    QString problem;
    {
        MtaUsage mta;
        const uchar* bits = img.constBits();
        const int w = img.width(), h = img.height(), stride = int(img.bytesPerLine());
        inMta([&] { problem = recognizeHere(bits, w, h, stride, &lines); });
    }
    if (!problem.isEmpty()) {
        if (error) *error = problem;
        return {};
    }
    if (scale != 1.0) {
        auto back = [scale](const QRectF& r) { return QRectF(r.x() / scale, r.y() / scale, r.width() / scale, r.height() / scale); };
        for (TextLine& l : lines) {
            l.box = back(l.box);
            for (TextWord& w : l.words) w.box = back(w.box);
        }
    }
    return lines;
}

} // namespace Transcribe

#else
namespace Transcribe {
bool textRecognitionAvailable(QString* why) { if (why) *why = QStringLiteral("Reading text needs Windows 10 or 11"); return false; }
QVector<TextLine> recognizeText(const QImage&, QString* error) { if (error) *error = QStringLiteral("Reading text needs Windows 10 or 11"); return {}; }
} // namespace Transcribe
#endif
