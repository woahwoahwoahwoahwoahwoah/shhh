#pragma once
#include <QImage>
#include <QSizeF>
#include <QString>
#include <QStringList>
#include <QVector>
#include <cmath>

namespace Transcribe {

struct StaffBand {
    double top = 0, bottom = 0;
    double interline = 0;
};

struct PageAnalysis {
    int width = 0, height = 0;
    double dpi = 0;
    double ink = 0;
    int contrast = 0;
    int paper = 255;
    double speckles = 0;
    double skew = 0;
    QVector<StaffBand> staves;
    int systems = 0;
    double interline = 0;
    int borderLeft = 0, borderTop = 0, borderRight = 0, borderBottom = 0;

    bool blank() const { return ink < 0.002; }
    bool lowContrast() const { return contrast < 90; }
    bool noisy() const { return speckles > 0.02; }
    bool skewed() const { return std::abs(skew) >= 0.15; }
    bool darkBorders() const { return borderLeft + borderTop + borderRight + borderBottom > 0; }
    bool grayPaper() const { return paper < 225; }
    double interlineAt300() const { return dpi > 0 ? interline * 300.0 / dpi : 0; }
    bool smallPrint() const { return interline > 0 && interlineAt300() < 16; }
    bool largePrint() const { return interlineAt300() > 27; }
    bool noStaves() const { return staves.isEmpty(); }
    bool scanned() const { return skewed() || noisy() || lowContrast() || darkBorders() || grayPaper(); }
    bool unreadable() const { return blank() || noStaves(); }
    QStringList problems() const;
    QString summary() const;
};

PageAnalysis analyzePage(const QImage& image, double dpi);
QImage preparePage(const QImage& image, const PageAnalysis& analysis, QStringList* done = nullptr);
QImage rotatePage(const QImage& gray, double degrees);
int readingDpi(const QVector<PageAnalysis>& pages);
int largestReadingDpi(const QVector<QSizeF>& pagePoints);

}
