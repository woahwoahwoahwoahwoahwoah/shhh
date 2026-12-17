#include "Pages.h"
#include "core/Autoplayer.h"
#include "core/Bus.h"
#include "core/Preferences.h"
#include "core/SheetAnalysis.h"
#include "core/Collections.h"
#include "core/PlaybackHistory.h"
#include "core/SheetStore.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/library/LibraryWidgets.h"

#include <QHBoxLayout>
#include <QHash>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>

// Everything here is calculated from Playback History and the library as they are now;
// nothing is estimated. With no sessions yet the playback figures say so instead.
namespace {

// A bar whose data end is rounded (4px) and whose baseline end is square.
QPainterPath dataBar(const QRectF& r, bool vertical) {
    const double rad = std::min({4.0, r.width() / 2, r.height() / 2});
    QPainterPath path;
    if (vertical) {   // grows upward from the bottom
        path.moveTo(r.bottomLeft());
        path.lineTo(r.left(), r.top() + rad);
        path.quadTo(r.topLeft(), QPointF(r.left() + rad, r.top()));
        path.lineTo(r.right() - rad, r.top());
        path.quadTo(r.topRight(), QPointF(r.right(), r.top() + rad));
        path.lineTo(r.bottomRight());
    } else {          // grows rightward from the left
        path.moveTo(r.topLeft());
        path.lineTo(r.right() - rad, r.top());
        path.quadTo(r.topRight(), QPointF(r.right(), r.top() + rad));
        path.lineTo(r.right(), r.bottom() - rad);
        path.quadTo(r.bottomRight(), QPointF(r.right() - rad, r.bottom()));
        path.lineTo(r.bottomLeft());
    }
    path.closeSubpath();
    return path;
}

QColor barColor(bool hovered) {
    const Palette& t = Theme::p();
    return hovered ? t.accent : mix(t.panel, t.accent, 0.72);
}

// Listening time per day for the last 14 days: one series, so no legend; the title names it.
class DailyBars : public QWidget {
public:
    explicit DailyBars(const QVector<QPair<QDate, qint64>>& days) : m_days(days) {
        setMinimumHeight(190);
        setMouseTracking(true);
        qint64 maxMs = 0;
        for (const auto& d : days) maxMs = std::max(maxMs, d.second);
        // Axis top: a round number of minutes just above the busiest day.
        const double maxMin = maxMs / 60000.0;
        const QList<double> steps = {1, 2, 5, 10, 15, 20, 30, 45, 60, 90, 120, 180, 240, 360, 480, 720, 1440};
        m_top = steps.last();
        for (double s : steps) if (s >= maxMin) { m_top = s; break; }
        QStringList a11y;
        for (const auto& d : days) a11y << QStringLiteral("%1: %2").arg(d.first.toString("d MMM"), PlaybackHistory::formatDuration(d.second));
        setAccessibleName("Listening time per day");
        setAccessibleDescription(a11y.join("; "));
    }
protected:
    QRectF plot() const { return QRectF(44, 10, width() - 52, height() - 38); }
    int barAt(double x) const {
        const QRectF pl = plot();
        if (m_days.isEmpty() || x < pl.left() || x > pl.right()) return -1;
        return std::clamp(int((x - pl.left()) / (pl.width() / m_days.size())), 0, int(m_days.size()) - 1);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        const QRectF pl = plot();
        p.setFont(uiFont(11));
        // Recessive grid: three hairlines with minute labels.
        for (int i = 0; i <= 2; ++i) {
            const double v = m_top * i / 2.0;
            const double y = pl.bottom() - pl.height() * i / 2.0;
            p.setPen(QPen(i == 0 ? t.borderStrong : t.border, 1));
            p.drawLine(QPointF(pl.left(), y), QPointF(pl.right(), y));
            p.setPen(t.text3);
            const QString label = v >= 60 ? QStringLiteral("%1 h").arg(v / 60, 0, 'g', 2) : QStringLiteral("%1 min").arg(v, 0, 'g', 3);
            p.drawText(QRectF(0, y - 8, pl.left() - 8, 16), Qt::AlignRight | Qt::AlignVCenter, i == 0 ? QStringLiteral("0") : label);
        }
        const double slot = pl.width() / std::max<qsizetype>(1, m_days.size());
        const double barW = std::clamp(slot * 0.5, 6.0, 22.0);
        for (int i = 0; i < m_days.size(); ++i) {
            const double cx = pl.left() + slot * (i + 0.5);
            const double h = m_top > 0 ? pl.height() * (m_days[i].second / 60000.0) / m_top : 0;
            if (h > 0.5) {
                p.setPen(Qt::NoPen);
                p.setBrush(barColor(i == m_hover));
                p.drawPath(dataBar(QRectF(cx - barW / 2, pl.bottom() - std::max(2.0, h), barW, std::max(2.0, h)), true));
            }
            // Day labels: every other day plus today, so they never collide.
            if (i % 2 == (m_days.size() - 1) % 2 || slot > 44) {
                p.setPen(i == m_days.size() - 1 ? t.text2 : t.text3);
                p.drawText(QRectF(cx - 30, pl.bottom() + 6, 60, 16), Qt::AlignHCenter | Qt::AlignTop,
                           i == m_days.size() - 1 ? QStringLiteral("Today") : m_days[i].first.toString("d MMM"));
            }
        }
        if (m_hover >= 0) {
            p.setPen(Qt::NoPen);
            p.setBrush(withAlpha(t.text, 0.04));
            p.drawRect(QRectF(pl.left() + slot * m_hover, pl.top(), slot, pl.height()));
        }
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        const int i = barAt(e->position().x());
        if (i == m_hover) return;
        m_hover = i;
        update();
        if (i >= 0) {
            const auto& d = m_days[i];
            QToolTip::showText(e->globalPosition().toPoint(),
                               QStringLiteral("%1\n%2 listening").arg(d.first.toString("dddd d MMMM"),
                                   d.second ? PlaybackHistory::formatDuration(d.second) : QStringLiteral("No")),
                               this);
        } else {
            QToolTip::hideText();
        }
    }
    void leaveEvent(QEvent*) override { m_hover = -1; update(); }
private:
    QVector<QPair<QDate, qint64>> m_days;
    double m_top = 1;
    int m_hover = -1;
};

// Ranked horizontal bars with the name and value as text beside each bar.
class RankBars : public QWidget {
public:
    RankBars(const QVector<QPair<QString, double>>& rows, std::function<QString(double)> format)
        : m_rows(rows), m_format(std::move(format)) {
        setMouseTracking(true);
        setFixedHeight(int(rows.size()) * 34);
        QStringList a11y;
        for (const auto& r : rows) { m_max = std::max(m_max, r.second); a11y << r.first + ": " + m_format(r.second); }
        setAccessibleDescription(a11y.join("; "));
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        const double labelW = std::min(220.0, width() * 0.42), valueW = 64;
        const double barX = labelW + 12, barMax = width() - barX - valueW - 8;
        for (int i = 0; i < m_rows.size(); ++i) {
            const double y = i * 34.0;
            const bool hov = i == m_hover;
            p.setFont(uiFont(13, hov ? QFont::Medium : QFont::Normal));
            p.setPen(t.text);
            p.drawText(QRectF(0, y, labelW, 34), Qt::AlignVCenter | Qt::AlignLeft,
                       QFontMetrics(p.font()).elidedText(m_rows[i].first, Qt::ElideRight, int(labelW)));
            const double w = m_max > 0 ? std::max(3.0, barMax * m_rows[i].second / m_max) : 3.0;
            p.setPen(Qt::NoPen);
            p.setBrush(t.raised);
            p.drawRect(QRectF(barX, y + 13, barMax, 8));
            p.setBrush(barColor(hov));
            p.drawPath(dataBar(QRectF(barX, y + 13, w, 8), false));
            p.setFont(uiFont(12, QFont::Medium));
            p.setPen(t.text2);
            p.drawText(QRectF(width() - valueW, y, valueW, 34), Qt::AlignVCenter | Qt::AlignRight, m_format(m_rows[i].second));
        }
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        const int i = std::clamp(int(e->position().y() / 34), 0, int(m_rows.size()) - 1);
        if (i != m_hover) { m_hover = i; update(); }
        QToolTip::showText(e->globalPosition().toPoint(), m_rows[i].first + ": " + m_format(m_rows[i].second), this);
    }
    void leaveEvent(QEvent*) override { m_hover = -1; update(); }
private:
    QVector<QPair<QString, double>> m_rows;
    std::function<QString(double)> m_format;
    double m_max = 0;
    int m_hover = -1;
};

// Vertical bars with a label under each (note names, octaves, delay buckets).
class ColumnChart : public QWidget {
public:
    struct Column { QString label; double value = 0; QString tip; };
    ColumnChart(const QVector<Column>& columns, const QString& accessibleName, int labelEvery = 1)
        : m_cols(columns), m_every(std::max(1, labelEvery)) {
        setMinimumHeight(170);
        setMouseTracking(true);
        for (const auto& c : columns) m_max = std::max(m_max, c.value);
        QStringList a11y;
        for (const auto& c : columns) a11y << c.tip;
        setAccessibleName(accessibleName);
        setAccessibleDescription(a11y.join("; "));
    }
protected:
    QRectF plot() const { return QRectF(8, 8, width() - 16, height() - 34); }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        const QRectF pl = plot();
        p.setPen(QPen(t.borderStrong, 1));
        p.drawLine(QPointF(pl.left(), pl.bottom()), QPointF(pl.right(), pl.bottom()));
        const double slot = pl.width() / std::max<qsizetype>(1, m_cols.size());
        const double barW = std::clamp(slot * 0.62, 4.0, 34.0);
        p.setFont(uiFont(11));
        for (int i = 0; i < m_cols.size(); ++i) {
            const double cx = pl.left() + slot * (i + 0.5);
            const double h = m_max > 0 ? pl.height() * m_cols[i].value / m_max : 0;
            if (h > 0.5) {
                p.setPen(Qt::NoPen);
                p.setBrush(barColor(i == m_hover));
                p.drawPath(dataBar(QRectF(cx - barW / 2, pl.bottom() - std::max(2.0, h), barW, std::max(2.0, h)), true));
            }
            if (i % m_every == 0 || i == m_cols.size() - 1) {
                p.setPen(i == m_hover ? t.text : t.text3);
                p.drawText(QRectF(cx - slot * m_every / 2.0, pl.bottom() + 5, slot * m_every, 16), Qt::AlignHCenter | Qt::AlignTop, m_cols[i].label);
            }
        }
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        const QRectF pl = plot();
        const int i = m_cols.isEmpty() ? -1 : std::clamp(int((e->position().x() - pl.left()) / (pl.width() / m_cols.size())), 0, int(m_cols.size()) - 1);
        if (i != m_hover) { m_hover = i; update(); }
        if (i >= 0) QToolTip::showText(e->globalPosition().toPoint(), m_cols[i].tip, this);
    }
    void leaveEvent(QEvent*) override { m_hover = -1; update(); }
private:
    QVector<Column> m_cols;
    int m_every;
    double m_max = 0;
    int m_hover = -1;
};

QWidget* histogramChart(const Analysis::Histogram& h, const QString& what, const QString& name) {
    QVector<ColumnChart::Column> cols;
    for (int i = 0; i < h.counts.size(); ++i) {
        const QString range = QStringLiteral("%1–%2").arg(Analysis::formatMs(h.edgesMs[i]), Analysis::formatMs(h.edgesMs[i + 1]));
        cols.push_back({Analysis::formatMs(h.edgesMs[i]), double(h.counts[i]),
                        QStringLiteral("%1: %2 %3 (%4%)").arg(range).arg(h.counts[i]).arg(what)
                            .arg(h.total ? qRound(100.0 * h.counts[i] / h.total) : 0)});
    }
    auto* chart = new ColumnChart(cols, name, h.counts.size() > 8 ? 3 : 1);
    chart->setObjectName(name);
    return chart;
}

// Each note's delay through the sheet, with the usual delay (the median) as a dashed line
// and unusual stretches tinted; clicking a stretch shows its notes in the Visual Viewer.
class TimingLine : public QWidget {
public:
    TimingLine(const QVector<int>& series, double median, const QVector<Analysis::UnusualSection>& unusual, int firstIndex)
        : m_series(series), m_median(median), m_unusual(unusual), m_first(firstIndex) {
        setMinimumHeight(180);
        setMouseTracking(true);
        for (int v : series) m_max = std::max(m_max, v);
        m_max = std::max(m_max, int(median * 1.5) + 1);
        setAccessibleName("Delay before each note, through the sheet");
        setAccessibleDescription(QStringLiteral("%1 notes; usual delay %2; %3 unusual stretch%4").arg(series.size())
                                     .arg(Analysis::formatMs(median)).arg(unusual.size()).arg(unusual.size() == 1 ? "" : "es"));
        setCursor(unusual.isEmpty() ? Qt::ArrowCursor : Qt::PointingHandCursor);
    }
protected:
    QRectF plot() const { return QRectF(52, 10, width() - 60, height() - 36); }
    double xFor(int i) const { const QRectF pl = plot(); return pl.left() + (m_series.size() > 1 ? pl.width() * i / (m_series.size() - 1) : pl.width() / 2); }
    double yFor(double v) const { const QRectF pl = plot(); return pl.bottom() - pl.height() * std::min(1.0, v / m_max); }
    int indexAt(double x) const {
        if (m_series.isEmpty()) return -1;
        const QRectF pl = plot();
        return std::clamp(int(std::lround((x - pl.left()) / std::max(1.0, pl.width()) * (m_series.size() - 1))), 0, int(m_series.size()) - 1);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        const QRectF pl = plot();
        p.setFont(uiFont(11));
        for (int i = 0; i <= 2; ++i) {
            const double v = m_max * i / 2.0;
            const double y = yFor(v);
            p.setPen(QPen(i == 0 ? t.borderStrong : t.border, 1));
            p.drawLine(QPointF(pl.left(), y), QPointF(pl.right(), y));
            p.setPen(t.text3);
            p.drawText(QRectF(0, y - 8, pl.left() - 8, 16), Qt::AlignRight | Qt::AlignVCenter, i == 0 ? QStringLiteral("0") : Analysis::formatMs(v));
        }
        // Unusual stretches: tinted bands.
        for (const auto& u : m_unusual) {
            const double x0 = xFor(std::max(0, u.first - m_first)) - 3, x1 = xFor(std::min(int(m_series.size()) - 1, u.last - m_first)) + 3;
            p.setPen(Qt::NoPen);
            p.setBrush(withAlpha(t.warning, u.first == m_hoverBand ? 0.26 : 0.14));
            p.drawRoundedRect(QRectF(x0, pl.top(), std::max(6.0, x1 - x0), pl.height()), 3, 3);
        }
        // The usual delay.
        p.setPen(QPen(t.text3, 1, Qt::DashLine));
        p.drawLine(QPointF(pl.left(), yFor(m_median)), QPointF(pl.right(), yFor(m_median)));
        // The delays.
        QPainterPath path;
        for (int i = 0; i < m_series.size(); ++i) {
            const QPointF pt(xFor(i), yFor(m_series[i]));
            if (i == 0) path.moveTo(pt); else path.lineTo(pt);
        }
        p.setPen(QPen(t.accent, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
        if (m_hover >= 0) {
            const QPointF pt(xFor(m_hover), yFor(m_series[m_hover]));
            p.setPen(QPen(withAlpha(t.text, 0.25), 1));
            p.drawLine(QPointF(pt.x(), pl.top()), QPointF(pt.x(), pl.bottom()));
            p.setPen(QPen(t.bg, 2));
            p.setBrush(t.accent);
            p.drawEllipse(pt, 4, 4);
        }
        p.setPen(t.text3);
        p.drawText(QRectF(pl.left(), pl.bottom() + 6, 120, 16), Qt::AlignLeft | Qt::AlignTop, QStringLiteral("Note %1").arg(m_first + 1));
        p.drawText(QRectF(pl.right() - 120, pl.bottom() + 6, 120, 16), Qt::AlignRight | Qt::AlignTop,
                   QStringLiteral("Note %1").arg(m_first + m_series.size()));
    }
    const Analysis::UnusualSection* bandAt(int i) const {
        for (const auto& u : m_unusual) if (i + m_first >= u.first - 1 && i + m_first <= u.last + 1) return &u;
        return nullptr;
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        const int i = indexAt(e->position().x());
        const auto* band = i >= 0 ? bandAt(i) : nullptr;
        const int bandKey = band ? band->first : -1;
        if (i != m_hover || bandKey != m_hoverBand) { m_hover = i; m_hoverBand = bandKey; update(); }
        if (i < 0) return;
        QString tip = QStringLiteral("Note %1: %2 after the one before").arg(i + m_first + 1).arg(Analysis::formatMs(m_series[i]));
        if (band) tip += QStringLiteral("\nUnusual: %1 — click to see these notes").arg(band->why);
        QToolTip::showText(e->globalPosition().toPoint(), tip, this);
    }
    void mousePressEvent(QMouseEvent* e) override {
        const int i = indexAt(e->position().x());
        const auto* band = i >= 0 ? bandAt(i) : nullptr;
        if (!band) return;
        QList<int> notes;
        for (int k = band->first; k <= band->last; ++k) notes << k;
        emit Bus::instance().showNotes(notes);
    }
    void leaveEvent(QEvent*) override { m_hover = -1; m_hoverBand = -1; update(); }
private:
    QVector<int> m_series;
    double m_median;
    QVector<Analysis::UnusualSection> m_unusual;
    int m_first;
    int m_max = 1;
    int m_hover = -1, m_hoverBand = -1;
};

class StatTile : public Card {
public:
    StatTile(const QString& icon, const QString& value, const QString& label, const QString& note = {})
        : Card(QMargins(18, 16, 18, 16), false, 0) {
        auto* h = new QHBoxLayout;
        h->setSpacing(8);
        h->addWidget(new IconView(icon, 15, "3"));
        h->addWidget(makeLabel(label, 12, QFont::Medium, "3"), 1);
        body()->addLayout(h);
        body()->addSpacing(8);
        auto* v = makeLabel(value, 24, QFont::DemiBold, "1", false, true, -0.4);
        v->setObjectName("statValue");
        body()->addWidget(v);
        if (!note.isEmpty()) {
            body()->addSpacing(2);
            auto* n = makeLabel(note, 12, QFont::Normal, "3", true);
            n->setToolTip(note);
            body()->addWidget(n);
        }
    }
};

QWidget* section(const QString& title, QWidget* content, const QString& note = {}) {
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(12);
    v->addWidget(new SectionLabel(title));
    auto* card = new Card(QMargins(20, 18, 20, 18), false, 0);
    if (!note.isEmpty()) {
        card->body()->addWidget(makeLabel(note, 12, QFont::Normal, "3", true));
        card->body()->addSpacing(12);
    }
    card->body()->addWidget(content);
    v->addWidget(card);
    return w;
}
} // namespace

StatisticsPage::StatisticsPage() : Page("statistics", "Statistics", "How the loaded sheet is played, and how you've used shhh — from the timing plan and your own history.") {
    auto* host = new QWidget;
    m_content = new QVBoxLayout(host);
    m_content->setContentsMargins(0, 0, 0, 0);
    m_content->setSpacing(28);
    body()->addWidget(host);
    finish();
    m_rebuild.setSingleShot(true);
    m_rebuild.setInterval(0);
    connect(&m_rebuild, &QTimer::timeout, this, [this] { if (isVisible()) rebuild(); });
    connect(&PlaybackHistory::instance(), &PlaybackHistory::changed, this, [this] { m_rebuild.start(); });
    connect(&SheetStore::instance(), &SheetStore::changed, this, [this] { m_rebuild.start(); });
    connect(&CollectionStore::instance(), &CollectionStore::changed, this, [this] { m_rebuild.start(); });
    connect(&Autoplayer::instance(), &Autoplayer::planChanged, this, [this] { m_rebuild.start(); });
    connect(&Autoplayer::instance(), &Autoplayer::sheetChanged, this, [this] { m_rebuild.start(); });
    rebuild();
}

// The loaded sheet as Automatic playback would play it, and how it has actually been played.
void StatisticsPage::buildAnalysis() {
    const auto& ap = Autoplayer::instance();
    const Analysis::SheetReport r = Analysis::analyzeSheet(ap.sheet(), ap.plan());
    auto* box = new QWidget;
    box->setObjectName("sheetAnalysis");
    auto* v = new QVBoxLayout(box);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(16);
    auto* head = new QHBoxLayout;
    head->addWidget(new SectionLabel(QStringLiteral("Playback analysis")));
    head->addStretch();
    if (r.notes > 0) {
        auto* viewer = new Button("Open in the Visual Viewer", "eye", Button::Ghost, true);
        connect(viewer, &QAbstractButton::clicked, [] { navigateTo("viewer"); });
        head->addWidget(viewer);
    }
    v->addLayout(head);
    if (r.notes == 0) {
        auto* go = new Button("Choose a sheet", "sheets", Button::Primary);
        connect(go, &QAbstractButton::clicked, [] { navigateTo("sheets"); });
        v->addWidget(new EmptyState("chart", "No sheet to analyze", "Load a sheet into the Autoplayer to see its notes, delays and timing here.", {go}));
        m_content->addWidget(box);
        return;
    }
    const bool original = ap.plan().original;
    v->addWidget(makeLabel(QStringLiteral("“%1”, timed as Automatic playback plays it%2 at %3% speed. Every figure comes from the timing plan.")
                               .arg(ap.sheetName(), original ? QStringLiteral(" (original timing, no Note Configuration)") : QStringLiteral(" (configured)"))
                               .arg(Preferences::instance().speedPercent()), 12, QFont::Normal, "3", true));
    auto* tiles = new ResponsiveGrid(150, 4, 12);
    tiles->setObjectName("analysisTiles");
    tiles->add(new StatTile("piano", QLocale().toString(r.notes), "Notes",
                            QStringLiteral("%1 single · %2 chords · %3 runs").arg(r.singles).arg(r.chords).arg(r.runs)));
    tiles->add(new StatTile("clock", PlaybackHistory::formatDuration(r.durationMs), "Playback duration",
                            r.originalDurationMs != r.durationMs ? QStringLiteral("%1 as written").arg(PlaybackHistory::formatDuration(r.originalDurationMs))
                                                                 : QStringLiteral("%1 notes a second").arg(r.notesPerSecond, 0, 'f', 1)));
    tiles->add(new StatTile("activity", Analysis::formatMs(r.gaps.median), "Usual delay",
                            QStringLiteral("average %1 · %2–%3").arg(Analysis::formatMs(r.gaps.mean), Analysis::formatMs(r.gaps.min), Analysis::formatMs(r.gaps.max))));
    tiles->add(new StatTile("target", QStringLiteral("%1%").arg(qRound(r.gaps.consistency)), "Timing consistency",
                            QStringLiteral("delays vary by ± %1").arg(Analysis::formatMs(r.gaps.stdDev))));
    tiles->add(new StatTile("sound", Analysis::formatMs(r.lengths.mean), "Average note length",
                            QStringLiteral("key hold, chord spread and runs")));
    tiles->add(new StatTile("sparkle", original ? QStringLiteral("Off") : Analysis::formatMs(r.humanizedShiftMs), "Configuration change",
                            original ? QStringLiteral("playing the original timing") : QStringLiteral("average change to each delay")));
    tiles->add(new StatTile("layers", QString::number(r.patterns.size()), "Repeated phrases",
                            r.patternNotes ? QStringLiteral("%1 of the notes").arg(QStringLiteral("%1%").arg(qRound(100.0 * r.patternNotes / r.notes))) : QStringLiteral("none found")));
    tiles->add(new StatTile("info", QString::number(r.unusual.size()), "Unusual stretches",
                            r.unusual.isEmpty() ? QStringLiteral("delays are even throughout") : QStringLiteral("highlighted below")));
    v->addWidget(tiles);
    m_content->addWidget(box);

    if (!r.gapSeries.isEmpty())
        m_content->addWidget(section("Delay before each note", new TimingLine(r.gapSeries, r.gaps.median, r.unusual, 1),
            QStringLiteral("The dashed line is the usual delay (%1). Tinted stretches stray far from what's around them — click one to see "
                           "those notes in the Visual Viewer.").arg(Analysis::formatMs(r.gaps.median))));

    auto* row = new ResponsiveRow(860, 16);
    if (r.gapHistogram.total > 0)
        row->box()->addWidget(section("Delay distribution", histogramChart(r.gapHistogram, "delays", "gapHistogram"),
                                      "How many delays fall in each range."), 1, Qt::AlignTop);
    QVector<ColumnChart::Column> names;
    static const char* pitchNames[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    for (int i = 0; i < 12; ++i)
        names.push_back({QString::fromLatin1(pitchNames[i]), double(r.pitchClassCounts.value(i)),
                         QStringLiteral("%1: %2 time%3").arg(QString::fromLatin1(pitchNames[i])).arg(r.pitchClassCounts.value(i)).arg(r.pitchClassCounts.value(i) == 1 ? "" : "s")});
    auto* notes = new ColumnChart(names, "Note distribution");
    notes->setObjectName("noteDistribution");
    row->box()->addWidget(section("Note distribution", notes, QStringLiteral("Every key pressed, by note name (%1 keys).").arg(r.keys)), 1, Qt::AlignTop);
    m_content->addWidget(row);

    auto* row2 = new ResponsiveRow(860, 16);
    QVector<ColumnChart::Column> octaves;
    for (int i = 0; i < r.octaveCounts.size(); ++i)
        octaves.push_back({QStringLiteral("Octave %1").arg(i + 2), double(r.octaveCounts[i]),
                           QStringLiteral("Octave %1 (C%1–B%1): %2 keys").arg(i + 2).arg(r.octaveCounts[i])});
    auto* oct = new ColumnChart(octaves, "Octaves");
    oct->setObjectName("octaveDistribution");
    row2->box()->addWidget(section("Octaves", oct), 1, Qt::AlignTop);
    QVector<ColumnChart::Column> density;
    for (int i = 0; i < r.density.size(); ++i)
        density.push_back({i % 5 == 0 ? QStringLiteral("%1%").arg(i * 5) : QString(), r.density[i],
                           QStringLiteral("%1–%2% of the way: %3 notes a second").arg(i * 5).arg(i * 5 + 5).arg(r.density[i], 0, 'f', 1)});
    auto* dens = new ColumnChart(density, "Notes per second through the sheet");
    dens->setObjectName("densityChart");
    row2->box()->addWidget(section("Busy and quiet passages", dens, "Notes a second, through the sheet."), 1, Qt::AlignTop);
    m_content->addWidget(row2);

    // Lists: unusual stretches and repeated phrases.
    auto* row3 = new ResponsiveRow(860, 16);
    auto* unusual = new QWidget;
    unusual->setObjectName("unusualList");
    auto* uv = new QVBoxLayout(unusual);
    uv->setContentsMargins(0, 0, 0, 0);
    uv->setSpacing(0);
    if (r.unusual.isEmpty()) uv->addWidget(makeLabel("Nothing stands out: the delays stay close to what's around them.", 12, QFont::Normal, "3", true));
    for (int i = 0; i < r.unusual.size() && i < 8; ++i) {
        const auto& u = r.unusual[i];
        if (i) uv->addWidget(new Divider);
        auto* line = new QHBoxLayout;
        line->setContentsMargins(0, 7, 0, 7);
        line->addWidget(new IconView("info", 14, "3"));
        line->addSpacing(6);
        line->addWidget(makeLabel(u.first == u.last ? QStringLiteral("Note %1").arg(u.first + 1) : QStringLiteral("Notes %1–%2").arg(u.first + 1).arg(u.last + 1),
                                  13, QFont::Medium));
        line->addWidget(makeLabel(u.why, 12, QFont::Normal, "3", true), 1);
        auto* show = new Button("Show", "eye", Button::Ghost, true);
        connect(show, &QAbstractButton::clicked, [first = u.first, last = u.last] {
            QList<int> n;
            for (int k = first; k <= last; ++k) n << k;
            emit Bus::instance().showNotes(n);
        });
        line->addWidget(show);
        uv->addLayout(line);
    }
    row3->box()->addWidget(section("Unusual stretches", unusual), 1, Qt::AlignTop);
    auto* phrases = new QWidget;
    auto* pv = new QVBoxLayout(phrases);
    pv->setContentsMargins(0, 0, 0, 0);
    pv->setSpacing(0);
    if (r.patterns.isEmpty()) pv->addWidget(makeLabel("No phrase of three or more notes comes back.", 12, QFont::Normal, "3", true));
    for (int i = 0; i < r.patterns.size(); ++i) {
        const auto& pt = r.patterns[i];
        if (i) pv->addWidget(new Divider);
        auto* line = new QHBoxLayout;
        line->setContentsMargins(0, 7, 0, 7);
        auto* text = makeLabel(pt.notes.join(' '), 13, QFont::Medium);
        text->setToolTip(pt.notes.join(' '));
        line->addWidget(text, 1);
        line->addWidget(makeLabel(QStringLiteral("×%1 · from note %2").arg(pt.starts.size()).arg(pt.starts.first() + 1), 12, QFont::Normal, "3"));
        auto* show = new Button("Show", "eye", Button::Ghost, true);
        connect(show, &QAbstractButton::clicked, [pt] {
            QList<int> n;
            for (int s : pt.starts) for (int k = 0; k < pt.notes.size(); ++k) n << s + k;
            emit Bus::instance().showNotes(n);
        });
        line->addWidget(show);
        pv->addLayout(line);
    }
    row3->box()->addWidget(section("Repeated phrases", phrases, "Played with the same timing each time when a configuration has "
                                                                "Same timing for repeated phrases on."), 1, Qt::AlignTop);
    m_content->addWidget(row3);

    // How it was actually played.
    const Analysis::PlayingReport mine = Analysis::analyzePlaying(PlaybackHistory::instance().all(), ap.sheetId(), QStringLiteral("Manual"));
    if (mine.sessions > 0 && mine.intervals.count >= 4) {
        auto* played = new QWidget;
        played->setObjectName("yourPlaying");
        auto* pv2 = new QVBoxLayout(played);
        pv2->setContentsMargins(0, 0, 0, 0);
        pv2->setSpacing(14);
        auto* t2 = new ResponsiveGrid(150, 4, 12);
        t2->add(new StatTile("history", QString::number(mine.sessions), "Sessions with timing"));
        t2->add(new StatTile("activity", Analysis::formatMs(mine.intervals.median), "Your usual gap",
                             QStringLiteral("average %1").arg(Analysis::formatMs(mine.intervals.mean))));
        t2->add(new StatTile("target", QStringLiteral("%1%").arg(qRound(mine.intervals.consistency)), "Your consistency",
                             QStringLiteral("± %1").arg(Analysis::formatMs(mine.intervals.stdDev))));
        t2->add(new StatTile("piano", QLocale().toString(mine.intervals.count), "Gaps measured"));
        pv2->addWidget(t2);
        auto* r4 = new ResponsiveRow(860, 16);
        r4->box()->addWidget(section("Your gaps between notes", histogramChart(mine.histogram, "gaps", "playingHistogram"),
                                     "Manual sessions of this sheet: the time from one note you played to the next."), 1, Qt::AlignTop);
        if (mine.recent.size() >= 2) {
            const Analysis::Spread rs = Analysis::spread(mine.recent);
            r4->box()->addWidget(section("Your latest session", new TimingLine(mine.recent, rs.median, {}, 1),
                                         QStringLiteral("Each gap, in order. Usual gap %1.").arg(Analysis::formatMs(rs.median))), 1, Qt::AlignTop);
        }
        pv2->addWidget(r4);
        m_content->addWidget(section("How you play it", played));
    }
}

void StatisticsPage::rebuild() {
    Library::clearLayout(m_content);
    buildAnalysis();
    const auto& history = PlaybackHistory::instance();
    const auto& sessions = history.all();
    const int sheets = int(SheetStore::instance().all().size());
    const int collections = int(CollectionStore::instance().userCollections().size());
    qint64 notes = 0;
    int completed = 0;
    for (const auto& s : sessions) { notes += s.notesPlayed; completed += s.completed; }

    // Headline figures.
    auto* tiles = new ResponsiveGrid(140, 5, 12);
    tiles->setObjectName("usageTiles");
    tiles->add(new StatTile("history", QString::number(sessions.size()), "Sessions",
                            completed ? QStringLiteral("%1 played to the end").arg(completed) : QString()));
    tiles->add(new StatTile("clock", sessions.isEmpty() ? QStringLiteral("0s") : PlaybackHistory::formatDuration(history.totalActiveMs()),
                            "Listening time"));
    tiles->add(new StatTile("piano", QLocale().toString(notes), "Notes played"));
    tiles->add(new StatTile("sheets", QString::number(sheets), "Sheets in library"));
    tiles->add(new StatTile("layers", QString::number(collections), "Collections"));
    auto* usageHead = new SectionLabel(QStringLiteral("Your use of shhh"));
    m_content->addWidget(usageHead);
    m_content->addWidget(tiles);

    if (sessions.isEmpty()) {
        auto* go = new Button("Open Autoplayer", "play", Button::Primary);
        connect(go, &QAbstractButton::clicked, [] { navigateTo("autoplayer"); });
        m_content->addWidget(new EmptyState("chart", "No playback to chart yet",
                                            "Charts of your listening time, most played sheets and playback profiles appear "
                                            "once you've played a sheet with the Autoplayer.", {go}));
        return;
    }

    // Listening time per day, last 14 days.
    QVector<QPair<QDate, qint64>> days;
    const QDate today = QDate::currentDate();
    for (int i = 13; i >= 0; --i) days.push_back({today.addDays(-i), 0});
    for (const auto& s : sessions) {
        const qint64 offset = s.started.date().daysTo(today);
        if (offset >= 0 && offset < 14) days[13 - int(offset)].second += s.activeMs;
    }
    qint64 fortnight = 0;
    int activeDays = 0;
    for (const auto& d : days) { fortnight += d.second; activeDays += d.second > 0; }
    m_content->addWidget(section("Listening time, last 14 days", new DailyBars(days),
        QStringLiteral("%1 over %2 day%3 with playback. Hover a day for its total.")
            .arg(PlaybackHistory::formatDuration(fortnight)).arg(activeDays).arg(activeDays == 1 ? "" : "s")));

    auto* row = new ResponsiveRow(860, 16);
    // Most played sheets.
    QVector<QPair<QString, double>> most;
    for (const auto& [name, n] : history.mostPlayed(6)) most.push_back({name, double(n)});
    row->box()->addWidget(section("Most played", new RankBars(most, [](double v) {
        return QStringLiteral("%1 session%2").arg(int(v)).arg(int(v) == 1 ? "" : "s");
    })), 1, Qt::AlignTop);
    // Playback profiles by listening time.
    QHash<QString, qint64> byProfile;
    for (const auto& s : sessions) byProfile[s.profileName.isEmpty() ? QStringLiteral("Normal") : s.profileName] += s.activeMs;
    QVector<QPair<QString, double>> profiles;
    for (auto it = byProfile.begin(); it != byProfile.end(); ++it) profiles.push_back({it.key(), double(it.value())});
    std::sort(profiles.begin(), profiles.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    if (profiles.size() > 6) profiles.resize(6);
    row->box()->addWidget(section("Playback profiles", new RankBars(profiles, [](double v) {
        return PlaybackHistory::formatDuration(qint64(v));
    }), "By listening time."), 1, Qt::AlignTop);
    m_content->addWidget(row);

    // Recently active.
    auto* recent = new QWidget;
    auto* rv = new QVBoxLayout(recent);
    rv->setContentsMargins(0, 0, 0, 0);
    rv->setSpacing(0);
    for (int i = 0; i < std::min<qsizetype>(sessions.size(), 5); ++i) {
        const auto& s = sessions[i];
        if (i) rv->addWidget(new Divider);
        auto* line = new QHBoxLayout;
        line->setContentsMargins(0, 9, 0, 9);
        line->addWidget(new IconView(s.completed ? "check-circle" : "clock", 15, "3"));
        line->addSpacing(8);
        const SheetEntry* e = SheetStore::instance().find(s.sheetId);
        line->addWidget(makeLabel(e ? e->name : s.sheetName, 13, QFont::Medium), 1);
        line->addWidget(makeLabel(QStringLiteral("%1 notes · %2 · %3").arg(s.notesPlayed)
                                      .arg(PlaybackHistory::formatDuration(s.activeMs), Library::relativeTime(s.started)),
                                  12, QFont::Normal, "3"));
        rv->addLayout(line);
    }
    auto* all = new Button("Playback History", "arrow-up-right", Button::Ghost, true);
    connect(all, &QAbstractButton::clicked, [] { navigateTo("history"); });
    rv->addSpacing(8);
    rv->addWidget(all, 0, Qt::AlignLeft);
    m_content->addWidget(section("Recently active", recent));
}
