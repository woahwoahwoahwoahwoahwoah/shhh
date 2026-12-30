#include "HumanizePicture.h"
#include "ViewerStyle.h"
#include "core/Autoplayer.h"
#include "core/Bus.h"
#include "ui/Pacer.h"
#include "ui/SheetEditor.h"
#include "ui/SyntaxColors.h"
#include "ui/Theme.h"
#include "ui/components/Controls.h"

#include <QFontMetricsF>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <algorithm>
#include <cmath>
#include <numeric>

namespace {
constexpr double kRuler = 24, kGutter = 58, kBar = 12;
constexpr double kMostZoom = 2400;

QString clock(qint64 us, bool exact) {
    const qint64 ms = us / 1000;
    const QString s = QStringLiteral("%1:%2").arg(ms / 60000).arg(ms / 1000 % 60, 2, 10, QLatin1Char('0'));
    return exact ? s + QStringLiteral(".%1").arg(ms % 1000, 3, 10, QLatin1Char('0')) : s;
}

QString keyName(int pitch) {
    static const char* names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    return QLatin1String(names[pitch % 12]) + QString::number(pitch / 12 - 1);
}

QString apart(qint64 us, const char* less, const char* more) {
    const qint64 ms = std::llround(double(us) / 1000.0);
    return ms == 0 ? QStringLiteral("as before") : QStringLiteral("%1 ms %2").arg(std::abs(ms)).arg(QLatin1String(ms < 0 ? less : more));
}

double loudness(int velocity) { return 0.34 + 0.66 * std::pow(velocity / 127.0, 0.8); }
}

void HumanizePicture::Layer::take(const Humanize::Score& s) {
    notes = s.notes;
    pedal = s.pedal;
    order.resize(notes.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [this](int a, int b) { return notes[a].start < notes[b].start; });
    reach.resize(order.size());
    qint64 furthest = 0;
    for (qsizetype i = 0; i < order.size(); ++i) reach[i] = furthest = std::max(furthest, notes[order[i]].end());
}

template <class Do> void HumanizePicture::Layer::each(double fromUs, double toUs, Do what) const {
    for (qsizetype i = std::lower_bound(reach.cbegin(), reach.cend(), qint64(std::max(0.0, fromUs))) - reach.cbegin(); i < order.size(); ++i) {
        const Humanize::Note& n = notes[order[i]];
        if (double(n.start) > toUs) return;
        if (double(n.end()) >= fromUs) what(order[i], n);
    }
}

template <class Do> void HumanizePicture::eachNow(Do what) const {
    const bool between = m_blend > 0 && m_blend < 1;
    const double slack = 30000 + (between ? m_slackUs : 0), from = m_scrollMs * 1000 - slack, to = (m_scrollMs + visibleMs()) * 1000 + slack;
    if (between) shown().each(from, to, [&](int i, const Humanize::Note&) { what(i, now(i)); });
    else shown().each(from, to, what);
}

HumanizePicture::HumanizePicture(QWidget* parent) : QWidget(parent) {
    setObjectName("humanizePicture");
    setAccessibleName("Notes, velocity and pedal, before and after");
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumHeight(160);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    showFocus(this);
    m_blending = new Tween(this, [this](double v) { m_blend = v; touch(); }, 420);
    m_ghosting = new Tween(this, [this](double v) { m_ghost = v; touch(); }, 200);
    m_bar = new QScrollBar(Qt::Horizontal, this);
    connect(m_bar, &QScrollBar::valueChanged, this, [this](int v) {
        m_scrollMs = v;
        touch();
        emit viewChanged();
    });
    connect(&Theme::instance(), &Theme::changed, this, &HumanizePicture::touch);
    connect(&SyntaxColors::instance(), &SyntaxColors::changed, this, &HumanizePicture::touch);
    connect(&Bus::instance(), &Bus::viewerStyleChanged, this, &HumanizePicture::touch);
    Pacer::onNotes(this, [this] { if (isVisible()) follow(); }, 33);
    connect(&Autoplayer::instance(), &Autoplayer::stateChanged, this, qOverload<>(&QWidget::update));
}

void HumanizePicture::touch() {
    m_stale = true;
    update();
}

void HumanizePicture::setMusic(const Humanize::Score& before, const Humanize::Score& after, bool humanized, bool sameSheet) {
    const bool was = m_humanized;
    m_humanized = humanized && before.notes.size() == after.notes.size();
    m_after.take(after);
    if (m_humanized) m_before.take(before);
    else m_before = m_after;
    m_kinds.resize(m_after.notes.size());
    m_first.fill(-1, after.steps.size());
    m_lengthUs = 0;
    m_slackUs = 0;
    int low = 127, high = 0;
    for (qsizetype i = 0; i < m_after.notes.size(); ++i) {
        const Humanize::Note &a = m_before.notes[i], &b = m_after.notes[i];
        const QVector<int>& steps = after.steps[b.event];
        m_kinds[i] = quint8(steps.size() > 1 ? Notation::Syntax::CurlyNote : steps.value(0) > 1 ? Notation::Syntax::SquareNote : Notation::Syntax::Note);
        if (m_first[b.event] < 0) m_first[b.event] = int(i);
        low = std::min(low, b.pitch);
        high = std::max(high, b.pitch);
        m_lengthUs = std::max({m_lengthUs, a.end(), b.end()});
        m_slackUs = std::max({m_slackUs, std::abs(double(b.start - a.start)), std::abs(double(b.end() - a.end()))});
    }
    for (const Layer* l : {&m_before, &m_after})
        if (!l->pedal.isEmpty()) m_lengthUs = std::max(m_lengthUs, l->pedal.last());
    if (high < low) { low = 60; high = 72; }
    while (high - low < 22) { low = std::max(0, low - 1); high = std::min(127, high + 1); }
    m_low = std::max(0, low - 2);
    m_high = std::min(127, high + 2);
    if (!sameSheet) {
        m_scrollMs = 0;
        m_picked = -1;
    }
    m_hover = -1;
    if (m_picked >= m_after.notes.size()) m_picked = -1;
    m_blending->stop();
    m_ghosting->stop();
    const double to = m_humanized && m_shows != Shows::Original ? 1 : 0;
    m_ghost = m_humanized && m_shows == Shows::Compare ? 1 : 0;
    if (sameSheet && m_humanized && to > 0 && isVisible() && Theme::motion()) {
        m_blend = was ? m_blend : 0;
        m_blending->to(was ? 0.35 : 0, to);
    } else m_blend = to;
    updateScrollBar();
    touch();
    emit viewChanged();
}

void HumanizePicture::setShows(Shows shows, bool animate) {
    if (shows == m_shows) return;
    m_shows = shows;
    const double blend = m_humanized && shows != Shows::Original ? 1 : 0, ghost = m_humanized && shows == Shows::Compare ? 1 : 0;
    m_blending->stop();
    m_ghosting->stop();
    if (animate && isVisible() && Theme::motion()) {
        if (blend != m_blend) m_blending->to(m_blend, blend, 260);
        if (ghost != m_ghost) m_ghosting->to(m_ghost, ghost);
    } else {
        m_blend = blend;
        m_ghost = ghost;
    }
    touch();
}

Humanize::Note HumanizePicture::now(int i) const {
    if (m_blend <= 0) return m_before.notes[i];
    if (m_blend >= 1) return m_after.notes[i];
    const Humanize::Note& a = m_before.notes[i];
    Humanize::Note n = m_after.notes[i];
    const auto between = [this](double from, double to) { return from + (to - from) * m_blend; };
    n.start = std::llround(between(double(a.start), double(n.start)));
    n.length = std::llround(between(double(a.length), double(n.length)));
    n.velocity = int(std::lround(between(a.velocity, n.velocity)));
    return n;
}

QRectF HumanizePicture::pedalRect() const {
    const double tall = height() < 300 ? 24 : 32;
    return {kGutter, height() - kBar - tall, std::max(1.0, width() - kGutter - 10), tall};
}

QRectF HumanizePicture::velocityRect() const {
    const QRectF pedal = pedalRect();
    const double tall = std::clamp(height() * 0.17, 34.0, 84.0);
    return {pedal.left(), pedal.top() - tall, pedal.width(), tall};
}

QRectF HumanizePicture::plotRect() const {
    const QRectF lane = velocityRect();
    return {lane.left(), kRuler, lane.width(), std::max(40.0, lane.top() - kRuler - 6)};
}

double HumanizePicture::rowHeight() const { return plotRect().height() / (m_high - m_low + 1); }
double HumanizePicture::xFor(double us) const { return kGutter + (us / 1000.0 - m_scrollMs) * m_pxPerSec / 1000.0; }
double HumanizePicture::visibleMs() const { return plotRect().width() * 1000.0 / m_pxPerSec; }
double HumanizePicture::leastZoom() const { return std::min(8.0, plotRect().width() * 1e6 / double(std::max<qint64>(1000000, m_lengthUs))); }

QRectF HumanizePicture::rectFor(const Humanize::Note& n) const {
    const double row = rowHeight(), tall = std::max(2.5, row - (row < 5 ? 0 : 1.2)), x = xFor(double(n.start));
    return {x, plotRect().top() + (m_high - n.pitch) * row + (row - tall) / 2, std::max(3.0, xFor(double(n.end())) - x - 1), tall};
}

QRectF HumanizePicture::noteRect(int i) const { return i >= 0 && i < m_after.notes.size() ? rectFor(now(i)) : QRectF(); }

QColor HumanizePicture::colorOf(int i, int pitch) const {
    const Palette& t = Theme::p();
    const ViewerStyle& style = ViewerStyle::current();
    if (style.coloring == ViewerStyle::ByPitch) return QColor::fromHsvF((pitch % 12) / 12.0f, t.dark ? 0.45f : 0.6f, t.dark ? 0.95f : 0.75f);
    if (style.coloring == ViewerStyle::Single) return style.noteColor.isValid() ? style.noteColor : t.text;
    return syntaxColor(Notation::Syntax(m_kinds[i]));
}

double HumanizePicture::timeStep() const {
    const double z = m_pxPerSec;
    return z >= 600 ? 0.25 : z >= 260 ? 0.5 : z >= 130 ? 1 : z >= 55 ? 2 : z >= 24 ? 5 : z >= 8 ? 15 : z >= 3 ? 60 : 120;
}

void HumanizePicture::updateScrollBar() {
    const double visible = visibleMs();
    const int most = int(std::max(0.0, std::ceil(double(m_lengthUs) / 1000.0 + visible * 0.04 - visible)));
    m_scrollMs = std::clamp(m_scrollMs, 0.0, double(most));
    const bool blocked = m_bar->blockSignals(true);
    m_bar->setRange(0, most);
    m_bar->setPageStep(int(visible));
    m_bar->setSingleStep(int(std::max(10.0, visible / 20)));
    m_bar->setValue(int(m_scrollMs));
    m_bar->blockSignals(blocked);
    m_bar->setVisible(most > 0);
}

void HumanizePicture::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    m_bar->setGeometry(int(kGutter), height() - int(kBar), std::max(1, width() - int(kGutter) - 10), int(kBar));
    if (m_pxPerSec < leastZoom()) m_pxPerSec = leastZoom();
    updateScrollBar();
    touch();
    emit viewChanged();
}

void HumanizePicture::setZoom(double pxPerSec, double anchorX) {
    pxPerSec = std::clamp(pxPerSec, leastZoom(), kMostZoom);
    if (std::abs(pxPerSec - m_pxPerSec) < 1e-6) return;
    const QRectF plot = plotRect();
    if (anchorX < 0) anchorX = m_picked >= 0 && plot.contains(noteRect(m_picked).center()) ? noteRect(m_picked).left() : plot.center().x();
    const double at = m_scrollMs + (anchorX - plot.left()) * 1000.0 / m_pxPerSec;
    m_pxPerSec = pxPerSec;
    m_scrollMs = at - (anchorX - plot.left()) * 1000.0 / m_pxPerSec;
    updateScrollBar();
    touch();
    emit viewChanged();
}

void HumanizePicture::showAll() {
    m_scrollMs = 0;
    m_pxPerSec = std::min(kMostZoom, plotRect().width() * 0.96 * 1e6 / double(std::max<qint64>(1000000, m_lengthUs)));
    updateScrollBar();
    touch();
    emit viewChanged();
}

bool HumanizePicture::allShown() const { return m_bar->maximum() == 0; }

void HumanizePicture::showTime(double ms) {
    const double visible = visibleMs();
    if (ms >= m_scrollMs + visible * 0.02 && ms <= m_scrollMs + visible * 0.9) return;
    m_scrollMs = ms - visible * 0.15;
    updateScrollBar();
    touch();
    emit viewChanged();
}

double HumanizePicture::playheadX() const {
    const auto& ap = Autoplayer::instance();
    if (!ap.inSession() || m_first.isEmpty() || ap.total() != m_first.size()) return -1;
    const int note = m_first.value(std::clamp(ap.position(), 0, int(m_first.size()) - 1), -1);
    return note < 0 ? -1 : xFor(double(now(note).start));
}

void HumanizePicture::follow() {
    const auto& ap = Autoplayer::instance();
    if (ap.active() && !m_dragging && ap.total() == m_first.size()) {
        const int note = m_first.value(std::min(ap.position(), int(m_first.size()) - 1), -1);
        if (note >= 0) showTime(double(now(note).start) / 1000.0);
    }
    update();
}

void HumanizePicture::render() {
    const qreal dpr = devicePixelRatioF();
    const QSize pixels = (QSizeF(size()) * dpr).toSize();
    if (m_still.size() != pixels) m_still = QPixmap(pixels);
    m_still.setDevicePixelRatio(dpr);
    m_still.fill(Qt::transparent);
    m_stale = false;
    QPainter p(&m_still);
    p.setRenderHint(QPainter::Antialiasing);
    paintGround(p);
    paintNotes(p);
    paintVelocity(p);
    paintPedal(p);
}

void HumanizePicture::paintGround(QPainter& p) const {
    const Palette& t = Theme::p();
    const QRectF plot = plotRect(), lane = velocityRect(), pedal = pedalRect();
    const double row = rowHeight(), step = timeStep(), until = (m_scrollMs + visibleMs()) / 1000.0;
    const auto faint = [&](double a) { return withAlpha(t.text, t.dark ? a : a * 1.3); };
    p.setFont(uiFont(11));
    const double tall = QFontMetricsF(p.font()).height();
    for (int pitch = m_low; pitch <= m_high; ++pitch) {
        if (pitch % 12) continue;
        const double y = plot.top() + (m_high - pitch + 1) * row;
        p.fillRect(QRectF(plot.left(), std::round(y), plot.width(), 1), faint(0.09));
        p.setPen(t.text3);
        p.drawText(QRectF(0, std::min(y - row / 2, plot.bottom() - tall / 2) - tall / 2, kGutter - 12, tall), Qt::AlignRight | Qt::AlignVCenter, keyName(pitch));
    }
    for (double s = std::floor(m_scrollMs / 1000.0 / step * 2) * step / 2; s <= until; s += step / 2) {
        const double x = std::round(xFor(s * 1e6));
        if (x < plot.left()) continue;
        const bool whole = std::abs(std::remainder(s, step)) < 1e-6;
        p.fillRect(QRectF(x, plot.top(), 1, pedal.bottom() - plot.top()), faint(whole ? 0.075 : 0.035));
        if (!whole) continue;
        const qint64 us = std::llround(s * 1e6);
        const QString time = clock(us, step < 1);
        if (x + 5 + p.fontMetrics().horizontalAdvance(time) > width() - 4) continue;
        p.setPen(t.text3);
        p.drawText(QRectF(x + 5, 0, 70, kRuler), Qt::AlignLeft | Qt::AlignVCenter, time);
    }
    for (const double y : {lane.top(), pedal.top()}) p.fillRect(QRectF(0, std::round(y), width(), 1), faint(0.09));
    p.setPen(t.text3);
    p.drawText(QRectF(10, lane.top() + 6, kGutter, tall), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("Velocity"));
    p.drawText(QRectF(10, pedal.top(), kGutter, pedal.height()), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("Pedal"));
}

void HumanizePicture::paintNotes(QPainter& p) const {
    const QRectF plot = plotRect();
    p.save();
    p.setClipRect(plot.adjusted(0, -2, 0, 4));
    QVector<double> covered(m_high - m_low + 1, -1e9);
    const auto hidden = [&](const QRectF& r, int pitch) {
        double& until = covered[pitch - m_low];
        if (r.width() <= 4 && r.right() <= until + 0.5) return true;
        until = std::max(until, r.right());
        return false;
    };
    p.setPen(Qt::NoPen);
    eachNow([&](int i, const Humanize::Note& n) {
        const QRectF r = rectFor(n);
        if (hidden(r, n.pitch)) return;
        const QColor c = withAlpha(colorOf(i, n.pitch), loudness(n.velocity));
        if (r.width() < 5) { p.fillRect(r, c); return; }
        p.setBrush(c);
        const double round = std::min(2.0, r.height() / 3);
        p.drawRoundedRect(r, round, round);
    });
    if (m_ghost > 0.01) {
        const Palette& t = Theme::p();
        covered.fill(-1e9);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(withAlpha(t.text, (t.dark ? 0.58 : 0.7) * m_ghost), 1));
        m_before.each(m_scrollMs * 1000 - 30000, (m_scrollMs + visibleMs()) * 1000 + 30000, [&](int i, const Humanize::Note& n) {
            const QRectF r = rectFor(n);
            const Humanize::Note& after = m_after.notes[i];
            const double px = m_pxPerSec / 1e6;
            if (std::max(std::abs(double(after.start - n.start)), std::abs(double(after.end() - n.end()))) * px < 1 || hidden(r, n.pitch)) return;
            const double round = std::min(2.0, r.height() / 3);
            p.drawRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), round, round);
        });
    }
    p.restore();
}

void HumanizePicture::paintVelocity(QPainter& p) const {
    const Palette& t = Theme::p();
    const QRectF lane = velocityRect().adjusted(0, 6, 0, -4);
    p.save();
    p.setClipRect(lane.adjusted(0, -2, 0, 1));
    p.setPen(Qt::NoPen);
    const double wide = std::clamp(m_pxPerSec * 0.03, 1.5, 4.0);
    const auto top = [&](int v) { return lane.bottom() - lane.height() * v / 127.0; };
    const int columns = std::max(1, int(std::ceil(lane.width())) + 2);
    struct Bar { int velocity = 0, note = -1; double x = 0; };
    QVector<Bar> bars(columns);
    struct Cap { double x; int velocity, note; };
    QVector<Cap> caps;
    const bool close = m_pxPerSec >= 40;
    eachNow([&](int i, const Humanize::Note& n) {
        const double x = xFor(double(n.start));
        const int column = int(x - lane.left());
        if (column < -4 || column >= columns) return;
        Bar& b = bars[std::max(0, column)];
        if (n.velocity > b.velocity) b = {n.velocity, i, x};
        if (close) caps << Cap{x, n.velocity, i};
    });
    for (const Bar& b : std::as_const(bars)) {
        if (b.note < 0) continue;
        p.fillRect(QRectF(b.x, top(b.velocity), wide, lane.bottom() - top(b.velocity)), withAlpha(colorOf(b.note, m_after.notes[b.note].pitch), close ? 0.5 : 0.85));
    }
    for (const Cap& c : std::as_const(caps)) p.fillRect(QRectF(c.x, top(c.velocity), wide + 1, 2), colorOf(c.note, m_after.notes[c.note].pitch));
    if (m_ghost > 0.01 && close) {
        const QColor ink = withAlpha(t.text, 0.6 * m_ghost);
        double last = -1e9;
        int lastVelocity = -1;
        m_before.each(m_scrollMs * 1000 - 30000, (m_scrollMs + visibleMs()) * 1000 + 30000, [&](int, const Humanize::Note& n) {
            const double x = xFor(double(n.start));
            if (std::abs(x - last) < 0.5 && n.velocity == lastVelocity) return;
            last = x;
            lastVelocity = n.velocity;
            p.fillRect(QRectF(x - 2, top(n.velocity), wide + 5, 1), ink);
        });
    }
    p.restore();
}

void HumanizePicture::paintPedal(QPainter& p) const {
    const Palette& t = Theme::p();
    const QRectF lane = pedalRect();
    p.save();
    p.setClipRect(lane);
    const auto spans = [&](const QVector<qint64>& pedal, double y, double tall, const QColor& fill, const QColor& line) {
        const double from = m_scrollMs * 1000, to = (m_scrollMs + visibleMs()) * 1000;
        p.setPen(line.isValid() ? QPen(line, 1) : QPen(Qt::NoPen));
        p.setBrush(fill.isValid() ? QBrush(fill) : QBrush(Qt::NoBrush));
        double covered = -1e9;
        for (qsizetype i = 0; i < pedal.size(); i += 2) {
            const double down = double(pedal[i]), up = i + 1 < pedal.size() ? double(pedal[i + 1]) : double(m_lengthUs);
            if (up < from) continue;
            if (down > to) break;
            QRectF r(xFor(down), y, std::max(1.5, xFor(up) - xFor(down) - 1), tall);
            if (r.right() <= covered) continue;
            covered = r.right();
            if (line.isValid()) r.adjust(0.5, 0.5, -0.5, -0.5);
            p.drawRoundedRect(r, 2, 2);
        }
    };
    const double middle = lane.center().y() + 0.5, apart = lane.height() * 0.19 * m_ghost, tall = 8 - 1.5 * m_ghost;
    if (m_blend < 1) spans(m_before.pedal, middle - tall / 2 + apart, tall, withAlpha(t.text, 0.82 * (1 - m_blend)), {});
    if (m_blend > 0) spans(m_after.pedal, middle - tall / 2 + apart, tall, withAlpha(t.text, 0.82 * m_blend), {});
    if (m_ghost > 0.01) spans(m_before.pedal, middle - tall / 2 - apart - 0.5, tall - 1, {}, withAlpha(t.text, 0.5 * m_ghost));
    if ((m_blend >= 1 ? m_after : m_before).pedal.isEmpty() && (m_ghost <= 0.01 || m_before.pedal.isEmpty())) {
        p.setFont(uiFont(11));
        p.setPen(withAlpha(t.text3, 0.85));
        p.drawText(lane.adjusted(2, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("No pedal"));
    }
    p.restore();
}

void HumanizePicture::paintEvent(QPaintEvent*) {
    const QSize pixels = (QSizeF(size()) * devicePixelRatioF()).toSize();
    if (m_stale || m_still.size() != pixels) render();
    QPainter p(this);
    p.drawPixmap(0, 0, m_still);
    if (m_after.notes.isEmpty()) return;
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    const QRectF plot = plotRect();
    if (const double x = playheadX(); x >= plot.left() && x <= plot.right())
        p.fillRect(QRectF(std::round(x) - 1, kRuler - 4, 2, pedalRect().bottom() - kRuler + 4), ViewerStyle::current().highlightOr(t.accent));
    const int note = m_picked >= 0 ? m_picked : m_hover;
    for (const int i : {m_hover, m_picked}) {
        if (i < 0) continue;
        const QRectF r = noteRect(i);
        if (r.right() < plot.left() || r.left() > plot.right()) continue;
        p.save();
        p.setClipRect(plot.adjusted(-3, -3, 3, 6));
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(i == m_picked ? t.accent : withAlpha(t.text, 0.75), 1.5));
        p.drawRoundedRect(r.adjusted(-2, -2, 2, 2), 3.5, 3.5);
        p.restore();
    }
    if (note >= 0 && !m_dragging) paintFacts(p, note);
}

QString HumanizePicture::heading(int i) const {
    if (i < 0 || i >= m_after.notes.size()) return {};
    const Humanize::Note& n = m_after.notes[i];
    return QStringLiteral("%1, note %2 of %3").arg(keyName(n.pitch)).arg(n.event + 1).arg(m_first.size());
}

QVector<HumanizePicture::Fact> HumanizePicture::facts(int i) const {
    if (i < 0 || i >= m_after.notes.size()) return {};
    const bool original = !m_humanized || m_shows == Shows::Original;
    const Humanize::Note &a = m_before.notes[i], &b = original ? a : m_after.notes[i];
    const QVector<qint64>& pedal = original ? m_before.pedal : m_after.pedal;
    const bool down = (std::upper_bound(pedal.cbegin(), pedal.cend(), b.start) - pedal.cbegin()) % 2 == 1;
    const int louder = b.velocity - a.velocity;
    QVector<Fact> all{
        {QStringLiteral("Starts"), clock(b.start, true), original ? QString() : apart(b.start - a.start, "earlier", "later")},
        {QStringLiteral("Lasts"), QStringLiteral("%1 ms").arg(std::llround(double(b.length) / 1000.0)), original ? QString() : apart(b.length - a.length, "shorter", "longer")},
        {QStringLiteral("Velocity"), QString::number(b.velocity),
         original ? QString() : louder == 0 ? QStringLiteral("as before") : QStringLiteral("%1 %2").arg(std::abs(louder)).arg(louder < 0 ? QStringLiteral("softer") : QStringLiteral("louder"))},
        {QStringLiteral("Pedal"), down ? QStringLiteral("down") : QStringLiteral("up"), {}}};
    return all;
}

void HumanizePicture::paintFacts(QPainter& p, int i) const {
    const Palette& t = Theme::p();
    const QRectF at = noteRect(i), plot = plotRect();
    if (at.right() < plot.left() || at.left() > plot.right()) return;
    const QString title = heading(i);
    const QVector<Fact> all = facts(i);
    const QFont bold = uiFont(12, QFont::DemiBold), plain = uiFont(12);
    const QFontMetricsF fb(bold), fp(plain);
    double names = 0, values = 0, changes = 0;
    for (const Fact& f : all) {
        names = std::max(names, fp.horizontalAdvance(f.name));
        values = std::max(values, fp.horizontalAdvance(f.value));
        changes = std::max(changes, fp.horizontalAdvance(f.change));
    }
    constexpr double pad = 10, gap = 12, line = 18;
    const double wide = std::max(fb.horizontalAdvance(title), names + gap + values + (changes > 0 ? gap + changes : 0)) + 2 * pad, tall = 2 * pad + 20 + line * double(all.size()) - 2;
    double x = std::clamp(at.left() - 8, kGutter + 4, std::max(kGutter + 4, width() - wide - 6)), y = at.top() - tall - 9;
    if (y < 4) y = std::min(at.bottom() + 9, height() - tall - 4);
    const QRectF box(std::round(x) + 0.5, std::round(std::max(4.0, y)) + 0.5, std::ceil(wide), std::ceil(tall));
    roundRect(p, box, Corner::Menu, t.menu, t.borderStrong);
    p.setFont(bold);
    p.setPen(t.text);
    p.drawText(QRectF(box.left() + pad, box.top() + pad - 2, wide, line), Qt::AlignLeft | Qt::AlignVCenter, title);
    p.setFont(plain);
    double top = box.top() + pad + 20;
    for (const Fact& f : all) {
        p.setPen(t.text3);
        p.drawText(QRectF(box.left() + pad, top, names + 4, line), Qt::AlignLeft | Qt::AlignVCenter, f.name);
        p.setPen(t.text);
        p.drawText(QRectF(box.left() + pad + names + gap, top, values + 4, line), Qt::AlignLeft | Qt::AlignVCenter, f.value);
        p.setPen(f.change == QLatin1String("as before") ? t.text3 : t.text2);
        p.drawText(QRectF(box.left() + pad + names + gap + values + gap, top, changes + 4, line), Qt::AlignLeft | Qt::AlignVCenter, f.change);
        top += line;
    }
}

int HumanizePicture::noteAt(const QPointF& at) const {
    const QRectF lane = velocityRect();
    const bool bars = lane.contains(at);
    if (!bars && !plotRect().adjusted(-2, -2, 2, 4).contains(at)) return -1;
    int best = -1;
    double nearest = 6 * 4;
    eachNow([&](int i, const Humanize::Note& n) {
        if (!bars) {
            if (rectFor(n).adjusted(-2, -1, 2, 1).contains(at)) best = i;
            return;
        }
        const double y = lane.bottom() - 4 - (lane.height() - 10) * n.velocity / 127.0, far = std::abs(xFor(double(n.start)) + 1 - at.x()) * 4;
        if (far >= 6 * 4) return;
        const double score = far + std::abs(y - at.y()) * 0.1;
        if (score < nearest || best < 0) { nearest = score; best = i; }
    });
    return best;
}

void HumanizePicture::pick(int i, bool scroll) {
    m_picked = i >= 0 && i < m_after.notes.size() ? i : -1;
    if (m_picked >= 0) {
        if (scroll) showTime(double(now(m_picked).start) / 1000.0);
        QStringList said{heading(m_picked)};
        for (const Fact& f : facts(m_picked)) said << f.name + QLatin1Char(' ') + f.value + (f.change.isEmpty() ? QString() : QStringLiteral(", ") + f.change);
        setAccessibleDescription(said.join(QStringLiteral(". ")));
    }
    update();
}

void HumanizePicture::mousePressEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) { QWidget::mousePressEvent(e); return; }
    m_pressed = true;
    m_dragging = false;
    m_from = e->position();
    m_fromMs = m_scrollMs;
}

void HumanizePicture::mouseMoveEvent(QMouseEvent* e) {
    if (m_pressed && !m_dragging && std::abs(e->position().x() - m_from.x()) > 4 && !allShown()) {
        m_dragging = true;
        setCursor(Qt::ClosedHandCursor);
    }
    if (m_dragging) {
        m_scrollMs = m_fromMs - (e->position().x() - m_from.x()) * 1000.0 / m_pxPerSec;
        updateScrollBar();
        touch();
        emit viewChanged();
        return;
    }
    const int over = noteAt(e->position());
    if (over == m_hover) return;
    m_hover = over;
    setCursor(over >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
    update();
}

void HumanizePicture::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton || !m_pressed) return;
    m_pressed = false;
    if (m_dragging) {
        m_dragging = false;
        m_hover = noteAt(e->position());
        setCursor(m_hover >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
        update();
        return;
    }
    const int on = noteAt(e->position());
    pick(on == m_picked ? -1 : on, false);
}

void HumanizePicture::wheelEvent(QWheelEvent* e) {
    const double by = e->angleDelta().y() ? e->angleDelta().y() : e->angleDelta().x();
    if (e->modifiers() & Qt::ControlModifier) setZoom(m_pxPerSec * std::pow(1.0015, by), e->position().x());
    else {
        m_scrollMs -= by * 1000.0 / m_pxPerSec * 0.6;
        updateScrollBar();
        touch();
        emit viewChanged();
    }
    e->accept();
}

void HumanizePicture::keyPressEvent(QKeyEvent* e) {
    const QVector<int>& order = shown().order;
    if (order.isEmpty()) { QWidget::keyPressEvent(e); return; }
    const auto step = [&](int by) {
        if (m_picked < 0) {
            int first = -1;
            eachNow([&](int i, const Humanize::Note& n) { if (first < 0 && xFor(double(n.start)) >= kGutter) first = i; });
            pick(first >= 0 ? first : order.first());
            return;
        }
        const qsizetype at = order.indexOf(m_picked);
        pick(order[std::clamp<qsizetype>(at + by, 0, order.size() - 1)]);
    };
    switch (e->key()) {
    case Qt::Key_Right: step(1); break;
    case Qt::Key_Left: step(-1); break;
    case Qt::Key_Home: m_bar->setValue(0); break;
    case Qt::Key_End: m_bar->setValue(m_bar->maximum()); break;
    case Qt::Key_PageDown: m_bar->triggerAction(QAbstractSlider::SliderPageStepAdd); break;
    case Qt::Key_PageUp: m_bar->triggerAction(QAbstractSlider::SliderPageStepSub); break;
    case Qt::Key_Plus:
    case Qt::Key_Equal: zoomBy(1.25); break;
    case Qt::Key_Minus: zoomBy(0.8); break;
    case Qt::Key_Escape:
        if (m_picked < 0) { QWidget::keyPressEvent(e); return; }
        pick(-1);
        break;
    default: QWidget::keyPressEvent(e); return;
    }
    e->accept();
}

void HumanizePicture::leaveEvent(QEvent* e) {
    QWidget::leaveEvent(e);
    if (m_hover < 0) return;
    m_hover = -1;
    update();
}
