#include "TempoMarks.h"
#include "MusicXml.h"

#include <QJsonArray>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>

namespace Transcribe {

QJsonObject TempoMark::toJson() const {
    return {{"box", QJsonArray{box.x(), box.y(), box.width(), box.height()}}, {"number", number}, {"beat", beat.toString()}, {"text", text}};
}

TempoMark TempoMark::fromJson(const QJsonObject& o) {
    TempoMark m;
    const QJsonArray b = o.value("box").toArray();
    if (b.size() == 4) m.box = QRectF(b[0].toDouble(), b[1].toDouble(), b[2].toDouble(), b[3].toDouble());
    m.number = o.value("number").toDouble();
    m.beat = Frac::fromString(o.value("beat").toString());
    m.text = o.value("text").toString();
    return m;
}

namespace {
struct Shape {
    QRect box;
    int pixels = 0;
    QVector<bool> mask;
    bool at(int x, int y) const { return box.contains(x, y) && mask[(y - box.top()) * box.width() + (x - box.left())]; }
};

QVector<Shape> shapesIn(const QImage& g, const QRect& area, int minPixels) {
    QVector<Shape> out;
    const int W = area.width(), H = area.height();
    if (W <= 0 || H <= 0) return out;
    QVector<int> label(W * H, -1);
    auto dark = [&](int x, int y) { return g.constScanLine(area.top() + y)[area.left() + x] < 140; };
    QVector<QPoint> stack;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            if (label[y * W + x] >= 0 || !dark(x, y)) continue;
            const int id = int(out.size());
            QVector<QPoint> pts;
            stack = {QPoint(x, y)};
            label[y * W + x] = id;
            int x0 = x, x1 = x, y0 = y, y1 = y;
            while (!stack.isEmpty()) {
                const QPoint p = stack.takeLast();
                pts << p;
                x0 = std::min(x0, p.x()); x1 = std::max(x1, p.x());
                y0 = std::min(y0, p.y()); y1 = std::max(y1, p.y());
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx) {
                        const int nx = p.x() + dx, ny = p.y() + dy;
                        if (nx < 0 || ny < 0 || nx >= W || ny >= H || label[ny * W + nx] >= 0 || !dark(nx, ny)) continue;
                        label[ny * W + nx] = id;
                        stack << QPoint(nx, ny);
                    }
            }
            Shape s;
            s.box = QRect(area.left() + x0, area.top() + y0, x1 - x0 + 1, y1 - y0 + 1);
            s.pixels = int(pts.size());
            s.mask.fill(false, s.box.width() * s.box.height());
            for (const QPoint& p : pts) s.mask[(p.y() - y0) * s.box.width() + (p.x() - x0)] = true;
            out << s;
        }
    QVector<Shape> kept;
    for (const Shape& s : out) if (s.pixels >= minPixels) kept << s;
    return kept;
}

QRectF partOf(const QRectF& word, int from, int to, int length) {
    if (length <= 0) return word;
    const double w = word.width() / length;
    return QRectF(word.left() + from * w, word.top(), (to - from) * w, word.height());
}
}

Frac metronomeBeat(const QImage& page, const QRectF& equals, const QRectF& number) {
    const double h = number.height();
    if (page.isNull() || h < 5) return {};
    const QImage g = page.format() == QImage::Format_Grayscale8 ? page : page.convertToFormat(QImage::Format_Grayscale8);
    const double base = number.bottom();
    const QRect area = QRect(QPoint(int(equals.left() - 3.2 * h), int(base - 2.8 * h)), QPoint(int(equals.left() - 1), int(base + 0.6 * h)))
                           .intersected(g.rect());
    if (area.width() < 3 || area.height() < 3) return {};
    const QVector<Shape> shapes = shapesIn(g, area, std::max(2, int(0.01 * h * h)));
    int note = -1;
    for (int i = 0; i < shapes.size(); ++i) {
        const Shape& s = shapes[i];
        if (s.box.height() < 0.7 * h || s.box.height() > 3.2 * h || s.box.width() > 1.6 * h) continue;
        if (note < 0 || s.box.right() > shapes[note].box.right()) note = i;
    }
    if (note < 0) return {};
    const Shape& n = shapes[note];
    const QRect b = n.box;
    const double ns = std::min(h, double(b.height()));
    int stemX = b.left(), stemCount = 0;
    for (int x = b.left(); x <= b.right(); ++x) {
        int c = 0;
        for (int y = b.top(); y <= b.bottom(); ++y) c += n.at(x, y);
        if (c > stemCount) { stemCount = c; stemX = x; }
    }
    if (stemCount < 0.6 * b.height()) return {};
    const int headTop = std::max(b.top(), int(b.bottom() - 0.8 * ns));
    const QRect head(b.left(), headTop, b.width(), b.bottom() - headTop + 1);
    const int HW = head.width() + 2, HH = head.height() + 2;
    QVector<char> outside(HW * HH, 0);
    auto ink = [&](int hx, int hy) { return hx >= 1 && hy >= 1 && hx <= head.width() && hy <= head.height() && n.at(head.left() + hx - 1, head.top() + hy - 1); };
    QVector<QPoint> fill{QPoint(0, 0)};
    outside[0] = 1;
    while (!fill.isEmpty()) {
        const QPoint p = fill.takeLast();
        static const int d[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (const auto& dd : d) {
            const int nx = p.x() + dd[0], ny = p.y() + dd[1];
            if (nx < 0 || ny < 0 || nx >= HW || ny >= HH || outside[ny * HW + nx] || ink(nx, ny)) continue;
            outside[ny * HW + nx] = 1;
            fill << QPoint(nx, ny);
        }
    }
    int enclosed = 0;
    for (int y = 1; y <= head.height(); ++y)
        for (int x = 1; x <= head.width(); ++x) enclosed += !outside[y * HW + x] && !ink(x, y);
    const bool hollow = enclosed >= std::max(3.0, 0.015 * ns * ns);
    int flag = 0;
    const int clear = stemX + std::max(2, int(std::lround(0.12 * ns)));
    for (int y = b.top(); y < b.top() + int(0.55 * b.height()); ++y)
        for (int x = clear; x <= b.right(); ++x) flag += n.at(x, y);
    const bool flagged = flag >= 0.06 * ns * ns;
    bool dotted = false;
    for (int i = 0; i < shapes.size(); ++i) {
        if (i == note) continue;
        const QRect s = shapes[i].box;
        if (s.left() <= b.right() || s.width() > 0.45 * h || s.height() > 0.45 * h) continue;
        const double cy = s.center().y();
        if (cy >= b.bottom() - 0.9 * h && cy <= b.bottom() + 0.1 * h) dotted = true;
    }
    Frac value = hollow ? Frac(2) : flagged ? Frac(1, 2) : Frac(1);
    if (dotted) value = value * Frac(3, 2);
    return value;
}

QVector<TempoMark> findTempoMarks(const QVector<TextLine>& lines, const QImage& page) {
    QVector<TempoMark> out;
    if (page.isNull()) return out;
    const double W = page.width(), H = page.height();
    auto fraction = [W, H](const QRectF& r) { return QRectF(r.x() / W, r.y() / H, r.width() / W, r.height() / H); };
    static const QRegularExpression numberRe(QStringLiteral("^[(~≈]*(?:c(?:a)?\\.)?(\\d{2,3})[).,:;]*$"));
    for (const TextLine& line : lines) {
        bool numbered = false;
        for (int i = 0; i < line.words.size(); ++i) {
            const TextWord& w = line.words[i];
            const int eq = int(w.text.indexOf(QLatin1Char('=')));
            if (eq < 0) continue;
            double number = 0;
            QRectF numberBox;
            const QString rest = w.text.mid(eq + 1).trimmed();
            QRegularExpressionMatch m = numberRe.match(rest);
            if (!rest.isEmpty() && m.hasMatch()) {
                number = m.captured(1).toDouble();
                numberBox = partOf(w.box, eq + 1, int(w.text.size()), int(w.text.size()));
            } else if (rest.isEmpty() && i + 1 < line.words.size()) {
                m = numberRe.match(line.words[i + 1].text.trimmed());
                if (m.hasMatch()) {
                    number = m.captured(1).toDouble();
                    numberBox = line.words[i + 1].box;
                }
            }
            if (number < 20 || number > 400) continue;
            const QRectF equals = w.text.size() == 1 ? w.box : partOf(w.box, eq, eq + 1, int(w.text.size()));
            const double h = numberBox.height();
            TempoMark mark;
            mark.number = number;
            mark.beat = metronomeBeat(page, equals, numberBox);
            mark.box = fraction(QRectF(QPointF(equals.left() - 2.4 * h, numberBox.bottom() - 2.4 * h), numberBox.bottomRight()));
            mark.text = line.text;
            out << mark;
            numbered = true;
        }
        if (!numbered && tempoFromWords(line.text) > 0) {
            TempoMark mark;
            mark.box = fraction(line.box);
            mark.text = line.text;
            out << mark;
        }
    }
    return out;
}

QVector<TempoMark> readTempoMarks(const QImage& page, const QImage& other, QString* error) {
    QString why;
    QVector<TempoMark> marks = findTempoMarks(recognizeText(page, &why), page);
    if (!why.isEmpty()) { if (error) *error = why; return {}; }
    if (!other.isNull() && other.width() > 0) {
        const double scale = double(other.width()) / page.width();
        QVector<TextLine> lines = recognizeText(other, &why);
        for (TextLine& l : lines) {
            l.box = QRectF(l.box.topLeft() / scale, l.box.size() / scale);
            for (TextWord& w : l.words) w.box = QRectF(w.box.topLeft() / scale, w.box.size() / scale);
        }
        for (const TempoMark& m : findTempoMarks(lines, page)) {
            bool known = false;
            for (const TempoMark& k : marks) {
                const QPointF d = k.box.center() - m.box.center();
                known |= std::abs(d.x()) < 0.02 && std::abs(d.y()) < 0.015 && k.number == m.number;
            }
            if (!known) marks << m;
        }
    }
    return marks;
}

double quarterBpm(const TempoMark& mark, int beats, int beatType) {
    if (mark.number <= 0) return 0;
    if (Frac() < mark.beat) return mark.number * mark.beat.value();
    if (beatType == 8 && beats % 3 == 0 && beats >= 6) return mark.number * 1.5;
    if (beatType == 2) return mark.number * 2;
    return mark.number * 4.0 / std::max(1, beatType);
}

int applyTempoMarks(Score* score, const QHash<int, QVector<TempoMark>>& marksByPage) {
    if (!score) return 0;
    Score& s = *score;
    int used = 0;
    for (int pass = 0; pass < 2; ++pass) {
        for (auto it = marksByPage.begin(); it != marksByPage.end(); ++it) {
            const int page = it.key();
            for (const TempoMark& mark : it.value()) {
                if ((pass == 0) != (mark.number > 0) || mark.box.isNull()) continue;
                double bestGap = 1e9, systemTop = 0;
                for (const Measure& m : s.measures) {
                    if (m.page != page || m.box.isNull()) continue;
                    const double gap = m.box.top() - mark.box.bottom();
                    if (gap < -0.006 || gap > 0.07) continue;
                    if (m.box.right() < mark.box.left() || m.box.left() > mark.box.right() + 0.3) continue;
                    if (gap < bestGap) { bestGap = gap; systemTop = m.box.top(); }
                }
                if (bestGap > 1) continue;
                int target = -1, first = -1;
                for (int i = 0; i < s.measures.size(); ++i) {
                    const Measure& m = s.measures[i];
                    if (m.page != page || m.box.isNull() || std::abs(m.box.top() - systemTop) > 0.004) continue;
                    if (first < 0 || m.box.left() < s.measures[first].box.left()) first = i;
                    if (m.box.left() <= mark.box.left() + 0.012 && (target < 0 || m.box.left() > s.measures[target].box.left())) target = i;
                }
                if (target < 0) target = first;
                if (target < 0) continue;
                const Measure& meas = s.measures[target];
                const double bpm = mark.number > 0 ? quarterBpm(mark, meas.beats, meas.beatType) : tempoFromWords(mark.text);
                if (bpm < 20 || bpm > 400) continue;
                const QString source = mark.number > 0 ? QStringLiteral("score") : QStringLiteral("words");
                int at = -1;
                for (int k = 0; k < s.tempos.size(); ++k)
                    if (s.tempos[k].measure == target && (at < 0 || s.tempos[k].offset < s.tempos[at].offset)) at = k;
                if (at >= 0) {
                    const QString was = s.tempos[at].source;
                    if (was == QLatin1String("you")) continue;
                    if (was == QLatin1String("score") && !(mark.number > 0 && Frac() < mark.beat)) continue;
                    if (mark.number <= 0 && was != QLatin1String("setting")) continue;
                    s.tempos[at].bpm = bpm;
                    s.tempos[at].source = source;
                    s.tempos[at].offset = Frac();
                } else {
                    s.tempos << Tempo{target, Frac(), bpm, source};
                }
                ++used;
            }
        }
    }
    std::stable_sort(s.tempos.begin(), s.tempos.end(), [](const Tempo& a, const Tempo& b) {
        return a.measure != b.measure ? a.measure < b.measure : a.offset < b.offset;
    });
    return used;
}

}
