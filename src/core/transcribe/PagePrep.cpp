#include "PagePrep.h"

#include <QPainter>
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace Transcribe {

namespace {
QImage toGray(const QImage& image) {
    return image.format() == QImage::Format_Grayscale8 ? image : image.convertToFormat(QImage::Format_Grayscale8);
}

std::array<qint64, 256> histogram(const QImage& g) {
    std::array<qint64, 256> h{};
    for (int y = 0; y < g.height(); ++y) {
        const uchar* row = g.constScanLine(y);
        for (int x = 0; x < g.width(); ++x) ++h[row[x]];
    }
    return h;
}

int percentile(const std::array<qint64, 256>& h, double p) {
    qint64 total = 0;
    for (qint64 v : h) total += v;
    const qint64 want = qint64(total * p);
    qint64 acc = 0;
    for (int i = 0; i < 256; ++i) { acc += h[i]; if (acc > want) return i; }
    return 255;
}

// Otsu's threshold: the gray level that best separates ink from paper.
int otsu(const std::array<qint64, 256>& h) {
    double total = 0, sum = 0;
    for (int i = 0; i < 256; ++i) { total += double(h[i]); sum += double(i) * double(h[i]); }
    double sumB = 0, wB = 0, best = -1;
    int threshold = 128;
    for (int t = 0; t < 256; ++t) {
        wB += double(h[t]);
        if (wB == 0) continue;
        const double wF = total - wB;
        if (wF == 0) break;
        sumB += double(t) * double(h[t]);
        const double mB = sumB / wB, mF = (sum - sumB) / wF;
        const double between = wB * wF * (mB - mF) * (mB - mF);
        if (between > best) { best = between; threshold = t; }
    }
    return threshold;
}
} // namespace

PageAnalysis analyzePage(const QImage& image, double dpi) {
    PageAnalysis a;
    const QImage gray = toGray(image);
    a.width = gray.width();
    a.height = gray.height();
    a.dpi = dpi;
    if (gray.isNull()) return a;
    // Measured on a smaller copy (staff lines still a pixel or more), specks on the full page.
    const double scale = std::min(1.0, 1400.0 / std::max(1, gray.width()));
    const QImage small = scale < 1.0 ? gray.scaled(int(gray.width() * scale), int(gray.height() * scale), Qt::IgnoreAspectRatio, Qt::SmoothTransformation) : gray;
    const auto hist = histogram(small);
    const int threshold = std::clamp(otsu(hist), 40, 220);
    // Paper and ink on the full page (thin lines blur to gray on the smaller copy): the ink's
    // darkest quarter is the core of its strokes.
    {
        const auto fullHist = histogram(gray);
        a.paper = percentile(fullHist, 0.5);
        const int cut = std::clamp(otsu(fullHist), 40, 220);
        qint64 inkPx = 0;
        for (int i = 0; i < cut; ++i) inkPx += fullHist[size_t(i)];
        int dark = a.paper;
        qint64 acc = 0;
        for (int i = 0; i < cut && inkPx > 0; ++i) {
            acc += fullHist[size_t(i)];
            if (acc * 4 >= inkPx) { dark = i; break; }
        }
        a.contrast = std::max(0, a.paper - dark);
    }
    const int W = small.width(), H = small.height();
    // Dark scanner edges: columns or rows at the border that are mostly dark.
    auto colDark = [&](int x) { int n = 0; for (int y = 0; y < H; ++y) n += small.constScanLine(y)[x] < threshold; return double(n) / H; };
    auto rowDark = [&](int y) { int n = 0; const uchar* r = small.constScanLine(y); for (int x = 0; x < W; ++x) n += r[x] < threshold; return double(n) / W; };
    int bl = 0, br = 0, bt = 0, bb = 0;
    while (bl < W / 8 && colDark(bl) > 0.5) ++bl;
    while (br < W / 8 && colDark(W - 1 - br) > 0.5) ++br;
    while (bt < H / 8 && rowDark(bt) > 0.5) ++bt;
    while (bb < H / 8 && rowDark(H - 1 - bb) > 0.5) ++bb;
    auto full = [&](int v) { return v ? int(std::ceil((v + 2) / scale)) : 0; };   // a little past the edge
    a.borderLeft = full(bl); a.borderRight = full(br); a.borderTop = full(bt); a.borderBottom = full(bb);
    // Ink, inside the borders.
    std::vector<QPoint> points;
    qint64 inkCount = 0, area = 0;
    const int x0 = bl + (bl ? 2 : 0), x1 = W - br - (br ? 2 : 0), y0 = bt + (bt ? 2 : 0), y1 = H - bb - (bb ? 2 : 0);
    for (int y = y0; y < y1; ++y) {
        const uchar* r = small.constScanLine(y);
        for (int x = x0; x < x1; ++x) {
            ++area;
            if (r[x] < threshold) { ++inkCount; points.push_back(QPoint(x, y)); }
        }
    }
    a.ink = area ? double(inkCount) / double(area) : 0;
    // Specks: dark pixels on the full page with no dark neighbor.
    {
        qint64 darkPx = 0, alone = 0;
        for (int y = 1; y + 1 < gray.height(); ++y) {
            const uchar* up = gray.constScanLine(y - 1);
            const uchar* r = gray.constScanLine(y);
            const uchar* dn = gray.constScanLine(y + 1);
            for (int x = 1; x + 1 < gray.width(); ++x) {
                if (r[x] >= threshold) continue;
                ++darkPx;
                if (up[x - 1] >= threshold && up[x] >= threshold && up[x + 1] >= threshold && r[x - 1] >= threshold && r[x + 1] >= threshold
                    && dn[x - 1] >= threshold && dn[x] >= threshold && dn[x + 1] >= threshold)
                    ++alone;
            }
        }
        a.speckles = darkPx ? double(alone) / double(darkPx) : 0;
    }
    if (a.blank() || points.empty()) return a;
    // Skew: the angle at which ink piles up most sharply into rows (staff lines line up).
    if (points.size() > 200000) {
        std::vector<QPoint> sample;
        const size_t step = points.size() / 200000 + 1;
        for (size_t i = 0; i < points.size(); i += step) sample.push_back(points[i]);
        points.swap(sample);
    }
    auto projection = [&](double deg, std::vector<int>* rows) {
        const double t = std::tan(deg * 3.14159265358979323846 / 180.0);
        const int margin = int(std::ceil(std::abs(t) * W)) + 2;
        rows->assign(size_t(H + 2 * margin), 0);
        for (const QPoint& p : points) {
            const int y = int(std::lround(p.y() - p.x() * t)) + margin;
            if (y >= 0 && y < int(rows->size())) ++(*rows)[size_t(y)];
        }
        double score = 0;
        for (int v : *rows) score += double(v) * v;
        return score;
    };
    std::vector<int> rows;
    double best = -1, bestAngle = 0;
    for (double d = -5.0; d <= 5.0001; d += 0.2) { const double s = projection(d, &rows); if (s > best) { best = s; bestAngle = d; } }
    const double center = bestAngle;
    for (double d = center - 0.2; d <= center + 0.2001; d += 0.02) { const double s = projection(d, &rows); if (s > best) { best = s; bestAngle = d; } }
    a.skew = std::abs(bestAngle) < 0.01 ? 0.0 : bestAngle;
    // Staves: rows dark across most of the music's width, five at even spacing.
    projection(a.skew, &rows);
    const int margin = int(rows.size() - size_t(H)) / 2;
    int left = W, right = 0;
    for (const QPoint& p : points) { left = std::min(left, p.x()); right = std::max(right, p.x()); }
    const double width = std::max(1, right - left);
    QVector<double> lines;   // center rows, in small-image pixels
    for (int y = 0; y < int(rows.size());) {
        if (rows[size_t(y)] < 0.45 * width) { ++y; continue; }
        int y2 = y;
        double sum = 0, weight = 0;
        while (y2 < int(rows.size()) && rows[size_t(y2)] >= 0.45 * width) { sum += double(y2) * rows[size_t(y2)]; weight += rows[size_t(y2)]; ++y2; }
        lines << sum / weight - margin;
        y = y2;
    }
    QVector<double> spacings;
    for (int i = 0; i + 4 < lines.size();) {
        double d[4];
        for (int k = 0; k < 4; ++k) d[k] = lines[i + k + 1] - lines[i + k];
        const double lo = *std::min_element(d, d + 4), hi = *std::max_element(d, d + 4);
        if (lo >= 2.0 && hi <= lo * 1.35 + 1.0) {
            StaffBand b;
            b.top = lines[i] / H;
            b.bottom = lines[i + 4] / H;
            b.interline = (lines[i + 4] - lines[i]) / 4.0 / scale;
            a.staves << b;
            spacings << b.interline;
            i += 5;
        } else ++i;
    }
    if (!spacings.isEmpty()) {
        std::sort(spacings.begin(), spacings.end());
        a.interline = spacings[spacings.size() / 2];
    }
    // Systems: staves closer together than the gaps between systems.
    if (a.staves.size() <= 1) a.systems = int(a.staves.size());
    else if (a.staves.size() == 2) a.systems = 1;
    else {
        QVector<double> gaps;
        for (int i = 1; i < a.staves.size(); ++i) gaps << a.staves[i].top - a.staves[i - 1].bottom;
        const double lo = *std::min_element(gaps.begin(), gaps.end()), hi = *std::max_element(gaps.begin(), gaps.end());
        if (hi > lo * 1.6) {
            const double cut = (lo + hi) / 2;
            a.systems = 1;
            for (double g : gaps) if (g > cut) ++a.systems;
        } else {
            a.systems = int(a.staves.size());
        }
    }
    return a;
}

QStringList PageAnalysis::problems() const {
    QStringList p;
    if (blank()) { p << QStringLiteral("The page looks empty"); return p; }
    if (noStaves()) p << QStringLiteral("No music staves found — it may not be sheet music, or the print is too faint or too small");
    if (smallPrint()) p << QStringLiteral("Small print: staff lines only %1 mm apart").arg(interline / dpi * 25.4, 0, 'f', 1);
    if (lowContrast()) p << QStringLiteral("Faint print");
    if (grayPaper()) p << QStringLiteral("Gray or yellowed paper");
    if (noisy()) p << QStringLiteral("Specks and noise, as in a scan");
    if (skewed()) p << QStringLiteral("Turned by %1°").arg(std::abs(skew), 0, 'f', 1);
    if (darkBorders()) p << QStringLiteral("Dark edges from the scanner");
    return p;
}

QString PageAnalysis::summary() const {
    if (blank()) return QStringLiteral("Empty page");
    if (staves.isEmpty()) return QStringLiteral("No music staves found");
    const int n = int(staves.size());
    if (systems > 0 && n == systems * 2) return QStringLiteral("%1 piano system%2 (%3 staves)").arg(systems).arg(systems == 1 ? "" : "s").arg(n);
    return QStringLiteral("%1 staff%2 in %3 system%4").arg(n).arg(n == 1 ? "" : "s").arg(systems).arg(systems == 1 ? "" : "s");
}

int readingDpi(const QVector<PageAnalysis>& pages) {
    QVector<double> spacing;
    for (const PageAnalysis& a : pages) if (!a.unreadable() && a.interline > 0) spacing << a.interlineAt300();
    if (spacing.isEmpty()) return 300;
    std::sort(spacing.begin(), spacing.end());
    const double median = spacing[spacing.size() / 2];
    if (median >= 16 && median <= 27) return 300;
    const int dpi = int(std::lround(300.0 * 21.0 / median / 25.0)) * 25;
    return std::clamp(dpi, 250, 500);
}

int largestReadingDpi(const QVector<QSizeF>& pagePoints) {
    double largest = 0;
    for (const QSizeF& s : pagePoints) largest = std::max(largest, s.width() * s.height());
    if (largest <= 0) return 600;
    const double dpi = std::sqrt(19.9e6 / largest) * 72.0;
    return std::max(72, int(dpi / 25) * 25);
}

QImage rotatePage(const QImage& gray, double degrees) {
    QImage out(gray.size(), QImage::Format_RGB32);
    out.fill(Qt::white);
    {
        QPainter p(&out);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        const QPointF c(gray.width() / 2.0, gray.height() / 2.0);
        p.translate(c);
        p.rotate(degrees);
        p.translate(-c);
        p.drawImage(0, 0, gray);
    }
    return out.convertToFormat(QImage::Format_Grayscale8);
}

QImage preparePage(const QImage& image, const PageAnalysis& a, QStringList* done) {
    QImage g = toGray(image);
    if (g.isNull()) return g;
    g.detach();
    if (a.darkBorders()) {
        QPainter p(&g);
        if (a.borderLeft) p.fillRect(QRect(0, 0, a.borderLeft, g.height()), Qt::white);
        if (a.borderRight) p.fillRect(QRect(g.width() - a.borderRight, 0, a.borderRight, g.height()), Qt::white);
        if (a.borderTop) p.fillRect(QRect(0, 0, g.width(), a.borderTop), Qt::white);
        if (a.borderBottom) p.fillRect(QRect(0, g.height() - a.borderBottom, g.width(), a.borderBottom), Qt::white);
        p.end();
        if (done) *done << QStringLiteral("dark edges whitened");
    }
    if (a.skewed()) {
        g = rotatePage(g, -a.skew);
        if (done) *done << QStringLiteral("straightened by %1°").arg(std::abs(a.skew), 0, 'f', 1);
    }
    if (a.lowContrast() || a.grayPaper()) {
        // Ink to black, paper to white; the grays between kept in proportion (anti-aliasing stays).
        const auto h = histogram(g);
        const int lo = percentile(h, 0.01), hi = std::max(lo + 30, a.paper - 4);
        uchar lut[256];
        for (int i = 0; i < 256; ++i) lut[i] = uchar(std::clamp((i - lo) * 255 / std::max(1, hi - lo), 0, 255));
        for (int y = 0; y < g.height(); ++y) { uchar* r = g.scanLine(y); for (int x = 0; x < g.width(); ++x) r[x] = lut[r[x]]; }
        if (done) *done << QStringLiteral("contrast evened out");
    }
    if (a.noisy()) {
        // Specks: dark blobs smaller than a staccato dot, far from anything else.
        const int maxArea = std::max(2, int(std::lround(6.0 * (a.dpi / 300.0) * (a.dpi / 300.0))));
        const auto h = histogram(g);
        const int threshold = std::clamp(otsu(h), 40, 220);
        const int W = g.width(), H = g.height();
        std::vector<uchar> seen(size_t(W) * size_t(H), 0);
        std::vector<int> stack, blob;
        int removed = 0;
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                const size_t i = size_t(y) * W + x;
                if (seen[i] || g.constScanLine(y)[x] >= threshold) continue;
                blob.clear();
                stack.assign(1, int(i));
                seen[i] = 1;
                while (!stack.empty()) {
                    const int k = stack.back();
                    stack.pop_back();
                    blob.push_back(k);
                    const int ky = k / W, kx = k % W;
                    for (int dy = -1; dy <= 1; ++dy)
                        for (int dx = -1; dx <= 1; ++dx) {
                            const int nx = kx + dx, ny = ky + dy;
                            if ((dx || dy) && nx >= 0 && ny >= 0 && nx < W && ny < H) {
                                const size_t j = size_t(ny) * W + nx;
                                if (!seen[j] && g.constScanLine(ny)[nx] < threshold) { seen[j] = 1; stack.push_back(int(j)); }
                            }
                        }
                }
                if (int(blob.size()) <= maxArea) {
                    for (int k : blob) g.scanLine(k / W)[k % W] = 255;
                    ++removed;
                }
            }
        }
        if (done && removed) *done << QStringLiteral("%1 specks removed").arg(removed);
    }
    return g;
}

} // namespace Transcribe
