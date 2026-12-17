#include "ActivityTimeline.h"
#include "RollView.h"
#include "ViewerStyle.h"
#include "core/Autoplayer.h"
#include "core/Bus.h"
#include "core/SheetDocument.h"
#include "ui/Theme.h"
#include "ui/components/Controls.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>
#include <algorithm>
#include <cmath>

ActivityTimeline::ActivityTimeline(bool compact, QWidget* parent) : QWidget(parent), m_compact(compact) {
    setObjectName("activityTimeline");
    setMouseTracking(true);
    setCursor(Qt::PointingHandCursor);
    setFixedHeight(compact ? 22 : 40);
    setAccessibleName("Sheet activity");
    setToolTip(compact ? QStringLiteral("Click or drag to move through the sheet")
                       : QStringLiteral("How busy the sheet is, from start to end. Click or drag to move playback there."));
    auto& ap = Autoplayer::instance();
    connect(&ap, &Autoplayer::progressChanged, this, qOverload<>(&QWidget::update));
    connect(&ap, &Autoplayer::stateChanged, this, qOverload<>(&QWidget::update));
    connect(&Theme::instance(), &Theme::changed, this, qOverload<>(&QWidget::update));
    connect(&Bus::instance(), &Bus::viewerStyleChanged, this, qOverload<>(&QWidget::update));
    setDocument(&SheetDocument::live());
}

QSize ActivityTimeline::sizeHint() const { return {400, height()}; }

void ActivityTimeline::setDocument(SheetDocument* doc) {
    if (m_doc) disconnect(m_doc, nullptr, this, nullptr);
    m_doc = doc;
    connect(m_doc, &SheetDocument::changed, this, &ActivityTimeline::rebuild);
    rebuild();
}

void ActivityTimeline::setRoll(RollView* roll) {
    m_roll = roll;
    if (roll) connect(roll, &RollView::viewChanged, this, qOverload<>(&QWidget::update));
    update();
}

bool ActivityTimeline::showsPlayback() const { return m_roll ? m_roll->playbackShown() : m_doc->isLive(); }

double ActivityTimeline::xForMs(double ms) const { return 2 + (width() - 4) * ms / double(m_totalMs); }
double ActivityTimeline::msForX(double x) const { return std::clamp((x - 2) / std::max(1.0, width() - 4.0), 0.0, 1.0) * m_totalMs; }

void ActivityTimeline::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    rebuild();
}

// Keys sounding per column, weighted by velocity when the sheet has it, smoothed a little.
void ActivityTimeline::rebuild() {
    const auto& plan = m_doc->plan();
    const auto& events = m_doc->sheet().events;
    m_totalMs = std::max<qint64>(1, plan.totalMs);
    const int cols = std::max(8, (width() - 4) / (m_compact ? 2 : 3));
    QVector<double> raw(cols, 0.0);
    for (const auto& n : plan.notes) {
        if (n.index >= events.size()) break;
        int keys = 0;
        for (const auto& s : events[n.index].steps) keys += int(s.keys.size());
        const double weight = keys * (n.velocity > 0 ? 0.4 + 0.6 * n.velocity / 127.0 : 1.0);
        const int c0 = std::clamp(int(cols * double(n.startMs) / m_totalMs), 0, cols - 1);
        const int c1 = std::clamp(int(cols * double(n.startMs + std::max(1, n.durationMs)) / m_totalMs), c0, cols - 1);
        for (int c = c0; c <= c1; ++c) raw[c] += weight / (c1 - c0 + 1);
    }
    m_levels.fill(0.0, cols);
    double peak = 0;
    for (int c = 0; c < cols; ++c) {
        const double v = 0.25 * raw.value(c - 1) + 0.5 * raw[c] + 0.25 * raw.value(c + 1);
        m_levels[c] = v;
        peak = std::max(peak, v);
    }
    if (peak > 0) for (double& v : m_levels) v = std::sqrt(v / peak);   // quiet passages stay visible
    update();
}

void ActivityTimeline::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    const QColor highlight = ViewerStyle::current().highlightOr(t.accent);
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    roundRect(p, r, 6, withAlpha(t.text, t.dark ? 0.03 : 0.04), t.border);
    const auto& plan = m_doc->plan();
    if (plan.notes.isEmpty() || m_levels.isEmpty()) {
        if (!m_compact) {
            p.setPen(t.text3);
            p.setFont(uiFont(11));
            p.drawText(r, Qt::AlignCenter, QStringLiteral("No notes"));
        }
        return;
    }
    // Sections: colored bands along the top.
    const double bandH = m_compact ? 2 : 3;
    const auto& labels = m_doc->state().state.labels;
    for (const NoteLabel& l : labels) {
        if (!l.section()) continue;
        const int a = std::clamp(l.index, 0, int(plan.notes.size()) - 1), b = std::clamp(l.endIndex, a, int(plan.notes.size()) - 1);
        const double x0 = xForMs(plan.notes[a].startMs), x1 = xForMs(plan.notes[b].startMs + plan.notes[b].durationMs);
        p.fillRect(QRectF(x0, 1, std::max(2.0, x1 - x0), bandH), withAlpha(sectionColor(l.kind), 0.85));
    }
    // The waveform, mirrored around the middle.
    const double mid = r.center().y() + bandH / 2, amp = (r.height() - bandH - 6) / 2;
    const int cols = int(m_levels.size());
    const double colW = (width() - 4) / double(cols);
    const auto& ap = Autoplayer::instance();
    const bool playing = showsPlayback();
    const int pos = !playing ? -1 : ap.state() == Autoplayer::State::Finished ? ap.total() : ap.position();
    const double headMs = pos < 0 ? -1 : pos < plan.notes.size() ? plan.notes[pos].startMs : plan.totalMs;
    const double headX = pos < 0 ? -1 : xForMs(headMs);
    QPainterPath wave;
    wave.moveTo(2, mid);
    for (int c = 0; c < cols; ++c) wave.lineTo(2 + (c + 0.5) * colW, mid - std::max(0.6, m_levels[c] * amp));
    wave.lineTo(width() - 2, mid);
    for (int c = cols - 1; c >= 0; --c) wave.lineTo(2 + (c + 0.5) * colW, mid + std::max(0.6, m_levels[c] * amp));
    wave.closeSubpath();
    p.setPen(Qt::NoPen);
    p.setBrush(withAlpha(t.text3, t.dark ? 0.55 : 0.45));
    p.drawPath(wave);
    if (headX > 2) {   // the part already played, in the highlight color
        p.save();
        p.setClipRect(QRectF(0, 0, headX, height()));
        p.setBrush(withAlpha(highlight, 0.85));
        p.drawPath(wave);
        p.restore();
    }
    // What the note view shows.
    if (m_roll && !m_compact) {
        const double x0 = xForMs(m_roll->visibleFromMs()), x1 = xForMs(std::min<double>(m_roll->visibleToMs(), m_totalMs));
        p.setPen(QPen(withAlpha(t.text, 0.35), 1));
        p.setBrush(withAlpha(t.text, 0.04));
        p.drawRoundedRect(QRectF(std::max(1.0, x0), 1.5, std::max(4.0, x1 - x0), height() - 3), 3, 3);
    }
    // The playhead.
    if (headX >= 0) {
        p.setPen(QPen(highlight, m_dragging ? 2.2 : 1.6));
        p.drawLine(QPointF(headX, 1), QPointF(headX, height() - 1));
        if (!m_compact) {
            p.setPen(Qt::NoPen);
            p.setBrush(highlight);
            p.drawEllipse(QPointF(headX, height() - 4), 3, 3);
        }
    }
}

void ActivityTimeline::moveTo(double x) {
    const auto& plan = m_doc->plan();
    if (plan.notes.isEmpty()) return;
    const double ms = msForX(x);
    if (!showsPlayback()) {   // a draft: move the view, not playback
        if (m_roll) m_roll->showTime(ms);
        return;
    }
    auto it = std::lower_bound(plan.notes.begin(), plan.notes.end(), ms, [](const Timing::NotePlan& n, double t) { return n.startMs < t; });
    int i = int(it - plan.notes.begin());
    if (i >= plan.notes.size()) i = int(plan.notes.size()) - 1;
    else if (i > 0 && ms - plan.notes[i - 1].startMs < plan.notes[i].startMs - ms) --i;
    auto& ap = Autoplayer::instance();
    if (i != ap.position() || ap.state() == Autoplayer::State::Finished) ap.seek(i);
    if (m_roll) m_roll->ensureVisible(i);
}

void ActivityTimeline::mousePressEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return;
    m_dragging = true;
    moveTo(e->position().x());
    update();
}

void ActivityTimeline::mouseMoveEvent(QMouseEvent* e) {
    const auto& plan = m_doc->plan();
    if (m_dragging && (e->buttons() & Qt::LeftButton)) { moveTo(e->position().x()); update(); }
    if (plan.notes.isEmpty()) return;
    const double ms = msForX(e->position().x());
    const int col = std::clamp(int((e->position().x() - 2) / std::max(1.0, (width() - 4) / double(std::max<qsizetype>(1, m_levels.size())))),
                               0, int(m_levels.size()) - 1);
    const double level = m_levels.value(col);
    const int sec = int(ms / 1000);
    QToolTip::showText(e->globalPosition().toPoint(),
                       QStringLiteral("%1:%2 · %3").arg(sec / 60).arg(sec % 60, 2, 10, QLatin1Char('0'))
                           .arg(level > 0.75 ? "busy" : level > 0.4 ? "moderate" : level > 0.05 ? "quiet" : "rest"),
                       this);
}

void ActivityTimeline::mouseReleaseEvent(QMouseEvent*) {
    m_dragging = false;
    update();
}
