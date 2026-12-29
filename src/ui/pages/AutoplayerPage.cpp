#include "Pages.h"
#include "ui/AppShortcuts.h"
#include "core/Autoplayer.h"
#include <QSpinBox>
#include <QSignalBlocker>
#include "core/Presets.h"
#include "core/Bus.h"
#include "core/Input.h"
#include "core/Keys.h"
#include "core/MidiDevices.h"
#include "core/OctaveMarks.h"
#include "ui/viewer/OctaveMarkPaint.h"
#include "core/Paths.h"
#include "core/PlaybackHistory.h"
#include "core/Preferences.h"
#include "core/Recovery.h"
#include "core/Humanizer.h"
#include "core/SheetDocument.h"
#include "core/SheetStore.h"
#include "ui/Glass.h"
#include "ui/Icons.h"
#include "ui/Pacer.h"
#include "ui/SheetEditor.h"
#include "ui/SyntaxColors.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/pages/ProfilePicker.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/components/MidiPanel.h"
#include "ui/components/MidiTracksPanel.h"
#include "ui/components/QueuePanel.h"
#include "ui/components/SessionBox.h"
#include "ui/components/VelocityPanel.h"
#include "ui/library/LibraryWidgets.h"
#include "ui/library/MidiImportDialog.h"
#include <QDateTime>
#include <cmath>
#include <QFileDialog>
#include <QFileInfo>
#include <QStandardPaths>
#include <QElapsedTimer>
#include <QGraphicsOpacityEffect>
#include <QPropertyAnimation>
#include <QStackedWidget>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QDragEnterEvent>
#include <QKeyEvent>
#include <QMimeData>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QToolTip>

namespace {
constexpr int kPartialHeight = 46;
int modeIndex(Autoplayer::Mode m) { return Preferences::modeIndex(m); }
Autoplayer::Mode modeAt(int i) { return Preferences::modeAt(i); }
constexpr int kFullHeight = 320, kFullLeast = 140, kFullMost = 1000, kFullStep = 20;
constexpr int kPlayerMin = 470;
constexpr int kColumnGap = 36, kHintRoom = 52, kLeadLeast = 34, kSessionMin = 300, kSessionSnug = 312, kSessionMax = 400;
constexpr int kSideBySideMin = kPlayerMin + kColumnGap + kSessionMin;

QColor playingColor() { return SyntaxColors::instance().color(SyntaxRole::ChordBracket); }

QString noteLabel(int index) {
    const auto& ev = Autoplayer::instance().sheet().events;
    if (index < 0 || index >= ev.size()) return {};
    return QStringLiteral("Note %1 of %2 · %3").arg(index + 1).arg(ev.size()).arg(ev[index].display());
}

constexpr double kStartCorner = 8;

QPainterPath keyShape(const QRectF& r) {
    const double k = Theme::p().radius, top = 1.5 * k, foot = 5 * k;
    QPainterPath path;
    path.moveTo(r.left() + top, r.top());
    path.lineTo(r.right() - top, r.top());
    path.quadTo(r.right(), r.top(), r.right(), r.top() + top);
    path.lineTo(r.right(), r.bottom() - foot);
    path.quadTo(r.right(), r.bottom(), r.right() - foot, r.bottom());
    path.lineTo(r.left() + foot, r.bottom());
    path.quadTo(r.left(), r.bottom(), r.left(), r.bottom() - foot);
    path.lineTo(r.left(), r.top() + top);
    path.quadTo(r.left(), r.top(), r.left() + top, r.top());
    path.closeSubpath();
    return path;
}

void paintKey(QPainter& p, const QRectF& r, const QColor& fill, const QColor& line, const QColor& lip) {
    const QPainterPath shape = keyShape(r);
    p.setPen(Qt::NoPen);
    if (fill.isValid()) p.fillPath(shape, fill);
    if (lip.isValid()) {
        p.save();
        p.setClipPath(shape, Qt::IntersectClip);
        p.fillRect(QRectF(r.left(), r.bottom() - 3, r.width(), 3), lip);
        p.restore();
    }
    p.strokePath(shape, QPen(line, 1));
}
}

class Timeline : public QWidget {
public:
    Timeline() {
        setFixedHeight(30);
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::PointingHandCursor);
        setAccessibleName("Playback position");
        m_tween = new Tween(this, [this](double v) { m_shown = v; update(); }, 140);
        m_hoverTween = new Tween(this, [this](double v) { m_hoverAmount = v; update(); }, 120);
    }
    void sync() {
        const auto& ap = Autoplayer::instance();
        const int total = ap.total();
        const int pos = ap.state() == Autoplayer::State::Finished ? total : ap.position();
        const double target = total ? double(pos) / total : 0.0;
        if (std::abs(target - m_target) > 1e-9) {
            m_target = target;
            m_tween->to(m_shown, target);
        }
        setEnabled(total > 0);
        update();
    }

protected:
    QRectF track() const { return QRectF(5, height() / 2.0 - 2, width() - 10, 4); }
    double xFor(int index) const {
        const int total = Autoplayer::instance().total();
        const QRectF t = track();
        return total ? t.left() + t.width() * double(index) / total : t.left();
    }
    int indexAt(double x) const {
        const int total = Autoplayer::instance().total();
        if (!total) return -1;
        const QRectF t = track();
        return std::clamp(int((x - t.left()) / t.width() * total), 0, total - 1);
    }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        const auto& ap = Autoplayer::instance();
        const QRectF tr = track();
        roundRect(p, tr, 1, withAlpha(t.text, t.dark ? 0.14 : 0.12));
        if (ap.hasLoop()) {
            const double x0 = xFor(ap.loopFirst()), x1 = xFor(ap.loopLast() + 1);
            const QColor c = ap.loopEnabled() ? t.info : t.text3;
            p.fillRect(QRectF(x0, tr.top() - 6, std::max(3.0, x1 - x0), tr.height() + 12), withAlpha(c, 0.16));
            for (double x : {x0, x1}) {
                const double foot = x == x0 ? 0 : -4;
                p.fillRect(QRectF(x - 1, tr.top() - 9, 2, tr.height() + 18), c);
                p.fillRect(QRectF(x - 1 + foot, tr.top() - 9, 6, 2), c);
                p.fillRect(QRectF(x - 1 + foot, tr.bottom() + 7, 6, 2), c);
            }
        }
        if (m_shown > 0) roundRect(p, QRectF(tr.left(), tr.top(), std::max(2.0, tr.width() * m_shown), tr.height()), 1, t.accent);
        if (m_hoverIndex >= 0 && m_hoverAmount > 0.01 && isEnabled()) {
            const double x = xFor(m_hoverIndex) + std::max(1.0, (xFor(m_hoverIndex + 1) - xFor(m_hoverIndex)) / 2);
            p.setPen(QPen(withAlpha(t.text, 0.45 * m_hoverAmount), 1));
            p.drawLine(QPointF(x, tr.top() - 7), QPointF(x, tr.bottom() + 7));
        }
        if (ap.total() && isEnabled()) {
            const QRectF cap(tr.left() + tr.width() * m_shown - 5, tr.center().y() - 9, 10, 18);
            const double lit = std::max(m_hoverAmount, hasFocus() ? 1.0 : 0.0);
            if (lit > 0.01) roundRect(p, cap.adjusted(-3, -3, 3, 3), Corner::Row, withAlpha(t.accent, (m_drag == Drag::Seek ? 0.26 : 0.15) * lit));
            faderCap(p, cap, hasFocus());
        }
    }

    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() != Qt::LeftButton || !isEnabled()) return;
        auto& ap = Autoplayer::instance();
        const double x = e->position().x();
        m_drag = Drag::Seek;
        if (ap.hasLoop()) {
            if (std::abs(x - xFor(ap.loopFirst())) <= 6) m_drag = Drag::LoopStart;
            else if (std::abs(x - xFor(ap.loopLast() + 1)) <= 6) m_drag = Drag::LoopEnd;
        }
        if (m_drag == Drag::Seek) seekTo(indexAt(x));
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        auto& ap = Autoplayer::instance();
        const double x = e->position().x();
        const int i = indexAt(x);
        if (m_drag == Drag::Seek) seekTo(i);
        else if (m_drag == Drag::LoopStart && i >= 0) ap.setLoop(std::min(i, ap.loopLast()), ap.loopLast());
        else if (m_drag == Drag::LoopEnd && i >= 0) ap.setLoop(ap.loopFirst(), std::max(i, ap.loopFirst()));
        const bool overHandle = ap.hasLoop() && (std::abs(x - xFor(ap.loopFirst())) <= 6 || std::abs(x - xFor(ap.loopLast() + 1)) <= 6);
        setCursor(overHandle || m_drag == Drag::LoopStart || m_drag == Drag::LoopEnd ? Qt::SizeHorCursor : Qt::PointingHandCursor);
        if (i != m_hoverIndex) {
            m_hoverIndex = i;
            if (i >= 0) showTip(this, e->globalPosition().toPoint(), noteLabel(i));
            update();
        }
    }
    void mouseReleaseEvent(QMouseEvent*) override { m_drag = Drag::None; }
    void enterEvent(QEnterEvent*) override { m_hoverTween->to(m_hoverAmount, 1.0); }
    void leaveEvent(QEvent*) override {
        m_hoverIndex = -1;
        m_hoverTween->to(m_hoverAmount, 0.0);
        QToolTip::hideText();
    }
    void keyPressEvent(QKeyEvent* e) override {
        auto& ap = Autoplayer::instance();
        const int pos = std::min(ap.position(), ap.total() - 1);
        switch (e->key()) {
        case Qt::Key_Left: seekTo(pos - 1); break;
        case Qt::Key_Right: seekTo(pos + 1); break;
        case Qt::Key_Home: seekTo(0); break;
        case Qt::Key_End: seekTo(ap.total() - 1); break;
        default: QWidget::keyPressEvent(e); return;
        }
        e->accept();
    }

private:
    void seekTo(int i) {
        auto& ap = Autoplayer::instance();
        if (i < 0 || i >= ap.total() || (i == ap.position() && ap.state() != Autoplayer::State::Finished)) return;
        ap.seek(i);
    }
    enum class Drag { None, Seek, LoopStart, LoopEnd };
    Drag m_drag = Drag::None;
    double m_shown = 0, m_target = -1;
    double m_hoverAmount = 0;
    int m_hoverIndex = -1;
    Tween* m_tween;
    Tween* m_hoverTween;
};

class EventStrip : public QWidget {
public:
    static constexpr int kText = 14, kChip = 32, kGap = 8, kPad = 10, kMaxChars = 14, kLargeText = 44, kLargeKey = 88, kLargePad = 26, kLargeGap = 18;
    std::function<void(int, const QPoint&)> contextMenu;
    EventStrip() {
        setMouseTracking(true);
        m_hoverTween = new Tween(this, [this](double v) { m_hoverAmount = v; update(); }, 120);
        setLarge(false);
    }
    void setLarge(bool on) {
        m_large = on;
        setFixedHeight(on ? kLargeKey + kLargeGap + kPartialHeight : kPartialHeight);
        update();
    }
    void rebuild() {
        m_chips.clear();
        update();
    }
    struct ChipText { QString text; QVector<Notation::Syntax> kinds; };
    const ChipText& chipText(int i) {
        auto it = m_chips.find(i);
        if (it == m_chips.end()) {
            if (m_chips.size() > 2000) m_chips.clear();
            const QString d = Autoplayer::instance().sheet().events[i].display();
            it = m_chips.insert(i, {d, Notation::parse(d).syntax});
        }
        return *it;
    }
    int chipAt(const QPointF& p) const {
        for (const auto& [r, i] : m_hits) if (r.contains(p)) return i;
        return -1;
    }
protected:
    double chipWidth(int i, int px, int pad, const OctaveMarks::Context& octave) {
        const QString& text = chipText(i).text;
        const bool cut = text.size() > kMaxChars;
        const int shown = cut ? kMaxChars - 1 : int(text.size());
        const QVector<int> marks = OctaveMarks::perKey(Autoplayer::instance().sheet().events[i], octave);
        double raised = 0;
        for (int c = 0, key = 0; c < shown; ++c)
            if (Notation::isNote(text[c])) raised += OctaveMarks::superscriptWidth(marks.value(key++), px);
        return (shown + (cut ? 1 : 0)) * QFontMetrics(sheetFont(px)).horizontalAdvance(QLatin1Char('M')) + raised + 2.0 * pad;
    }
    void paintChip(QPainter& p, int i, const QRectF& chip, int px, int pad, const OctaveMarks::Context& octave) {
        const Palette& t = Theme::p();
        const auto& ap = Autoplayer::instance();
        const int pos = ap.position();
        const bool done = ap.state() == Autoplayer::State::Finished, natural = ap.natural();
        const NaturalMode& nm = Preferences::instance().naturalMode();
        const ChipText& content = chipText(i);
        const QString& text = content.text;
        const bool cut = text.size() > kMaxChars;
        const int shown = cut ? kMaxChars - 1 : int(text.size());
        const QVector<int> marks = OctaveMarks::perKey(ap.sheet().events[i], octave);
        const bool played = i < pos || done, next = i == pos && !done, hovered = i == m_hover;
        const double lit = hovered ? m_hoverAmount : 0.0;
        QColor mark;
        if (natural) {
            switch (ap.noteStatus(i)) {
            case Autoplayer::NoteStatus::Wrong: if (nm.showWrong) mark = t.danger; break;
            case Autoplayer::NoteStatus::Correct: if (nm.showDone) mark = t.success; break;
            case Autoplayer::NoteStatus::Assisted: if (nm.showAssist) mark = t.info; break;
            case Autoplayer::NoteStatus::Skipped: if (nm.showDone) mark = t.text3; break;
            case Autoplayer::NoteStatus::Pending: break;
            }
        }
        if (mark.isValid() && next) paintKey(p, chip, withAlpha(mark, 0.14), mark, mark);
        else if (next) paintKey(p, chip, mix(withAlpha(playingColor(), 0.16), t.hover, 0.4 * lit), playingColor(), playingColor());
        else if (mark.isValid()) paintKey(p, chip, withAlpha(mark, 0.10), withAlpha(mark, 0.6), withAlpha(mark, 0.45));
        else if (played) paintKey(p, chip, withAlpha(t.text, (t.dark ? 0.08 : 0.06) * lit), mix(t.border, t.borderStrong, lit), QColor());
        else paintKey(p, chip, mix(t.raised, t.hover, lit), mix(t.borderStrong, t.borderHover, lit), mix(t.borderStrong, t.borderHover, lit));
        p.setFont(sheetFont(px));
        const QFontMetrics fm(p.font());
        const double cw = fm.horizontalAdvance(QLatin1Char('M'));
        double cx = chip.left() + pad;
        const QRectF face = chip.adjusted(0, 0, 0, -2);
        const double baseline = face.center().y() + (fm.ascent() - fm.descent()) / 2.0;
        int key = 0;
        for (int c = 0; c < shown; ++c) {
            QColor col = syntaxColor(content.kinds.value(c, Notation::Syntax::Note));
            if (played) col = withAlpha(col, 0.45);
            p.setPen(col);
            p.drawText(QRectF(cx, face.top(), cw + 1, face.height()), Qt::AlignVCenter | Qt::AlignLeft, QString(text[c]));
            cx += cw;
            if (Notation::isNote(text[c])) {
                if (const int o = marks.value(key)) {
                    OctaveMarks::superscript(p, cx - 1, baseline, o, px, col);
                    cx += OctaveMarks::superscriptWidth(o, px);
                    p.setFont(sheetFont(px));
                }
                ++key;
            }
        }
        if (cut) {
            p.setPen(t.text3);
            p.drawText(QRectF(cx, face.top(), cw + 1, face.height()), Qt::AlignVCenter | Qt::AlignLeft, QStringLiteral("…"));
        }
        if (natural && mark.isValid() && ap.noteStatus(i) == Autoplayer::NoteStatus::Skipped)
            p.fillRect(QRectF(chip.left() + 8, chip.center().y(), chip.width() - 16, 1.2), withAlpha(t.text3, 0.8));
        m_hits.push_back({chip, i});
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        const auto& ap = Autoplayer::instance();
        m_hits.clear();
        const int count = int(ap.sheet().events.size());
        if (!count) {
            p.setFont(sheetFont(kText));
            p.setPen(t.text3);
            p.drawText(rect(), Qt::AlignCenter, QStringLiteral("No notes to show"));
            return;
        }
        const OctaveMarks::Context octave = OctaveMarks::Context::current();
        const int at = std::max(0, std::min(ap.position(), count - 1));
        const double top = height() - kPartialHeight + (kPartialHeight - kChip) / 2.0;
        QVector<double> widths;
        double total = 0;
        for (int i = std::max(0, at - 3); i < count; ++i) {
            const double w = chipWidth(i, kText, kPad, octave);
            if (total + w > width()) break;
            widths << w;
            total += w + kGap;
        }
        double x = std::max(0.0, std::floor((width() - (total - kGap)) / 2));
        for (int k = 0; k < widths.size(); ++k) {
            const int i = std::max(0, at - 3) + k;
            const QRectF chip(x + 0.5, top + 0.5, widths[k] - 1, kChip - 1);
            paintChip(p, i, chip, kText, kPad, octave);
            if (ap.hasLoop() && i >= ap.loopFirst() && i <= ap.loopLast())
                p.fillRect(QRectF(chip.left(), chip.bottom() + 3, chip.width() + (i < ap.loopLast() && k + 1 < widths.size() ? kGap : 0), 2), withAlpha(ap.loopEnabled() ? t.info : t.text3, 0.8));
            x += widths[k] + kGap;
        }
        if (!m_large) return;
        int px = kLargeText;
        while (px > kText && chipWidth(at, px, kLargePad, octave) > width()) px -= 2;
        const double w = std::max<double>(kLargeKey, chipWidth(at, px, kLargePad, octave));
        const double text = chipWidth(at, px, 0, octave);
        paintChip(p, at, QRectF(std::floor((width() - w) / 2) + 0.5, 0.5, w - 1, kLargeKey - 1), px, int((w - text) / 2), octave);
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        const int i = chipAt(e->position());
        setCursor(i >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
        if (i == m_hover) return;
        m_hover = i;
        setToolTip(i >= 0 ? noteLabel(i) + QStringLiteral("\nClick to play from here · right-click for loop options") : QString());
        m_hoverTween->to(0.0, i >= 0 ? 1.0 : 0.0);
    }
    void leaveEvent(QEvent*) override { m_hover = -1; update(); }
    void mouseReleaseEvent(QMouseEvent* e) override {
        const int i = chipAt(e->position());
        if (i < 0) return;
        if (e->button() == Qt::LeftButton) Autoplayer::instance().seek(i);
        else if (e->button() == Qt::RightButton && contextMenu) contextMenu(i, e->globalPosition().toPoint());
    }
private:
    QHash<int, ChipText> m_chips;
    QVector<QPair<QRectF, int>> m_hits;
    int m_hover = -1;
    double m_hoverAmount = 0;
    bool m_large = false;
    Tween* m_hoverTween;
};

class HeightEdge : public QWidget {
public:
    static constexpr int kTall = 11;
    std::function<void(int top)> dragged;
    std::function<void(int by)> nudged;
    std::function<void()> dropped, usual;
    HeightEdge() {
        setObjectName("fullEdge");
        setFixedHeight(kTall);
        setCursor(Qt::SizeVerCursor);
        setFocusPolicy(Qt::TabFocus);
        setToolTip("Drag to change the height, double-click for the usual one");
        setAccessibleName("Height of the sheet");
        showFocus(this, Corner::Tag);
    }
protected:
    void enterEvent(QEnterEvent*) override { m_hot = true; update(); }
    void leaveEvent(QEvent*) override { m_hot = false; update(); }
    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() != Qt::LeftButton) return;
        m_grab = qRound(e->position().y());
        m_held = true;
        update();
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if (m_held && dragged) dragged(qRound(e->globalPosition().y()) - m_grab);
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        if (!m_held || e->button() != Qt::LeftButton) return;
        m_held = false;
        if (dropped) dropped();
        update();
    }
    void mouseDoubleClickEvent(QMouseEvent* e) override {
        if (e->button() != Qt::LeftButton) return;
        m_held = false;
        if (usual) usual();
        update();
    }
    void keyPressEvent(QKeyEvent* e) override {
        const int k = e->key();
        if (k == Qt::Key_Up || k == Qt::Key_Down) { if (nudged) nudged(k == Qt::Key_Up ? -kFullStep : kFullStep); }
        else if (k == Qt::Key_Return || k == Qt::Key_Enter || k == Qt::Key_Home) { if (usual) usual(); }
        else QWidget::keyPressEvent(e);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        roundRect(p, QRectF(width() / 2.0 - 17, kTall / 2.0 - 0.5, 34, 3), 1.5, withAlpha(Theme::p().text, m_held ? 0.7 : m_hot || hasFocus() ? 0.5 : 0.2));
    }
private:
    int m_grab = 0;
    bool m_hot = false, m_held = false;
};

class ToolbarFlow : public ChipFlow {
public:
    std::function<void()> fit;
    void setLeast(int width) {
        if (width == m_least) return;
        m_least = width;
        updateGeometry();
    }
    QSize minimumSizeHint() const override { return {m_least, ChipFlow::minimumSizeHint().height()}; }
protected:
    void resizeEvent(QResizeEvent* e) override {
        if (fit) fit();
        ChipFlow::resizeEvent(e);
    }
private:
    int m_least = 0;
};

class StartStopButton : public Interactive {
public:
    StartStopButton() {
        setFixedSize(200, 56);
        setFocusPolicy(Qt::StrongFocus);
        setAccessibleName("Start");
    }
    void setActive(bool a) {
        if (a == m_active) return;
        m_active = a;
        setAccessibleName(a ? "Stop" : "Start");
        update();
    }
    void setCaption(const QString& c) { if (c != m_caption) { m_caption = c; update(); } }
    void setActiveCaption(const QString& c) { if (c != m_activeCaption) { m_activeCaption = c; update(); } }
    void setPaused(bool p) {
        if (p == m_paused) return;
        m_paused = p;
        update();
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        begin(p);
        const Palette& t = Theme::p();
        const double lift = m_active ? 0.0 : isDown() ? 0.5 : -1.0 * m_hover;
        const QRectF body = QRectF(0, 3, width() - 2, height() - 9).translated(0, lift);
        const double corner = kStartCorner * t.radius;

        const Glass& glass = Glass::instance();
        if (glass.active()) {
            p.setPen(Qt::NoPen);
            for (int i = 0; i < 4; ++i) {
                p.setBrush(withAlpha(Qt::black, (t.dark ? 0.10 : 0.05) * (0.6 + 0.4 * m_hover)));
                p.drawRoundedRect(body.adjusted(1 - i * 0.5, 2 + i, -1 + i * 0.5, 1.5 + i * 1.2), corner, corner);
            }
        }

        QColor fg, sub;
        if (!m_active) {
            if (glass.active()) {
                const QColor edge = t.dark ? QColor(Qt::black) : QColor(Qt::white);
                QLinearGradient g(body.topLeft(), body.bottomLeft());
                g.setColorAt(0, glass.pane(mix(t.accent, t.dark ? QColor(Qt::white) : QColor(0x3A, 0x3B, 0x40), 0.10 * m_hover + (t.dark ? 0 : 0.10)), m_hover, t.onAccent));
                g.setColorAt(1, glass.pane(mix(t.accent, edge, t.dark ? 0.11 : 0.0), m_hover, t.onAccent));
                p.setBrush(g);
                p.setPen(QPen(mix(t.accent, edge, 0.18), 1));
                p.drawRoundedRect(body.adjusted(0.5, 0.5, -0.5, -0.5), corner, corner);
                p.save();
                p.setClipRect(QRectF(body.left(), body.top(), body.width(), 7));
                p.setBrush(Qt::NoBrush);
                p.setPen(QPen(QColor(255, 255, 255, t.dark ? 120 : 60), 1));
                p.drawRoundedRect(body.adjusted(1, 1, -1, -1), corner - 1, corner - 1);
                p.restore();
                if (m_hover > 0.01) {
                    QPainterPath clip;
                    clip.addRoundedRect(body, corner, corner);
                    p.save();
                    p.setClipPath(clip);
                    const double x = body.left() - 60 + (body.width() + 120) * m_hover;
                    QLinearGradient sheen(x - 40, 0, x + 40, 0);
                    sheen.setColorAt(0, QColor(255, 255, 255, 0));
                    sheen.setColorAt(0.5, QColor(255, 255, 255, t.dark ? 70 : 40));
                    sheen.setColorAt(1, QColor(255, 255, 255, 0));
                    p.fillRect(body, sheen);
                    p.restore();
                }
            } else {
                p.setPen(Qt::NoPen);
                p.setBrush(mix(t.accent, t.dark ? QColor(Qt::black) : QColor(Qt::white), isDown() ? 0.18 : 0.10 * m_hover));
                p.drawRoundedRect(body, corner, corner);
            }
            fg = t.onAccent;
            sub = withAlpha(t.onAccent, 0.6);
        } else {
            p.setBrush(Glass::instance().pane(mix(t.raised, t.hover, m_hover), m_hover));
            p.setPen(QPen(mix(t.borderStrong, t.borderHover, m_hover), 1));
            p.drawRoundedRect(body.adjusted(0.5, 0.5, -0.5, -0.5), corner, corner);
            fg = t.text;
            sub = t.text2;
        }
        drawFocus(p, body, kStartCorner, m_active ? QColor() : t.accent);

        const QPointF c(body.left() + 24, body.center().y());
        if (m_active) {
            p.setPen(Qt::NoPen);
            p.setBrush(fg);
            p.drawRoundedRect(QRectF(c.x() - 6, c.y() - 6, 12, 12), 2, 2);
        } else {
            QPainterPath triangle;
            triangle.moveTo(c.x() - 5, c.y() - 7.5);
            triangle.lineTo(c.x() + 7.5, c.y());
            triangle.lineTo(c.x() - 5, c.y() + 7.5);
            triangle.closeSubpath();
            p.setPen(QPen(fg, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(fg);
            p.drawPath(triangle);
        }

        const double tx = c.x() + 22;
        const QFont title = uiFont(15, QFont::DemiBold);
        const QFont small = uiFont(11, QFont::Medium);
        p.setFont(title);
        p.setPen(fg);
        p.drawText(QRectF(tx, body.top() + 8, body.right() - tx - 12, 20), Qt::AlignLeft | Qt::AlignVCenter,
                   m_active ? QStringLiteral("Stop") : QStringLiteral("Start"));
        p.setFont(small);
        p.setPen(sub);
        const QString caption = m_active ? (m_paused ? QStringLiteral("Paused") : m_activeCaption) : m_caption;
        p.drawText(QRectF(tx, body.top() + 26, body.right() - tx - 12, 16), Qt::AlignLeft | Qt::AlignVCenter,
                   QFontMetrics(small).elidedText(caption, Qt::ElideRight, int(body.right() - tx - 12)));
    }
private:
    bool m_active = false;
    bool m_paused = false;
    QString m_activeCaption = QStringLiteral("Listening…");
    QString m_caption;
};

AutoplayerPage::AutoplayerPage()
    : Page("autoplayer", "Autoplayer", {}) {
    auto& ap = Autoplayer::instance();
    auto& prefs = Preferences::instance();
    auto* library = new Button("Sheets", "sheets", Button::Ghost, true);
    connect(library, &QAbstractButton::clicked, [] { navigateTo("sheets"); });
    m_importMidi = new Button("Import MIDI", "midi", Button::Ghost, true);
    m_importMidi->setObjectName("autoplayerImportMidi");
    m_importMidi->setToolTip("Turn a .mid or .midi file into a sheet (notes, chords and timing), save it to your library and play it here");
    connect(m_importMidi, &QAbstractButton::clicked, this, [this] { importMidi(); });
    m_layoutChoice = new SegmentedControl({"Side by side", "Standard"}, 0);
    m_layoutChoice->setIcons({"layout-side", "layout-stack"});
    m_layoutChoice->setBare(true);
    m_layoutChoice->setObjectName("autoplayerLayout");
    m_layoutChoice->setAccessibleName("Layout");
    m_layoutChoice->setOptionTips({"Side by side (the default): the Session box next to the player whenever the window has room",
                                   "Standard: the Session box under the player (beside it only on very wide windows)"});
    connect(m_layoutChoice, &SegmentedControl::changed, this, [this](int i) {
        Paths::settings().setValue(m_full ? "autoplayer/layout" : "autoplayer/layoutPartial", i == 0 ? "side" : "standard");
        applyLayout(true);
    });
    m_editButton = new Button("Edit sheet", "pen", Button::Ghost, true);
    m_editButton->setObjectName("autoplayerEditSheet");
    connect(m_editButton, &QAbstractButton::clicked, this, &AutoplayerPage::openEditor);
    auto* copySheet = new IconButton("copy", "Copy sheet: the notation, to paste anywhere", 30, 15);
    copySheet->setObjectName("copySheet");
    connect(copySheet, &QAbstractButton::clicked, this, [] {
        const auto& a = Autoplayer::instance();
        Library::copyNotation(a.text(), a.sheetName());
    });
    auto* star = new StarButton(ap.sheetId(), 30);
    star->setObjectName("autoplayerStar");
    m_sheetName = header()->useName();
    m_sheetName->setObjectName("autoplayerSheetName");
    header()->add(m_editButton);
    header()->add(star);
    header()->add(copySheet);
    header()->add(m_importMidi);
    header()->add(library);
    body()->setSpacing(0);
    setAcceptDrops(true);
    auto* drop = new Card(QMargins(18, 14, 18, 14), false, 0);
    drop->setObjectName("autoplayerDropHint");
    {
        auto* h = new QHBoxLayout;
        h->addWidget(new IconView("upload", 18, "1"));
        h->addSpacing(8);
        h->addWidget(makeLabel("Drop a MIDI file (.mid, .midi) or a text sheet (.txt): it's added to your library and loaded here.",
                               13, QFont::Medium, "1", true), 1);
        drop->body()->addLayout(h);
    }
    m_dropHint = new QWidget;
    auto* dropRow = new QVBoxLayout(m_dropHint);
    dropRow->setContentsMargins(0, 0, 0, 16);
    dropRow->addWidget(drop);
    m_dropHint->hide();

    m_state = new Tag("Stopped", Tag::Neutral, true);
    m_state->setBare(true);
    auto* stateRow = new ChipFlow;
    stateRow->setObjectName("autoplayerStateRow");
    stateRow->setSpacing(18, 6);
    stateRow->setLeastAtWidth(true);
    stateRow->add(m_state);
    m_stayPaused = new Button("Stay paused", "pause", Button::Ghost, true);
    m_stayPaused->setObjectName("stayPaused");
    m_stayPaused->setToolTip("Paused because the target window lost focus. Auto Resume plays on once it's back.\n"
                             "Stay paused keeps it paused until you press Resume.");
    connect(m_stayPaused, &QAbstractButton::clicked, [] { Autoplayer::instance().pause(); });
    stateRow->add(m_stayPaused);
    m_stayPaused->hide();
    m_resume = new Button("Resume", "flag", Button::Ghost, true);
    m_resume->setObjectName("resumeLast");
    stateRow->add(m_resume);
    m_resume->hide();
    auto keyGroup = [stateRow](const char* name, const char* titleName, const char* capsName, const QString& title, QLabel** label, QWidget** caps) {
        auto* group = new QWidget;
        group->setObjectName(QString::fromLatin1(name));
        auto* h = new QHBoxLayout(group);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(7);
        h->setSizeConstraint(QLayout::SetFixedSize);
        *label = makeLabel(title, 11, QFont::Medium, "3");
        (*label)->setObjectName(QString::fromLatin1(titleName));
        *caps = new QWidget;
        (*caps)->setObjectName(QString::fromLatin1(capsName));
        auto* row = new QHBoxLayout(*caps);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(4);
        h->addWidget(*label, 0, Qt::AlignVCenter);
        h->addWidget(*caps, 0, Qt::AlignVCenter);
        stateRow->add(group);
        return group;
    };
    m_startKeys = keyGroup("autoplayerStartKeys", "startKeyTitle", "startKeyCaps", "Start / Stop", &m_startTitle, &m_startCaps);
    m_actionKeys = keyGroup("autoplayerActionKeys", "actionKeyTitle", "actionKeyCaps", "Trigger", &m_keyTitle, &m_keyCaps);
    auto* editKey = new IconButton("pen", "Change these keys in Settings › Keyboard Shortcuts", 26, 13);
    editKey->setObjectName("editKey");
    connect(editKey, &QAbstractButton::clicked, [] {
        navigateTo("settings");
        emit Bus::instance().revealSetting(Autoplayer::instance().automatic() ? "pause" : "trigger");
    });
    m_actionKeys->layout()->addWidget(editKey);
    stateRow->add(m_layoutChoice);
    stateRow->setLastAtRight(true);
    body()->addSpacing(6);
    body()->addWidget(stateRow);
    body()->addSpacing(20);
    body()->addWidget(m_dropHint);

    m_row = new ResponsiveRow(1180, kColumnGap);
    m_player = new QWidget;
    m_player->setObjectName("playerBox");
    auto* player = new QVBoxLayout(m_player);
    player->setContentsMargins(0, 0, 0, 0);
    player->setSpacing(0);

    auto* toolbar = new ToolbarFlow;
    toolbar->fit = [this] { fitToolbar(); };
    toolbar->setObjectName("autoplayerToolbar");
    toolbar->setSpacing(16, 10);
    toolbar->setLastAtRight(true);
    toolbar->setLeastAtWidth(true);
    m_toolbar = toolbar;
    auto* modeGroup = new QWidget;
    modeGroup->setObjectName("autoplayerModeGroup");
    auto* tb = new QHBoxLayout(modeGroup);
    tb->setContentsMargins(0, 0, 0, 0);
    tb->setSpacing(6);
    tb->setSizeConstraint(QLayout::SetFixedSize);
    m_viewAndTools = new QWidget;
    auto* vt = new QHBoxLayout(m_viewAndTools);
    vt->setContentsMargins(0, 0, 0, 0);
    vt->setSpacing(12);
    vt->setSizeConstraint(QLayout::SetFixedSize);
    auto* viewGroup = new QWidget;
    viewGroup->setObjectName("autoplayerViewGroup");
    auto* vg = new QHBoxLayout(viewGroup);
    vg->setContentsMargins(0, 0, 0, 0);
    vg->setSizeConstraint(QLayout::SetFixedSize);
    auto* toolGroup = new QWidget;
    toolGroup->setObjectName("autoplayerViewTools");
    auto* tbr = new QHBoxLayout(toolGroup);
    tbr->setContentsMargins(0, 0, 0, 0);
    tbr->setSpacing(6);
    tbr->setSizeConstraint(QLayout::SetFixedSize);
    m_viewMode = new SegmentedControl({"Partial", "Full"}, 0);
    m_viewMode->setBare(true);
    m_viewMode->setObjectName("autoplayerViewMode");
    m_viewMode->setAccessibleName("How much of the sheet to show");
    m_viewMode->setToolTip("How much of the sheet to show. Click any note to play from there.");
    connect(m_viewMode, &SegmentedControl::changed, this, [this](int i) { setFullView(i == 1); });
    m_playMode = new SegmentedControl({"Automatic", "Manual", "Natural"}, modeIndex(ap.mode()));
    m_playMode->setBare(true);
    m_playMode->setObjectName("playMode");
    m_playMode->setAccessibleName("Play mode");
    m_playMode->setOptionTips({"Automatic (the default): shhh plays the whole sheet by itself",
                               "Manual: each press of the trigger key plays the next note",
                               "Natural: you play the sheet yourself and shhh follows along"});
    connect(m_playMode, &SegmentedControl::changed, this, [](int i) {
        auto& a = Autoplayer::instance();
        const bool wasPlaying = a.inSession();
        const auto mode = modeAt(i);
        a.setMode(mode);
        notifyInfo(QStringLiteral("%1 playback%2").arg(Preferences::modeName(mode), wasPlaying ? ": the session was stopped" : QString()),
                   mode == Autoplayer::Mode::Automatic ? "play" : mode == Autoplayer::Mode::Natural ? "piano" : "keyboard");
    });
    tb->addWidget(m_playMode);
    m_naturalSettings = new IconButton("settings", "Natural settings: recognition, wrong notes, skipping and Note Assist "
                                                   "(Note Configuration › Natural)", 30, 15);
    m_naturalSettings->setObjectName("naturalSettings");
    connect(m_naturalSettings, &QAbstractButton::clicked, [] { emit Bus::instance().openNaturalSettings(); });
    tb->addWidget(m_naturalSettings);
    auto* exitFocus = new Button("Exit Focus Mode", "x", Button::Secondary, true);
    m_exitFocus = exitFocus;
    exitFocus->setToolTip("Esc");
    connect(exitFocus, &QAbstractButton::clicked, [] { emit Bus::instance().setFocusMode(false); });
    m_exitFocus->hide();
    auto* floating = new Button("Float", "window", Button::Ghost, true);
    floating->setObjectName("autoplayerFloat");
    floating->setAccessibleName("Float");
    floating->setToolTip("Float: open the floating viewer, which stays on top of your game");
    m_floatButton = floating;
    connect(floating, &QAbstractButton::clicked, [] { emit Bus::instance().openFloatingViewer(); });
    tbr->addWidget(floating);
    m_focusButton = new Button("Focus", "focus", Button::Ghost, true);
    m_focusButton->setObjectName("autoplayerFocus");
    m_focusButton->setAccessibleName("Focus");
    auto focusTip = [this] {
        const QString key = AppShortcuts::instance().hint("focus");
        m_focusButton->setToolTip(QStringLiteral("Focus Mode: just the sheet and the playback controls") + (key.isEmpty() ? QString() : QStringLiteral("  (%1)").arg(key)));
    };
    focusTip();
    connect(&AppShortcuts::instance(), &AppShortcuts::changed, m_focusButton, focusTip);
    connect(m_focusButton, &QAbstractButton::clicked, [] { emit Bus::instance().setFocusMode(true); });
    tbr->addWidget(m_focusButton);
    tbr->addWidget(m_exitFocus);
    vg->addWidget(m_viewMode);
    vt->addWidget(viewGroup);
    vt->addWidget(toolGroup);
    m_toolWords = m_floatButton->sizeHint().width() + m_focusButton->sizeHint().width();
    toolbar->add(modeGroup);
    toolbar->add(m_viewAndTools);
    player->addWidget(m_toolbar);
    player->addSpacing(10);
    m_lead = new QWidget;
    auto* leadRow = new QHBoxLayout(m_lead);
    leadRow->setContentsMargins(0, 0, 0, 0);
    leadRow->addStretch(1);
    m_largeNote = new Button("Large note", {}, Button::Ghost, true);
    m_largeNote->setObjectName("autoplayerLargeNote");
    m_largeNote->setCheckStyle(true, true);
    m_largeNote->setChecked(Paths::settings().value("autoplayer/largeNote", false).toBool());
    m_largeNote->setToolTip("Show the next note large, above the row");
    connect(m_largeNote, &QAbstractButton::clicked, this, [this](bool on) {
        Paths::settings().setValue("autoplayer/largeNote", on);
        m_strip->setLarge(on);
        fitHeights();
    });
    leadRow->addWidget(m_largeNote, 0, Qt::AlignTop);
    player->addWidget(m_lead);

    m_viewer = new QWidget;
    auto* vv = new QVBoxLayout(m_viewer);
    vv->setContentsMargins(0, 0, 0, 0);
    vv->setSpacing(0);
    m_strip = new EventStrip;
    m_strip->setObjectName("partialView");
    m_strip->setLarge(m_largeNote->isChecked());
    m_strip->contextMenu = [this](int i, const QPoint& g) { noteMenu(i, g); };
    vv->addWidget(m_strip);
    m_fullView = new SheetEditor;
    m_fullView->setObjectName("fullView");
    m_fullView->setViewer(true);
    m_fullView->setPlaceholderText("No sheet loaded");
    m_fullView->setAccessibleName("The whole sheet");
    m_fullView->setNoteNavigation([](int pos) -> std::pair<int, int> {
        const auto& a = Autoplayer::instance();
        const int i = a.eventAt(pos);
        if (i < 0) return {-1, 0};
        const auto& e = a.sheet().events[i];
        return {e.start, e.length};
    });
    connect(m_fullView, &SheetEditor::noteClicked, this, [](int pos) {
        auto& a = Autoplayer::instance();
        const int i = a.eventAt(pos);
        if (i >= 0) a.seek(i);
    });
    connect(m_fullView, &SheetEditor::noteContextMenu, this, [this](int pos, const QPoint& g) {
        const int i = Autoplayer::instance().eventAt(pos);
        if (i >= 0) noteMenu(i, g);
    });
    vv->addWidget(m_fullView, 1);
    auto* edge = new HeightEdge;
    edge->dragged = [this](int top) { setFullHeight(m_viewer->mapFromGlobal(QPoint(0, top)).y() + HeightEdge::kTall, false); };
    edge->nudged = [this](int by) { setFullHeight(fullHeight() + by); };
    edge->dropped = [this] { setFullHeight(fullHeight()); };
    edge->usual = [this] { useUsualHeight(); };
    m_fullEdge = edge;
    vv->addWidget(m_fullEdge);
    if (Paths::settings().contains("autoplayer/fullHeight")) m_fullWant = std::clamp(Paths::settings().value("autoplayer/fullHeight").toInt(), kFullLeast, kFullMost);
    player->addWidget(m_viewer);
    {
        auto* heardRow = new QHBoxLayout;
        heardRow->setContentsMargins(0, 6, 0, 0);
        heardRow->setSpacing(10);
        m_heard = makeLabel("", 12, QFont::Medium, "2");
        m_heard->setObjectName("naturalHeard");
        m_heard->setTextFormat(Qt::RichText);
        heardRow->addWidget(m_heard, 1);
        m_naturalStats = makeLabel("", 12, QFont::Medium, "3");
        m_naturalStats->setObjectName("naturalStats");
        heardRow->addWidget(m_naturalStats);
        player->addLayout(heardRow);
    }
    m_viewerTween = new Tween(this, [this](double t) { setViewerHeight(t); }, 240);
    connect(m_viewerTween, &Tween::finished, this, [this] {
        m_strip->setGraphicsEffect(nullptr);
        m_fullView->setGraphicsEffect(nullptr);
        if (m_full && std::abs(m_viewerHeight - fullHeight()) > 1) {
            m_animFrom = m_animTo = fullHeight();
            setViewerHeight(1.0);
        }
    });

    m_editorPanel = new QWidget;
    auto* ed = new QVBoxLayout(m_editorPanel);
    ed->setContentsMargins(0, 0, 0, 0);
    ed->setSpacing(10);
    m_editor = new SheetEditor;
    m_editor->followOctaveMarks([this] { return OctaveMarks::forStored(m_editor->toPlainText(), SheetDocument::live().state().timing, OctaveMarks::Context::current()); });
    m_editor->setPlaceholderText("Paste a whole sheet here, e.g.  [tu] u i o | o i u y | {tuo} …");
    m_editor->setAccessibleName("Sheet text");
    m_editor->setMinimumHeight(320);
    connect(m_editor, &SheetEditor::cleaned, this, [this](int n) {
        m_cleanNote = QStringLiteral("Removed %1 unsupported character%2").arg(n).arg(n == 1 ? "" : "s");
        m_cleanTimer.start();
        validateEditor();
    });
    ed->addWidget(m_editor, 1);
    m_editorStatus = makeLabel("", 12, QFont::Normal, "2", true);
    ed->addWidget(m_editorStatus);
    auto* edActions = new QHBoxLayout;
    edActions->setSpacing(8);
    auto* cancel = new Button("Cancel", "x", Button::Ghost);
    cancel->setToolTip("Discard these edits and go back to the sheet as it was");
    connect(cancel, &QAbstractButton::clicked, this, &AutoplayerPage::cancelEditing);
    edActions->addWidget(cancel);
    edActions->addStretch();
    auto* saveBtn = new Button("Save to library", "save", Button::Secondary);
    saveBtn->setToolTip("Keep these edits in your Sheets library");
    connect(saveBtn, &QAbstractButton::clicked, this, [this] { saveEditorToLibrary(); });
    auto* done = new Button("Done", "check", Button::Primary);
    done->setToolTip("Use these edits for this session (not saved to the library)");
    connect(done, &QAbstractButton::clicked, this, &AutoplayerPage::finishEditing);
    edActions->addWidget(saveBtn);
    edActions->addWidget(done);
    ed->addLayout(edActions);
    player->addWidget(m_editorPanel);
    m_validate.setSingleShot(true);
    m_validate.setInterval(180);
    connect(&m_validate, &QTimer::timeout, this, &AutoplayerPage::validateEditor);
    m_recovery.setSingleShot(true);
    m_recovery.setInterval(800);
    connect(&m_recovery, &QTimer::timeout, this, &AutoplayerPage::stashRecovery);
    connect(m_editor, &QPlainTextEdit::textChanged, this, [this] { m_validate.start(); if (m_editing) m_recovery.start(); });
    askSheetName = [this](const QString& suggestion) {
        return Library::askText(this, "Save to library", "Name this sheet", suggestion, "Save");
    };
    confirmDiscard = [this] {
        return Library::confirm(this, "Discard edits", "Discard your changes to this sheet?",
                                "The sheet goes back to how it was before you started editing.", "Discard");
    };
    m_cleanTimer.setSingleShot(true);
    m_cleanTimer.setInterval(4000);
    connect(&m_cleanTimer, &QTimer::timeout, this, [this] { m_cleanNote.clear(); validateEditor(); });

    m_hint = makeLabel("", 13, QFont::Normal, "2", true);
    m_hint->setObjectName("autoplayerHint");
    player->addSpacing(8);
    player->addWidget(m_hint);

    QVBoxLayout* dock = addFooter();
    footer()->setObjectName("autoplayerDock");
    m_timeline = new Timeline;
    m_timeline->setObjectName("timeline");
    dock->addWidget(m_timeline);
    auto* facts = new ChipFlow;
    facts->setObjectName("autoplayerFacts");
    facts->setSpacing(18, 4);
    facts->setLastAtRight(true);
    facts->setLeastAtWidth(true);
    m_position = makeLabel("", 12, QFont::Medium, "2");
    facts->add(m_position);
    for (QLabel*& part : m_meta) {
        part = makeLabel("", 12, QFont::Medium, "2");
        part->hide();
        facts->add(part);
    }
    m_loopLabel = makeLabel("", 12, QFont::Medium, "3");
    m_elapsed = makeLabel("", 12, QFont::Medium, "3");
    facts->add(m_loopLabel);
    facts->add(m_elapsed);
    dock->addWidget(facts);
    dock->addSpacing(10);

    auto* loopGroup = new QWidget;
    loopGroup->setObjectName("autoplayerLoopGroup");
    auto* loopRow = new QHBoxLayout(loopGroup);
    loopRow->setContentsMargins(0, 0, 0, 0);
    loopRow->setSpacing(4);
    loopRow->setSizeConstraint(QLayout::SetFixedSize);
    m_loopButton = new Button("Loop section", "repeat", Button::Ghost, true);
    m_loopButton->setCheckable(true);
    m_loopButton->setToolTip("Repeat a section of the sheet. Set its start and end here, drag them on the timeline, "
                             "or right-click a note.");
    connect(m_loopButton, &QAbstractButton::clicked, this, [this] {
        auto& a = Autoplayer::instance();
        a.setLoopEnabled(!a.loopEnabled());
        if (a.loopEnabled()) toast(QStringLiteral("Looping notes %1 to %2").arg(a.loopFirst() + 1).arg(a.loopLast() + 1), "repeat");
    });
    m_loopStart = new Button("Set start", "flag", Button::Ghost, true);
    connect(m_loopStart, &QAbstractButton::clicked, this, [] {
        auto& a = Autoplayer::instance();
        a.setLoopStart(std::min(a.position(), a.total() - 1));
    });
    m_loopEnd = new Button("Set end", "flag", Button::Ghost, true);
    connect(m_loopEnd, &QAbstractButton::clicked, this, [] {
        auto& a = Autoplayer::instance();
        a.setLoopEnd(std::max(0, std::min(a.position() > 0 ? a.position() - 1 : 0, a.total() - 1)));
    });
    m_loopClear = new IconButton("x", "Clear the loop", 28, 14);
    connect(m_resume, &QAbstractButton::clicked, this, [] {
        auto& a = Autoplayer::instance();
        const int at = a.lastPosition();
        if (at > 0 && a.seek(at)) toast(QStringLiteral("Next: note %1, where you stopped").arg(at + 1), "flag");
    });
    connect(m_loopClear, &QAbstractButton::clicked, this, [] { Autoplayer::instance().clearLoop(); });
    loopRow->addWidget(m_loopButton);
    loopRow->addWidget(m_loopStart);
    loopRow->addWidget(m_loopEnd);
    loopRow->addWidget(m_loopClear);

    auto* controlsFlow = new ChipFlow;
    controlsFlow->setObjectName("autoplayerControls");
    controlsFlow->setSpacing(8, 10);
    controlsFlow->setLastAtRight(true);
    auto* transport = new QWidget;
    auto* controls = new QHBoxLayout(transport);
    controls->setContentsMargins(0, 0, 4, 0);
    controls->setSpacing(8);
    controls->setSizeConstraint(QLayout::SetFixedSize);
    m_startStop = new StartStopButton;
    connect(m_startStop, &QAbstractButton::clicked, this, &AutoplayerPage::toggle);
    controls->addWidget(m_startStop);
    auto* steps = new QWidget;
    auto* stepRow = new QHBoxLayout(steps);
    stepRow->setContentsMargins(0, 0, 0, 0);
    stepRow->setSpacing(8);
    stepRow->setSizeConstraint(QLayout::SetFixedSize);
    m_pause = new Button("Pause", "pause", Button::Secondary);
    m_pause->setToolTip("Stop listening for a moment without losing your place");
    connect(m_pause, &QAbstractButton::clicked, this, &AutoplayerPage::togglePause);
    stepRow->addWidget(m_pause, 0, Qt::AlignVCenter);
    m_restart = new IconButton("skip-back", "Back to the first note (or the loop start)", 36, 18);
    connect(m_restart, &QAbstractButton::clicked, this, [] { Autoplayer::instance().restart(); });
    stepRow->addWidget(m_restart, 0, Qt::AlignVCenter);
    m_scheduling = new Button("Scheduling", {}, Button::Ghost, true);
    m_scheduling->setObjectName("autoScheduling");
    m_scheduling->setCheckStyle(true, true);
    m_scheduling->setChecked(prefs.autoScheduling());
    connect(m_scheduling, &QAbstractButton::clicked, this, [this](bool on) {
        auto& a = Autoplayer::instance();
        if (!on && a.scheduled()) a.cancelSchedule();
        Preferences::instance().setAutoScheduling(on);
        toast(on ? QStringLiteral("Automatic: a countdown first, and Schedule") : QStringLiteral("Automatic starts the moment you press Start"), "clock");
        refresh();
    });
    m_schedule = new Button("Schedule", "clock", Button::Ghost, true);
    m_schedule->setObjectName("schedule");
    m_schedule->setToolTip("Start by itself after a delay, with a countdown");
    connect(m_schedule, &QAbstractButton::clicked, this, &AutoplayerPage::scheduleMenu);
    m_skip = new Button("Skip", "skip-forward", Button::Ghost, true);
    m_skip->setObjectName("naturalSkip");
    connect(m_skip, &QAbstractButton::clicked, this, [] {
        QString err;
        if (!Autoplayer::instance().skip(&err) && !err.isEmpty()) notifyInfo(err);
    });
    m_schedule->setMinimumWidth(m_schedule->sizeHint().width());
    m_scheduleGroup = new QWidget;
    m_scheduleGroup->setObjectName("autoplayerScheduleGroup");
    auto* sg = new QHBoxLayout(m_scheduleGroup);
    sg->setContentsMargins(0, 0, 0, 0);
    sg->setSpacing(8);
    sg->setSizeConstraint(QLayout::SetFixedSize);
    sg->addWidget(m_scheduling, 0, Qt::AlignVCenter);
    sg->addWidget(m_schedule, 0, Qt::AlignVCenter);
    controlsFlow->add(transport);
    controlsFlow->add(steps);
    controlsFlow->add(m_scheduleGroup);
    controlsFlow->add(m_skip);
    controlsFlow->add(loopGroup);
    dock->addWidget(controlsFlow);
    auto* playerColumn = new QWidget;
    m_playerColumn = playerColumn;
    auto* pc = new QVBoxLayout(playerColumn);
    pc->setContentsMargins(0, 0, 0, 0);
    pc->setSpacing(0);
    pc->addWidget(m_player);
    pc->addStretch(1);
    m_row->box()->addWidget(playerColumn, 3);

    auto* session = new SessionBox;
    m_session = session;
    auto* sessionColumn = new QWidget;
    auto* sc = new QVBoxLayout(sessionColumn);
    sc->setContentsMargins(0, 0, 0, 0);
    sc->setSpacing(0);
    sc->addWidget(session);
    sc->addStretch(1);
    m_row->box()->addWidget(sessionColumn, 2);
    body()->addWidget(m_row);
    for (QWidget* w : {static_cast<QWidget*>(m_row), m_viewer, m_player, m_editorPanel}) w->installEventFilter(this);
    connect(m_row, &ResponsiveRow::directionChanged, this, [this] { applyLayout(false); });
    finish();

    m_flash.setSingleShot(true);
    m_flash.setInterval(140);
    connect(&m_flash, &QTimer::timeout, this, [this] { for (KeyCap* c : m_caps) c->setLit(false); });
    m_tick.setInterval(1000);
    connect(&m_tick, &QTimer::timeout, this, [this] { if (isVisible()) refresh(); else m_stale = true; });
    connect(&ap, &Autoplayer::stateChanged, this, [this] {
        if (Autoplayer::instance().active()) m_tick.start(); else m_tick.stop();
        refresh();
    });
    connect(&ap, &Autoplayer::sheetChanged, this, [this, star] {
        star->setSheet(Autoplayer::instance().sheetId());
        m_strip->rebuild();
        syncFullText();
        refresh();
    });
    connect(&ap, &Autoplayer::loopChanged, this, &AutoplayerPage::refresh);
    connect(&ap, &Autoplayer::modeChanged, this, [this] { refreshKeys(); refresh(); });
    connect(&ap, &Autoplayer::countdownChanged, this, &AutoplayerPage::refresh);
    connect(&ap, &Autoplayer::armedChanged, this, &AutoplayerPage::refresh);
    connect(&ap, &Autoplayer::holdPlayChanged, this, &AutoplayerPage::refresh);
    connect(&ap, &Autoplayer::planChanged, this, [this] {
        refresh();
        syncOctaveMarks();
    });
    connect(&ap, &Autoplayer::scheduleChanged, this, &AutoplayerPage::refresh);
    connect(&ap, &Autoplayer::heard, this, [this] { refreshHeard(); });
    connect(&ap, &Autoplayer::statusChanged, this, [this] { m_strip->update(); refreshHeard(); });
    connect(&HumanizerStore::instance(), &HumanizerStore::changed, this, &AutoplayerPage::refresh);
    Pacer::onNotes(this, [this] {
        const int pos = Autoplayer::instance().position();
        if (isVisible()) refresh();
        else m_stale = true;
        if (pos > 0 && Autoplayer::instance().active() && isVisible()) {
            for (KeyCap* c : m_caps) c->setLit(true);
            m_flash.start();
        }
    });
    connect(&ap, &Autoplayer::notice, this, [this](const QString& msg) {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (msg == m_lastNotice && now - m_lastNoticeAt < 2500) return;
        m_lastNotice = msg;
        m_lastNoticeAt = now;
        notifyInfo(msg, msg.startsWith("Looping") ? "repeat" : "info");
    });
    connect(&prefs, &Preferences::changed, this, [this] { refreshKeys(); refresh(); marksMayChange(); });
    connect(&MidiDevices::instance(), &MidiDevices::changed, this, [this] { marksMayChange(); });
    connect(&SyntaxColors::instance(), &SyntaxColors::changed, this, &AutoplayerPage::recolor);
    connect(&Theme::instance(), &Theme::changed, this, &AutoplayerPage::recolor);
    recolor();
    connect(&PlaybackHistory::instance(), &PlaybackHistory::changed, this, &AutoplayerPage::refresh);

    m_full = Paths::settings().value("autoplayer/view").toString() == QStringLiteral("full");
    m_viewMode->setIndex(m_full ? 1 : 0, false);
    m_strip->rebuild();
    syncFullText();
    refreshKeys();
    applyLayout(false);
    updateLayout();
    refresh();
}

void AutoplayerPage::recolor() {
    const QColor c = playingColor();
    m_state->setDotColor(m_state->tone() == Tag::Success ? c : QColor());
    m_fullView->setCurrentColor(c);
    m_strip->update();
}

int AutoplayerPage::roomBelow(const QWidget* w) const {
    return viewport()->height() - topSpace() - bottomSpace() - w->mapTo(body()->parentWidget(), QPoint(0, 0)).y();
}

int AutoplayerPage::usualHeight() const {
    if (!m_focus && !m_row->horizontal()) return kFullHeight;
    return std::clamp(roomBelow(m_viewer) - (m_focus ? 18 : kHintRoom) - (m_heard->isHidden() && m_naturalStats->isHidden() ? 0 : 18), kFullLeast + 60, kFullMost);
}

bool AutoplayerPage::sideBySide() const {
    if (m_full) return Paths::settings().value("autoplayer/layout", "side").toString() != QLatin1String("standard");
    return Paths::settings().value("autoplayer/layoutPartial", "standard").toString() == QLatin1String("side");
}

void AutoplayerPage::fitHeights() {
    const bool beside = m_row->horizontal();
    const bool partial = !m_full && !m_editing;
    const int taken = m_toolbar->height() + kLeadLeast + m_strip->height() + kHintRoom + 18 + kColumnGap;
    m_session->setFixedHeight(beside ? std::max(360, roomBelow(m_row)) : partial ? std::max(240, roomBelow(m_row) - taken) : SessionBox::kHeight);
    m_session->parentWidget()->setVisible(!m_focus && (beside || !m_editing));
    m_editor->setMinimumHeight(160);
    m_editorPanel->setFixedHeight(std::max(280, roomBelow(m_editorPanel) - 8));
    m_hint->setVisible(!m_focus && !m_editing);
    m_lead->setVisible(partial);
    m_hint->setAlignment(partial ? Qt::AlignHCenter | Qt::AlignTop : Qt::AlignLeft | Qt::AlignTop);
    if (partial) m_lead->setFixedHeight(beside ? std::max(kLeadLeast, int((roomBelow(m_lead) - m_strip->height() - kHintRoom) * 0.44)) : kLeadLeast);
    if (m_editing || m_viewerTween->isRunning()) return;
    m_animFrom = m_animTo = m_full ? fullHeight() : m_strip->height();
    setViewerHeight(1.0);
}

bool AutoplayerPage::eventFilter(QObject* o, QEvent* e) {
    if (e->type() == QEvent::Move && (o == m_row || o == m_viewer || o == m_player || o == m_editorPanel)) fitHeights();
    return Page::eventFilter(o, e);
}

void AutoplayerPage::applyLayout(bool animate) {
    const bool side = sideBySide();
    if (m_layoutChoice->index() != (side ? 0 : 1)) m_layoutChoice->setIndex(side ? 0 : 1, false);
    const bool wasBeside = m_row->horizontal();
    m_row->setBreakpoint(side ? kSideBySideMin : 1180);
    m_row->setItemStretch(m_playerColumn, side ? 1 : 3);
    QWidget* sessionColumn = m_session->parentWidget();
    m_row->setItemStretch(sessionColumn, side ? 0 : 2);
    const bool beside = m_row->horizontal();
    sessionColumn->setMinimumWidth(beside && side ? kSessionMin : 0);
    if (!(beside && side)) sessionColumn->setMaximumWidth(QWIDGETSIZE_MAX);
    fitToolbar();
    m_playerColumn->setMinimumWidth(beside ? kPlayerMin : 0);
    fitHeights();
    if (animate && beside != wasBeside && Theme::motion()) {
        auto* fx = new QGraphicsOpacityEffect(m_session);
        fx->setOpacity(0.0);
        m_session->setGraphicsEffect(fx);
        auto* fade = new QPropertyAnimation(fx, "opacity", m_session);
        fade->setDuration(200);
        fade->setStartValue(0.0);
        fade->setEndValue(1.0);
        fade->setEasingCurve(QEasingCurve::OutCubic);
        connect(fade, &QPropertyAnimation::finished, m_session, [this] { m_session->setGraphicsEffect(nullptr); });
        fade->start(QAbstractAnimation::DeleteWhenStopped);
    }
}

void AutoplayerPage::setFullView(bool full) {
    if (full == m_full) return;
    if (m_focus && !full) { m_viewMode->setIndex(1, false); return; }
    m_full = full;
    m_viewMode->setIndex(full ? 1 : 0, false);
    if (!m_focus) Paths::settings().setValue("autoplayer/view", full ? "full" : "partial");
    const double before = m_viewerHeight + m_lead->height();
    applyLayout(true);
    QWidget* incoming = full ? static_cast<QWidget*>(m_fullView) : m_strip;
    m_strip->setVisible(!full);
    m_fullView->setVisible(full);
    m_fullEdge->setVisible(full && !m_focus);
    auto* fx = new QGraphicsOpacityEffect(incoming);
    fx->setOpacity(0.0);
    incoming->setGraphicsEffect(fx);
    m_animFrom = full ? before : m_strip->height();
    m_animTo = full ? fullHeight() : m_strip->height();
    m_viewerTween->to(0.0, 1.0);
    fitHeights();
    showCurrentNote();
    refresh();
}

int AutoplayerPage::fullHeight() const {
    if (m_focus || !m_fullWant) return usualHeight();
    return std::clamp(m_fullWant, kFullLeast, std::clamp(viewport()->height() - 20, kFullHeight, kFullMost));
}

void AutoplayerPage::useUsualHeight() {
    if (m_focus) return;
    m_fullWant = 0;
    Paths::settings().remove("autoplayer/fullHeight");
    m_viewerTween->stop();
    m_fullView->setGraphicsEffect(nullptr);
    fitHeights();
}

void AutoplayerPage::setFullHeight(int px, bool keep) {
    if (m_focus) return;
    m_fullWant = std::clamp(px, kFullLeast, kFullMost);
    m_fullWant = fullHeight();
    if (keep) Paths::settings().setValue("autoplayer/fullHeight", m_fullWant);
    if (!m_full || m_editing) return;
    m_viewerTween->stop();
    m_fullView->setGraphicsEffect(nullptr);
    m_animFrom = m_animTo = m_fullWant;
    setViewerHeight(1.0);
    layOutNow(widget(), {m_viewer->layout()});
    ensureWidgetVisible(m_fullEdge, 0, 16);
}

void AutoplayerPage::resizeEvent(QResizeEvent* e) {
    Page::resizeEvent(e);
    fitToolbar();
    fitHeights();
}

void AutoplayerPage::setFocusMode(bool on) {
    if (on == m_focus) return;
    if (on && m_editing && !cancelEditing()) return;
    m_focus = on;
    header()->showSide(!on);
    m_session->parentWidget()->setVisible(!on);
    m_startKeys->setVisible(!on);
    m_actionKeys->setVisible(!on);
    m_layoutChoice->setVisible(!on);
    m_focusButton->setVisible(!on);
    m_exitFocus->setVisible(on);
    fitToolbar();
    if (on) {
        m_full = false;
        setFullView(true);
    } else {
        const bool wasFull = Paths::settings().value("autoplayer/view").toString() == QStringLiteral("full");
        m_full = !wasFull;
        setFullView(wasFull);
    }
    refresh();
}

void AutoplayerPage::fitToolbar() {
    constexpr int kButtonGap = 6, kTightPad = 6, kTightGap = 6, kEase = 30;
    auto* bar = static_cast<ToolbarFlow*>(m_toolbar);
    const int width = m_toolbar->width();
    const int gear = kButtonGap + m_naturalSettings->sizeHint().expandedTo(m_naturalSettings->minimumSize()).width();
    const int wideModes = m_playMode->besideWidth(), wideView = m_viewMode->besideWidth();
    const QFontMetrics fm(uiFont(12, QFont::Medium));
    auto tight = [&](const SegmentedControl* c) {
        int text = 0;
        for (const QString& o : c->options()) text = std::max(text, fm.horizontalAdvance(o));
        return std::min(c->besideWidth(), (text + kTightPad) * int(c->options().size()) + 6);
    };
    const int leastModes = tight(m_playMode), leastView = tight(m_viewMode);
    const int tools = m_focus ? m_exitFocus->sizeHint().width() : m_toolWords + kButtonGap;
    if (m_row->horizontal() && sideBySide()) {
        const int least = leastModes + gear + leastView + tools + 2 * kTightGap;
        const int left = m_row->width() - kColumnGap - least;
        m_session->parentWidget()->setMaximumWidth(left < kSessionSnug ? kSessionMax : std::clamp(left - kEase, kSessionSnug, kSessionMax));
    }
    bar->setLeast(std::max(leastModes + gear, leastView + kTightGap + tools));
    int gap = 16, toolGap = 12;
    auto spare = [&](int modes, int view) { return width - modes - gear - gap - view - toolGap - tools; };
    if (spare(wideModes, wideView) < 0) gap = toolGap = 8;
    if (spare(leastModes, leastView) < 0) gap = toolGap = kTightGap;
    if (const int over = spare(leastModes, leastView); over >= 0) {
        const int slack = (wideModes - leastModes) + (wideView - leastView);
        const double open = slack > 0 ? std::min(double(over) / slack, 1.0) : 1.0;
        m_playMode->setFixedWidth(leastModes + int((wideModes - leastModes) * open));
        m_viewMode->setFixedWidth(leastView + int((wideView - leastView) * open));
    } else {
        const int view = std::clamp(width - toolGap - tools, leastView, wideView);
        m_playMode->setFixedWidth(std::clamp(width - gear, leastModes, wideModes));
        m_viewMode->setFixedWidth(view);
        toolGap = std::max(toolGap, width - view - tools);
    }
    m_viewAndTools->layout()->setSpacing(toolGap);
    bar->setSpacing(gap, 10);
}

void AutoplayerPage::setViewerHeight(double t) {
    m_viewerHeight = m_animFrom + (m_animTo - m_animFrom) * t;
    m_viewer->setFixedHeight(qRound(m_viewerHeight));
    QWidget* incoming = m_full ? static_cast<QWidget*>(m_fullView) : m_strip;
    if (auto* fx = qobject_cast<QGraphicsOpacityEffect*>(incoming->graphicsEffect())) fx->setOpacity(t);
}

void AutoplayerPage::updateLayout() {
    m_toolbar->setVisible(!m_editing);
    m_viewer->setVisible(!m_editing);
    m_editorPanel->setVisible(m_editing);
    m_strip->setVisible(!m_full);
    m_fullView->setVisible(m_full);
    m_fullEdge->setVisible(m_full && !m_focus);
    fitHeights();
    m_animFrom = m_animTo = m_full ? fullHeight() : m_strip->height();
    setViewerHeight(1.0);
    showCurrentNote();
}

void AutoplayerPage::syncOctaveMarks() {
    const auto& ap = Autoplayer::instance();
    m_octave = OctaveMarks::Context::current();
    m_fullView->setOctaveMarks(OctaveMarks::inText(ap.sheet(), m_fullView->toPlainText(), m_octave));
    m_strip->update();
}

void AutoplayerPage::marksMayChange() {
    if (OctaveMarks::Context::current() != m_octave) syncOctaveMarks();
}

void AutoplayerPage::syncFullText() {
    const QString shown = Autoplayer::instance().displayText();
    if (m_fullView->toPlainText() == shown) { syncOctaveMarks(); return; }
    m_fullView->setOctaveMarks({});
    const int scroll = m_fullView->verticalScrollBar()->value();
    m_fullView->setPlainText(shown);
    m_fullView->verticalScrollBar()->setValue(scroll);
    syncOctaveMarks();
    showCurrentNote();
}

void AutoplayerPage::showCurrentNote() {
    const auto& ap = Autoplayer::instance();
    const bool finished = ap.state() == Autoplayer::State::Finished;
    const bool hasNext = ap.total() > 0 && !finished && ap.position() < ap.total();
    int playedEnd = 0;
    if (finished) playedEnd = int(ap.text().size());
    else if (hasNext && ap.position() > 0) playedEnd = ap.sheet().events[ap.position()].start;
    m_fullView->setPlayedUntil(playedEnd);
    if (ap.hasLoop()) {
        const auto& ev = ap.sheet().events;
        m_fullView->setLoopSpan(ev[ap.loopFirst()].start, ev[ap.loopLast()].start + ev[ap.loopLast()].length);
    } else {
        m_fullView->setLoopSpan(-1, -1);
    }
    if (!m_full || !hasNext) {
        m_fullView->setCurrentSpan(-1, 0);
        return;
    }
    const auto& e = ap.sheet().events[ap.position()];
    m_fullView->setCurrentSpan(e.start, e.length);
}

void AutoplayerPage::noteMenu(int index, const QPoint& globalPos) {
    auto& ap = Autoplayer::instance();
    if (index < 0 || index >= ap.total()) return;
    Menu m(this);
    m.add(QStringLiteral("Play from note %1").arg(index + 1), "play", "Click", [index] { Autoplayer::instance().seek(index); });
    m.add(QStringLiteral("Show in the Visual Viewer"), "eye", {}, [index] { emit Bus::instance().showNotes({index}); });
    m.add(QStringLiteral("Edit this note"), "pen", {}, [index] { emit Bus::instance().editNote(index); });
    m.addSeparator();
    m.add(QStringLiteral("Start loop here"), "flag", {}, [index] { Autoplayer::instance().setLoopStart(index); });
    m.add(QStringLiteral("End loop here"), "flag", {}, [index] { Autoplayer::instance().setLoopEnd(index); });
    if (ap.hasLoop()) m.add(QStringLiteral("Clear loop"), "x", {}, [] { Autoplayer::instance().clearLoop(); });
    m.exec(globalPos);
}

void AutoplayerPage::openEditor() {
    if (m_editing) return;
    auto& ap = Autoplayer::instance();
    if (ap.inSession()) {
        notifyInfo("Stop the autoplayer before editing the sheet");
        return;
    }
    m_editor->setPlainText(ap.text());
    m_editing = true;
    updateLayout();
    validateEditor();
    refresh();
    m_editor->setFocus();
}

void AutoplayerPage::restoreDraft(const RecoveryDraft& d) {
    auto& ap = Autoplayer::instance();
    if (ap.inSession()) ap.stop();
    if (m_editing && !cancelEditing()) return;
    if (!d.sheetId.isEmpty() && SheetStore::instance().find(d.sheetId)) ap.loadSheet(d.sheetId);
    openEditor();
    m_editor->setPlainText(d.text);
    stashRecovery();
}

void AutoplayerPage::stashRecovery() {
    if (!editorDirty()) { Recovery::instance().drop(QStringLiteral("autoplayer")); return; }
    const auto& ap = Autoplayer::instance();
    RecoveryDraft d;
    d.key = QStringLiteral("autoplayer");
    d.sheetId = ap.sheetId();
    d.name = ap.sheetName();
    d.text = m_editor->toPlainText();
    d.baseText = ap.text();
    d.source = QStringLiteral("the Autoplayer");
    Recovery::instance().stash(d);
}

bool AutoplayerPage::editorDirty() const {
    return m_editing && m_editor->toPlainText() != Autoplayer::instance().text();
}

void AutoplayerPage::validateEditor() {
    QString text = sheetSummary(m_editor->toPlainText());
    if (!m_cleanNote.isEmpty()) text = m_cleanNote + QStringLiteral(" · ") + text;
    m_editorStatus->setText(text);
}

bool AutoplayerPage::saveEditorToLibrary() {
    auto& store = SheetStore::instance();
    auto& ap = Autoplayer::instance();
    const SheetEntry* origin = store.find(ap.sheetId());
    const QString suggestion = origin ? origin->name
                             : !ap.sheetName().isEmpty() ? ap.sheetName()
                             : store.uniqueName(QStringLiteral("Untitled sheet"));
    const auto answer = askSheetName ? askSheetName(suggestion) : std::optional<QString>();
    if (!answer) return false;
    const QString name = answer->simplified();
    if (name.isEmpty()) {
        notifyInfo("Give the sheet a name");
        return false;
    }
    const QString text = m_editor->toPlainText();
    QString err, id;
    if (origin && origin->name.compare(name, Qt::CaseInsensitive) == 0) {
        if (store.editor(origin->id)) {
            notifyInfo(QStringLiteral("“%1” is being edited elsewhere: save it under another name").arg(origin->name));
            return false;
        }
        if (!store.update(origin->id, name, text, &err)) { notifyError(err); return false; }
        id = origin->id;
    } else {
        id = store.create(store.uniqueName(name), text, &err);
        if (id.isEmpty()) { notifyError(err); return false; }
        if (const QJsonObject timing = ap.draftTiming(); !timing.isEmpty() && store.find(id)->text == ap.text()) store.setTiming(id, timing);
    }
    ap.loadSheet(id);
    Recovery::instance().drop(QStringLiteral("autoplayer"));
    toast(QStringLiteral("Saved “%1” to your library").arg(ap.sheetName()), "save");
    refresh();
    return true;
}

static int changedChars(const QString& a, const QString& b) {
    const int n = int(std::min(a.size(), b.size()));
    int prefix = 0;
    while (prefix < n && a[prefix] == b[prefix]) ++prefix;
    int suffix = 0;
    while (suffix < n - prefix && a[a.size() - 1 - suffix] == b[b.size() - 1 - suffix]) ++suffix;
    return int(a.size() + b.size()) - 2 * (prefix + suffix);
}

bool AutoplayerPage::cancelEditing() {
    if (!m_editing) return true;
    const int changed = changedChars(m_editor->toPlainText(), Autoplayer::instance().text());
    if (changed > kConfirmDiscardChars && confirmDiscard && !confirmDiscard()) return false;
    m_editor->setPlainText(Autoplayer::instance().text());
    m_editing = false;
    Recovery::instance().drop(QStringLiteral("autoplayer"));
    updateLayout();
    refresh();
    return true;
}

void AutoplayerPage::finishEditing() {
    if (!m_editing) return;
    auto& ap = Autoplayer::instance();
    if (editorDirty())
        ap.setDraft(ap.sheetName().isEmpty() ? QStringLiteral("Untitled sheet") : ap.sheetName(), m_editor->toPlainText());
    m_editing = false;
    Recovery::instance().drop(QStringLiteral("autoplayer"));
    updateLayout();
    refresh();
}

void AutoplayerPage::toggle() {
    auto& ap = Autoplayer::instance();
    if (ap.inSession()) {
        ap.stop();
        notifyInfo("Autoplayer stopped", "stop");
        return;
    }
    if (ap.scheduled()) {
        ap.cancelSchedule();
        notifyInfo("Scheduled start cancelled", "clock");
        return;
    }
    QString err;
    const int from = ap.state() == Autoplayer::State::Finished ? 0 : ap.position();
    if (!ap.start(&err)) {
        notifyError(err);
        return;
    }
    const auto& p = Preferences::instance();
    const QString where = p.targetMode() == Preferences::TargetMode::Window ? p.targetExe() : QStringLiteral("your piano game");
    if (ap.scheduled()) {
        toast(QStringLiteral("Starting in %1 s: switch to %2").arg(ap.scheduledIn()).arg(where), "clock");
        return;
    }
    if (ap.automatic()) {
        toast(ap.countdown() > 0 ? QStringLiteral("Switch to %1: playing in %2 s").arg(where).arg(ap.countdown())
                                 : QStringLiteral("Playing into %1").arg(where), "play");
        return;
    }
    if (ap.natural()) {
        toast(from > 0 ? QStringLiteral("Following you from note %1: play it in %2").arg(from + 1).arg(where)
                       : QStringLiteral("Following you: play the sheet in %1").arg(where), "piano");
        return;
    }
    toast(from > 0 ? QStringLiteral("Listening from note %1: press %2 in %3").arg(from + 1).arg(p.keyNames(Preferences::Action::Trigger), where)
                   : QStringLiteral("Listening: press %1 in %2").arg(p.keyNames(Preferences::Action::Trigger), where),
          "play");
}

void AutoplayerPage::schedule(int seconds) {
    QString err;
    if (!Autoplayer::instance().scheduleStart(seconds, &err)) { notifyError(err); return; }
    const int m = seconds / 60, s = seconds % 60;
    toast(m ? QStringLiteral("Starts by itself in %1:%2").arg(m).arg(s, 2, 10, QLatin1Char('0'))
            : QStringLiteral("Starts by itself in %1 s").arg(s), "clock");
}

void AutoplayerPage::scheduleMenu() {
    auto& ap = Autoplayer::instance();
    Menu m(this);
    if (ap.scheduled()) {
        m.add("Start now", "play", {}, [] {
            QString err;
            if (!Autoplayer::instance().startNow(&err)) notifyError(err);
        });
        m.add("Cancel the scheduled start", "x", {}, [] { Autoplayer::instance().cancelSchedule(); notifyInfo("Scheduled start cancelled", "clock"); });
    } else {
        for (int sec : {10, 30, 60, 300}) {
            m.add(sec < 60 ? QStringLiteral("Start in %1 seconds").arg(sec) : QStringLiteral("Start in %1 minute%2").arg(sec / 60).arg(sec == 60 ? "" : "s"),
                  "clock", {}, [this, sec] { schedule(sec); });
        }
        m.add("Choose a delay…", "pen", {}, [this] {
            const auto text = Library::askText(this, "Schedule start", "Start in (seconds, or minutes:seconds)", "45", "Schedule");
            if (!text) return;
            const QString t = text->trimmed();
            bool ok = false;
            int seconds = 0;
            if (t.contains(':')) {
                bool okM = false, okS = false;
                const int mm = t.section(':', 0, 0).toInt(&okM), ss = t.section(':', 1, 1).toInt(&okS);
                ok = okM && okS && ss >= 0 && ss < 60 && mm >= 0;
                seconds = mm * 60 + ss;
            } else {
                seconds = t.toInt(&ok);
            }
            if (!ok || seconds < 1 || seconds > Preferences::kStartDelayMax) {
                notifyError("Enter a delay from 1 second to 60 minutes, e.g. 45 or 2:30");
                return;
            }
            schedule(seconds);
        });
    }
    m.popupBelow(m_schedule);
}

void AutoplayerPage::togglePause() {
    auto& ap = Autoplayer::instance();
    if (ap.active()) {
        ap.pause();
        notifyInfo(QStringLiteral("Paused at note %1. Trigger keys reach your game normally").arg(ap.position() + 1), "pause");
    } else if (ap.paused()) {
        QString err;
        if (ap.resume(&err)) toast(QStringLiteral("Listening again from note %1").arg(ap.position() + 1), "play");
        else notifyError(err);
    }
}

void AutoplayerPage::refreshKeys() {
    const bool automatic = Autoplayer::instance().automatic();
    const bool natural = Autoplayer::instance().natural();
    const auto action = automatic ? Preferences::Action::Pause : Preferences::Action::Trigger;
    const Preferences& prefs = Preferences::instance();
    m_keyTitle->setText(automatic ? "Pause" : natural ? "Skip" : "Trigger");
    if (auto* edit = findChild<QAbstractButton*>("editKey"))
        edit->setToolTip(automatic ? "Change the start and pause keys in Settings › Keyboard Shortcuts"
                         : natural ? "Change the start key, and the trigger keys that skip a note in Natural playback, in Settings › Keyboard Shortcuts"
                                   : "Change the start and trigger keys in Settings › Keyboard Shortcuts");
    auto fill = [](QWidget* box, const QList<quint32>& keys, const QString& tip, QList<KeyCap*>* out) {
        Library::clearLayout(box->layout());
        if (keys.isEmpty()) {
            auto* none = makeLabel("None", 11, QFont::Medium, "3");
            none->setToolTip(tip);
            box->layout()->addWidget(none);
        }
        for (int i = 0; i < keys.size(); ++i) {
            if (i == 3) {
                box->layout()->addWidget(makeLabel(QStringLiteral("+%1").arg(keys.size() - 3), 11, QFont::DemiBold, "2"));
                break;
            }
            auto* cap = new KeyCap(Keys::name(keys[i]), 24);
            cap->setToolTip(tip);
            box->layout()->addWidget(cap);
            if (out) *out << cap;
        }
    };
    const QList<quint32>& start = prefs.keys(Preferences::Action::Start);
    const QString startTip = start.isEmpty()
        ? QStringLiteral("No key starts and stops the Autoplayer: bind one in Settings › Keyboard Shortcuts")
        : QStringLiteral("%1 starts the Autoplayer from any window, and stops it while it plays").arg(prefs.keyNames(Preferences::Action::Start, QStringLiteral(" / ")));
    m_startTitle->setToolTip(startTip);
    fill(m_startCaps, start, startTip, nullptr);
    m_caps.clear();
    const QString tip = QStringLiteral("%1: %2").arg(Preferences::actionName(action), prefs.keyNames(action));
    m_keyTitle->setToolTip(tip);
    fill(m_keyCaps, prefs.keys(action), tip, &m_caps);
}

void AutoplayerPage::importMidi(const QString& chosen) {
    if (m_editing) { notifyInfo("Press Done or Cancel in the editor first"); return; }
    Library::importMidiFile(chosen, this, runMidiImport);
}

void AutoplayerPage::importDropped(const QStringList& paths) {
    if (m_editing) { notifyInfo("Press Done or Cancel in the editor first"); return; }
    Library::importAndLoad(paths, this, [this](const QString& path) -> QString {
        MidiImportDialog dlg(path, window());
        if (!dlg.loaded()) {
            notifyError(QStringLiteral("%1: %2").arg(QFileInfo(path).fileName(), dlg.error()));
            return {};
        }
        return runMidiImport ? runMidiImport(dlg) : (dlg.exec() == QDialog::Accepted ? dlg.importedId() : QString());
    });
}

void AutoplayerPage::dragEnterEvent(QDragEnterEvent* e) {
    if (!Library::hasDropPlayable(e->mimeData())) { e->ignore(); return; }
    e->acceptProposedAction();
    m_dropHint->show();
}

void AutoplayerPage::dragLeaveEvent(QDragLeaveEvent* e) {
    m_dropHint->hide();
    Page::dragLeaveEvent(e);
}

void AutoplayerPage::dropEvent(QDropEvent* e) {
    m_dropHint->hide();
    const QStringList paths = Library::dropPaths(e->mimeData());
    if (paths.isEmpty()) return;
    e->acceptProposedAction();
    QTimer::singleShot(0, this, [this, paths] { importDropped(paths); });
}

void AutoplayerPage::refresh() {
    SessionBox::setEditing(m_editing);
    const auto& ap = Autoplayer::instance();
    const auto& prefs = Preferences::instance();
    const QString keys = prefs.keyNames(Preferences::Action::Trigger);
    const bool windowMode = prefs.targetMode() == Preferences::TargetMode::Window;

    switch (ap.state()) {
    case Autoplayer::State::Active:
        m_state->setText(ap.natural() ? "Following you" : !ap.automatic() ? "Listening" : ap.armed() ? QStringLiteral("Ready") : ap.countdown() > 0 ? QStringLiteral("Starting in %1").arg(ap.countdown()) : "Playing");
        m_state->setTone(Tag::Success);
        break;
    case Autoplayer::State::Paused:
        m_state->setText(ap.interrupted() && prefs.autoResume() ? QStringLiteral("Paused · resumes when you're back") : QStringLiteral("Paused"));
        m_state->setTone(Tag::Warning);
        break;
    case Autoplayer::State::Finished: m_state->setText("Finished"); m_state->setTone(Tag::Info); break;
    case Autoplayer::State::Stopped: m_state->setText("Stopped"); m_state->setTone(Tag::Neutral); break;
    }
    const auto clockText = [](int s) { return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0')); };
    if (ap.scheduled()) {
        m_state->setText(QStringLiteral("Starts in %1").arg(clockText(ap.scheduledIn())));
        m_state->setTone(Tag::Info);
    }
    m_state->setDotColor(m_state->tone() == Tag::Success ? playingColor() : QColor());
    m_stayPaused->setVisible(ap.paused() && ap.interrupted() && prefs.autoResume());
    m_startStop->setActive(ap.inSession() || ap.scheduled());
    m_startStop->setPaused(ap.paused());
    const int startAt = ap.state() == Autoplayer::State::Finished ? 0 : ap.position();
    m_startStop->setCaption(startAt > 0 && ap.total() ? QStringLiteral("from note %1").arg(startAt + 1)
                            : ap.automatic() ? QStringLiteral("plays the whole sheet")
                            : ap.natural() ? QStringLiteral("then play the sheet yourself")
                            : ap.anyKeysActive() ? QStringLiteral("then press any keys")
                                             : QStringLiteral("then press %1").arg(prefs.keyNames(Preferences::Action::Trigger, QStringLiteral(" / "))));
    m_startStop->setActiveCaption(ap.scheduled() ? QStringLiteral("starts in %1").arg(clockText(ap.scheduledIn()))
                                  : ap.natural() ? QStringLiteral("Following you…")
                                  : !ap.automatic() ? QStringLiteral("Listening…")
                                  : ap.armed() ? (prefs.holdToRun() ? QStringLiteral("hold %1 to play") : QStringLiteral("press %1 to begin"))
                                                     .arg(prefs.keyNames(Preferences::Action::Pause))
                                  : ap.countdown() > 0 ? QStringLiteral("starting in %1…").arg(ap.countdown()) : QStringLiteral("Playing…"));
    m_scheduling->setVisible(ap.automatic() && !m_editing);
    m_scheduling->setChecked(prefs.autoScheduling());
    m_scheduling->setToolTip(prefs.autoScheduling()
        ? QStringLiteral("On: Start counts down %1 s first (Settings › Playback), a start delay applies, and Schedule starts it later. Untick to start at once.")
              .arg(prefs.autoCountdownSec())
        : QStringLiteral("Off: Start plays at once, no countdown, no start delay, no Schedule. Tick to turn scheduling on."));
    m_schedule->setVisible(!ap.inSession() && !m_editing && ap.schedulingAllowed());
    m_schedule->setText(ap.scheduled() ? clockText(ap.scheduledIn()) : QStringLiteral("Schedule"));
    m_schedule->setToolTip(ap.scheduled() ? QStringLiteral("Starts in %1. Click to start now or cancel").arg(clockText(ap.scheduledIn()))
                                          : QStringLiteral("Start by itself after a delay, with a countdown"));
    m_scheduleGroup->setVisible(ap.automatic() && !m_editing);
    m_playMode->setIndex(modeIndex(ap.mode()), false);
    if (m_naturalSettings->isHidden() == ap.natural()) {
        m_naturalSettings->setVisible(ap.natural());
        fitToolbar();
    }
    m_skip->setVisible(ap.natural() && !m_editing);
    m_skip->setEnabled(ap.active() && prefs.naturalMode().allowSkip && ap.position() < ap.total());
    m_skip->setToolTip(!prefs.naturalMode().allowSkip ? QStringLiteral("Skipping is off: turn it on in Note Configuration › Natural")
                       : QStringLiteral("Pass over the note you're on. It's marked as skipped  (%1)").arg(keys));
    const int last = ap.lastPosition();
    m_resume->setVisible(ap.state() == Autoplayer::State::Stopped && ap.position() == 0 && last > 0);
    m_resume->setText(QStringLiteral("Resume at note %1").arg(last + 1));
    m_resume->setToolTip("Continue where your last session of this sheet stopped");
    m_startStop->setEnabled(!m_editing);
    m_startStop->setToolTip(m_editing ? QStringLiteral("Press Done to use your edits first") : QString());
    m_pause->setEnabled(ap.inSession());
    m_pause->setText(ap.paused() ? QStringLiteral("Resume") : QStringLiteral("Pause"));
    m_pause->setIconName(ap.paused() ? "play" : "pause");
    m_pause->setToolTip(QStringLiteral("%1  (%2)").arg(ap.paused() ? (ap.automatic() ? "Carry on playing" : ap.natural() ? "Follow your playing again" : "Listen for the trigger key again")
                                                                    : (ap.automatic() ? "Pause playback without losing your place"
                                                                                      : "Stop listening for a moment without losing your place"),
                                                         prefs.keyNames(Preferences::Action::Pause)));
    m_restart->setEnabled(ap.total() > 0 && !m_editing);
    m_editButton->setEnabled(!ap.inSession());
    m_importMidi->setEnabled(!m_editing);
    m_editButton->setToolTip(ap.inSession() ? QStringLiteral("Stop the autoplayer to edit the sheet") : QStringLiteral("Paste or edit notation right here"));

    const auto& sheet = ap.sheet();
    m_sheetName->setText(ap.sheetName().isEmpty() ? QStringLiteral("No sheet loaded") : ap.sheetName());
    m_sheetName->setToolTip(ap.sheetName());
    QStringList meta(3);
    if (ap.sheetName().isEmpty() && ap.text().isEmpty()) meta[0] = QStringLiteral("Choose a sheet, or press Edit sheet to paste one.");
    else if (sheet.errorCount())
        meta[0] = QStringLiteral("%1 notation error%2: press Edit sheet to fix").arg(sheet.errorCount()).arg(sheet.errorCount() == 1 ? "" : "s");
    else {
        const qint64 est = ap.estimateMs(ap.hasDraft() ? QString() : ap.sheetId());
        const qint64 shown = est >= 0 ? est : ap.plan().totalMs;
        if (shown > 0) meta[0] = QStringLiteral("About %1 to play").arg(Autoplayer::formatEstimate(shown));
    }
    QStringList pitch;
    if (prefs.octave()) pitch << QStringLiteral("Octave %1%2").arg(prefs.octave() > 0 ? "+" : "").arg(prefs.octave());
    if (prefs.transpose()) pitch << QStringLiteral("transposed %1%2").arg(prefs.transpose() > 0 ? "+" : "").arg(prefs.transpose());
    meta[1] = pitch.join(QStringLiteral(", "));
    if (!meta[1].isEmpty()) meta[1][0] = meta[1][0].toUpper();
    if (ap.hasDraft()) meta[2] = ap.hasSourceTiming() && ap.sheetId().isEmpty() ? QStringLiteral("Not saved to your library") : QStringLiteral("Edited here, not saved to your library");
    for (int i = 0; i < meta.size(); ++i) {
        m_meta[i]->setText(meta[i]);
        m_meta[i]->setVisible(!m_focus && !meta[i].isEmpty());
    }

    const int total = ap.total();
    const bool finished = ap.state() == Autoplayer::State::Finished;
    const int pos = finished ? total : ap.position();
    m_timeline->sync();
    m_position->setText(!total ? QStringLiteral("No notes yet")
                        : finished ? QStringLiteral("All %1 notes played").arg(total)
                        : pos == 0 ? QStringLiteral("Next: note 1 of %1").arg(total)
                                   : QStringLiteral("Next: note %1 of %2 · %3% played").arg(pos + 1).arg(total).arg(qRound(100.0 * pos / total)));
    QStringList timing;
    if (ap.inSession()) timing << QStringLiteral("%1 listening").arg(PlaybackHistory::formatDuration(ap.elapsedMs()));
    if (const PlaybackSession* last = PlaybackHistory::instance().lastCompletedFor(ap.sheetId()))
        timing << QStringLiteral("last full play %1").arg(PlaybackHistory::formatDuration(last->activeMs));
    m_elapsed->setText(timing.join(QStringLiteral(" · ")));
    m_elapsed->setVisible(!timing.isEmpty());
    m_elapsed->setToolTip(QStringLiteral("You set the pace with the trigger key, so a sheet's length is the time you took. "
                                         "Your last complete play is shown when there is one."));
    m_strip->update();
    showCurrentNote();
    const bool hasLoop = ap.hasLoop();
    m_loopButton->setChecked(ap.loopEnabled());
    m_loopButton->setText(ap.loopEnabled() ? QStringLiteral("Looping") : QStringLiteral("Loop section"));
    m_loopButton->setEnabled(total > 0);
    m_loopStart->setEnabled(total > 0);
    m_loopEnd->setEnabled(total > 0);
    m_loopStart->setToolTip(QStringLiteral("Start the loop at the next note (note %1)").arg(std::min(ap.position(), std::max(0, total - 1)) + 1));
    m_loopEnd->setToolTip(QStringLiteral("End the loop at the last note played (note %1)").arg(std::max(1, ap.position())));
    m_loopClear->setVisible(hasLoop);
    m_loopLabel->setText(hasLoop ? QStringLiteral("Loop: notes %1 to %2%3").arg(ap.loopFirst() + 1).arg(ap.loopLast() + 1)
                                       .arg(ap.loopEnabled() ? QString() : QStringLiteral(" (off)"))
                                 : QString());
    m_loopLabel->setVisible(hasLoop);

    const QString where = windowMode ? (prefs.targetExe().isEmpty() ? QString() : prefs.targetExe()) : QStringLiteral("your piano game");
    const QString pauseKey = prefs.keyNames(Preferences::Action::Pause);
    if (ap.scheduled()) {
        m_hint->setText(QStringLiteral("Playback starts by itself in %1. Switch to %2. Press Cancel to call it off, or Start now (Schedule menu).")
                            .arg(clockText(ap.scheduledIn()), where.isEmpty() ? QStringLiteral("the target window") : where));
    } else if (ap.automatic() && prefs.holdToRun()) {
        const QString target = where.isEmpty() ? QStringLiteral("the target window") : where;
        const QString key = pauseKey.isEmpty() ? QStringLiteral("the pause key (bind it in Settings › Keyboard Shortcuts)") : pauseKey;
        switch (ap.state()) {
        case Autoplayer::State::Active:
            m_hint->setText(ap.armed() ? QStringLiteral("Ready. Switch to %1 and hold %2. Notes play only while it's held.").arg(target, key)
                                       : QStringLiteral("Playing while %1 is held. Let go to stop at once. %2 ends playback.").arg(key, keys));
            break;
        case Autoplayer::State::Paused:
            m_hint->setText(QStringLiteral("Stopped at note %1. Hold %2 to carry on from there.").arg(ap.position() + 1).arg(key));
            break;
        case Autoplayer::State::Finished:
            m_hint->setText(QStringLiteral("Played to the end. Press Start to play it again, or click a note to start from there."));
            break;
        case Autoplayer::State::Stopped:
            m_hint->setText(QStringLiteral("Press Start, switch to %1, then hold %2: shhh plays while it's held, and stops when you let go.")
                                            .arg(target, key));
            break;
        }
    } else if (ap.automatic()) {
        const int countdown = prefs.autoScheduling() ? prefs.autoCountdownSec() : 0;
        switch (ap.state()) {
        case Autoplayer::State::Active:
            if (ap.armed()) {
                m_hint->setText(QStringLiteral("Ready. Switch to %1 and press %2 to begin at once. %3 stops.")
                                    .arg(where.isEmpty() ? QStringLiteral("the target window") : where, pauseKey, keys));
                break;
            }
            m_hint->setText(ap.countdown() > 0 ? QStringLiteral("Switch to %1 now: playback starts in %2 s.").arg(where.isEmpty() ? QStringLiteral("the target window") : where).arg(ap.countdown())
                                               : QStringLiteral("Playing every note into %1. %2 pauses, %3 stops. Click a note to jump to it.")
                                        .arg(where, pauseKey, keys));
            break;
        case Autoplayer::State::Paused:
            m_hint->setText(QStringLiteral("Paused at note %1. Press Resume or %2 to carry on.").arg(ap.position() + 1).arg(pauseKey));
            break;
        case Autoplayer::State::Finished:
            m_hint->setText(QStringLiteral("Played to the end. Press Start to play it again, or click a note to start from there."));
            break;
        case Autoplayer::State::Stopped:
            m_hint->setText(prefs.pauseKeyStarts()
                            ? QStringLiteral("Press Start, switch to %1, then press %2: shhh plays the whole sheet from that moment.")
                                  .arg(where.isEmpty() ? QStringLiteral("the target window") : where, pauseKey)
                            : QStringLiteral("Press Start, then switch to %1%2. shhh plays the whole sheet, no keys needed.")
                                  .arg(where.isEmpty() ? QStringLiteral("the target window") : where)
                                  .arg(countdown ? QStringLiteral(" during the %1 s countdown").arg(countdown) : QString()));
            break;
        }
    } else if (ap.natural()) {
        const NaturalMode& nm = prefs.naturalMode();
        switch (ap.state()) {
        case Autoplayer::State::Active:
            m_hint->setText(QStringLiteral("Play the sheet in %1. shhh never plays it for you. %2%3Click a note to move your place.")
                                .arg(where.isEmpty() ? QStringLiteral("the target window") : where,
                                     nm.wrong == NaturalMode::Wrong::Wait ? QStringLiteral("A wrong note waits until you get it right. ")
                                                                          : QStringLiteral("A wrong note is marked and you go on. "),
                                     nm.allowSkip && !keys.isEmpty() ? QStringLiteral("%1 skips a note. ").arg(keys) : QString()));
            break;
        case Autoplayer::State::Paused:
            m_hint->setText(QStringLiteral("Paused at note %1: your playing isn't followed. Press Resume or %2 to carry on.").arg(ap.position() + 1).arg(pauseKey));
            break;
        case Autoplayer::State::Finished: {
            const auto& st = ap.naturalStats();
            m_hint->setText(QStringLiteral("End of the sheet: %1 right, %2 mistake%3%4%5. Press Start to play it again.")
                                .arg(st.correct).arg(st.mistakes).arg(st.mistakes == 1 ? "" : "s")
                                .arg(st.assisted ? QStringLiteral(", %1 assisted").arg(st.assisted) : QString())
                                .arg(st.skipped ? QStringLiteral(", %1 skipped").arg(st.skipped) : QString()));
            break;
        }
        case Autoplayer::State::Stopped:
            m_hint->setText(QStringLiteral("Press Start, then play the sheet yourself in %1. Your keys reach the game as they are. shhh marks "
                                             "each note right or wrong and keeps your place.")
                                  .arg(where.isEmpty() ? QStringLiteral("the target window") : where));
            break;
        }
    } else switch (ap.state()) {
    case Autoplayer::State::Active: {
        const QString holdPart = !prefs.manualHoldToPlay() || pauseKey.isEmpty() ? QString()
            : ap.holdPlaying() ? QStringLiteral(" Playing on while %1 is held. Let go to stop.").arg(pauseKey)
                               : QStringLiteral(" Hold %1 to play on in time.").arg(pauseKey);
        m_hint->setText(ap.anyKeysActive()
                            ? QStringLiteral("Focus %1 and press any keys: keys pressed together play the next note or chord.%2 Click a note to jump to it.").arg(where, holdPart)
                            : QStringLiteral("Focus %1 and press %2. Each press plays the next note.%3 Click a note to jump to it.").arg(where, keys, holdPart));
        break;
    }
    case Autoplayer::State::Paused:
        m_hint->setText(QStringLiteral("Paused: trigger keys reach your game normally. Press Resume to carry on from note %1.").arg(ap.position() + 1));
        break;
    case Autoplayer::State::Finished:
        m_hint->setText(QStringLiteral("End of the sheet. Press Start to play it again, or click a note to start from there."));
        break;
    case Autoplayer::State::Stopped:
        m_hint->setText(where.isEmpty() ? QStringLiteral("Choose a target window, then press Start.")
                                          : (windowMode ? QStringLiteral("Notes go only to %1, while it's focused. Click a note to start from it.").arg(where)
                                                        : QStringLiteral("Then switch to your piano game. Each press plays the next note. Click a note to start from it.")));
        break;
    }

    refreshHeard();
}

void AutoplayerPage::refreshHeard() {
    const auto& ap = Autoplayer::instance();
    const NaturalMode& nm = Preferences::instance().naturalMode();
    const bool listening = ap.natural() || ap.anyKeysActive();
    const auto& st = ap.naturalStats();
    const bool any = st.correct + st.wrong + st.assisted + st.skipped > 0;
    const bool tried = any || st.mistakes > 0;
    m_naturalStats->setVisible(ap.natural() && tried);
    if (ap.natural() && tried)
        m_naturalStats->setText(QStringLiteral("%1 right · %2 mistake%3%4%5").arg(st.correct).arg(st.mistakes).arg(st.mistakes == 1 ? "" : "s")
                                    .arg(st.assisted ? QStringLiteral(" · %1 assisted").arg(st.assisted) : QString())
                                    .arg(st.skipped ? QStringLiteral(" · %1 skipped").arg(st.skipped) : QString()));
    const Autoplayer::Heard& h = ap.lastHeard();
    const bool show = listening && (ap.natural() ? nm.showInput : true) && ap.inSession();
    m_heard->setVisible(show);
    fitHeights();
    if (!show) return;
    const Palette& t = Theme::p();
    auto colored = [](const QColor& c, const QString& text) {
        return QStringLiteral("<span style=\"color:%1\">%2</span>").arg(c.name(), text.toHtmlEscaped());
    };
    auto keysText = [](const QString& k) { return QStringLiteral("<b>%1</b>").arg(k.toHtmlEscaped()); };
    QString text;
    switch (h.kind) {
    case Autoplayer::Heard::None:
        text = ap.natural() ? QStringLiteral("Play note %1. The keys you press show here").arg(std::min(ap.position() + 1, std::max(1, ap.total())))
                            : QStringLiteral("Press any keys: they show here");
        break;
    case Autoplayer::Heard::Played:
        text = QStringLiteral("Heard %1 → played %2").arg(keysText(h.pressed), keysText(h.expected));
        break;
    case Autoplayer::Heard::Ignored:
        text = ap.natural()
            ? QStringLiteral("You played %1: %2").arg(keysText(h.pressed), colored(t.text3, QStringLiteral("ignored, not played. The note is %1").arg(h.expected)))
            : colored(t.warning, QStringLiteral("Heard %1 key%2: %3 needs more pressed together").arg(h.count).arg(h.count == 1 ? "" : "s").arg(h.expected));
        break;
    case Autoplayer::Heard::Correct:
        text = h.assisted.isEmpty()
            ? QStringLiteral("You played %1: %2").arg(keysText(h.pressed), colored(t.success, QStringLiteral("right")))
            : QStringLiteral("You played %1: %2 %3").arg(keysText(h.pressed), colored(t.success, QStringLiteral("right,")),
                                                          colored(t.info, QStringLiteral("Note Assist played %1 in its place").arg(h.assisted)));
        break;
    case Autoplayer::Heard::Partial:
        text = QStringLiteral("You played %1: %2").arg(keysText(h.pressed), colored(t.warning, QStringLiteral("part of %1, play the rest").arg(h.expected)));
        if (!h.assisted.isEmpty())
            text += QStringLiteral(" · ") + colored(t.info, QStringLiteral("%1 played in the sheet's case").arg(h.assisted));
        break;
    case Autoplayer::Heard::Wrong:
        text = QStringLiteral("You played %1: %2").arg(keysText(h.pressed), colored(t.danger, QStringLiteral("the note is %1").arg(h.expected)));
        break;
    case Autoplayer::Heard::Assisted:
        text = QStringLiteral("You played %1: %2").arg(keysText(h.pressed),
                                                       colored(t.info, h.caseForced ? QStringLiteral("the sheet's case played: %1").arg(h.assisted)
                                                                                    : QStringLiteral("Note Assist played %1").arg(h.assisted)));
        break;
    case Autoplayer::Heard::Ahead:
        text = QStringLiteral("You played %1: %2").arg(keysText(h.pressed), colored(t.success, QStringLiteral("ahead: right, the notes before it missed")));
        break;
    case Autoplayer::Heard::Skipped:
        text = QStringLiteral("Skipped %1").arg(keysText(h.expected));
        break;
    }
    m_heard->setText(text);
}

void AutoplayerPage::showEvent(QShowEvent* e) {
    Page::showEvent(e);
    fitHeights();
    if (!m_stale) return;
    m_stale = false;
    refresh();
}
