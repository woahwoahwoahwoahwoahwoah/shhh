#include "ActivityTimeline.h"
#include "ui/Pacer.h"
#include "RollView.h"
#include "ViewerStyle.h"
#include "core/Autoplayer.h"
#include "core/Bus.h"
#include "core/SheetDocument.h"
#include "ui/Theme.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>

namespace {
constexpr double kTop = 9;
constexpr double kOpening = 12;
constexpr double kBar = 3;
}

ActivityTimeline::ActivityTimeline(bool compact, QWidget* parent) : QWidget(parent), m_compact(compact) {
    setObjectName("activityTimeline");
    setMouseTracking(true);
    setCursor(Qt::PointingHandCursor);
    setFixedHeight(compact ? 22 : 62);
    setAccessibleName("Sheet activity");
    setToolTip(compact ? QStringLiteral("Click or drag to move through the sheet")
                       : QStringLiteral("How busy the sheet is, from start to end. Click or drag to move playback there."));
    auto& ap = Autoplayer::instance();
    Pacer::onNotes(this, [this] { update(); });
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
    if (roll) connect(roll, &RollView::viewChanged, this, [this] { fitToRoll(); update(); });
    fitToRoll();
    update();
}

void ActivityTimeline::fitToRoll() {
    const auto [left, right] = m_roll && !m_compact ? m_roll->plotEdges() : qMakePair(2.0, width() - 2.0);
    if (std::abs(left - m_left) < 0.5 && std::abs(width() - right - m_right) < 0.5) return;
    m_left = left;
    m_right = width() - right;
    rebuild();
}

bool ActivityTimeline::showsPlayback() const { return m_roll ? m_roll->playbackShown() : m_doc->isLive(); }

double ActivityTimeline::xForMs(double ms) const { return m_left + (width() - m_left - m_right) * ms / double(m_totalMs); }
double ActivityTimeline::msForX(double x) const { return std::clamp((x - m_left) / std::max(1.0, width() - m_left - m_right), 0.0, 1.0) * m_totalMs; }

void ActivityTimeline::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    fitToRoll();
    rebuild();
}

void ActivityTimeline::rebuild() {
    const auto& plan = m_doc->plan();
    const auto& events = m_doc->sheet().events;
    m_totalMs = std::max<qint64>(1, plan.totalMs);
    const int cols = std::max(8, int(width() - m_left - m_right) / (m_compact ? 2 : int(kBar)));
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
    if (peak > 0) for (double& v : m_levels) v = std::sqrt(v / peak);
    update();
}

void ActivityTimeline::paintPlain(QPainter& p) {
    const Palette& t = Theme::p();
    const QColor highlight = ViewerStyle::current().highlightOr(t.accent);
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    roundRect(p, r, 6, withAlpha(t.text, t.dark ? 0.03 : 0.04), t.border);
    const auto& plan = m_doc->plan();
    if (plan.notes.isEmpty() || m_levels.isEmpty()) return;
    const double bandH = 2;
    const auto& labels = m_doc->state().state.labels;
    for (const NoteLabel& l : labels) {
        if (!l.section()) continue;
        const int a = std::clamp(l.index, 0, int(plan.notes.size()) - 1), b = std::clamp(l.endIndex, a, int(plan.notes.size()) - 1);
        const double x0 = xForMs(plan.notes[a].startMs), x1 = xForMs(plan.notes[b].startMs + plan.notes[b].durationMs);
        p.fillRect(QRectF(x0, 1, std::max(2.0, x1 - x0), bandH), withAlpha(sectionColor(l.kind, true), 0.85));
    }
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
    if (headX > 2) {
        p.save();
        p.setClipRect(QRectF(0, 0, headX, height()));
        p.setBrush(withAlpha(highlight, 0.85));
        p.drawPath(wave);
        p.restore();
    }
    if (headX >= 0) {
        p.setPen(QPen(highlight, m_dragging ? 2.2 : 1.6));
        p.drawLine(QPointF(headX, 1), QPointF(headX, height() - 1));
    }
}

void ActivityTimeline::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (m_compact) { paintPlain(p); return; }
    const Palette& t = Theme::p();
    const QColor highlight = ViewerStyle::current().highlightOr(t.accent);
    const auto& plan = m_doc->plan();
    const double left = m_left, right = width() - m_right;
    const double top = kTop, bottom = height() - kOpening, middle = (top + bottom) / 2;
    if (plan.notes.isEmpty() || m_levels.isEmpty()) {
        p.fillRect(QRectF(left, middle, right - left, 1), t.borderStrong);
        return;
    }
    const auto& ap = Autoplayer::instance();
    const int pos = !showsPlayback() ? -1 : ap.state() == Autoplayer::State::Finished ? ap.total() : ap.position();
    const double headX = pos < 0 ? -1 : xForMs(pos < plan.notes.size() ? plan.notes[pos].startMs : plan.totalMs);
    double x0 = left, x1 = right;
    const bool window = m_roll;
    if (window) {
        x0 = std::clamp(xForMs(m_roll->visibleFromMs()), left, right);
        x1 = std::clamp(xForMs(std::min<double>(m_roll->visibleToMs(), m_totalMs)), x0 + 3, right);
        const auto [edgeL, edgeR] = m_roll->plotEdges();
        QPainterPath opening;
        opening.moveTo(x0, bottom);
        opening.lineTo(x1, bottom);
        opening.cubicTo(x1, bottom + kOpening * 0.7, edgeR, bottom + kOpening * 0.3, edgeR, height());
        opening.lineTo(edgeL, height());
        opening.cubicTo(edgeL, bottom + kOpening * 0.3, x0, bottom + kOpening * 0.7, x0, bottom);
        p.fillPath(opening, withAlpha(t.text, t.dark ? 0.055 : 0.05));
        p.fillRect(QRectF(x0, top - 3, x1 - x0, bottom - top + 3), withAlpha(t.text, t.dark ? 0.055 : 0.05));
    }
    for (const NoteLabel& l : m_doc->state().state.labels) {
        if (!l.section()) continue;
        const int a = std::clamp(l.index, 0, int(plan.notes.size()) - 1), b = std::clamp(l.endIndex, a, int(plan.notes.size()) - 1);
        const double from = xForMs(plan.notes[a].startMs), to = xForMs(plan.notes[b].startMs + plan.notes[b].durationMs);
        p.fillRect(QRectF(from, 2, std::max(2.0, to - from - 1), 3), sectionColor(l.kind));
    }
    if (showsPlayback() && ap.hasLoop() && ap.loopLast() < plan.notes.size()) {
        const double from = xForMs(plan.notes[ap.loopFirst()].startMs), to = xForMs(plan.notes[ap.loopLast()].startMs + plan.notes[ap.loopLast()].durationMs);
        p.fillRect(QRectF(from, bottom - 1.5, std::max(2.0, to - from), 1.5), withAlpha(selectionColor(), ap.loopEnabled() ? 1.0 : 0.4));
    }
    const int cols = int(m_levels.size());
    const double step = (right - left) / cols, amp = (bottom - top) / 2 - 1;
    for (int c = 0; c < cols; ++c) {
        const double x = left + c * step, center = x + step / 2, tall = std::max(0.75, m_levels[c] * amp);
        const bool inside = !window || (center >= x0 && center <= x1), played = headX >= 0 && center <= headX;
        p.fillRect(QRectF(x, middle - tall, std::max(1.0, step - 1), tall * 2), played ? withAlpha(highlight, inside ? 0.95 : 0.55) : withAlpha(t.text, inside ? 0.46 : 0.20));
    }
    if (window && x1 - x0 < right - left - 1)
        for (double x : {x0, x1 - 1}) p.fillRect(QRectF(x, top - 3, 1, bottom - top + 3), withAlpha(t.text, 0.5));
    for (const Bookmark& b : m_doc->state().state.bookmarks)
        if (b.index >= 0 && b.index < plan.notes.size()) p.fillRect(QRectF(xForMs(plan.notes[b.index].startMs), top - 3, 1.5, bottom - top + 3), withAlpha(t.warning, 0.8));
    if (headX >= 0) {
        const double wide = m_dragging ? 2.5 : 2;
        p.fillRect(QRectF(headX - wide / 2, top - 5, wide, bottom - top + 5), highlight);
        p.fillRect(QRectF(headX - 3.5, top - 6, 7, 4), highlight);
    }
    if (left > 40) {
        const int sec = int(m_totalMs / 1000);
        p.setFont(uiFont(11, QFont::Medium));
        p.setPen(t.text2);
        p.drawText(QRectF(0, top, left - 8, bottom - top), Qt::AlignVCenter | Qt::AlignRight, QStringLiteral("%1:%2").arg(sec / 60).arg(sec % 60, 2, 10, QLatin1Char('0')));
    }
}

void ActivityTimeline::moveTo(double x) {
    const auto& plan = m_doc->plan();
    if (plan.notes.isEmpty()) return;
    const double ms = msForX(x);
    if (!showsPlayback()) {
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
    const int col = std::clamp(int((e->position().x() - m_left) / std::max(1.0, (width() - m_left - m_right) / double(std::max<qsizetype>(1, m_levels.size())))),
                               0, int(m_levels.size()) - 1);
    const double level = m_levels.value(col);
    const int sec = int(ms / 1000);
    showTip(this, e->globalPosition().toPoint(),
            QStringLiteral("%1:%2 · %3").arg(sec / 60).arg(sec % 60, 2, 10, QLatin1Char('0'))
                .arg(level > 0.75 ? "busy" : level > 0.4 ? "moderate" : level > 0.05 ? "quiet" : "rest"));
}

void ActivityTimeline::mouseReleaseEvent(QMouseEvent*) {
    m_dragging = false;
    update();
}
