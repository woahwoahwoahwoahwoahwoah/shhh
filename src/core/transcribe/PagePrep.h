#pragma once
#include <QImage>
#include <QSizeF>
#include <QString>
#include <QStringList>
#include <QVector>
#include <cmath>

// Looking at a page before reading its music, and cleaning up scans so the recognizer sees it
// clearly — without degrading what's already clean.
//
// The analysis measures ink, contrast, speckle noise, dark scanner borders and skew (the angle
// that lines staff lines up best), finds the staves (five evenly spaced lines) and their spacing,
// and says what's wrong in plain words. Preparation straightens the page, whitens dark borders,
// stretches a weak contrast and removes isolated specks — each only when the page needs it —
// and keeps the image in gray (the recognizer binarizes it its own way).
namespace Transcribe {

struct StaffBand {
    double top = 0, bottom = 0;      // page fractions
    double interline = 0;            // pixels between lines, at the analyzed resolution
};

struct PageAnalysis {
    int width = 0, height = 0;       // pixels analyzed
    double dpi = 0;
    double ink = 0;                  // share of dark pixels
    int contrast = 0;                // spread between ink and paper (0–255)
    int paper = 255;                 // the paper's gray (255: white)
    double speckles = 0;             // share of dark pixels that stand alone
    double skew = 0;                 // degrees: positive means turned clockwise
    QVector<StaffBand> staves;
    int systems = 0;                 // groups of staves (a piano system is two)
    double interline = 0;            // median line spacing, pixels at `dpi`
    int borderLeft = 0, borderTop = 0, borderRight = 0, borderBottom = 0;   // dark scanner edges, pixels

    bool blank() const { return ink < 0.002; }
    bool lowContrast() const { return contrast < 90; }
    bool noisy() const { return speckles > 0.02; }
    bool skewed() const { return std::abs(skew) >= 0.15; }
    bool darkBorders() const { return borderLeft + borderTop + borderRight + borderBottom > 0; }
    bool grayPaper() const { return paper < 225; }
    // Staff line spacing at 300 dpi: about 21 px in ordinary print (1.8 mm).
    double interlineAt300() const { return dpi > 0 ? interline * 300.0 / dpi : 0; }
    bool smallPrint() const { return interline > 0 && interlineAt300() < 16; }
    bool largePrint() const { return interlineAt300() > 27; }
    bool noStaves() const { return staves.isEmpty(); }
    // Looks scanned or photographed (not a clean digital page).
    bool scanned() const { return skewed() || noisy() || lowContrast() || darkBorders() || grayPaper(); }
    // Can't be read well whatever is done (shown as a warning on the page).
    bool unreadable() const { return blank() || noStaves(); }
    QStringList problems() const;    // in plain words
    QString summary() const;         // "2 piano systems (4 staves)", "No music staves found"
};

// `gray` at `dpi`: any format (converted to 8-bit gray).
PageAnalysis analyzePage(const QImage& image, double dpi);
// A cleaned-up copy: straightened, borders whitened, contrast stretched, specks removed — as the
// analysis says the page needs. Returns `image` (as gray) unchanged when nothing needs doing.
QImage preparePage(const QImage& image, const PageAnalysis& analysis, QStringList* done = nullptr);
// The same image turned by `degrees` around its center (white where nothing was): for tests and previews.
QImage rotatePage(const QImage& gray, double degrees);
// The resolution the recognizer reads these pages best at: 300 dpi for ordinary print; for small
// or large print, what brings the staff lines about 21 px apart (it is tuned for that), 250–500.
int readingDpi(const QVector<PageAnalysis>& pages);
// The recognizer leaves out pages over 20 million pixels: the highest resolution (to 25 dpi)
// at which every page of these sizes (in points) fits. 72 at least.
int largestReadingDpi(const QVector<QSizeF>& pagePoints);

} // namespace Transcribe
