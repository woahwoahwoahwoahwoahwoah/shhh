#include "AudioRoll.h"
#include "ui/Theme.h"

#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QToolTip>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

using namespace Audio;

namespace {
bool blackKey(int midi) {
    const int pc = ((midi % 12) + 12) % 12;
    return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}
QString clockText(double s, bool tenths) {
    s = std::max(0.0, s);
    const int whole = int(s);
    QString out = QStringLiteral("%1:%2").arg(whole / 60).arg(whole % 60, 2, 10, QLatin1Char('0'));
    if (tenths) out += QStringLiteral(".%1").arg(int((s - whole) * 10));
    return out;
}
QColor confidenceColor(const Note& n, const Palette& t) {
    if (n.edited || n.added || n.confidence == Confidence::High) return t.accent;
    return n.confidence == Confidence::Medium ? t.warning : t.danger;
}
} // namespace

AudioRoll::AudioRoll(QWidget* parent) : QWidget(parent) {
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setMinimumHeight(kRuler + kWave + kGap + 200 + kBar);
    setAttribute(Qt::WA_OpaquePaintEvent, false);
    m_hbar = new QScrollBar(Qt::Horizontal, this);
    m_vbar = new QScrollBar(Qt::Vertical, this);
    for (QScrollBar* b : {m_hbar, m_vbar}) b->setCursor(Qt::ArrowCursor);
    connect(m_hbar, &QScrollBar::valueChanged, this, [this](int v) {
        if (m_syncing) return;
        m_left = v / 1000.0;
        update();
    });
    connect(m_vbar, &QScrollBar::valueChanged, this, [this](int v) {
        if (m_syncing) return;
        m_top = v;
        update();
    });
    connect(&Theme::instance(), &Theme::changed, this, [this] { m_heardKey.clear(); update(); });
}

void AudioRoll::setData(const Transcription* t, const Waveform* w, const Activations* a) {
    m_t = t;
    m_w = w;
    m_act = a;
    m_selection.clear();
    m_playhead = -1;
    m_a = 0;
    m_b = -1;
    m_heardKey.clear();
    m_waveGain = w && w->blocks() > 0 ? std::clamp(0.92 / std::max(1e-3, w->loudest()), 1.0, 12.0) : 1.0;
    refresh();
    fitRows();
    fit();
    // Laid out again at its real size once it's shown (it may not have one yet).
    m_fitPending = !isVisible() || height() < minimumHeight();
}

void AudioRoll::refresh() {
    m_longest = 0;
    if (m_t) {
        for (const Note& n : m_t->notes) m_longest = std::max(m_longest, n.length());
        m_selection.removeIf([this](int id) { return !m_t->find(id); });
    }
    if (m_hover && (!m_t || !m_t->find(m_hover))) m_hover = 0;
    syncBars();
    update();
}

// ------------------------------------------------------------------ geometry
QRect AudioRoll::rulerRect() const { return QRect(kGutter, 0, std::max(1, width() - kGutter - (m_vbar->isVisible() ? kBar : 0)), kRuler); }
QRect AudioRoll::waveformRect() const { return QRect(kGutter, kRuler, rulerRect().width(), kWave); }
QRect AudioRoll::rollRect() const {
    const int top = kRuler + kWave + kGap;
    return QRect(kGutter, top, rulerRect().width(), std::max(1, height() - top - kBar));
}
QRect AudioRoll::gutterRect() const { return QRect(0, rollRect().top(), kGutter, rollRect().height()); }

double AudioRoll::total() const {
    double end = m_w && m_w->samples > 0 ? m_w->seconds() : 0;
    if (m_t) {
        end = std::max(end, m_t->duration);
        for (const Note& n : m_t->notes) end = std::max(end, n.end);
    }
    return std::max(1.0, end + 0.5);
}

double AudioRoll::viewSeconds() const { return rollRect().width() / m_pps; }
double AudioRoll::xOf(double s) const { return rollRect().left() + (s - m_left) * m_pps; }
double AudioRoll::timeAt(double x) const { return m_left + (x - rollRect().left()) / m_pps; }
double AudioRoll::yOf(int midi) const { return rollRect().top() + (kHighestMidi - midi) * m_rowHeight - m_top; }
int AudioRoll::midiAt(double y) const { return kHighestMidi - int(std::floor((y - rollRect().top() + m_top) / m_rowHeight)); }

QRectF AudioRoll::noteRect(int id) const {
    const Note* n = m_t ? m_t->find(id) : nullptr;
    if (!n) return {};
    const double x0 = xOf(n->start), x1 = std::max(x0 + 3, xOf(n->end));
    return QRectF(x0, yOf(n->midi) + 1, x1 - x0, std::max(2.0, m_rowHeight - 2));
}

QPointF AudioRoll::pointFor(double s, int midi) const { return QPointF(xOf(s), yOf(midi) + m_rowHeight / 2); }

void AudioRoll::fitRows() {
    // The keys the notes use (and a few either side) fill the roll; more scroll.
    int lo = 48, hi = 84;
    if (m_t && !m_t->notes.isEmpty()) {
        lo = 127;
        hi = 0;
        for (const Note& n : m_t->notes) { lo = std::min(lo, n.midi); hi = std::max(hi, n.midi); }
        lo = std::max(kLowestMidi, lo - 3);
        hi = std::min(kHighestMidi, hi + 3);
        if (hi - lo < 24) { const int mid = (lo + hi) / 2; lo = std::max(kLowestMidi, mid - 12); hi = std::min(kHighestMidi, lo + 24); }
    }
    m_rowHeight = std::clamp(double(rollRect().height()) / (hi - lo + 1), 6.0, 16.0);
    syncBars();
    m_top = std::clamp(int((kHighestMidi - hi) * m_rowHeight), 0, m_vbar->maximum());
    m_syncing = true;
    m_vbar->setValue(m_top);
    m_syncing = false;
    update();
}

void AudioRoll::syncBars() {
    m_syncing = true;
    const int content = int(std::ceil(kKeys * m_rowHeight));
    const bool needV = content > rollRect().height() + 1;
    m_vbar->setVisible(needV);
    const QRect roll = rollRect();
    m_vbar->setGeometry(width() - kBar, roll.top(), kBar, roll.height());
    m_vbar->setRange(0, std::max(0, content - roll.height()));
    m_vbar->setPageStep(roll.height());
    m_vbar->setSingleStep(int(m_rowHeight * 3));
    m_top = std::clamp(m_top, 0, m_vbar->maximum());
    m_vbar->setValue(m_top);
    const double span = std::max(0.0, total() - viewSeconds());
    m_hbar->setGeometry(kGutter, height() - kBar, roll.width(), kBar);
    m_hbar->setRange(0, int(std::ceil(span * 1000)));
    m_hbar->setPageStep(std::max(1, int(viewSeconds() * 1000)));
    m_hbar->setSingleStep(std::max(1, int(viewSeconds() * 100)));
    m_left = std::clamp(m_left, 0.0, span);
    m_hbar->setValue(int(std::lround(m_left * 1000)));
    m_hbar->setVisible(span > 0.001);
    m_syncing = false;
}

void AudioRoll::clampView() {
    const double minPps = std::max(2.0, rollRect().width() / total() * 0.98);
    m_pps = std::clamp(m_pps, std::min(minPps, 4000.0), 4000.0);
    m_left = std::clamp(m_left, 0.0, std::max(0.0, total() - viewSeconds()));
    syncBars();
    m_heardKey.clear();
    update();
}

void AudioRoll::setPixelsPerSecond(double pps, double around) {
    if (around < 0) around = m_left + viewSeconds() / 2;
    const double xFrac = (around - m_left) / std::max(1e-9, viewSeconds());
    m_pps = pps;
    clampView();
    m_left = around - xFrac * viewSeconds();
    clampView();
}

void AudioRoll::zoomBy(double factor) {
    const double around = m_playhead >= m_left && m_playhead <= m_left + viewSeconds() ? m_playhead : -1;
    setPixelsPerSecond(m_pps * factor, around);
}

void AudioRoll::fit() {
    m_pps = std::max(1.0, rollRect().width() / total());
    m_left = 0;
    clampView();
}

void AudioRoll::reveal(double s) {
    const double span = viewSeconds();
    if (s < m_left || s > m_left + span) {
        m_left = std::max(0.0, s - span * 0.2);
        clampView();
    }
}

void AudioRoll::setPlayhead(double s, bool follow) {
    if (std::abs(s - m_playhead) < 1e-4) return;
    m_playhead = s;
    emit playheadMoved(s);
    if (follow && s >= 0) {
        const double span = viewSeconds();
        if (s > m_left + span * 0.88 || s < m_left) {
            m_left = std::max(0.0, s - span * 0.12);
            clampView();
        }
    }
    update();
}

void AudioRoll::setSection(double a, double b) {
    m_a = a;
    m_b = b;
    update();
}

void AudioRoll::setSelection(const QList<int>& ids, bool show) {
    QList<int> keep;
    for (int id : ids) if (m_t && m_t->find(id) && !keep.contains(id)) keep << id;
    if (keep == m_selection) {
        if (show && !keep.isEmpty()) reveal(m_t->find(keep.last())->start);
        return;
    }
    m_selection = keep;
    if (show && !keep.isEmpty()) {
        const Note* n = m_t->find(keep.last());
        reveal(n->start);
        // And its key into view.
        const double y = yOf(n->midi);
        const QRect roll = rollRect();
        if (y < roll.top() || y + m_rowHeight > roll.bottom()) {
            m_top = std::clamp(int((kHighestMidi - n->midi) * m_rowHeight - roll.height() / 2), 0, m_vbar->maximum());
            syncBars();
        }
    }
    update();
    emit selectionChanged();
}

void AudioRoll::selectAll() {
    QList<int> all;
    if (m_t) for (const Note& n : m_t->notes) all << n.id;
    setSelection(all, false);
}

void AudioRoll::setTool(Tool t) {
    m_tool = t;
    setCursor(t == Tool::Draw ? Qt::CrossCursor : Qt::ArrowCursor);
}

void AudioRoll::setGrid(int division) {
    m_grid = std::max(0, division);
    update();
}

double AudioRoll::snap(double s) const {
    if (m_grid > 0 && m_t) return std::max(0.0, m_t->beats.snap(s, m_grid));
    return std::max(0.0, std::round(s * 100) / 100);
}

double AudioRoll::gridStep(double at) const {
    if (m_grid > 0 && m_t) {
        const double b = m_t->beats.beatAt(at);
        return std::max(0.005, m_t->beats.timeOfBeat(b + 1.0 / m_grid) - m_t->beats.timeOfBeat(b));
    }
    return 0.01;
}

void AudioRoll::setShowHeard(bool on) {
    m_showHeard = on;
    update();
}

int AudioRoll::noteAt(const QPointF& p, int* edge) const {
    if (!m_t || !rollRect().contains(p.toPoint())) return 0;
    const int midi = midiAt(p.y());
    const double t = timeAt(p.x());
    const double slack = 4 / m_pps;   // a few pixels around short notes
    int found = 0;
    for (int i = int(m_t->notes.size()) - 1; i >= 0; --i) {
        const Note& n = m_t->notes[i];
        if (n.midi != midi || t < n.start - slack || t > std::max(n.end, n.start + 3 / m_pps) + slack) continue;
        found = n.id;
        if (edge) {
            const QRectF r = noteRect(n.id);
            *edge = r.width() >= 12 && p.x() >= r.right() - 5 ? 1 : (r.width() >= 18 && p.x() <= r.left() + 4 ? -1 : 0);
        }
        break;
    }
    return found;
}

// ------------------------------------------------------------------ painting
void AudioRoll::paintEvent(QPaintEvent*) {
    QPainter p(this);
    const Palette& t = Theme::p();
    p.fillRect(rect(), t.sheet);
    paintRuler(p);
    paintWaveform(p);
    paintRoll(p);
    paintGutter(p);
    // The section and the playhead over all three lanes.
    const QRect lanes(kGutter, 0, rulerRect().width(), rollRect().bottom() + 1);
    p.save();
    p.setClipRect(lanes);
    if (hasSection()) {
        const double x0 = xOf(m_a), x1 = xOf(m_b);
        p.fillRect(QRectF(x0, kRuler, x1 - x0, lanes.height() - kRuler), withAlpha(t.accent, 0.07));
        p.setPen(QPen(withAlpha(t.accent, 0.7), 1));
        p.drawLine(QPointF(x0, kRuler), QPointF(x0, lanes.bottom()));
        p.drawLine(QPointF(x1, kRuler), QPointF(x1, lanes.bottom()));
        p.fillRect(QRectF(x0, 0, x1 - x0, 4), withAlpha(t.accent, 0.8));
    }
    if (!m_ghosts.isEmpty()) {
        p.save();
        p.setClipRect(rollRect());
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(t.accent, 1.6, Qt::DashLine));
        p.setBrush(withAlpha(t.accent, 0.18));
        for (const Ghost& g : m_ghosts) {
            const double x0 = xOf(g.start), x1 = std::max(x0 + 6, xOf(g.end));
            p.drawRoundedRect(QRectF(x0, yOf(g.midi) + 0.5, x1 - x0, std::max(3.0, m_rowHeight - 1)), 2, 2);
        }
        p.restore();
    }
    if (m_playhead >= 0) {
        const double x = std::round(xOf(m_playhead)) + 0.5;
        p.setPen(QPen(t.text, 1));
        p.drawLine(QPointF(x, 6), QPointF(x, lanes.bottom()));
        p.setRenderHint(QPainter::Antialiasing);
        QPainterPath tri;
        tri.moveTo(x - 5, 0);
        tri.lineTo(x + 5, 0);
        tri.lineTo(x, 7);
        tri.closeSubpath();
        p.fillPath(tri, t.text);
        p.setRenderHint(QPainter::Antialiasing, false);
    }
    p.restore();
    if (hasFocus()) {
        p.setPen(QPen(withAlpha(t.accent, 0.5), 1));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5));
    }
}

void AudioRoll::paintGrid(QPainter& p, const QRect& area, bool labels) {
    const Palette& t = Theme::p();
    if (!m_t) return;
    const Beats& b = m_t->beats;
    const double t0 = timeAt(area.left()), t1 = timeAt(area.right());
    if (b.isEmpty() && b.bpm <= 0) {
        // No beat: seconds.
        const double step = m_pps >= 60 ? 1 : m_pps >= 12 ? 5 : m_pps >= 3 ? 15 : 60;
        for (double s = std::floor(t0 / step) * step; s <= t1; s += step) {
            const double x = std::round(xOf(s)) + 0.5;
            p.setPen(QPen(withAlpha(t.text, 0.07), 1));
            p.drawLine(QPointF(x, area.top()), QPointF(x, area.bottom()));
            if (labels) {
                p.setPen(t.text3);
                p.drawText(QRectF(x + 4, 0, 60, kRuler), Qt::AlignVCenter | Qt::AlignLeft, clockText(s, false));
            }
        }
        return;
    }
    const int per = std::max(1, b.beatsPerBar);
    const double beatPx = std::abs(xOf(b.timeOfBeat(b.beatAt(t0) + 1)) - xOf(b.timeOfBeat(b.beatAt(t0))));
    const double barPx = beatPx * per;
    const int first = int(std::floor(b.beatAt(t0))) - 1, last = int(std::ceil(b.beatAt(t1))) + 1;
    // Subdivisions of the grid, when there's room.
    if (m_grid > 1 && beatPx / m_grid >= 7) {
        p.setPen(QPen(withAlpha(t.text, 0.035), 1));
        for (int k = first; k <= last; ++k)
            for (int d = 1; d < m_grid; ++d) {
                const double x = std::round(xOf(b.timeOfBeat(k + double(d) / m_grid))) + 0.5;
                if (x >= area.left() && x <= area.right()) p.drawLine(QPointF(x, area.top()), QPointF(x, area.bottom()));
            }
    }
    const int labelEvery = std::max(1, int(std::ceil(34.0 / std::max(1.0, barPx))));
    for (int k = first; k <= last; ++k) {
        const bool bar = ((k - b.downbeat) % per + per) % per == 0;
        if (!bar && beatPx < 5) continue;
        if (bar && barPx < 3) continue;
        const double x = std::round(xOf(b.timeOfBeat(k))) + 0.5;
        if (x < area.left() || x > area.right()) continue;
        p.setPen(QPen(withAlpha(t.text, bar ? 0.13 : 0.06), 1));
        p.drawLine(QPointF(x, area.top()), QPointF(x, area.bottom()));
        if (labels && bar) {
            const int number = (k - b.downbeat) / per + (k >= b.downbeat ? 1 : 0);
            if (((number % labelEvery) + labelEvery) % labelEvery != 0 && labelEvery > 1) continue;
            p.setPen(number >= 1 ? t.text2 : t.text3);
            p.drawText(QRectF(x + 4, 0, 60, kRuler), Qt::AlignVCenter | Qt::AlignLeft, QString::number(number));
        }
    }
}

void AudioRoll::paintRuler(QPainter& p) {
    const Palette& t = Theme::p();
    const QRect r = rulerRect();
    p.fillRect(r, t.panel);
    p.setPen(QPen(t.border, 1));
    p.drawLine(QPointF(r.left(), r.bottom() + 0.5), QPointF(r.right(), r.bottom() + 0.5));
    p.save();
    p.setClipRect(r);
    p.setFont(uiFont(10, QFont::Medium));
    paintGrid(p, r, true);
    p.restore();
}

void AudioRoll::paintWaveform(QPainter& p) {
    const Palette& t = Theme::p();
    const QRect r = waveformRect();
    p.fillRect(r, mix(t.sheet, t.panel, 0.6));
    p.save();
    p.setClipRect(r);
    paintGrid(p, r, false);
    const double mid = r.center().y() + 0.5, half = r.height() / 2.0 - 4;
    p.setPen(QPen(withAlpha(t.text, 0.08), 1));
    p.drawLine(QPointF(r.left(), mid), QPointF(r.right(), mid));
    if (m_w && m_w->blocks() > 0) {
        const double perBlock = m_w->blockSeconds();
        const auto* peaks = reinterpret_cast<const qint8*>(m_w->peaks.constData());
        const QColor played = withAlpha(t.accent, 0.85), rest = withAlpha(t.text2, 0.55);
        for (int x = r.left(); x <= r.right(); ++x) {
            const double a = timeAt(x), b = timeAt(x + 1);
            if (b < 0) continue;
            int b0 = std::max(0, int(std::floor(a / perBlock))), b1 = std::min(m_w->blocks() - 1, int(std::floor(b / perBlock)));
            if (b0 >= m_w->blocks()) break;
            b1 = std::max(b0, b1);
            int lo = 127, hi = -127;
            for (int k = b0; k <= b1; ++k) { lo = std::min(lo, int(peaks[2 * k])); hi = std::max(hi, int(peaks[2 * k + 1])); }
            if (hi < lo) continue;
            const double y0 = mid - std::min(1.0, hi / 127.0 * m_waveGain) * half, y1 = mid - std::max(-1.0, lo / 127.0 * m_waveGain) * half;
            p.setPen(m_playhead >= 0 && a < m_playhead ? played : rest);
            p.drawLine(QPointF(x + 0.5, y0), QPointF(x + 0.5, std::max(y0 + 1, y1)));
        }
    } else {
        p.setPen(t.text3);
        p.setFont(uiFont(11));
        p.drawText(r, Qt::AlignCenter, QStringLiteral("The recording's waveform appears here"));
    }
    p.restore();
}

void AudioRoll::rebuildHeard() {
    const QRect roll = rollRect();
    const QString key = QStringLiteral("%1|%2|%3|%4|%5").arg(m_left, 0, 'f', 5).arg(m_pps, 0, 'f', 4).arg(roll.width()).arg(quintptr(m_act)).arg(m_act ? m_act->frames : 0);
    if (key == m_heardKey) return;
    m_heardKey = key;
    m_heard = QImage();
    if (!m_act || m_act->isEmpty()) return;
    const Palette& t = Theme::p();
    const int w = roll.width();
    m_heard = QImage(w, kKeys, QImage::Format_ARGB32_Premultiplied);
    m_heard.fill(Qt::transparent);
    const QColor c = t.accent;
    for (int x = 0; x < w; ++x) {
        const double a = timeAt(roll.left() + x), b = timeAt(roll.left() + x + 1);
        int f0 = int(std::floor(a * kFrameRate)), f1 = int(std::floor(b * kFrameRate));
        if (f1 < 0 || f0 >= m_act->frames) continue;
        f0 = std::max(0, f0);
        f1 = std::clamp(f1, f0, m_act->frames - 1);
        for (int k = 0; k < kKeys; ++k) {
            int v = 0;
            for (int f = f0; f <= f1; ++f) v = std::max(v, int(m_act->noteRow(f)[k]));
            if (v < 40) continue;
            const double alpha = std::pow((v - 40) / 215.0, 1.4) * 0.5;
            m_heard.setPixel(x, kKeys - 1 - k, qPremultiply(qRgba(c.red(), c.green(), c.blue(), int(alpha * 255))));
        }
    }
}

void AudioRoll::paintRoll(QPainter& p) {
    const Palette& t = Theme::p();
    const QRect r = rollRect();
    p.save();
    p.setClipRect(r);
    // Rows: black keys a little darker, a line under each C.
    const int topMidi = std::min(kHighestMidi, midiAt(r.top()) + 1), bottomMidi = std::max(kLowestMidi, midiAt(r.bottom()) - 1);
    for (int m = bottomMidi; m <= topMidi; ++m) {
        const QRectF row(r.left(), yOf(m), r.width(), m_rowHeight);
        if (blackKey(m)) p.fillRect(row, withAlpha(t.text, t.dark ? 0.028 : 0.035));
        if (m % 12 == 0) {
            p.setPen(QPen(withAlpha(t.text, 0.09), 1));
            p.drawLine(QPointF(r.left(), row.bottom() - 0.5), QPointF(r.right(), row.bottom() - 0.5));
        }
    }
    paintGrid(p, r, false);
    // What the model heard, behind the notes.
    if (m_showHeard) {
        rebuildHeard();
        if (!m_heard.isNull()) {
            const QRectF target(r.left(), yOf(kHighestMidi), r.width(), kKeys * m_rowHeight);
            p.drawImage(target, m_heard);
        }
    }
    if (!m_t) { p.restore(); return; }
    p.setRenderHint(QPainter::Antialiasing);
    const double t0 = timeAt(r.left()) - m_longest - 0.1, t1 = timeAt(r.right()) + 0.1;
    const auto& notes = m_t->notes;
    auto firstVisible = std::lower_bound(notes.begin(), notes.end(), t0, [](const Note& n, double s) { return n.start < s; });
    const bool moving = m_drag == Drag::Move && m_moved;
    for (auto it = firstVisible; it != notes.end() && it->start <= t1; ++it) {
        const Note& n = *it;
        if (n.midi < bottomMidi - 1 || n.midi > topMidi + 1) continue;
        const bool selected = m_selection.contains(n.id);
        QRectF box = noteRect(n.id);
        if (m_drag == Drag::ResizeStart && m_moved && n.id == m_pressNote) box.setLeft(std::min(box.right() - 2, xOf(m_dragSeconds)));
        if (m_drag == Drag::ResizeEnd && m_moved && n.id == m_pressNote) box.setRight(std::max(box.left() + 2, xOf(m_dragSeconds)));
        const QColor c = confidenceColor(n, t);
        const double strength = 0.55 + 0.45 * std::clamp((n.velocity - 20) / 107.0, 0.0, 1.0);
        const bool unsure = !(n.edited || n.added) && n.confidence != Confidence::High;
        if (moving && selected) {
            // Where it was: faint; where it goes: drawn after.
            p.setPen(Qt::NoPen);
            p.setBrush(withAlpha(c, 0.18));
            p.drawRoundedRect(box, 2, 2);
            continue;
        }
        p.setPen(unsure ? QPen(c, 1.2) : Qt::NoPen);
        p.setBrush(withAlpha(c, (unsure ? 0.42 : 0.9) * strength));
        p.drawRoundedRect(box.adjusted(0.5, 0.5, -0.5, -0.5), 2, 2);
        if (n.edited || n.added) {
            p.setPen(Qt::NoPen);
            p.setBrush(t.onAccent);
            if (box.width() >= 8) p.drawEllipse(QPointF(box.left() + 4, box.center().y()), 1.6, 1.6);
        }
        if (selected) {
            p.setPen(QPen(t.text, 1.6));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(box.adjusted(-1, -1, 1, 1), 3, 3);
        } else if (n.id == m_hover) {
            p.setPen(QPen(withAlpha(t.text, 0.6), 1));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(box.adjusted(-0.5, -0.5, 0.5, 0.5), 2.5, 2.5);
        }
    }
    if (moving) {
        for (int id : m_selection) {
            const Note* n = m_t->find(id);
            if (!n) continue;
            QRectF box = noteRect(id).translated(m_dragSeconds * m_pps, -m_dragSemitones * m_rowHeight);
            const QColor c = confidenceColor(*n, t);
            p.setPen(QPen(t.text, 1.4));
            p.setBrush(withAlpha(c, 0.85));
            p.drawRoundedRect(box, 2, 2);
        }
    }
    if (m_drag == Drag::Draw && m_moved) {
        const double a = std::min(m_pressTime, m_dragSeconds), b = std::max(m_pressTime, m_dragSeconds);
        const QRectF box(xOf(a), yOf(m_pressMidi) + 1, std::max(3.0, (b - a) * m_pps), std::max(2.0, m_rowHeight - 2));
        p.setPen(QPen(t.text, 1.2, Qt::DashLine));
        p.setBrush(withAlpha(t.accent, 0.5));
        p.drawRoundedRect(box, 2, 2);
    }
    if (m_drag == Drag::Box && m_moved) {
        const QRectF box = QRectF(m_press, m_mouse).normalized();
        p.setPen(QPen(withAlpha(t.accent, 0.9), 1));
        p.setBrush(withAlpha(t.accent, 0.10));
        p.drawRect(box);
    }
    p.restore();
}

void AudioRoll::paintGutter(QPainter& p) {
    const Palette& t = Theme::p();
    // Beside the ruler and the waveform: what they are.
    p.fillRect(QRect(0, 0, kGutter, kRuler + kWave), t.sheet);
    p.setPen(t.text3);
    p.setFont(uiFont(10, QFont::Medium));
    p.drawText(QRect(0, 0, kGutter - 8, kRuler), Qt::AlignVCenter | Qt::AlignRight,
               m_t && (!m_t->beats.isEmpty() || m_t->beats.bpm > 0) ? QStringLiteral("Bar") : QStringLiteral("Time"));
    p.drawText(QRect(0, kRuler, kGutter - 8, kWave), Qt::AlignVCenter | Qt::AlignRight, QStringLiteral("Audio"));
    // The keyboard.
    const QRect g = gutterRect();
    p.save();
    p.setClipRect(g);
    p.fillRect(g, t.panel);
    const QRect roll = rollRect();
    const int topMidi = std::min(kHighestMidi, midiAt(roll.top()) + 1), bottomMidi = std::max(kLowestMidi, midiAt(roll.bottom()) - 1);
    p.setFont(uiFont(std::clamp(int(m_rowHeight) + 1, 8, 10), QFont::Medium));
    for (int m = bottomMidi; m <= topMidi; ++m) {
        const QRectF row(0, yOf(m), kGutter - 1, m_rowHeight);
        const bool lit = m == m_hoverKey || m == m_playingKey;
        if (blackKey(m)) {
            p.fillRect(QRectF(0, row.top(), kGutter * 0.62, row.height()), lit ? withAlpha(t.accent, 0.8) : mix(t.text, t.panel, 0.25));
        } else {
            p.fillRect(QRectF(0, row.top(), kGutter - 1, row.height()), lit ? withAlpha(t.accent, 0.35) : mix(t.panel, t.text, 0.07));
        }
        if (m % 12 == 0 || m % 12 == 5) {
            p.setPen(QPen(withAlpha(t.text, 0.18), 1));
            p.drawLine(QPointF(0, row.bottom() - 0.5), QPointF(kGutter - 1, row.bottom() - 0.5));
        }
        if (m % 12 == 0 && m_rowHeight >= 7) {
            p.setPen(t.text2);
            p.drawText(row.adjusted(0, 0, -5, 0), Qt::AlignVCenter | Qt::AlignRight, noteName(m));
        }
    }
    p.setPen(QPen(t.border, 1));
    p.drawLine(QPointF(kGutter - 0.5, g.top()), QPointF(kGutter - 0.5, g.bottom()));
    p.restore();
}

// ------------------------------------------------------------------ input
void AudioRoll::resizeEvent(QResizeEvent*) {
    if (m_fitPending && isVisible() && height() >= minimumHeight()) {
        m_fitPending = false;
        fitRows();
        fit();
        return;
    }
    clampView();
}

void AudioRoll::showEvent(QShowEvent*) {
    if (m_fitPending && height() >= minimumHeight()) {
        m_fitPending = false;
        fitRows();
        fit();
    }
}

void AudioRoll::mousePressEvent(QMouseEvent* e) {
    setFocus(Qt::MouseFocusReason);
    const QPointF pos = e->position();
    m_press = m_mouse = pos;
    m_moved = false;
    m_pressTime = timeAt(pos.x());
    m_pressMidi = midiAt(pos.y());
    m_dragSeconds = 0;
    m_dragSemitones = 0;
    if (e->button() == Qt::RightButton) return;   // the context menu
    if (e->button() != Qt::LeftButton) return;
    const QPoint pt = pos.toPoint();
    if (gutterRect().contains(pt)) {
        const int midi = midiAt(pos.y());
        if (midi >= kLowestMidi && midi <= kHighestMidi) {
            m_playingKey = midi;
            update();
            emit auditionRequested(midi);
        }
        return;
    }
    if (pos.y() < kRuler + kWave && pos.x() >= kGutter) {
        // The ruler and the waveform: click to place the playhead, drag to mark a section.
        m_drag = Drag::Section;
        return;
    }
    if (!rollRect().contains(pt) || !m_t) return;
    int edge = 0;
    const int id = noteAt(pos, &edge);
    if (id) {
        m_pressNote = id;
        if (e->modifiers() & Qt::ControlModifier) {
            QList<int> s = m_selection;
            if (s.contains(id)) s.removeAll(id); else s << id;
            setSelection(s, false);
            m_drag = Drag::None;
            return;
        }
        if (e->modifiers() & Qt::ShiftModifier) {
            if (!m_selection.contains(id)) setSelection(m_selection + QList<int>{id}, false);
        } else if (!m_selection.contains(id) || edge != 0) {
            setSelection({id}, false);
        } else {
            // Clicked one of several selected: it's the one shown.
            QList<int> s = m_selection;
            s.removeAll(id);
            s << id;
            m_selection = s;
            emit selectionChanged();
        }
        m_drag = edge < 0 ? Drag::ResizeStart : edge > 0 ? Drag::ResizeEnd : Drag::Move;
        emit auditionRequested(m_t->find(id)->midi);
        return;
    }
    if (m_tool == Tool::Draw) {
        m_drag = Drag::Draw;
        m_pressTime = (e->modifiers() & Qt::AltModifier) ? m_pressTime : snap(m_pressTime);
        m_dragSeconds = m_pressTime;
        return;
    }
    m_drag = Drag::Box;
    m_boxBase = (e->modifiers() & Qt::ShiftModifier) ? m_selection : QList<int>{};
}

void AudioRoll::mouseMoveEvent(QMouseEvent* e) {
    const QPointF pos = e->position();
    m_mouse = pos;
    if (m_drag == Drag::None) {
        const QPoint pt = pos.toPoint();
        int edge = 0;
        const int id = rollRect().contains(pt) ? noteAt(pos, &edge) : 0;
        const int key = gutterRect().contains(pt) ? midiAt(pos.y()) : -1;
        if (id != m_hover || key != m_hoverKey) {
            m_hover = id;
            m_hoverKey = key;
            update();
        }
        if (gutterRect().contains(pt)) setCursor(Qt::PointingHandCursor);
        else if (pos.y() < kRuler + kWave) setCursor(Qt::IBeamCursor);
        else if (id) setCursor(edge ? Qt::SizeHorCursor : Qt::OpenHandCursor);
        else setCursor(m_tool == Tool::Draw ? Qt::CrossCursor : Qt::ArrowCursor);
        return;
    }
    if (!m_moved && (pos - m_press).manhattanLength() < 4) return;
    m_moved = true;
    const bool free = e->modifiers() & Qt::AltModifier;
    const double now = timeAt(pos.x());
    switch (m_drag) {
    case Drag::Section: {
        const double a = free ? m_pressTime : snap(m_pressTime), b = free ? now : snap(now);
        setSection(std::max(0.0, std::min(a, b)), std::max(0.0, std::max(a, b)));
        break;
    }
    case Drag::Box: {
        const QRectF box = QRectF(m_press, pos).normalized();
        QList<int> s = m_boxBase;
        for (const Note& n : m_t->notes)
            if (box.intersects(noteRect(n.id)) && !s.contains(n.id)) s << n.id;
        m_selection = s;
        emit selectionChanged();
        update();
        break;
    }
    case Drag::Move: {
        const Note* n = m_t->find(m_pressNote);
        if (!n) break;
        const double raw = now - m_pressTime;
        const double target = free ? n->start + raw : snap(n->start + raw);
        m_dragSeconds = target - n->start;
        m_dragSemitones = midiAt(pos.y()) - m_pressMidi;
        setCursor(Qt::ClosedHandCursor);
        update();
        break;
    }
    case Drag::ResizeStart:
    case Drag::ResizeEnd:
    case Drag::Draw:
        m_dragSeconds = std::max(0.0, free ? now : snap(now));
        update();
        break;
    default:
        break;
    }
}

void AudioRoll::mouseReleaseEvent(QMouseEvent* e) {
    const Drag drag = m_drag;
    m_drag = Drag::None;
    if (m_playingKey >= 0) { m_playingKey = -1; update(); }
    if (e->button() != Qt::LeftButton) return;
    switch (drag) {
    case Drag::Section:
        if (m_moved) {
            if (m_b - m_a < 0.05) setSection(0, -1);
            emit sectionChanged(m_a, m_b);
        } else {
            emit seekRequested(std::max(0.0, m_pressTime));
        }
        break;
    case Drag::Box:
        if (!m_moved && !m_boxBase.isEmpty()) break;
        if (!m_moved) setSelection({}, false);
        break;
    case Drag::Move:
        if (m_moved && (std::abs(m_dragSeconds) > 1e-6 || m_dragSemitones)) emit moveRequested(m_selection, m_dragSeconds, m_dragSemitones);
        break;
    case Drag::ResizeStart:
    case Drag::ResizeEnd:
        if (m_moved) {
            if (const Note* n = m_t->find(m_pressNote)) {
                const double start = drag == Drag::ResizeStart ? std::min(m_dragSeconds, n->end - 0.02) : n->start;
                const double end = drag == Drag::ResizeEnd ? std::max(m_dragSeconds, n->start + 0.02) : n->end;
                emit resizeRequested(n->id, start, end);
            }
        }
        break;
    case Drag::Draw: {
        double a = m_pressTime, b = m_moved ? m_dragSeconds : m_pressTime;
        if (b < a) std::swap(a, b);
        if (b - a < 0.02) b = a + std::max(0.1, gridStep(a));
        if (m_pressMidi >= kLowestMidi && m_pressMidi <= kHighestMidi) emit addRequested(a, b, m_pressMidi);
        break;
    }
    default:
        break;
    }
    m_moved = false;
    update();
}

void AudioRoll::mouseDoubleClickEvent(QMouseEvent* e) {
    const QPointF pos = e->position();
    if (pos.y() < kRuler + kWave && pos.x() >= kGutter) {
        // The bar around the point becomes the section (or the section goes).
        if (hasSection()) {
            setSection(0, -1);
        } else if (m_t && (!m_t->beats.isEmpty() || m_t->beats.bpm > 0)) {
            const int bar = m_t->beats.barAt(timeAt(pos.x()));
            setSection(std::max(0.0, m_t->beats.barStart(bar)), m_t->beats.barStart(bar + 1));
        }
        emit sectionChanged(m_a, m_b);
        return;
    }
    if (!rollRect().contains(pos.toPoint()) || !m_t || m_tool != Tool::Select || noteAt(pos)) return;
    const double a = (e->modifiers() & Qt::AltModifier) ? timeAt(pos.x()) : snap(timeAt(pos.x()));
    const int midi = midiAt(pos.y());
    if (midi >= kLowestMidi && midi <= kHighestMidi) emit addRequested(std::max(0.0, a), std::max(0.0, a) + std::max(0.1, gridStep(a)), midi);
}

void AudioRoll::leaveEvent(QEvent*) {
    if (m_hover || m_hoverKey >= 0) {
        m_hover = 0;
        m_hoverKey = -1;
        update();
    }
}

void AudioRoll::wheelEvent(QWheelEvent* e) {
    const QPoint d = e->angleDelta();
    if (e->modifiers() & Qt::ControlModifier) {
        const double factor = std::pow(1.0015, d.y());
        setPixelsPerSecond(m_pps * factor, timeAt(e->position().x()));
    } else if (e->modifiers() & Qt::ShiftModifier) {
        m_top = std::clamp(m_top - int(d.y() / 120.0 * m_rowHeight * 3), 0, m_vbar->maximum());
        syncBars();
        update();
    } else {
        const int delta = d.x() != 0 ? d.x() : d.y();
        m_left -= delta / 120.0 * viewSeconds() * 0.12;
        clampView();
    }
    e->accept();
}

void AudioRoll::keyPressEvent(QKeyEvent* e) {
    const bool shift = e->modifiers() & Qt::ShiftModifier;
    const bool any = !m_selection.isEmpty();
    switch (e->key()) {
    case Qt::Key_Up:
    case Qt::Key_Down:
        if (!any) break;
        emit editRequested(shift ? QStringLiteral("octave") : QStringLiteral("pitch"), e->key() == Qt::Key_Up ? 1 : -1);
        return;
    case Qt::Key_Left:
    case Qt::Key_Right:
        if (!any) break;
        emit editRequested(shift ? QStringLiteral("length") : QStringLiteral("move"), e->key() == Qt::Key_Right ? 1 : -1);
        return;
    case Qt::Key_Delete:
    case Qt::Key_Backspace:
        if (!any) break;
        emit editRequested(QStringLiteral("delete"), 0);
        return;
    case Qt::Key_Space:
        emit playRequested();
        return;
    case Qt::Key_Escape:
        if (any) { setSelection({}, false); return; }
        if (hasSection()) { setSection(0, -1); emit sectionChanged(m_a, m_b); return; }
        break;
    case Qt::Key_A:
        if (e->modifiers() & Qt::ControlModifier) { selectAll(); return; }
        break;
    case Qt::Key_Home:
        emit seekRequested(0);
        return;
    case Qt::Key_Plus:
    case Qt::Key_Equal:
        zoomBy(1.5);
        return;
    case Qt::Key_Minus:
        zoomBy(1 / 1.5);
        return;
    default:
        break;
    }
    QWidget::keyPressEvent(e);
}

void AudioRoll::contextMenuEvent(QContextMenuEvent* e) {
    if (!rollRect().contains(e->pos()) || !m_t) return;
    const int id = noteAt(e->pos());
    if (id && !m_selection.contains(id)) setSelection({id}, false);
    emit contextMenuRequested(e->globalPos());
}

QString AudioRoll::describe(int id) const {
    const Note* n = m_t ? m_t->find(id) : nullptr;
    if (!n) return {};
    const QString state = n->added ? QStringLiteral("added by you") : n->edited ? QStringLiteral("checked by you")
                        : n->confidence == Confidence::High ? QStringLiteral("sure")
                        : n->confidence == Confidence::Medium ? QStringLiteral("check it") : QStringLiteral("doubtful");
    return QStringLiteral("%1 · %2 · %3 s · %4").arg(n->name(), clockText(n->start, true)).arg(n->length(), 0, 'f', 2).arg(state);
}

bool AudioRoll::event(QEvent* e) {
    if (e->type() == QEvent::ToolTip) {
        auto* he = static_cast<QHelpEvent*>(e);
        const QPoint pt = he->pos();
        QString tip;
        if (const int id = rollRect().contains(pt) ? noteAt(pt) : 0) tip = describe(id);
        else if (gutterRect().contains(pt)) tip = QStringLiteral("%1 · click to hear it").arg(noteName(midiAt(pt.y())));
        else if (pt.y() < kRuler + kWave && pt.x() >= kGutter) {
            const double s = timeAt(pt.x());
            tip = m_t && (!m_t->beats.isEmpty()) ? QStringLiteral("%1 · bar %2").arg(clockText(s, true)).arg(m_t->beats.barAt(s)) : clockText(s, true);
            tip += QStringLiteral(" · click to play from here, drag to mark a section");
        }
        if (tip.isEmpty()) QToolTip::hideText(); else QToolTip::showText(he->globalPos(), tip, this);
        return true;
    }
    return QWidget::event(e);
}
