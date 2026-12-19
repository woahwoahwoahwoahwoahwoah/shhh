#pragma once
#include <QByteArray>
#include <QImage>
#include <QSizeF>
#include <QString>
#include <QVector>
#include <memory>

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
    QSizeF pageSize(int page) const;
    int pageRotation(int page) const;
    QImage render(int page, double dpi, QString* error = nullptr) const;
    QImage renderFitting(int page, int maxPixels, QString* error = nullptr) const;

    static bool looksLikePdf(const QString& path, QString* error);
    static bool unloadWindowsRenderer();

private:
    bool openHere(const QString& path, QString* error);
    QByteArray renderHere(int page, double dpi, QString* error) const;
    struct Impl;
    std::unique_ptr<Impl> d;
};

}
