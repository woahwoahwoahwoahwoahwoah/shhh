#include "Pdf.h"

#include <QFile>
#include <QFileInfo>
#include <atomic>
#include <mutex>
#include <thread>

#ifdef Q_OS_WIN
#include "WinRt.h"
#include <windows.h>
#include <asyncinfo.h>
#include <roapi.h>
#include <shcore.h>
#include <shlwapi.h>
#include <winstring.h>
#include <windows.foundation.h>
#include <windows.storage.streams.h>
#endif

namespace Transcribe {

#ifdef Q_OS_WIN
// Windows.Data.Pdf, declared by hand from its documented binary interface (MinGW has no header
// for it). Only what shhh calls is declared; the methods before them keep the vtable in order.
// Not in an anonymous namespace: there the compiler would take these abstract interfaces for the
// whole class tree and turn every call into a pure virtual call.
namespace PdfAbi {
using ABI::Windows::Foundation::IAsyncAction;
using ABI::Windows::Storage::Streams::IRandomAccessStream;

struct WinSize { float Width, Height; };

MIDL_INTERFACE("9DB4B0C8-5320-4CFC-AD76-493FDAD0E594")
IPdfPage : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE RenderToStreamAsync(IRandomAccessStream* out, IAsyncAction** op) = 0;
    virtual HRESULT STDMETHODCALLTYPE RenderWithOptionsToStreamAsync(IRandomAccessStream* out, IInspectable* options, IAsyncAction** op) = 0;
    virtual HRESULT STDMETHODCALLTYPE PreparePageAsync(IAsyncAction** op) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Index(UINT32* v) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Size(WinSize* v) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Dimensions(IInspectable** v) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Rotation(INT32* v) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_PreferredZoom(FLOAT* v) = 0;
};
MIDL_INTERFACE("AC7EBEDD-80FA-4089-846E-81B77FF5A86C")
IPdfDocument : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE GetPage(UINT32 index, IPdfPage** page) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_PageCount(UINT32* v) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_IsPasswordProtected(boolean* v) = 0;
};
// IAsyncOperation<PdfDocument>: only its own methods after IInspectable's.
struct IAsyncOpDocument : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE put_Completed(void* handler) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Completed(void** handler) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetResults(IPdfDocument** result) = 0;
};
MIDL_INTERFACE("433A0B5F-C007-4788-90F2-08143D922599")
IPdfDocumentStatics : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE LoadFromFileAsync(IInspectable* file, IAsyncOpDocument** op) = 0;
    virtual HRESULT STDMETHODCALLTYPE LoadFromFileWithPasswordAsync(IInspectable* file, HSTRING password, IAsyncOpDocument** op) = 0;
    virtual HRESULT STDMETHODCALLTYPE LoadFromStreamAsync(IRandomAccessStream* stream, IAsyncOpDocument** op) = 0;
    virtual HRESULT STDMETHODCALLTYPE LoadFromStreamWithPasswordAsync(IRandomAccessStream* stream, HSTRING password, IAsyncOpDocument** op) = 0;
};
MIDL_INTERFACE("3C98056F-B7CF-4C29-9A04-52D90267F425")
IPdfPageRenderOptions : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_SourceRect(ABI::Windows::Foundation::Rect* v) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_SourceRect(ABI::Windows::Foundation::Rect v) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_DestinationWidth(UINT32* v) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_DestinationWidth(UINT32 v) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_DestinationHeight(UINT32* v) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_DestinationHeight(UINT32 v) = 0;
};

} // namespace PdfAbi

namespace {
using namespace PdfAbi;
using ABI::Windows::Foundation::IAsyncAction;
using ABI::Windows::Storage::Streams::IRandomAccessStream;

const IID kIPdfDocumentStatics = {0x433A0B5F, 0xC007, 0x4788, {0x90, 0xF2, 0x08, 0x14, 0x3D, 0x92, 0x25, 0x99}};
const IID kIPdfPageRenderOptions = {0x3C98056F, 0xB7CF, 0x4C29, {0x9A, 0x04, 0x52, 0xD9, 0x02, 0x67, 0xF4, 0x25}};

using namespace WinRt;
} // namespace

struct PdfFile::Impl {
    CO_MTA_USAGE_COOKIE mta = nullptr;   // keeps the apartment, and so the objects, alive between calls
    std::mutex busy;
    IPdfDocument* doc = nullptr;
    QVector<IPdfPage*> pages;
    QVector<QSizeF> sizes;
    QVector<int> rotations;
    static inline std::atomic<int> alive{0};
    Impl() { CoIncrementMTAUsage(&mta); ++alive; }
    ~Impl() {
        if (doc) inMta([&] {
            for (IPdfPage*& p : pages) release(p);
            release(doc);
        });
        // The last one: Windows' PDF renderer goes now, not at exit (where its graphics clean-up
        // can crash in the driver, whose threads are gone by then).
        if (--alive == 0) PdfFile::unloadWindowsRenderer();
        if (mta) CoDecrementMTAUsage(mta);
    }
    IPdfPage* page(int i) {   // in the apartment
        if (i < 0 || i >= pages.size() || !doc) return nullptr;
        if (!pages[i]) doc->GetPage(UINT32(i), &pages[i]);
        return pages[i];
    }
};

PdfFile::PdfFile() : d(std::make_unique<Impl>()) {}
PdfFile::~PdfFile() = default;

bool PdfFile::open(const QString& path, QString* error) {
    if (!looksLikePdf(path, error)) return false;
    std::lock_guard<std::mutex> lock(d->busy);
    if (d->doc) {   // a second file in the same object: let the first go
        inMta([&] {
            for (IPdfPage*& p : d->pages) release(p);
            release(d->doc);
        });
        d->pages.clear();
        d->sizes.clear();
        d->rotations.clear();
    }
    QString message;
    bool ok = false;
    const QString absolute = QFileInfo(path).absoluteFilePath();
    inMta([&] { ok = openHere(absolute, &message); });
    if (!ok && error) *error = message;
    return ok;
}

// In the apartment, maybe on the helper thread: Windows calls and plain strings only (Qt objects
// made on a thread that's about to end would outlive it).
bool PdfFile::openHere(const QString& path, QString* error) {
    auto fail = [&](const QString& m) { if (error) *error = m; return false; };
    IStream* file = nullptr;
    const std::wstring wide = path.toStdWString();
    if (FAILED(SHCreateStreamOnFileEx(wide.c_str(), STGM_READ | STGM_SHARE_DENY_NONE, 0, FALSE, nullptr, &file)))
        return fail(QStringLiteral("%1 couldn't be opened — it may be in use or no longer there").arg(path.mid(path.lastIndexOf(QLatin1Char('/')) + 1)));
    IRandomAccessStream* stream = nullptr;
    HRESULT hr = CreateRandomAccessStreamOverStream(file, BSOS_DEFAULT, __uuidof(IRandomAccessStream), reinterpret_cast<void**>(&stream));
    file->Release();
    if (FAILED(hr)) return fail(QStringLiteral("Windows couldn't read the PDF (error %1)").arg(quint32(hr), 8, 16, QLatin1Char('0')));
    HSTRING cls = hstring(L"Windows.Data.Pdf.PdfDocument");
    IPdfDocumentStatics* statics = nullptr;
    hr = RoGetActivationFactory(cls, kIPdfDocumentStatics, reinterpret_cast<void**>(&statics));
    WindowsDeleteString(cls);
    if (FAILED(hr)) { stream->Release(); return fail(QStringLiteral("This version of Windows can't read PDF files")); }
    IAsyncOpDocument* op = nullptr;
    hr = statics->LoadFromStreamAsync(stream, &op);
    statics->Release();
    if (SUCCEEDED(hr)) hr = waitFor(op);
    if (SUCCEEDED(hr)) hr = op->GetResults(&d->doc);
    release(op);
    stream->Release();
    if (FAILED(hr) || !d->doc) {
        // 0x8007052B: a wrong (or missing) password.
        if (hr == HRESULT(0x8007052B)) return fail(QStringLiteral("This PDF is protected by a password. Open it in a PDF viewer, save a copy without the password, then import that"));
        return fail(QStringLiteral("This PDF couldn't be opened — it may be damaged (error %1)").arg(quint32(hr), 8, 16, QLatin1Char('0')));
    }
    UINT32 count = 0;
    d->doc->get_PageCount(&count);
    if (count == 0) return fail(QStringLiteral("This PDF has no pages"));
    d->pages.fill(nullptr, int(count));
    for (int i = 0; i < int(count); ++i) {
        IPdfPage* p = d->page(i);
        WinSize size{0, 0};
        INT32 rot = 0;
        if (p) { p->get_Size(&size); p->get_Rotation(&rot); }
        // Size is in device-independent pixels (1/96 inch): points are 72 a inch.
        d->sizes << QSizeF(size.Width * 72.0 / 96.0, size.Height * 72.0 / 96.0);
        d->rotations << (rot & 3) * 90;
    }
    return true;
}

bool PdfFile::unloadWindowsRenderer() {
    // Once no PDF is open, Windows may let its PDF library go now rather than at exit: its own
    // clean-up then runs while the graphics driver's threads are still there.
    freeUnusedLibraries();
    return GetModuleHandleW(L"Windows.Data.Pdf.dll") == nullptr;
}

bool PdfFile::isOpen() const { return d->doc != nullptr; }
int PdfFile::pageCount() const { return int(d->sizes.size()); }
QSizeF PdfFile::pageSize(int page) const { return d->sizes.value(page); }
int PdfFile::pageRotation(int page) const { return d->rotations.value(page); }

QImage PdfFile::render(int page, double dpi, QString* error) const {
    std::lock_guard<std::mutex> lock(d->busy);
    QByteArray png;
    QString message;
    if (page < 0 || page >= int(d->sizes.size())) message = QStringLiteral("Page %1 isn't in this PDF").arg(page + 1);
    else inMta([&] { png = renderHere(page, dpi, &message); });
    // Decoded here, on the caller's thread.
    QImage image;
    if (!png.isEmpty()) {
        image = QImage::fromData(png, "PNG");
        if (image.isNull()) message = QStringLiteral("Page %1 couldn't be drawn").arg(page + 1);
    }
    if (image.isNull() && error) *error = message;
    return image;
}

// The page as PNG bytes, drawn by Windows (in the apartment: Windows calls and plain data only).
QByteArray PdfFile::renderHere(int page, double dpi, QString* error) const {
    auto fail = [&](const QString& m) { if (error) *error = m; return QByteArray(); };
    IPdfPage* p = d->page(page);
    if (!p) return fail(QStringLiteral("Page %1 isn't in this PDF").arg(page + 1));
    const QSizeF pts = pageSize(page);
    const UINT32 w = UINT32(std::max(1.0, pts.width() * dpi / 72.0)), h = UINT32(std::max(1.0, pts.height() * dpi / 72.0));
    if (qint64(w) * h > 400LL * 1000 * 1000) return fail(QStringLiteral("Page %1 is too large to draw at %2 dpi").arg(page + 1).arg(dpi));
    IStream* mem = nullptr;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &mem))) return fail(QStringLiteral("Out of memory drawing page %1").arg(page + 1));
    IRandomAccessStream* out = nullptr;
    HRESULT hr = CreateRandomAccessStreamOverStream(mem, BSOS_PREFERDESTINATIONSTREAM, __uuidof(IRandomAccessStream), reinterpret_cast<void**>(&out));
    IInspectable* optsI = nullptr;
    IPdfPageRenderOptions* opts = nullptr;
    if (SUCCEEDED(hr)) {
        HSTRING cls = hstring(L"Windows.Data.Pdf.PdfPageRenderOptions");
        hr = RoActivateInstance(cls, &optsI);
        WindowsDeleteString(cls);
    }
    if (SUCCEEDED(hr)) hr = optsI->QueryInterface(kIPdfPageRenderOptions, reinterpret_cast<void**>(&opts));
    if (SUCCEEDED(hr)) { opts->put_DestinationWidth(w); opts->put_DestinationHeight(h); }
    IAsyncAction* act = nullptr;
    if (SUCCEEDED(hr)) hr = p->RenderWithOptionsToStreamAsync(out, opts, &act);
    if (SUCCEEDED(hr)) hr = waitFor(act);
    release(act);
    release(opts);
    release(optsI);
    release(out);
    QByteArray png;
    if (SUCCEEDED(hr)) {
        STATSTG stat{};
        HGLOBAL global = nullptr;
        if (SUCCEEDED(mem->Stat(&stat, STATFLAG_NONAME)) && SUCCEEDED(GetHGlobalFromStream(mem, &global))) {
            const void* bytes = GlobalLock(global);
            if (bytes) png = QByteArray(static_cast<const char*>(bytes), qsizetype(stat.cbSize.QuadPart));
            GlobalUnlock(global);
        }
    }
    mem->Release();
    if (png.isEmpty()) return fail(QStringLiteral("Page %1 couldn't be drawn (error %2)").arg(page + 1).arg(quint32(hr), 8, 16, QLatin1Char('0')));
    return png;
}

#else
bool PdfFile::unloadWindowsRenderer() { return true; }
struct PdfFile::Impl {};
PdfFile::PdfFile() : d(std::make_unique<Impl>()) {}
PdfFile::~PdfFile() = default;
bool PdfFile::open(const QString&, QString* error) { if (error) *error = QStringLiteral("Reading PDF files needs Windows 10 or 11"); return false; }
bool PdfFile::isOpen() const { return false; }
int PdfFile::pageCount() const { return 0; }
QSizeF PdfFile::pageSize(int) const { return {}; }
int PdfFile::pageRotation(int) const { return 0; }
QImage PdfFile::render(int, double, QString* error) const { if (error) *error = QStringLiteral("Reading PDF files needs Windows"); return {}; }
#endif

QImage PdfFile::renderFitting(int page, int maxPixels, QString* error) const {
    const QSizeF pts = pageSize(page);
    const double longer = std::max(pts.width(), pts.height());
    if (longer <= 0) { if (error) *error = QStringLiteral("Page %1 isn't in this PDF").arg(page + 1); return {}; }
    return render(page, std::max(10.0, maxPixels * 72.0 / longer), error);
}

bool PdfFile::looksLikePdf(const QString& path, QString* error) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("%1 couldn't be opened").arg(QFileInfo(path).fileName());
        return false;
    }
    // The header may follow a little junk, as PDF readers allow (within the first kilobyte).
    const QByteArray head = f.read(1024);
    if (!head.contains("%PDF-")) {
        if (error) *error = QStringLiteral("%1 isn't a PDF file").arg(QFileInfo(path).fileName());
        return false;
    }
    if (f.size() < 64) {
        if (error) *error = QStringLiteral("%1 is too small to be a whole PDF").arg(QFileInfo(path).fileName());
        return false;
    }
    return true;
}

} // namespace Transcribe
