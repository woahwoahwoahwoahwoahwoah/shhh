#include "Pictures.h"

#ifdef Q_OS_WIN
#include <windows.h>
#include <initguid.h>
#include <wincodec.h>
#endif

namespace Pictures {
#ifdef Q_OS_WIN
QImage readWithWindows(const QString& path, QString* error) {
    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    QImage out;
    IWICImagingFactory* factory = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* converter = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory, reinterpret_cast<void**>(&factory));
    bool noCodec = false;
    if (SUCCEEDED(hr)) {
        hr = factory->CreateDecoderFromFilename(reinterpret_cast<LPCWSTR>(path.utf16()), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder);
        noCodec = FAILED(hr);
    }
    if (SUCCEEDED(hr)) hr = decoder->GetFrame(0, &frame);
    if (SUCCEEDED(hr)) hr = factory->CreateFormatConverter(&converter);
    if (SUCCEEDED(hr)) hr = converter->Initialize(frame, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);
    UINT w = 0, h = 0;
    if (SUCCEEDED(hr)) hr = converter->GetSize(&w, &h);
    if (SUCCEEDED(hr) && w > 0 && h > 0 && qint64(w) * h <= 16384ll * 16384) {
        out = QImage(int(w), int(h), QImage::Format_ARGB32_Premultiplied);
        if (out.isNull()) hr = E_OUTOFMEMORY;
        else hr = converter->CopyPixels(nullptr, UINT(out.bytesPerLine()), UINT(out.sizeInBytes()), out.bits());
    } else if (SUCCEEDED(hr)) hr = E_FAIL;
    if (FAILED(hr)) out = QImage();
    if (converter) converter->Release();
    if (frame) frame->Release();
    if (decoder) decoder->Release();
    if (factory) factory->Release();
    if (SUCCEEDED(init)) CoUninitialize();
    if (out.isNull() && error)
        *error = noCodec ? QStringLiteral("Windows can't read WebP pictures here: its WebP support (“Webp Image Extensions”, from the Microsoft Store) isn't installed")
                         : QStringLiteral("The picture couldn't be read");
    return out;
}
#else
QImage readWithWindows(const QString&, QString* error) {
    if (error) *error = QStringLiteral("The picture couldn't be read");
    return {};
}
#endif
}
