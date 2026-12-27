#include "RollView.h"
#include "ui/Pacer.h"
#include "PianoKeyboard.h"
#include "ViewerStyle.h"
#include "OctaveMarkPaint.h"
#include "core/MidiDevices.h"
#include "core/Preferences.h"
#include "core/Autoplayer.h"
#include "core/Bus.h"
#include "core/DelayProfiles.h"
#include "core/Notation.h"
#include "core/SheetDocument.h"
#include "ui/Icons.h"
#include "ui/SheetEditor.h"
#include "ui/SyntaxColors.h"
#include "ui/Theme.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"

#include <QCursor>
#include <QFontMetricsF>
#include <QHash>
#include <QKeyEvent>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QScrollBar>
#include <QToolTip>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace {
constexpr double kGutter = 46;
constexpr double kRuler = 26;
constexpr double kWaits = 22;
constexpr double kLabels = 20;
constexpr double kEdge = 6;
constexpr int kTrail = 6;
}

static bool monochrome() { return Theme::p().info.hsvSaturationF() < 0.15; }

QColor selectionColor() { return monochrome() ? Theme::p().pianoKeys : Theme::p().info; }

QColor sectionColor(const QString& kind, bool plain) {
    const Palette& t = Theme::p();
    if (!plain && monochrome()) {
        const auto tone = [&t](int hue) { return QColor::fromHsv(hue, t.dark ? 95 : 170, t.dark ? 214 : 150); };
        if (kind == "Intro") return tone(212);
        if (kind == "Verse") return tone(146);
        if (kind == "Chorus") return tone(38);
        if (kind == "Bridge") return tone(268);
        if (kind == "Outro") return tone(350);
        return t.accent;
    }
    if (kind == "Intro") return t.info;
    if (kind == "Verse") return t.success;
    if (kind == "Chorus") return t.warning;
    if (kind == "Bridge") return mix(t.info, t.danger, 0.5);
    if (kind == "Outro") return mix(t.text3, t.info, 0.3);
    return t.accent;
}

RollView::RollView(bool compact, QWidget* parent) : QWidget(parent), m_compact(compact) {
    setMouseTracking(true);
    setFocusPolicy(compact ? Qt::NoFocus : Qt::StrongFocus);
    setMinimumHeight(compact ? 80 : 220);
    setAccessibleName("Sheet notes");
    if (!compact) showFocus(this);
    m_pulse = new Tween(this, [this](double v) { m_pulseT = v; update(); }, 420);
    connect(&MidiDevices::instance(), &MidiDevices::changed, this, qOverload<>(&QWidget::update));
    connect(&Preferences::instance(), &Preferences::changed, this, qOverload<>(&QWidget::update));
    m_scroll = new QScrollBar(Qt::Horizontal, this);
    m_scroll->setVisible(!compact);
    connect(m_scroll, &QScrollBar::valueChanged, this, [this](int v) {
        m_scrollMs = v;
        update();
        emit viewChanged();
    });
    auto& ap = Autoplayer::instance();
    Pacer::onNotes(this, [this] { onPosition(); }, 16);
    connect(&ap, &Autoplayer::stateChanged, this, [this] { syncGlide(); update(); });
    connect(&ap, &Autoplayer::statusChanged, this, [this] { if (playbackShown()) update(); });
    m_keysPacer = new Pacer(this, [this] { update(); }, 16);
    m_glide.setInterval(16);
    m_glide.setTimerType(Qt::PreciseTimer);
    connect(&m_glide, &QTimer::timeout, this, [this] {
        const auto& plan = m_doc->plan();
        const double now = PianoKeys::playbackNowMs(plan, playbackShown(), plan.totalMs);
        const double target = now - 10.0 * 1000.0 / m_pxPerSec;
        if (std::abs(target - m_scrollMs) * m_pxPerSec / 1000.0 >= 0.25) {
            m_scrollMs = target;
            updateScrollBar();
            update();
        }
        syncGlide();
    });
    connect(&ap, &Autoplayer::loopChanged, this, qOverload<>(&QWidget::update));
    connect(&Theme::instance(), &Theme::changed, this, qOverload<>(&QWidget::update));
    connect(&SyntaxColors::instance(), &SyntaxColors::changed, this, qOverload<>(&QWidget::update));
    connect(&Bus::instance(), &Bus::viewerStyleChanged, this, [this] {
        if (m_keyboard) { resizeEvent(nullptr); syncGlide(); }
        update();
    });
    setDocument(&SheetDocument::live());
}

void RollView::setDocument(SheetDocument* doc) {
    if (m_doc) disconnect(m_doc, nullptr, this, nullptr);
    m_doc = doc;
    connect(m_doc, &SheetDocument::changed, this, &RollView::sync);
    connect(m_doc, &SheetDocument::reloaded, this, [this] { m_selection.clear(); m_primary = -1; sync(); emit selectionChanged(); });
    sync();
}

int RollView::count() const { return int(m_doc->plan().notes.size()); }

bool RollView::playbackShown() const {
    if (m_doc->isLive()) return true;
    const auto& ap = Autoplayer::instance();
    return !m_doc->dirty() && !m_doc->sheetId().isEmpty() && m_doc->sheetId() == ap.sheetId() && !ap.hasDraft() && ap.total() == count();
}

void RollView::setTimelineEditing(bool on) {
    m_editing = on;
    m_drag = Drag::None;
    if (!on && m_tool != Tool::Select) { m_tool = Tool::Select; emit toolChanged(); }
    updateCursor(mapFromGlobal(QCursor::pos()));
    update();
}

void RollView::setTool(Tool tool) {
    if (tool == m_tool) return;
    m_tool = tool;
    m_drag = Drag::None;
    m_rubber = false;
    if (underMouse()) updateCursor(mapFromGlobal(QCursor::pos()));
    update();
    emit toolChanged();
}

QCursor RollView::toolCursor(Tool tool) {
    if (tool == Tool::Select) return QCursor(Qt::ArrowCursor);
    static QHash<int, QCursor> made;
    if (made.contains(int(tool))) return made.value(int(tool));
    const char* icon = tool == Tool::Add ? "plus" : tool == Tool::Cut ? "scissors" : "trash";
    const int size = 24;
    QPixmap pm(size * 2, size * 2);
    pm.setDevicePixelRatio(2.0);
    pm.fill(Qt::transparent);
    {
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        for (int dx = -1; dx <= 1; ++dx)
            for (int dy = -1; dy <= 1; ++dy)
                if (dx || dy) Icons::draw(p, icon, QColor(0, 0, 0, 200), 2 + dx * 0.9, 2 + dy * 0.9, size - 4, 2.6);
        Icons::draw(p, icon, Qt::white, 2, 2, size - 4, 1.9);
    }
    const QCursor c(pm, size / 2, size / 2);
    made.insert(int(tool), c);
    return c;
}

void RollView::updateCursor(const QPointF& at) {
    if (toolActive() && plotRect().contains(at)) { setCursor(toolCursor(m_tool)); return; }
    if (cursor().shape() == Qt::BitmapCursor) setCursor(Qt::ArrowCursor);
}

double RollView::waitsHeight() const { return height() < 300 ? kWaits / 2 : kWaits; }

QRectF RollView::plotRect() const {
    const double bottom = height() - (m_scroll->isVisible() ? m_scroll->height() + 2 : 0) - (m_showDelays && !m_compact ? waitsHeight() + 7 : 0);
    const double left = m_keyboard && keysLeft() ? keyboardWidth() + 4 : m_compact ? 4 : kGutter;
    const double right = m_keyboard && !keysLeft() ? keyboardWidth() + 6 : 6;
    const double top = m_compact ? 4 : kRuler + (m_labels.isEmpty() ? 0 : kLabels);
    return QRectF(left, top, std::max(10.0, width() - left - right), std::max(10.0, bottom - top));
}

double RollView::keyboardWidth() const {
    if (!m_keyboard) return 0;
    return std::clamp(double(ViewerStyle::current().pianoWidth), m_compact ? 24.0 : 28.0, 160.0);
}

bool RollView::keysLeft() const { return ViewerStyle::current().pianoSide == ViewerStyle::Left; }

QRectF RollView::keyboardRect() const {
    if (!m_keyboard) return {};
    const QRectF plot = plotRect();
    return keysLeft() ? QRectF(plot.left() - keyboardWidth() - 2, plot.top(), keyboardWidth(), plot.height())
                      : QRectF(plot.right() + 2, plot.top(), keyboardWidth(), plot.height());
}

void RollView::syncGlide() {
    const auto& ap = Autoplayer::instance();
    const bool on = m_keyboard && keysLeft() && m_follow && isVisible() && playbackShown() && ap.active() && !m_scrubbing
                 && m_drag == Drag::None && count() > 0;
    if (on && !m_glide.isActive()) m_glide.start();
    else if (!on) m_glide.stop();
}

void RollView::setKeyboard(bool on) {
    if (on == m_keyboard) return;
    m_keyboard = on;
    if (on) connect(&SoundingKeys::instance(), &SoundingKeys::changed, this, [this] { m_keysPacer->ask(); });
    else disconnect(&SoundingKeys::instance(), &SoundingKeys::changed, this, nullptr);
    resizeEvent(nullptr);
    syncGlide();
    update();
    emit viewChanged();
}

double RollView::xForMs(double ms) const { return plotRect().left() + (ms - m_scrollMs) * m_pxPerSec / 1000.0; }
double RollView::msForX(double x) const { return m_scrollMs + (x - plotRect().left()) * 1000.0 / m_pxPerSec; }
int RollView::reorderTarget(double x) const {
    const auto& notes = m_doc->plan().notes;
    const double ms = msForX(x);
    for (int i = 0; i < notes.size(); ++i)
        if (notes[i].startMs + noteDurationMs(i) / 2.0 > ms) return i;
    return int(notes.size());
}

double RollView::visibleToMs() const { return m_scrollMs + plotRect().width() * 1000.0 / m_pxPerSec; }

double RollView::yForPitch(int pitch) const {
    const QRectF r = plotRect();
    const int rows = m_maxPitch - m_minPitch + 1;
    const double rowH = r.height() / rows;
    return r.bottom() - (pitch - m_minPitch + 1) * rowH;
}

int RollView::noteDurationMs(int i) const {
    const auto& plan = m_doc->plan();
    const auto& n = plan.notes[i];
    if (n.customHold || plan.sourceTiming) return n.durationMs;
    const int next = i + 1 < plan.notes.size() ? int(plan.notes[i + 1].startMs - n.startMs) : 400;
    return std::clamp(int(next * 0.85), std::max(60, n.automatic.lengthMs() + 60), 1200);
}

int RollView::keyDurationMs(int i, int step, int key, int whole) const {
    const auto& n = m_doc->plan().notes[i];
    if (const int own = n.keyDurationMs.value(step).value(key, -1); own >= 0) return own;
    const auto& steps = m_doc->sheet().events[i].steps;
    return steps.size() > 1 ? std::max(40, n.automatic.stepOffsetMs.value(step + 1, whole) - n.automatic.stepOffsetMs.value(step)) : whole;
}

void RollView::sync() {
    const auto& plan = m_doc->plan();
    int lo = 99, hi = -1;
    QVector<int> gaps;
    m_longestMs = 2500;
    for (const auto& n : plan.notes) {
        for (QChar c : n.display) {
            const int p = Notation::pitchOf(c);
            if (p >= 0) { lo = std::min(lo, p); hi = std::max(hi, p); }
        }
        if (n.index > 0) gaps << n.gapMs;
        m_longestMs = std::max<qint64>(m_longestMs, n.durationMs + 100);
    }
    if (hi < 0) { lo = 24; hi = 36; }
    m_minPitch = std::max(0, lo - 2);
    m_maxPitch = std::min(Notation::keyCount() - 1, hi + 2);
    if (m_maxPitch - m_minPitch < 12) m_maxPitch = std::min(Notation::keyCount() - 1, m_minPitch + 12);
    m_totalMs = std::max<qint64>(1000, plan.totalMs + 500);
    if (!gaps.isEmpty()) {
        std::nth_element(gaps.begin(), gaps.begin() + gaps.size() / 2, gaps.end());
        m_medianGap = std::max(1, gaps[gaps.size() / 2]);
    }
    QSet<int> valid;
    for (int i : m_selection) if (i < plan.notes.size()) valid.insert(i);
    m_selection = valid;
    if (m_primary >= plan.notes.size()) m_primary = -1;
    loadLabels();
    updateScrollBar();
    update();
}

void RollView::loadLabels() {
    m_labels.clear();
    if (m_compact) return;
    const auto& plan = m_doc->plan();
    auto indexOf = [&](const QString& id, int hint) {
        if (hint >= 0 && hint < plan.notes.size() && plan.notes[hint].id == id) return hint;
        for (const auto& n : plan.notes) if (n.id == id) return n.index;
        return hint >= 0 && hint < plan.notes.size() ? hint : -1;
    };
    for (const NoteLabel& l : m_doc->state().state.labels) {
        const int first = indexOf(l.noteId, l.index);
        if (first < 0) continue;
        int last = first;
        if (!l.endNoteId.isEmpty()) last = std::max(first, indexOf(l.endNoteId, l.endIndex));
        m_labels.push_back({first, last, l.text, l.kind});
    }
    std::sort(m_labels.begin(), m_labels.end(), [](const Label& a, const Label& b) { return a.first < b.first; });
}

bool RollView::nearRightEdge(int index, const QPointF& p) const {
    if (!m_editing || index < 0) return false;
    const QRectF r = noteRect(index);
    return r.width() > 10 && p.x() >= r.right() - kEdge && p.x() <= r.right() + 1;
}

double RollView::playheadX() const {
    if (!playbackShown() || count() == 0) return -1;
    const auto& ap = Autoplayer::instance();
    const auto& plan = m_doc->plan();
    const int pos = ap.state() == Autoplayer::State::Finished ? ap.total() : ap.position();
    return xForMs(pos < plan.notes.size() ? plan.notes[pos].startMs : plan.totalMs);
}

bool RollView::nearPlayhead(const QPointF& p) const {
    if (m_compact) return false;
    const double hx = playheadX();
    return hx >= 0 && std::abs(p.x() - hx) <= 6 && p.y() <= plotRect().bottom();
}

void RollView::scrubTo(double x) {
    const auto& plan = m_doc->plan();
    if (plan.notes.isEmpty()) return;
    const double ms = msForX(std::clamp(x, plotRect().left(), plotRect().right()));
    auto it = std::lower_bound(plan.notes.begin(), plan.notes.end(), ms, [](const Timing::NotePlan& n, double t) { return n.startMs < t; });
    int i = int(it - plan.notes.begin());
    if (i >= plan.notes.size()) i = int(plan.notes.size()) - 1;
    else if (i > 0 && ms - plan.notes[i - 1].startMs < plan.notes[i].startMs - ms) --i;
    auto& ap = Autoplayer::instance();
    if (i != ap.position() || ap.state() == Autoplayer::State::Finished) ap.seek(i);
}

void RollView::updateScrollBar() {
    const double visibleMs = plotRect().width() * 1000.0 / m_pxPerSec;
    const double room = m_keyboard && keysLeft() ? visibleMs * 0.9 : 0;
    const int max = int(std::max(0.0, m_totalMs - visibleMs + room));
    m_scroll->blockSignals(true);
    m_scroll->setRange(0, max);
    m_scroll->setPageStep(int(visibleMs));
    m_scroll->setSingleStep(int(std::max(10.0, visibleMs / 20)));
    m_scrollMs = std::clamp(m_scrollMs, 0.0, double(max));
    m_scroll->setValue(int(m_scrollMs));
    m_scroll->blockSignals(false);
    emit viewChanged();
}

void RollView::resizeEvent(QResizeEvent* e) {
    if (e) QWidget::resizeEvent(e);
    const QRectF plot = plotRect();
    const int left = int(std::max(kGutter, plot.left()));
    m_scroll->setGeometry(left, height() - 12, int(plot.right()) - left, 12);
    updateScrollBar();
}

void RollView::setZoom(double pxPerSec, double anchorX) {
    pxPerSec = std::clamp(pxPerSec, 8.0, 2400.0);
    if (anchorX < 0) anchorX = plotRect().center().x();
    const double anchorMs = msForX(anchorX);
    m_pxPerSec = pxPerSec;
    m_scrollMs = anchorMs - (anchorX - plotRect().left()) * 1000.0 / m_pxPerSec;
    updateScrollBar();
    update();
    emit zoomChanged(m_pxPerSec);
}

void RollView::zoomBy(double factor) { setZoom(m_pxPerSec * factor); }

void RollView::fit() {
    m_scrollMs = 0;
    setZoom(std::max(8.0, plotRect().width() * 1000.0 / double(m_totalMs)), plotRect().left());
}

void RollView::setFollow(bool on) {
    m_follow = on;
    if (on) onPosition();
}

void RollView::showTime(double ms) {
    const double visibleMs = plotRect().width() * 1000.0 / m_pxPerSec;
    m_scrollMs = std::max(0.0, ms - visibleMs * 0.4);
    updateScrollBar();
    update();
}

void RollView::ensureVisible(int index) {
    const auto& plan = m_doc->plan();
    if (index < 0 || index >= plan.notes.size()) return;
    const double ms = plan.notes[index].startMs;
    const double visibleMs = plotRect().width() * 1000.0 / m_pxPerSec;
    if (ms < m_scrollMs + visibleMs * 0.08 || ms > m_scrollMs + visibleMs * 0.85) {
        m_scrollMs = std::max(0.0, ms - visibleMs * 0.25);
        updateScrollBar();
    }
    update();
}

void RollView::onPosition() {
    syncGlide();
    if (m_follow && playbackShown() && !m_scrubbing && !m_glide.isActive()) ensureVisible(std::min(Autoplayer::instance().position(), count() - 1));
    update();
}

void RollView::setSelection(const QSet<int>& s, int primary, bool scroll) {
    const int newPrimary = primary >= 0 ? primary : (s.isEmpty() ? -1 : *std::min_element(s.begin(), s.end()));
    if (s == m_selection && newPrimary == m_primary) {
        if (scroll && m_primary >= 0) ensureVisible(m_primary);
        return;
    }
    m_pulsed = s - m_selection;
    if (!m_pulsed.isEmpty() && m_pulsed.size() <= 400 && Theme::motion()) m_pulse->to(1.0, 0.0);
    else m_pulseT = 0;
    m_selection = s;
    m_primary = primary >= 0 ? primary : (s.isEmpty() ? -1 : *std::min_element(s.begin(), s.end()));
    if (scroll && m_primary >= 0) ensureVisible(m_primary);
    update();
    emit selectionChanged();
}

void RollView::selectAll() {
    QSet<int> all;
    for (int i = 0; i < count(); ++i) all.insert(i);
    setSelection(all, count() ? 0 : -1, false);
}

QRectF RollView::noteRect(int index) const {
    const auto& plan = m_doc->plan();
    if (index < 0 || index >= plan.notes.size()) return {};
    const auto& n = plan.notes[index];
    int lo = 99, hi = -1;
    for (QChar c : n.display) {
        const int p = Notation::pitchOf(c);
        if (p >= 0) { lo = std::min(lo, p); hi = std::max(hi, p); }
    }
    if (hi < 0) return {};
    const QRectF r = plotRect();
    const double rowH = r.height() / (m_maxPitch - m_minPitch + 1);
    const double x0 = xForMs(n.startMs), x1 = xForMs(n.startMs + noteDurationMs(index));
    return QRectF(x0 - 2, yForPitch(hi) - 1, std::max(6.0, x1 - x0) + 4, (hi - lo + 1) * rowH + 2);
}

QSet<int> RollView::overlapping() const {
    QSet<int> out;
    const auto& plan = m_doc->plan();
    const auto& events = m_doc->sheet().events;
    QHash<int, double> endAt;
    for (int i = 0; i < plan.notes.size() && i < events.size(); ++i) {
        const auto& n = plan.notes[i];
        const int dur = noteDurationMs(i);
        for (int s = 0; s < events[i].steps.size(); ++s) {
            const QString& keys = events[i].steps[s].keys;
            for (int k = 0; k < keys.size(); ++k) {
                const int pitch = Notation::pitchOf(keys[k]);
                if (pitch < 0) continue;
                const double at = n.startMs + n.automatic.stepOffsetMs.value(s) + n.automatic.keyOffsetMs.value(s).value(k);
                if (endAt.contains(pitch) && at < endAt.value(pitch) - 0.5) out.insert(i);
                endAt[pitch] = std::max(endAt.value(pitch), at + keyDurationMs(i, s, k, dur));
            }
        }
    }
    return out;
}

int RollView::noteAt(const QPointF& p) const {
    const auto& plan = m_doc->plan();
    if (plan.notes.isEmpty() || !plotRect().contains(p)) return -1;
    const double ms = msForX(p.x());
    auto it = std::upper_bound(plan.notes.begin(), plan.notes.end(), ms, [](double t, const Timing::NotePlan& n) { return t < n.startMs; });
    int best = -1;
    for (int k = 0, i = int(it - plan.notes.begin()) - 1; k < 64 && i >= 0; ++k, --i) {
        const QRectF r = noteRect(i);
        if (r.contains(p)) { best = i; break; }
        if (xForMs(plan.notes[i].startMs) + 1200 * m_pxPerSec / 1000.0 < p.x()) break;
    }
    return best;
}

bool RollView::spotAt(const QPointF& p, int* after, int* pitch) const {
    const QRectF plot = plotRect();
    if (!plot.contains(p) || m_compact) return false;
    const int rows = m_maxPitch - m_minPitch + 1;
    const double rowH = plot.height() / std::max(1, rows);
    const int row = std::clamp(int((plot.bottom() - p.y()) / rowH), 0, rows - 1);
    const double ms = msForX(p.x());
    const auto& notes = m_doc->plan().notes;
    auto it = std::upper_bound(notes.begin(), notes.end(), ms, [](double t, const Timing::NotePlan& n) { return t < n.startMs; });
    if (after) *after = int(it - notes.begin()) - 1;
    if (pitch) *pitch = std::clamp(m_minPitch + row, 0, Notation::keyCount() - 1);
    return true;
}

bool RollView::spotUnderCursor(int* after, int* pitch) const {
    if (!isVisible() || !underMouse()) return false;
    return spotAt(mapFromGlobal(QCursor::pos()), after, pitch);
}

double RollView::timeStep(double* minor) const {
    const double step = m_pxPerSec >= 200 ? 1 : m_pxPerSec >= 60 ? 5 : m_pxPerSec >= 20 ? 15 : 60;
    if (minor) *minor = step == 1 ? (m_pxPerSec >= 600 ? 0.1 : 0.25) : step / 5.0;
    return step;
}

void RollView::paintGround(QPainter& p, const QRectF& plot, double rowH) const {
    const Palette& t = Theme::p();
    const ViewerStyle& style = ViewerStyle::current();
    const QColor white = style.background.isValid() ? style.background : t.dark ? mix(t.bg, t.text, 0.062) : t.sheet;
    const QColor black = t.dark ? mix(white, Qt::black, 0.42) : mix(white, t.text, 0.045);
    p.fillRect(plot, white);
    for (int pitch = m_minPitch; pitch <= m_maxPitch; ++pitch) {
        const double y = yForPitch(pitch);
        if (Notation::isSharp(pitch)) p.fillRect(QRectF(plot.left(), y, plot.width(), rowH), black);
        else if (pitch % 12 == 0) p.fillRect(QRectF(plot.left(), y + rowH - 0.5, plot.width(), 1), withAlpha(t.text, t.dark ? 0.15 : 0.20));
        else if (pitch % 12 == 5) p.fillRect(QRectF(plot.left(), y + rowH - 0.5, plot.width(), 1), withAlpha(t.text, t.dark ? 0.045 : 0.07));
    }
    if (m_hoverPitch >= m_minPitch && m_hoverPitch <= m_maxPitch)
        p.fillRect(QRectF(plot.left(), yForPitch(m_hoverPitch), plot.width(), rowH), withAlpha(t.text, t.dark ? 0.045 : 0.05));
    double minor = 1;
    const double step = timeStep(&minor), until = m_scrollMs + plot.width() * 1000.0 / m_pxPerSec;
    const auto lines = [&](double every, double alpha) {
        for (double s = std::floor(m_scrollMs / 1000 / every) * every; s * 1000 <= until; s += every)
            if (const double x = xForMs(s * 1000); x >= plot.left()) p.fillRect(QRectF(std::round(x), plot.top(), 1, plot.height()), withAlpha(t.text, alpha));
    };
    if (minor * m_pxPerSec >= 14) lines(minor, 0.028);
    lines(step, 0.075);
}

void RollView::paintGutter(QPainter& p, const QRectF& plot, double rowH) const {
    const Palette& t = Theme::p();
    if (m_keyboard) return;
    const double keys = 9, x = plot.left() - keys - 1;
    const QColor white = t.dark ? mix(t.bg, t.text, 0.62) : QColor(Qt::white), black = t.dark ? mix(t.bg, t.text, 0.12) : mix(t.text, t.sheet, 0.25);
    p.fillRect(QRectF(x, plot.top(), keys, plot.height()), white);
    for (int pitch = m_minPitch; pitch <= m_maxPitch; ++pitch) {
        const double y = yForPitch(pitch);
        if (Notation::isSharp(pitch)) p.fillRect(QRectF(x, y + 0.4, keys * 0.64, rowH - 0.8), black);
        else if (pitch % 12 == 0 || pitch % 12 == 5) p.fillRect(QRectF(x, y + rowH - 0.5, keys, 0.8), withAlpha(black, 0.8));
        if (pitch == m_hoverPitch) p.fillRect(QRectF(x, y, keys, rowH), withAlpha(ViewerStyle::current().highlightOr(t.accent), 0.75));
    }
    const QFont small = uiFont(10, QFont::Medium);
    p.setFont(small);
    const double tall = QFontMetricsF(small).height();
    const auto name = [&](int pitch, const QColor& ink) {
        const double y = std::clamp(yForPitch(pitch) + rowH / 2, plot.top() + tall / 2, plot.bottom() - tall / 2);
        p.setPen(ink);
        p.drawText(QRectF(0, y - tall / 2, x - 6, tall), Qt::AlignVCenter | Qt::AlignRight, Notation::noteName(pitch));
    };
    const bool pointed = m_hoverPitch >= m_minPitch && m_hoverPitch <= m_maxPitch;
    for (int pitch = m_minPitch; pitch <= m_maxPitch; ++pitch)
        if (pitch % 12 == 0 && (!pointed || std::abs(pitch - m_hoverPitch) * rowH >= tall)) name(pitch, t.text3);
    if (pointed) name(m_hoverPitch, t.text);
}

void RollView::paintRuler(QPainter& p, const QRectF& plot, double playhead) const {
    const Palette& t = Theme::p();
    const auto& ap = Autoplayer::instance();
    const auto& plan = m_doc->plan();
    const QColor highlight = ViewerStyle::current().highlightOr(t.accent);
    p.fillRect(QRectF(0, 0, width(), kRuler), withAlpha(t.text, t.dark ? 0.025 : 0.03));
    p.fillRect(QRectF(0, kRuler - 1, width(), 1), t.border);
    double minor = 1;
    const double step = timeStep(&minor), until = m_scrollMs + plot.width() * 1000.0 / m_pxPerSec;
    if (minor * m_pxPerSec >= 6)
        for (double s = std::floor(m_scrollMs / 1000 / minor) * minor; s * 1000 <= until; s += minor)
            if (const double x = xForMs(s * 1000); x >= plot.left()) p.fillRect(QRectF(std::round(x), kRuler - 5, 1, 4), withAlpha(t.text, 0.16));
    p.setFont(uiFont(11, QFont::Medium));
    for (double s = std::floor(m_scrollMs / 1000 / step) * step; s * 1000 <= until; s += step) {
        const double x = xForMs(s * 1000);
        if (x < plot.left() - 0.5) continue;
        p.fillRect(QRectF(std::round(x), kRuler - 10, 1, 9), withAlpha(t.text, 0.34));
        const int sec = int(s);
        const double clear = std::abs(playhead - x) < 14 ? playhead + 11 : x + 5;
        p.setPen(t.text2);
        p.drawText(QRectF(clear, 0, 60, kRuler - 3), Qt::AlignVCenter, QStringLiteral("%1:%2").arg(sec / 60).arg(sec % 60, 2, 10, QLatin1Char('0')));
    }
    if (playbackShown() && ap.hasLoop() && ap.loopLast() < plan.notes.size()) {
        const double x0 = std::max(plot.left(), xForMs(plan.notes[ap.loopFirst()].startMs));
        const double x1 = std::min(plot.right(), xForMs(plan.notes[ap.loopLast()].startMs + noteDurationMs(ap.loopLast())));
        const QColor c = ap.loopEnabled() ? selectionColor() : t.text3;
        if (x1 > x0) {
            p.fillRect(QRectF(x0, kRuler - 4, x1 - x0, 3), c);
            p.fillRect(QRectF(x0, kRuler - 10, 2, 9), c);
            p.fillRect(QRectF(x1 - 2, kRuler - 10, 2, 9), c);
        }
    }
    p.setPen(Qt::NoPen);
    for (const Bookmark& b : m_doc->state().state.bookmarks) {
        if (b.index < 0 || b.index >= plan.notes.size()) continue;
        const double x = xForMs(plan.notes[b.index].startMs);
        if (x < plot.left() - 1 || x > plot.right()) continue;
        p.fillRect(QRectF(x, 3, 1.5, kRuler - 4), t.warning);
        p.setBrush(t.warning);
        p.drawPolygon(QPolygonF{QPointF(x + 1, 3), QPointF(x + 11, 3), QPointF(x + 8, 7), QPointF(x + 11, 11), QPointF(x + 1, 11)});
        p.fillRect(QRectF(x, plot.top(), 1, plot.height()), withAlpha(t.warning, 0.30));
    }
    if (playhead >= plot.left() - 1 && playhead <= plot.right() + 1) {
        p.setBrush(highlight);
        const double w = m_scrubbing ? 7 : 6, y = kRuler - 15;
        p.drawPolygon(QPolygonF{QPointF(playhead - w, y), QPointF(playhead + w, y), QPointF(playhead + w, y + 7), QPointF(playhead, kRuler), QPointF(playhead - w, y + 7)});
    }
}

void RollView::paintLabels(QPainter& p, const QRectF& plot) const {
    m_labelHits.clear();
    if (m_labels.isEmpty()) return;
    const Palette& t = Theme::p();
    const auto& plan = m_doc->plan();
    const double top = kRuler + 1, tall = kLabels - 3;
    p.setFont(uiFont(11, QFont::Medium));
    const QFontMetricsF fm(p.font());
    p.save();
    p.setClipRect(QRectF(plot.left(), kRuler, plot.width(), kLabels + plot.height()));
    for (int k = 0; k < m_labels.size(); ++k) {
        const Label& l = m_labels[k];
        if (l.first >= plan.notes.size()) continue;
        const QColor color = sectionColor(l.kind);
        const bool area = l.last > l.first && l.last < plan.notes.size();
        const double x0 = xForMs(plan.notes[l.first].startMs), x1 = area ? xForMs(plan.notes[l.last].startMs + noteDurationMs(l.last)) : x0;
        if (std::max(x1, x0 + 120) < plot.left() || x0 > plot.right()) continue;
        double room = plot.right() - x0;
        if (k + 1 < m_labels.size() && m_labels[k + 1].first < plan.notes.size())
            room = std::max(24.0, xForMs(plan.notes[m_labels[k + 1].first].startMs) - x0 - 3);
        const double from = std::max(plot.left(), x0), wide = area ? std::max(20.0, x1 - from) : 0;
        const QString text = fm.elidedText(l.text, Qt::ElideRight, std::max(14.0, (area ? wide : std::min(room, 220.0)) - 14));
        const QRectF bar(from, top, area ? wide : fm.horizontalAdvance(text) + 14, tall);
        p.setPen(Qt::NoPen);
        p.setBrush(withAlpha(color, l.kind.isEmpty() ? 0.20 : 0.30));
        p.drawRoundedRect(bar, 2, 2);
        p.fillRect(QRectF(x0, top, 2, tall), color);
        p.setPen(t.text);
        p.drawText(bar.adjusted(8, 0, -4, 0), Qt::AlignVCenter | Qt::AlignLeft, text);
        p.fillRect(QRectF(x0, plot.top(), 1, plot.height()), withAlpha(color, 0.32));
        m_labelHits.push_back({bar, k});
    }
    p.restore();
}

void RollView::paintWaits(QPainter& p, const QRectF& plot) const {
    if (!m_showDelays) return;
    const Palette& t = Theme::p();
    const auto& plan = m_doc->plan();
    const QRectF lane(plot.left(), plot.bottom() + 5, plot.width(), waitsHeight());
    p.fillRect(lane, withAlpha(t.text, t.dark ? 0.03 : 0.035));
    p.setFont(uiFont(10, QFont::Medium));
    if (!m_keyboard || !keysLeft()) {
        p.setPen(t.text3);
        p.drawText(QRectF(0, lane.top(), plot.left() - 7, lane.height()), Qt::AlignVCenter | Qt::AlignRight, QStringLiteral("Delay"));
    }
    p.save();
    p.setClipRect(lane);
    const double until = m_scrollMs + plot.width() * 1000.0 / m_pxPerSec;
    auto it = std::lower_bound(plan.notes.begin(), plan.notes.end(), m_scrollMs, [](const Timing::NotePlan& n, double ms) { return n.startMs < ms; });
    for (; it != plan.notes.end() && it->startMs - it->gapMs <= until; ++it) {
        if (it->index == 0) continue;
        const double ratio = it->gapMs / m_medianGap;
        const QColor c = ratio >= 1.6 ? mix(t.warning, t.danger, std::min(1.0, (ratio - 1.6) / 2.4)) : ratio <= 0.55 ? selectionColor() : withAlpha(t.text, 0.34);
        const double x0 = xForMs(it->startMs - it->gapMs), x1 = xForMs(it->startMs);
        const double h = std::max(2.0, lane.height() * std::min(1.0, std::log2(1 + ratio) / 2.32));
        p.fillRect(QRectF(x0 + 0.5, lane.bottom() - h, std::max(1.0, x1 - x0 - 1), h), c);
    }
    p.restore();
}

void RollView::paintGhost(QPainter& p, const QRectF& plot, double rowH) const {
    int pitch = -1;
    if (m_tool != Tool::Add || !toolActive() || !underMouse() || !spotAt(m_pointer, nullptr, &pitch)) return;
    const Palette& t = Theme::p();
    const double w = std::clamp(m_medianGap * 0.85 * m_pxPerSec / 1000.0, 10.0, plot.width() / 3);
    const QRectF r(m_pointer.x(), yForPitch(pitch) + 0.5, w, rowH - 1);
    p.setPen(QPen(withAlpha(t.text, 0.85), 1, Qt::DashLine));
    p.setBrush(withAlpha(t.text, 0.18));
    p.drawRoundedRect(r, 2, 2);
}

QColor RollView::statusColor(int index) const {
    const auto& ap = Autoplayer::instance();
    if (!playbackShown() || !ap.natural()) return {};
    const Palette& t = Theme::p();
    const NaturalMode& nm = Preferences::instance().naturalMode();
    switch (ap.noteStatus(index)) {
    case Autoplayer::NoteStatus::Wrong: return nm.showWrong ? t.danger : QColor();
    case Autoplayer::NoteStatus::Correct: return nm.showDone ? t.success : QColor();
    case Autoplayer::NoteStatus::Assisted: return nm.showAssist ? t.info : QColor();
    case Autoplayer::NoteStatus::Skipped: return nm.showDone ? t.text3 : QColor();
    case Autoplayer::NoteStatus::Pending: break;
    }
    return {};
}

QColor RollView::noteColor(const Notation::Event& e, const QString& keys, int pitch) const {
    const Palette& t = Theme::p();
    const ViewerStyle& style = ViewerStyle::current();
    if (style.coloring == ViewerStyle::ByPitch) return QColor::fromHsvF((pitch % 12) / 12.0, t.dark ? 0.45 : 0.6, t.dark ? 0.95 : 0.75);
    if (style.coloring == ViewerStyle::Single) return style.noteColor.isValid() ? style.noteColor : t.text;
    return syntaxColor(e.run ? Notation::Syntax::CurlyNote : keys.size() > 1 ? Notation::Syntax::SquareNote : Notation::Syntax::Note);
}

void RollView::paintFloating(QPainter& p) const {
    const Palette& t = Theme::p();
    const ViewerStyle& style = ViewerStyle::current();
    const QColor highlight = style.highlightOr(t.accent);
    const auto& ap = Autoplayer::instance();
    const auto& plan = m_doc->plan();
    const QRectF plot = plotRect();
    const double rowH = plot.height() / (m_maxPitch - m_minPitch + 1);
    const bool showPlayback = playbackShown();

    if (style.background.isValid()) p.fillRect(plot.adjusted(-2, -2, 2, 2), style.background);
    for (int pitch = m_minPitch; pitch <= m_maxPitch; ++pitch) {
        const double y = yForPitch(pitch);
        if (Notation::isSharp(pitch)) p.fillRect(QRectF(plot.left(), y, plot.width(), rowH), withAlpha(t.text, t.dark ? 0.018 : 0.025));
        if (pitch % 12 == 0) p.fillRect(QRectF(plot.left(), y + rowH - 0.5, plot.width(), 1), t.border);
    }
    if (m_keyboard)
        PianoKeys::paintVertical(p, keyboardRect(), m_minPitch, m_maxPitch, [this, rowH](int pitch) { return QRectF(0, yForPitch(pitch), 0, rowH); },
                                 showPlayback, keysLeft());
    if (plan.notes.isEmpty()) {
        p.setPen(t.text3);
        p.setFont(uiFont(13));
        p.drawText(plot, Qt::AlignCenter, m_doc->name().isEmpty() ? QStringLiteral("No sheet loaded") : QStringLiteral("No notes to show"));
        return;
    }

    p.setClipRect(plot.adjusted(-2, -2, 2, 2));
    const double visibleMs = plot.width() * 1000.0 / m_pxPerSec;
    for (const Label& l : m_labels) {
        if (l.kind.isEmpty() || l.last <= l.first || l.last >= plan.notes.size()) continue;
        const double x0 = xForMs(plan.notes[l.first].startMs), x1 = xForMs(plan.notes[l.last].startMs + noteDurationMs(l.last));
        p.fillRect(QRectF(x0, plot.top(), x1 - x0, plot.height()), withAlpha(sectionColor(l.kind, true), 0.05));
    }
    if (showPlayback && ap.hasLoop() && ap.loopLast() < plan.notes.size()) {
        const double x0 = xForMs(plan.notes[ap.loopFirst()].startMs);
        const double x1 = xForMs(plan.notes[ap.loopLast()].startMs + noteDurationMs(ap.loopLast()));
        p.fillRect(QRectF(x0, plot.top(), x1 - x0, plot.height()), withAlpha(ap.loopEnabled() ? t.info : t.text3, 0.07));
    }
    const int pos = !showPlayback ? -1 : ap.state() == Autoplayer::State::Finished ? ap.total() : ap.position();
    if (showPlayback && style.trail && pos > 0 && pos <= plan.notes.size()) {
        const double x0 = xForMs(plan.notes[std::max(0, pos - kTrail)].startMs);
        const double x1 = xForMs(pos < plan.notes.size() ? plan.notes[pos].startMs : plan.totalMs);
        if (x1 > x0) {
            QLinearGradient g(x0, 0, x1, 0);
            g.setColorAt(0, withAlpha(highlight, 0.0));
            g.setColorAt(1, withAlpha(highlight, 0.10));
            p.fillRect(QRectF(x0, plot.top(), x1 - x0, plot.height()), g);
        }
    }
    const double heightFactor = style.density == ViewerStyle::Roomy ? 0.62 : style.density == ViewerStyle::Compact ? 1.0 : 0.9;
    const double h = std::max(2.0, rowH * heightFactor - (style.density == ViewerStyle::Compact ? 0 : 1)), radius = std::min(3.0, h / 2);
    auto it = std::lower_bound(plan.notes.begin(), plan.notes.end(), m_scrollMs - m_longestMs,
                               [](const Timing::NotePlan& n, double ms) { return n.startMs < ms; });
    QHash<int, double> keyUp;
    const QBrush hatch(withAlpha(t.text, t.dark ? 0.45 : 0.35), Qt::BDiagPattern);
    for (; it != plan.notes.end() && it->startMs <= m_scrollMs + visibleMs + 50; ++it) {
        const int i = it->index;
        if (i >= m_doc->sheet().events.size()) break;
        const bool played = pos >= 0 && i < pos, current = i == pos, upcoming = pos >= 0 && i > pos && i <= pos + 3;
        const int trailStep = played && style.trail ? pos - i : 0;
        const QColor mark = statusColor(i);
        const Notation::Event& ev = m_doc->sheet().events[i];
        const int dur = noteDurationMs(i);
        for (int s = 0; s < ev.steps.size(); ++s) {
            const QString& keys = ev.steps[s].keys;
            const double stepMs = it->startMs + it->automatic.stepOffsetMs.value(s);
            for (int k = 0; k < keys.size(); ++k) {
                const int pitch = Notation::pitchOf(keys[k]);
                if (pitch < 0) continue;
                const double keyAt = stepMs + it->automatic.keyOffsetMs.value(s).value(k);
                const int keyDur = keyDurationMs(i, s, k, dur);
                const QRectF r(xForMs(keyAt), yForPitch(pitch) + (rowH - h) / 2, std::max(4.0, keyDur * m_pxPerSec / 1000.0 - 1), h);
                QColor fill = noteColor(ev, keys, pitch);
                const QColor playedColor = withAlpha(mix(fill, t.text3, 0.55), 0.55);
                if (played) fill = trailStep > 0 && trailStep <= kTrail ? mix(highlight, playedColor, double(trailStep - 1) / kTrail) : playedColor;
                if (current) fill = highlight;
                if (mark.isValid()) fill = current ? mark : withAlpha(mark, 0.8);
                QColor edge = i == m_hover ? withAlpha(t.text, 0.6) : current ? (mark.isValid() ? mark : highlight) : upcoming ? withAlpha(highlight, 0.7) : QColor();
                if (current) {
                    p.setPen(Qt::NoPen);
                    p.setBrush(withAlpha(mark.isValid() ? mark : highlight, 0.22));
                    p.drawRoundedRect(r.adjusted(-3, -3, 3, 3), 4, 4);
                }
                const double prevUp = keyUp.value(pitch, -1);
                const bool overlaps = prevUp > keyAt + 0.5;
                keyUp[pitch] = std::max(prevUp, keyAt + keyDur);
                if (overlaps && !edge.isValid()) edge = t.warning;
                p.setPen(edge.isValid() ? QPen(edge, 1.2) : Qt::NoPen);
                p.setBrush(fill);
                p.drawRoundedRect(r, radius, radius);
                if (overlaps) {
                    p.setPen(Qt::NoPen);
                    p.setBrush(hatch);
                    p.drawRoundedRect(QRectF(r.left(), r.top(), std::max(3.0, std::min(r.width(), (prevUp - keyAt) * m_pxPerSec / 1000.0)), r.height()), radius, radius);
                }
            }
        }
    }
    if (const double hx = playheadX(); hx >= 0) {
        p.setPen(QPen(withAlpha(highlight, ap.inSession() ? 0.95 : 0.6), 1.5));
        p.drawLine(QPointF(hx, plot.top()), QPointF(hx, plot.bottom()));
    }
}

void RollView::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (m_compact) { paintFloating(p); return; }
    const Palette& t = Theme::p();
    const ViewerStyle& style = ViewerStyle::current();
    const QColor highlight = style.highlightOr(t.accent), chosen = selectionColor();
    const auto& ap = Autoplayer::instance();
    const auto& plan = m_doc->plan();
    const QRectF plot = plotRect();
    const double rowH = plot.height() / (m_maxPitch - m_minPitch + 1);
    const bool showPlayback = playbackShown();

    paintGround(p, plot, rowH);
    paintGutter(p, plot, rowH);
    if (m_keyboard)
        PianoKeys::paintVertical(p, keyboardRect(), m_minPitch, m_maxPitch, [this, rowH](int pitch) { return QRectF(0, yForPitch(pitch), 0, rowH); },
                                 showPlayback, keysLeft());
    if (plan.notes.isEmpty()) {
        paintRuler(p, plot, -1);
        p.setPen(t.text2);
        p.setFont(uiFont(13));
        p.drawText(plot, Qt::AlignCenter, m_doc->name().isEmpty() ? QStringLiteral("No sheet loaded") : QStringLiteral("No notes to show"));
        return;
    }

    p.save();
    p.setClipRect(plot);
    const double visibleMs = plot.width() * 1000.0 / m_pxPerSec;
    for (const Label& l : m_labels) {
        if (l.kind.isEmpty() || l.last <= l.first || l.last >= plan.notes.size()) continue;
        const double x0 = xForMs(plan.notes[l.first].startMs), x1 = xForMs(plan.notes[l.last].startMs + noteDurationMs(l.last));
        p.fillRect(QRectF(x0, plot.top(), x1 - x0, plot.height()), withAlpha(sectionColor(l.kind), 0.06));
    }
    if (showPlayback && ap.hasLoop() && ap.loopLast() < plan.notes.size()) {
        const double x0 = xForMs(plan.notes[ap.loopFirst()].startMs);
        const double x1 = xForMs(plan.notes[ap.loopLast()].startMs + noteDurationMs(ap.loopLast()));
        p.fillRect(QRectF(x0, plot.top(), x1 - x0, plot.height()), withAlpha(ap.loopEnabled() ? chosen : t.text3, 0.09));
        for (double x : {x0, x1}) p.fillRect(QRectF(x, plot.top(), 1, plot.height()), withAlpha(ap.loopEnabled() ? chosen : t.text3, 0.55));
    }
    const int pos = !showPlayback ? -1 : ap.state() == Autoplayer::State::Finished ? ap.total() : ap.position();
    const double hx = playheadX();
    if (hx > plot.left()) p.fillRect(QRectF(plot.left(), plot.top(), hx - plot.left(), plot.height()), withAlpha(t.dark ? QColor(Qt::black) : t.text, t.dark ? 0.26 : 0.035));
    if (showPlayback && style.trail && pos > 0 && pos <= plan.notes.size()) {
        const double x0 = xForMs(plan.notes[std::max(0, pos - kTrail)].startMs);
        const double x1 = xForMs(pos < plan.notes.size() ? plan.notes[pos].startMs : plan.totalMs);
        if (x1 > x0) {
            QLinearGradient g(x0, 0, x1, 0);
            g.setColorAt(0, withAlpha(highlight, 0.0));
            g.setColorAt(1, withAlpha(highlight, 0.06));
            p.fillRect(QRectF(x0, plot.top(), x1 - x0, plot.height()), g);
        }
    }
    const DelayProfile& overrides = ap.automatic() ? m_doc->state().automatic : m_doc->state().manual;
    const double heightFactor = style.density == ViewerStyle::Roomy ? 0.66 : 1.0;
    const double h = std::max(2.5, rowH * heightFactor - (style.density == ViewerStyle::Compact || rowH < 4 ? 0 : 1)), radius = std::min(2.0, h / 3);
    const bool letters = h >= 10.5;
    const QFont letterFont = sheetFont(int(std::clamp(h - 1.5, 9.0, 13.0)));
    const double letterW = letters ? QFontMetricsF(letterFont).horizontalAdvance(QLatin1Char('M')) : 0;
    auto first = std::lower_bound(plan.notes.begin(), plan.notes.end(), m_scrollMs - m_longestMs,
                                  [](const Timing::NotePlan& n, double ms) { return n.startMs < ms; });
    QHash<int, double> keyUp;
    QBrush hatch(withAlpha(t.bg, 0.55), Qt::BDiagPattern);
    const OctaveMarks::Context octave = OctaveMarks::Context::current();
    QVector<std::tuple<QRectF, int, QColor>> octaveMarks;
    for (auto it = first; it != plan.notes.end() && it->startMs <= m_scrollMs + visibleMs + 50; ++it) {
        const int i = it->index;
        if (i >= m_doc->sheet().events.size()) break;
        const bool played = pos >= 0 && i < pos, current = i == pos, upcoming = pos >= 0 && i > pos && i <= pos + 3;
        const int trailStep = played && style.trail ? pos - i : 0;
        const bool selected = m_selection.contains(i), hover = i == m_hover;
        const QColor mark = statusColor(i);
        const Notation::Event& ev = m_doc->sheet().events[i];
        const int dur = noteDurationMs(i);
        for (int s = 0; s < ev.steps.size(); ++s) {
            const QString& keys = ev.steps[s].keys;
            const double stepMs = it->startMs + it->automatic.stepOffsetMs.value(s);
            for (int k = 0; k < keys.size(); ++k) {
                const int pitch = Notation::pitchOf(keys[k]);
                if (pitch < 0) continue;
                const double keyAt = stepMs + it->automatic.keyOffsetMs.value(s).value(k);
                const int keyDur = keyDurationMs(i, s, k, dur);
                const double w = std::max(4.0, keyDur * m_pxPerSec / 1000.0 - 1);
                const QRectF r(xForMs(keyAt), yForPitch(pitch) + (rowH - h) / 2, w, h);
                QColor own = noteColor(ev, keys, pitch);
                if (mark.isValid()) own = mark;
                else if (current) own = highlight;
                const double fade = trailStep > 0 && trailStep <= kTrail ? 1.0 - double(trailStep) / (kTrail + 1) : 0;
                const QColor body = selected ? mix(own, chosen, 0.8) : played && fade > 0 ? mix(own, highlight, fade) : own;
                const double prevUp = keyUp.value(pitch, -1);
                const bool overlaps = prevUp > keyAt + 0.5;
                keyUp[pitch] = std::max(prevUp, keyAt + keyDur);
                if (current) {
                    p.setPen(Qt::NoPen);
                    p.setBrush(withAlpha(own, 0.22));
                    p.drawRoundedRect(r.adjusted(-3.5, -3.5, 3.5, 3.5), radius + 2.5, radius + 2.5);
                }
                if (selected && m_pulseT > 0.01 && m_pulsed.contains(i)) {
                    const double grow = 2 + 4 * m_pulseT;
                    p.setPen(Qt::NoPen);
                    p.setBrush(withAlpha(chosen, 0.35 * m_pulseT));
                    p.drawRoundedRect(r.adjusted(-grow, -grow, grow, grow), radius + grow, radius + grow);
                }
                if (played && !current) {
                    p.setPen(QPen(withAlpha(body, 0.42 + 0.4 * fade), 1));
                    p.setBrush(withAlpha(body, (selected ? 0.42 : 0.13) + 0.5 * fade));
                    p.drawRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
                } else {
                    p.setPen(Qt::NoPen);
                    p.setBrush(body);
                    p.drawRoundedRect(r, radius, radius);
                    if (w >= 9 && h >= 5) p.fillRect(QRectF(r.right() - 1.5, r.top() + 1, 1.5, h - 2), withAlpha(t.bg, 0.28));
                }
                if (overlaps) {
                    const double overlapW = std::min(r.width(), (prevUp - keyAt) * m_pxPerSec / 1000.0);
                    p.setPen(Qt::NoPen);
                    p.setBrush(hatch);
                    p.drawRect(QRectF(r.left(), r.top(), std::max(3.0, overlapW), r.height()));
                }
                QColor ring = selected ? mix(chosen, t.text, 0.45) : hover ? withAlpha(t.text, 0.75) : overlaps ? t.warning : upcoming ? withAlpha(highlight, 0.42) : QColor();
                if (ring.isValid()) {
                    const double out = selected || hover ? 2.0 : 1.5;
                    p.setPen(QPen(ring, selected ? 1.6 : 1.0));
                    p.setBrush(Qt::NoBrush);
                    p.drawRoundedRect(r.adjusted(-out, -out, out, out), radius + 1.5, radius + 1.5);
                }
                if (letters && w >= letterW + 6) {
                    const bool filled = !played || current;
                    p.setFont(letterFont);
                    p.setPen(filled ? readableOn(body) : withAlpha(mix(body, t.text, 0.4), 0.75));
                    p.drawText(r.adjusted(3, -1, 0, 0), Qt::AlignVCenter | Qt::AlignLeft, QString(keys[k]));
                }
                if (const int o = OctaveMarks::offset(ev.steps[s], k, octave)) octaveMarks.push_back({r, o, played ? withAlpha(body, 0.6) : body});
                if (m_editing && selected && w > 12) {
                    const QColor grip = withAlpha(readableOn(body), 0.7);
                    p.fillRect(QRectF(r.right() - 3, r.top() + 1.5, 1, h - 3), grip);
                    p.fillRect(QRectF(r.right() - 5, r.top() + 1.5, 1, h - 3), grip);
                }
            }
        }
        if (overrides.notes.contains(it->id)) {
            const QRectF b = noteRect(i);
            p.setPen(Qt::NoPen);
            p.setBrush(t.warning);
            p.drawPolygon(QPolygonF{QPointF(b.left() + 2, b.top() - 5), QPointF(b.left() + 9, b.top() - 5), QPointF(b.left() + 5.5, b.top() - 1)});
        }
    }
    for (const auto& [r, o, ink] : octaveMarks) {
        const double px = std::clamp(rowH * 1.1, 12.0, 18.0);
        OctaveMarks::superscript(p, r.right() + 1, r.center().y() + px * 0.42, o, px, ink);
    }
    paintGhost(p, plot, rowH);
    const double dragDx = m_drag == Drag::Move ? m_dragMs * m_pxPerSec / 1000.0 : 0;
    if (m_drag == Drag::Move || m_drag == Drag::Resize) {
        p.setPen(QPen(mix(chosen, t.text, 0.45), 1.4, Qt::DashLine));
        p.setBrush(withAlpha(chosen, 0.16));
        if (m_drag == Drag::Move) {
            const double dy = -m_dragPitch * rowH;
            for (int i : m_selection) {
                const QRectF r = noteRect(i);
                if (!r.isEmpty()) p.drawRoundedRect(r.translated(dragDx, dy), 2, 2);
            }
        } else if (m_dragNote >= 0) {
            const QRectF r = noteRect(m_dragNote);
            p.drawRoundedRect(QRectF(r.left(), r.top(), std::max(6.0, r.width() + m_dragMs * m_pxPerSec / 1000.0), r.height()), 2, 2);
        }
        if (m_drag == Drag::Move && m_dragNote >= 0) {
            const double gx = xForMs(plan.notes[m_dragNote].startMs) + dragDx;
            p.setPen(QPen(withAlpha(chosen, 0.7), 1, Qt::DotLine));
            p.drawLine(QPointF(gx, plot.top()), QPointF(gx, plot.bottom()));
        }
    }
    if (m_drag == Drag::Reorder && m_reorderBefore >= 0) {
        const auto& notes = plan.notes;
        const double ms = m_reorderBefore < notes.size() ? notes[m_reorderBefore].startMs - 1
                        : notes.isEmpty() ? 0 : notes.last().startMs + noteDurationMs(int(notes.size()) - 1) + 1;
        p.fillRect(QRectF(xForMs(ms) - 1, plot.top(), 2, plot.height()), chosen);
        p.setPen(Qt::NoPen);
        p.setBrush(withAlpha(chosen, 0.14));
        for (int i : m_selection) {
            const QRectF r = noteRect(i);
            if (!r.isEmpty()) p.drawRoundedRect(r.adjusted(-2, -2, 2, 2), 3, 3);
        }
    }
    if (hx >= 0) {
        const double wide = m_scrubbing || ap.inSession() ? 2.0 : 1.5;
        p.fillRect(QRectF(hx - wide / 2, plot.top(), wide, plot.height()), withAlpha(highlight, ap.inSession() || m_scrubbing ? 1.0 : 0.75));
    }
    if (m_rubber) {
        p.setPen(QPen(withAlpha(chosen, 0.9), 1));
        p.setBrush(withAlpha(chosen, 0.12));
        p.drawRect(QRectF(m_rubberFrom, m_rubberTo).normalized());
    }
    p.restore();
    paintWaits(p, plot);
    paintRuler(p, plot, hx);
    paintLabels(p, plot);
}

void RollView::mousePressEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return;
    setFocus(Qt::MouseFocusReason);
    m_reorderPending = false;
    for (const auto& hit : m_labelHits) {
        if (!hit.first.contains(e->position())) continue;
        const Label& l = m_labels.value(hit.second);
        emit labelClicked(l.first, l.last);
        if (m_editing && !m_compact) {
            m_drag = Drag::Pending;
            m_reorderPending = true;
            m_dragNote = l.first;
            m_dragFrom = e->position();
            m_resizeGrip = false;
            m_selectOnRelease = false;
        }
        return;
    }
    m_drag = Drag::None;
    m_selectOnRelease = false;
    if (playbackShown() && !m_compact && (nearPlayhead(e->position()) || e->position().y() < kRuler - 1)) {
        m_scrubbing = true;
        scrubTo(e->position().x());
        update();
        return;
    }
    const int i = noteAt(e->position());
    m_pressedOnNote = i >= 0;
    if (toolActive() && plotRect().contains(e->position())) {
        if (m_tool == Tool::Add) {
            emit toolUsed(Tool::Add, -1, e->position());
            return;
        }
        if (i >= 0) {
            if (!m_selection.contains(i)) setSelection({i}, i, false);
            else if (m_primary != i) setSelection(m_selection, i, false);
            emit toolUsed(m_tool, i, e->position());
            return;
        }
    }
    if (i < 0) {
        if (m_compact) return;
        m_rubber = true;
        m_rubberFrom = m_rubberTo = e->position();
        if (!(e->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier))) setSelection({}, -1, false);
        return;
    }
    if (m_clickJumps) { Autoplayer::instance().seek(i); return; }
    if (!(e->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier))) {
        m_drag = Drag::Pending;
        m_dragNote = i;
        m_dragFrom = e->position();
        m_dragMs = 0;
        m_dragPitch = 0;
        m_resizeGrip = nearRightEdge(i, e->position());
        if (m_editing && m_selection.contains(i) && (e->modifiers() & Qt::AltModifier)) {
            m_reorderPending = true;
            m_resizeGrip = false;
        }
        if (m_editing && m_selection.contains(i)) {
            m_selectOnRelease = m_selection.size() > 1;
            m_anchor = i;
            if (m_primary != i) setSelection(m_selection, i, false);
            return;
        }
    }
    QSet<int> sel = m_selection;
    if (e->modifiers() & Qt::ControlModifier) {
        if (sel.contains(i)) sel.remove(i); else sel.insert(i);
        m_anchor = i;
    } else if ((e->modifiers() & Qt::ShiftModifier) && m_anchor >= 0) {
        for (int k = std::min(m_anchor, i); k <= std::max(m_anchor, i); ++k) sel.insert(k);
    } else {
        sel = {i};
        m_anchor = i;
    }
    setSelection(sel, i, false);
    if (m_clickNavigates && !m_editing && !(e->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier))) emit jumpRequested(i);
}

void RollView::mouseMoveEvent(QMouseEvent* e) {
    if (m_scrubbing && (e->buttons() & Qt::LeftButton)) {
        scrubTo(e->position().x());
        const auto& plan = m_doc->plan();
        const int pos = Autoplayer::instance().position();
        if (pos < plan.notes.size())
            showTip(this, e->globalPosition().toPoint(), QStringLiteral("Note %1 · %2").arg(pos + 1).arg(plan.notes[pos].display));
        update();
        return;
    }
    if (m_drag != Drag::None && (e->buttons() & Qt::LeftButton)) {
        const double dx = e->position().x() - m_dragFrom.x(), dy = e->position().y() - m_dragFrom.y();
        if (m_drag == Drag::Pending && std::max(std::abs(dx), std::abs(dy)) >= 4) {
            if (!m_editing) { m_drag = Drag::None; emit editBlocked(); return; }
            m_drag = m_reorderPending ? Drag::Reorder : m_resizeGrip ? Drag::Resize : Drag::Move;
        }
        if (m_drag == Drag::Pending) return;
        if (m_drag == Drag::Reorder) {
            m_reorderBefore = reorderTarget(e->position().x());
            setCursor(Qt::ClosedHandCursor);
            const QList<int> sel = [this] { QList<int> l(m_selection.begin(), m_selection.end()); std::sort(l.begin(), l.end()); return l; }();
            const bool inside = !sel.isEmpty() && m_reorderBefore >= sel.first() && m_reorderBefore <= sel.last() + 1;
            const int total = int(m_doc->plan().notes.size());
            showTip(this, e->globalPosition().toPoint(),
                    inside ? QStringLiteral("Drop elsewhere to move %1").arg(sel.size() == 1 ? "the note" : "these notes")
                    : m_reorderBefore >= total ? QStringLiteral("Move to the end")
                                               : QStringLiteral("Move before note %1").arg(m_reorderBefore + 1));
            update();
            return;
        }
        const QRectF plot = plotRect();
        const double rowH = plot.height() / (m_maxPitch - m_minPitch + 1);
        m_dragMs = (m_drag == Drag::Move && !m_timeEditable) ? 0 : dx * 1000.0 / m_pxPerSec;
        m_dragPitch = m_drag == Drag::Move ? int(std::lround(-dy / rowH)) : 0;
        setCursor(m_drag == Drag::Resize ? Qt::SizeHorCursor : Qt::ClosedHandCursor);
        const int ms = int(std::lround(m_dragMs));
        QString tip;
        if (m_drag == Drag::Move) {
            QStringList parts;
            if (ms) parts << QStringLiteral("%1%2 ms").arg(ms >= 0 ? "+" : "").arg(ms);
            if (m_dragPitch) parts << QStringLiteral("%1%2 semitone%3").arg(m_dragPitch > 0 ? "+" : "").arg(m_dragPitch).arg(std::abs(m_dragPitch) == 1 ? "" : "s");
            tip = parts.isEmpty() ? QStringLiteral("No change") : parts.join(QStringLiteral(" · "));
        } else {
            tip = QStringLiteral("Length %1 ms").arg(std::max(5, noteDurationMs(m_dragNote) + ms));
        }
        showTip(this, e->globalPosition().toPoint(), tip);
        update();
        return;
    }
    if (m_rubber) {
        m_rubberTo = e->position();
        update();
        return;
    }
    const int i = noteAt(e->position());
    pointAt(e->position());
    if (toolActive() && plotRect().contains(e->position())) setCursor(toolCursor(m_tool));
    else
    setCursor(nearPlayhead(e->position()) || (playbackShown() && !m_compact && e->position().y() < kRuler - 1) ? Qt::SizeHorCursor
              : nearRightEdge(i, e->position()) ? Qt::SizeHorCursor
              : i >= 0 ? (m_editing && m_selection.contains(i) ? Qt::OpenHandCursor : Qt::PointingHandCursor)
                       : Qt::ArrowCursor);
    if (i != m_hover) {
        m_hover = i;
        update();
        if (i >= 0) {
            const auto& n = m_doc->plan().notes[i];
            const QString action = m_clickJumps ? QStringLiteral("Click to play from here")
                                 : m_editing ? QStringLiteral("Drag to move (up/down changes the pitch) · Alt-drag to change its place · drag its end to change its length")
                                 : m_clickNavigates ? QStringLiteral("Click to play from here")
                                                    : QStringLiteral("Double-click to play from here");
            showTip(this, e->globalPosition().toPoint(),
                    QStringLiteral("Note %1 · %2\n%3 · %4 ms before it\n%5").arg(i + 1).arg(n.display)
                        .arg(QStringLiteral("%1:%2.%3").arg(n.startMs / 60000).arg((n.startMs / 1000) % 60, 2, 10, QLatin1Char('0'))
                                 .arg((n.startMs % 1000) / 10, 2, 10, QLatin1Char('0')))
                        .arg(n.gapMs).arg(action));
        } else {
            QToolTip::hideText();
        }
    }
}

void RollView::mouseReleaseEvent(QMouseEvent*) {
    if (m_scrubbing) {
        m_scrubbing = false;
        update();
        return;
    }
    if (m_drag == Drag::Reorder) {
        m_drag = Drag::None;
        m_reorderPending = false;
        const int before = m_reorderBefore;
        m_reorderBefore = -1;
        setCursor(Qt::ArrowCursor);
        update();
        QList<int> sel(m_selection.begin(), m_selection.end());
        std::sort(sel.begin(), sel.end());
        if (!sel.isEmpty() && before >= 0 && (before < sel.first() || before > sel.last() + 1)) emit reorderRequested(before);
        return;
    }
    m_reorderPending = false;
    if (m_drag != Drag::None) {
        const Drag drag = m_drag;
        m_drag = Drag::None;
        const int ms = int(std::lround(m_dragMs)), pitch = m_dragPitch;
        m_dragMs = 0;
        m_dragPitch = 0;
        setCursor(Qt::ArrowCursor);
        update();
        if (drag == Drag::Move && (ms != 0 || pitch != 0)) { emit moveRequested(ms, pitch); return; }
        if (drag == Drag::Resize && ms != 0 && m_dragNote >= 0) {
            emit resizeRequested(m_dragNote, std::max(5, noteDurationMs(m_dragNote) + ms));
            return;
        }
        if (drag == Drag::Pending && m_selectOnRelease) setSelection({m_dragNote}, m_dragNote, false);
        return;
    }
    if (!m_rubber) return;
    m_rubber = false;
    const QRectF band = QRectF(m_rubberFrom, m_rubberTo).normalized();
    if (band.width() < 4 && band.height() < 4) { update(); return; }
    QSet<int> sel = m_selection;
    for (const auto& n : m_doc->plan().notes) if (noteRect(n.index).intersects(band)) sel.insert(n.index);
    setSelection(sel, -1, false);
}

void RollView::mouseDoubleClickEvent(QMouseEvent* e) {
    if (toolActive()) { mousePressEvent(e); return; }
    const int i = noteAt(e->position());
    if (i >= 0) emit jumpRequested(i);
}

void RollView::wheelEvent(QWheelEvent* e) {
    const double dy = e->angleDelta().y() ? e->angleDelta().y() : e->angleDelta().x();
    if (e->modifiers() & Qt::ControlModifier) {
        setZoom(m_pxPerSec * std::pow(1.0015, dy), e->position().x());
    } else {
        m_scrollMs = std::max(0.0, m_scrollMs - dy * 1000.0 / m_pxPerSec * 0.6);
        updateScrollBar();
        update();
    }
    e->accept();
}

void RollView::keyPressEvent(QKeyEvent* e) {
    const int total = count();
    if (!total) return QWidget::keyPressEvent(e);
    const int cur = m_primary >= 0 ? m_primary : (playbackShown() ? std::min(Autoplayer::instance().position(), total - 1) : 0);
    switch (e->key()) {
    case Qt::Key_Right: setSelection({std::min(total - 1, cur + 1)}, std::min(total - 1, cur + 1)); break;
    case Qt::Key_Left: setSelection({std::max(0, cur - 1)}, std::max(0, cur - 1)); break;
    case Qt::Key_Up:
    case Qt::Key_Down:
        if (!m_editing || m_selection.isEmpty()) { QWidget::keyPressEvent(e); return; }
        emit moveRequested(0, (e->key() == Qt::Key_Up ? 1 : -1) * (e->modifiers() & Qt::ShiftModifier ? 12 : 1));
        break;
    case Qt::Key_Return:
    case Qt::Key_Enter: if (m_primary >= 0) emit jumpRequested(m_primary); break;
    case Qt::Key_A:
        if (!(e->modifiers() & Qt::ControlModifier)) { QWidget::keyPressEvent(e); return; }
        selectAll();
        break;
    case Qt::Key_Escape:
        if (m_tool != Tool::Select) { setTool(Tool::Select); break; }
        if (m_drag == Drag::Move || m_drag == Drag::Resize || m_drag == Drag::Reorder) {
            m_drag = Drag::None; m_dragMs = 0; m_dragPitch = 0; m_reorderPending = false; m_reorderBefore = -1; update(); break;
        }
        setSelection({}, -1, false);
        break;
    case Qt::Key_Delete:
    case Qt::Key_Backspace:
        if (m_compact || !m_editing || m_selection.isEmpty()) { QWidget::keyPressEvent(e); return; }
        emit deleteRequested();
        break;
    case Qt::Key_Insert:
        if (m_compact || !m_editing) { QWidget::keyPressEvent(e); return; }
        emit insertRequested();
        break;
    case Qt::Key_Plus:
    case Qt::Key_Equal: zoomBy(1.25); break;
    case Qt::Key_Minus: zoomBy(0.8); break;
    default: QWidget::keyPressEvent(e); return;
    }
    e->accept();
}

void RollView::pointAt(const QPointF& at) {
    m_pointer = at;
    int pitch = -1;
    if (!spotAt(at, nullptr, &pitch)) pitch = -1;
    if (pitch == m_hoverPitch && !(toolActive() && m_tool == Tool::Add)) return;
    m_hoverPitch = pitch;
    update();
}

void RollView::leaveEvent(QEvent*) {
    m_hover = -1;
    m_hoverPitch = -1;
    setCursor(Qt::ArrowCursor);
    update();
}

void RollView::contextMenuEvent(QContextMenuEvent* e) {
    const int i = noteAt(e->pos());
    if (i >= 0 && !m_selection.contains(i)) setSelection({i}, i, false);
    emit contextMenuRequested(i, e->globalPos());
}
