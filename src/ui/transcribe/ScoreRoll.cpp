#include "ScoreRoll.h"
#include "ui/components/Controls.h"
#include "ui/Theme.h"
#include "ui/components/Feedback.h"

#include <QHelpEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QToolTip>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

using namespace Transcribe;

namespace {
bool blackKey(int midi) {
    const int pc = ((midi % 12) + 12) % 12;
    return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}
QString beatText(const Frac& offset, int beatType) {
    const Frac beats = offset * Frac(beatType, 4);
    const qint64 whole = beats.num / beats.den;
    const Frac rest = beats - Frac(whole);
    if (rest.num == 0) return QString::number(whole + 1);
    if (rest == Frac(1, 2)) return QStringLiteral("%1½").arg(whole + 1);
    return QStringLiteral("%1 %2").arg(whole + 1).arg(rest.toString());
}
QString durationText(const Note& n) {
    static const QHash<QString, QString> words = {{"whole", "whole"}, {"half", "half"}, {"quarter", "quarter"}, {"eighth", "eighth"},
                                                   {"16th", "16th"}, {"32nd", "32nd"}, {"64th", "64th"}, {"breve", "double whole"}};
    QString type;
    int dots = 0;
    if (noteValue(n.duration, &type, &dots))
        return QStringLiteral("%1%2 note").arg(dots == 2 ? QStringLiteral("double-dotted ") : dots == 1 ? QStringLiteral("dotted ") : QString(), words.value(type, type));
    return QStringLiteral("%1 quarter%2").arg(n.duration.toString(), n.duration == Frac(1) ? "" : "s");
}
}

QColor ScoreRoll::handColor(Hand hand) {
    switch (hand) {
    case Hand::Right: return QColor(56, 132, 255);
    case Hand::Left: return QColor(176, 104, 238);
    case Hand::Unknown: break;
    }
    return QColor(128, 128, 140);
}

ScoreRoll::ScoreRoll(QWidget* parent) : QWidget(parent) {
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setMinimumHeight(180);
    setAttribute(Qt::WA_OpaquePaintEvent);
    showFocus(this);
    m_bar = new QScrollBar(Qt::Horizontal, this);
    m_bar->setFixedHeight(kBar);
    connect(m_bar, &QScrollBar::valueChanged, this, [this] { update(); });
    connect(&Theme::instance(), &Theme::changed, this, [this] { update(); });
}

void ScoreRoll::setScore(const Score* score) {
    m_score = score;
    refresh();
}

void ScoreRoll::refresh() {
    m_starts.clear();
    m_total = 0;
    if (m_score) {
        Frac at;
        for (const Measure& m : m_score->measures) {
            m_starts << at.value();
            at += Frac() < m.length ? m.length : m.expected;
        }
        m_total = at.value();
        int lo = 108, hi = 21;
        for (const Note& n : m_score->notes) { lo = std::min(lo, n.midi); hi = std::max(hi, n.midi); }
        if (lo > hi) { lo = 48; hi = 84; }
        lo -= 2;
        hi += 2;
        if (hi - lo < 24) { const int c = (lo + hi) / 2; lo = c - 12; hi = c + 12; }
        m_low = std::max(21, lo);
        m_high = std::min(108, hi);
        if (m_selected && !m_score->find(m_selected)) m_selected = 0;
    }
    updateScrollBar();
    update();
}

void ScoreRoll::setSelected(int noteId, bool show) {
    m_selected = noteId;
    if (show && noteId) ensureVisible(noteId);
    update();
}

void ScoreRoll::setPlayhead(double q) {
    m_playhead = q;
    if (q >= 0) {
        const double x = xOf(q);
        if (x > width() - 60 || x < kGutter) m_bar->setValue(int(q * m_scale - (width() - kGutter) * 0.2));
    }
    update();
}

void ScoreRoll::setAddMode(bool on) {
    m_addMode = on;
    setCursor(on ? Qt::CrossCursor : Qt::ArrowCursor);
    update();
}

double ScoreRoll::rowHeight() const {
    return std::max(2.0, double(height() - kHeader - kBar) / std::max(1, m_high - m_low + 1));
}
double ScoreRoll::xOf(double q) const { return kGutter + q * m_scale - m_bar->value(); }
double ScoreRoll::yOf(int midi) const { return kHeader + (m_high - midi) * rowHeight(); }

QRectF ScoreRoll::noteRect(int noteId) const {
    if (!m_score) return {};
    const Note* n = m_score->find(noteId);
    if (!n || n->measure < 0 || n->measure >= m_starts.size()) return {};
    const double start = m_starts[n->measure] + n->offset.value();
    const double rh = rowHeight();
    return QRectF(xOf(start), yOf(n->midi) + 0.5, std::max(3.0, n->duration.value() * m_scale - 1.5), std::max(2.0, rh - 1));
}

int ScoreRoll::noteAt(const QPointF& p) const {
    if (!m_score) return 0;
    for (int i = int(m_score->notes.size()) - 1; i >= 0; --i) {
        const Note& n = m_score->notes[i];
        if (noteRect(n.id).adjusted(-1, -2, 1, 2).contains(p)) return n.id;
    }
    return 0;
}

bool ScoreRoll::locate(const QPointF& p, int* measure, Frac* offset, int* midi) const {
    if (!m_score || m_score->measures.isEmpty() || p.x() < kGutter || p.y() < kHeader || p.y() > height() - kBar) return false;
    const double q = (p.x() - kGutter + m_bar->value()) / m_scale;
    if (q < 0 || q >= m_total) return false;
    int m = int(std::upper_bound(m_starts.begin(), m_starts.end(), q) - m_starts.begin()) - 1;
    m = std::clamp(m, 0, int(m_starts.size()) - 1);
    const Measure& meas = m_score->measures[m];
    const Frac length = Frac() < meas.length ? meas.length : meas.expected;
    const double inside = q - m_starts[m];
    const qint64 steps = qint64(std::floor(inside / m_grid.value() + 1e-9));
    Frac off = m_grid * Frac(steps);
    if (!(off < length)) off = length - m_grid;
    if (off < Frac()) off = Frac();
    const int pitch = m_high - int(std::floor((p.y() - kHeader) / rowHeight()));
    if (pitch < 21 || pitch > 108) return false;
    if (measure) *measure = m;
    if (offset) *offset = off;
    if (midi) *midi = pitch;
    return true;
}

void ScoreRoll::updateScrollBar() {
    const int content = int(std::ceil(m_total * m_scale)) + 40;
    const int view = std::max(1, width() - kGutter);
    m_bar->setRange(0, std::max(0, content - view));
    m_bar->setPageStep(view);
    m_bar->setSingleStep(std::max(4, int(m_scale)));
    m_bar->setGeometry(kGutter, height() - kBar, width() - kGutter, kBar);
}

void ScoreRoll::ensureVisible(int noteId) {
    const QRectF r = noteRect(noteId);
    if (r.isNull()) return;
    if (r.left() < kGutter + 20) m_bar->setValue(m_bar->value() - int(kGutter + 60 - r.left()));
    else if (r.right() > width() - 20) m_bar->setValue(m_bar->value() + int(r.right() - width() + 80));
}

void ScoreRoll::resizeEvent(QResizeEvent*) { updateScrollBar(); }

void ScoreRoll::paintEvent(QPaintEvent*) {
    QPainter p(this);
    const Palette& t = Theme::p();
    p.fillRect(rect(), t.panel);
    const double rh = rowHeight();
    const QRectF area(kGutter, kHeader, width() - kGutter, height() - kHeader - kBar);
    for (int m = m_low; m <= m_high; ++m) {
        const QRectF row(area.left(), yOf(m), area.width(), rh);
        if (blackKey(m)) p.fillRect(row, withAlpha(t.text, t.dark ? 0.035 : 0.04));
        if (m % 12 == 0) {
            p.fillRect(QRectF(area.left(), row.bottom() - 0.5, area.width(), 1), withAlpha(t.text, 0.10));
            if (rh * 12 >= 30) {
                p.setPen(t.text3);
                p.setFont(uiFont(10));
                p.drawText(QRectF(0, row.top() - 6, kGutter - 6, rh + 12), Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("C%1").arg(m / 12 - 1));
            }
        }
    }
    if (!m_score || m_score->measures.isEmpty()) {
        p.setPen(t.text3);
        p.setFont(uiFont(12));
        p.drawText(area, Qt::AlignCenter, QStringLiteral("No notes yet"));
        return;
    }
    p.save();
    p.setClipRect(QRectF(kGutter, 0, width() - kGutter, height()));
    p.setFont(uiFont(10, QFont::DemiBold));
    for (int i = 0; i < m_starts.size(); ++i) {
        const Measure& meas = m_score->measures[i];
        const double x = xOf(m_starts[i]);
        const double len = (Frac() < meas.length ? meas.length : meas.expected).value();
        if (x > width() || x + len * m_scale < kGutter) continue;
        const double beat = 4.0 / std::max(1, meas.beatType);
        if (beat * m_scale >= 10)
            for (double b = beat; b < len - 1e-9; b += beat)
                p.fillRect(QRectF(xOf(m_starts[i] + b), area.top(), 1, area.height()), withAlpha(t.text, 0.05));
        p.fillRect(QRectF(x, area.top(), 1, area.height()), withAlpha(t.text, 0.16));
        p.setPen(t.text3);
        p.drawText(QRectF(x + 3, 0, 60, kHeader), Qt::AlignLeft | Qt::AlignVCenter, meas.number);
    }
    for (const Note& n : m_score->notes) {
        const QRectF r = noteRect(n.id);
        if (r.right() < kGutter || r.left() > width()) continue;
        const QColor hand = handColor(n.hand);
        const double alpha = n.confidence == Confidence::High ? 0.9 : 0.55;
        p.setPen(Qt::NoPen);
        p.setBrush(withAlpha(hand, alpha));
        p.drawRoundedRect(r, 2, 2);
        if (n.confidence != Confidence::High) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(n.confidence == Confidence::Low ? t.danger : t.warning, n.confidence == Confidence::Low ? 2.0 : 1.5));
            p.drawRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), 2, 2);
        }
        if ((n.edited || n.added) && r.width() > 6) {
            p.setPen(Qt::NoPen);
            p.setBrush(t.onAccent);
            p.drawEllipse(QPointF(r.left() + 3, r.center().y()), 1.4, 1.4);
        }
    }
    if (m_selected) {
        const QRectF r = noteRect(m_selected).adjusted(-2, -2, 2, 2);
        if (!r.isNull()) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(withAlpha(t.text, 0.35), 5));
            p.drawRoundedRect(r, 3, 3);
            p.setPen(QPen(t.text, 1.8));
            p.drawRoundedRect(r, 3, 3);
        }
    }
    if (m_hover && m_hover != m_selected) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(withAlpha(t.text, 0.6), 1, Qt::DashLine));
        p.drawRoundedRect(noteRect(m_hover).adjusted(-1.5, -1.5, 1.5, 1.5), 3, 3);
    }
    int am = 0, amidi = 0;
    Frac aoff;
    if (m_addMode && !m_hover && locate(m_mouse, &am, &aoff, &amidi)) {
        const QRectF ghost(xOf(m_starts[am] + aoff.value()), yOf(amidi) + 0.5, std::max(3.0, m_scale - 1.5), std::max(2.0, rh - 1));
        p.setPen(QPen(t.accent, 1.2, Qt::DashLine));
        p.setBrush(withAlpha(t.accent, 0.2));
        p.drawRoundedRect(ghost, 2, 2);
    }
    if (m_playhead >= 0) {
        const double x = xOf(m_playhead);
        p.fillRect(QRectF(x - 0.75, area.top(), 1.5, area.height()), t.text);
    }
    p.restore();
    p.fillRect(QRectF(0, 0, width(), 0.5), t.border);
    p.fillRect(QRectF(kGutter - 0.5, kHeader, 0.5, area.height()), t.border);
}

void ScoreRoll::mousePressEvent(QMouseEvent* e) {
    setFocus(Qt::MouseFocusReason);
    if (e->button() != Qt::LeftButton) return;
    const int id = noteAt(e->position());
    if (id) {
        m_selected = id;
        update();
        emit noteClicked(id);
        return;
    }
    int m = 0, midi = 0;
    Frac off;
    if (m_addMode && locate(e->position(), &m, &off, &midi)) {
        emit addRequested(m, off, midi);
        return;
    }
    if (m_selected) {
        m_selected = 0;
        update();
        emit noteClicked(0);
    }
}

void ScoreRoll::mouseMoveEvent(QMouseEvent* e) {
    m_mouse = e->position();
    const int id = noteAt(m_mouse);
    if (id != m_hover) m_hover = id;
    setCursor(id ? Qt::PointingHandCursor : m_addMode ? Qt::CrossCursor : Qt::ArrowCursor);
    update();
}

void ScoreRoll::leaveEvent(QEvent*) {
    m_mouse = QPointF(-1, -1);
    m_hover = 0;
    update();
}

void ScoreRoll::wheelEvent(QWheelEvent* e) {
    const int dy = e->angleDelta().y(), dx = e->angleDelta().x();
    if (e->modifiers() & Qt::ControlModifier) {
        const double q = (e->position().x() - kGutter + m_bar->value()) / m_scale;
        m_scale = std::clamp(m_scale * (dy > 0 ? 1.2 : 1 / 1.2), 6.0, 160.0);
        updateScrollBar();
        m_bar->setValue(int(q * m_scale - (e->position().x() - kGutter)));
        update();
    } else {
        m_bar->setValue(m_bar->value() - (dx ? dx : dy));
    }
    e->accept();
}

void ScoreRoll::keyPressEvent(QKeyEvent* e) {
    const bool shift = e->modifiers() & Qt::ShiftModifier;
    if (e->key() == Qt::Key_Escape) {
        if (m_addMode) { setAddMode(false); return; }
        if (m_selected) { m_selected = 0; update(); emit noteClicked(0); return; }
    }
    if (!m_selected) { QWidget::keyPressEvent(e); return; }
    switch (e->key()) {
    case Qt::Key_Up: emit editRequested(shift ? QStringLiteral("octave") : QStringLiteral("pitch"), 1); return;
    case Qt::Key_Down: emit editRequested(shift ? QStringLiteral("octave") : QStringLiteral("pitch"), -1); return;
    case Qt::Key_Left: emit editRequested(shift ? QStringLiteral("length") : QStringLiteral("move"), -1); return;
    case Qt::Key_Right: emit editRequested(shift ? QStringLiteral("length") : QStringLiteral("move"), 1); return;
    case Qt::Key_Delete:
    case Qt::Key_Backspace: emit editRequested(QStringLiteral("delete"), 0); return;
    default: QWidget::keyPressEvent(e);
    }
}

bool ScoreRoll::event(QEvent* e) {
    if (e->type() == QEvent::ToolTip && m_score) {
        auto* h = static_cast<QHelpEvent*>(e);
        const int id = noteAt(h->pos());
        const Note* n = id ? m_score->find(id) : nullptr;
        if (!n) { QToolTip::hideText(); e->ignore(); return true; }
        const Measure& meas = m_score->measures.value(n->measure);
        if (m_plain) {
            const int beat = int((n->offset * Frac(meas.beatType, 4)).value() + 1e-6) + 1;
            showTip(this, h->globalPos(), QStringLiteral("<b>%1</b> · %2<br>Measure %3, beat %4").arg(n->name(), handName(n->hand), meas.number).arg(beat));
            return true;
        }
        QString text = QStringLiteral("<b>%1</b> · %2<br>Measure %3, beat %4 · %5").arg(n->name(), handName(n->hand), meas.number,
                                                                                      beatText(n->offset, meas.beatType), durationText(*n));
        text += QStringLiteral("<br>%1").arg(n->added ? QStringLiteral("Added by you") : n->edited ? QStringLiteral("Corrected by you")
                                                       : QStringLiteral("Reading: %1").arg(confidenceName(n->confidence).toLower()));
        for (const QString& d : n->doubts) text += QStringLiteral("<br>• %1").arg(d.toHtmlEscaped());
        showTip(this, h->globalPos(), text);
        return true;
    }
    return QWidget::event(e);
}
