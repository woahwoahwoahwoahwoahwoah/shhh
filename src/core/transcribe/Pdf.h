#pragma once
#include <QByteArray>
#include <QImage>
#include <QSizeF>
#include <QString>
#include <QVector>
#include <memory>

// PDF pages, read and rendered by Windows itself (Windows.Data.Pdf, part of Windows 10 and 11):
// no PDF library to ship. Pages keep their orientation and proportions; scanned and digitally
// made PDFs render alike.
//
// Any thread may use a PdfFile, one call at a time (calls wait for each other). Drawing a page
// blocks while Windows works: keep large pages off the UI thread.
namespace Transcribe {

class PdfFile {
public:
    PdfFile();
    ~PdfFile();
    PdfFile(const PdfFile&) = delete;
    PdfFile& operator=(const PdfFile&) = delete;

    bool open(const QString& path, QString* error);
    bool isOpen() const;
    int pageCount() const;
    QSizeF pageSize(int page) const;      // in points (1/72 inch), as shown (rotation applied)
    int pageRotation(int page) const;     // 0, 90, 180 or 270: how the page is turned in the file
    // The page at `dpi` dots per inch on white. A null image (and `error`) when it can't be drawn.
    QImage render(int page, double dpi, QString* error = nullptr) const;
    // The same, no larger than `maxPixels` on its longer side.
    QImage renderFitting(int page, int maxPixels, QString* error = nullptr) const;

    // Plain checks before opening: a PDF at all (its header), and a readable file.
    static bool looksLikePdf(const QString& path, QString* error);
    // With no PdfFile left open: lets Windows unload its PDF renderer. True when it's gone.
    static bool unloadWindowsRenderer();

private:
    bool openHere(const QString& path, QString* error);
    QByteArray renderHere(int page, double dpi, QString* error) const;
    struct Impl;
    std::unique_ptr<Impl> d;
};

} // namespace Transcribe
