#include "Pages.h"
#include "ui/AppShortcuts.h"
#include "core/Autoplayer.h"
#include <QSpinBox>
#include <QSignalBlocker>
#include "core/Presets.h"
#include "core/Bus.h"
#include "core/Input.h"
#include "core/Keys.h"
#include "core/Paths.h"
#include "core/PlaybackHistory.h"
#include "core/Preferences.h"
#include "core/Recovery.h"
#include "core/Humanizer.h"
#include "core/SheetStore.h"
#include "ui/Glass.h"
#include "ui/Icons.h"
#include "ui/SheetEditor.h"
#include "ui/SyntaxColors.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/pages/ProfilePicker.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/components/QueuePanel.h"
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
// "Hold \\ to play": with the key it's about — the pause key, the first when there are more.
QString holdToPlayText() {
    const QList<quint32>& keys = Preferences::instance().keys(Preferences::Action::Pause);
    return keys.isEmpty() ? QStringLiteral("Hold a key to play") : QStringLiteral("Hold %1 to play").arg(Keys::name(keys.first()));
}
// The layout chosen: Side by side unless Standard was.
bool sideBySide() { return Paths::settings().value("autoplayer/layout", "side").toString() != QLatin1String("standard"); }
constexpr int kFullHeight = 320;
constexpr int kSessionHeight = 540;                      // the Session box, whatever tab is open
constexpr int kPlayerMin = 470;                          // the player's controls, each group on a line
constexpr int kSideBySideMin = kPlayerMin + 16 + 300;    // the player beside the narrowest Session box

// A tab of the Session box: what it holds, scrolling when it's more than the box has room for.
class TabScroll : public SteadyScroll {
public:
    explicit TabScroll(QWidget* content) {
        setObjectName("sessionTabScroll");
        setFrameShape(QFrame::NoFrame);
        setWidgetResizable(true);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        viewport()->setAutoFillBackground(false);
        content->setAutoFillBackground(false);
        setWidget(content);
        content->setAutoFillBackground(false);   // (setWidget turns it on)
    }
    // As narrow as what it holds gets: the box keeps its own width rules.
    QSize minimumSizeHint() const override { return {widget() ? widget()->minimumSizeHint().width() : 0, 60}; }
};

QString noteLabel(int index) {
    const auto& ev = Autoplayer::instance().sheet().events;
    if (index < 0 || index >= ev.size()) return {};
    return QStringLiteral("Note %1 of %2 · %3").arg(index + 1).arg(ev.size()).arg(ev[index].display());
}
} // namespace

// ---------------------------------------------------------------- Timeline
// The sheet from first to last note. Click or drag to move playback to a note; the
// shaded band is the section loop, and its two handles drag to change it. Arrow keys
// step one note, Home and End jump to the first and last.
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
    // Moves the fill smoothly to the autoplayer's position.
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
    QRectF track() const { return QRectF(9, height() / 2.0 - 3, width() - 18, 6); }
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
        roundRect(p, tr, 3, t.raised, t.border);
        // Section loop: a band behind the track, with a handle at each end.
        if (ap.hasLoop()) {
            const double x0 = xFor(ap.loopFirst()), x1 = xFor(ap.loopLast() + 1);
            const QColor c = ap.loopEnabled() ? t.info : t.text3;
            roundRect(p, QRectF(x0, tr.top() - 5, std::max(3.0, x1 - x0), tr.height() + 10), 4, withAlpha(c, 0.16), withAlpha(c, 0.35));
            for (double x : {x0, x1}) roundRect(p, QRectF(x - 1.5, tr.top() - 8, 3, tr.height() + 16), 1.5, c);
        }
        if (m_shown > 0) roundRect(p, QRectF(tr.left(), tr.top(), std::max(6.0, tr.width() * m_shown), tr.height()), 3, t.accent);
        // Where the pointer is: a hairline, so the note a click lands on is clear.
        if (m_hoverIndex >= 0 && m_hoverAmount > 0.01 && isEnabled()) {
            const double x = xFor(m_hoverIndex) + std::max(1.0, (xFor(m_hoverIndex + 1) - xFor(m_hoverIndex)) / 2);
            p.setPen(QPen(withAlpha(t.text, 0.45 * m_hoverAmount), 1));
            p.drawLine(QPointF(x, tr.top() - 7), QPointF(x, tr.bottom() + 7));
        }
        if (ap.total() && isEnabled()) {
            const QPointF c(tr.left() + tr.width() * m_shown, tr.center().y());
            const double r = 6.5 + 1.5 * m_hoverAmount + (hasFocus() ? 1.0 : 0.0);
            p.setPen(QPen(t.panel, 2));
            p.setBrush(t.accent);
            p.drawEllipse(c, r, r);
            if (hasFocus()) {
                p.setBrush(Qt::NoBrush);
                p.setPen(QPen(withAlpha(t.accent, 0.4), 1.5));
                p.drawEllipse(c, r + 3.5, r + 3.5);
            }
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
            if (i >= 0) QToolTip::showText(e->globalPosition().toPoint(), noteLabel(i), this);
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

// ---------------------------------------------------- EventStrip (Partial)
// Note chips around the current position: played notes dimmed, the next note
// outlined, notes in the section loop underlined. Chip text carries the same syntax
// colors as the editors. Click a chip to move playback there; right-click for loop options.
// Natural playback marks each note as you play it: done (green), wrong (red), assisted
// (accent), skipped (struck through) — as Note Configuration › Natural › Visual Feedback says.
class EventStrip : public QWidget {
public:
    std::function<void(int, const QPoint&)> contextMenu;
    EventStrip() {
        setFixedHeight(kPartialHeight);
        setMouseTracking(true);
        m_hoverTween = new Tween(this, [this](double v) { m_hoverAmount = v; update(); }, 120);
    }
    // Called when the sheet changes, so playback itself never re-parses.
    void rebuild() {
        m_texts.clear();
        m_kinds.clear();
        for (const auto& e : Autoplayer::instance().sheet().events) {
            const QString d = e.display();
            m_texts << d;
            m_kinds << Notation::parse(d).syntax;
        }
        update();
    }
    int chipAt(const QPointF& p) const {
        for (const auto& [r, i] : m_hits) if (r.contains(p)) return i;
        return -1;
    }
    QRectF chipRect(int index) const {
        for (const auto& [r, i] : m_hits) if (i == index) return r;
        return {};
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        const auto& ap = Autoplayer::instance();
        p.setFont(sheetFont(14));
        const QFontMetrics fm(p.font());
        m_hits.clear();
        if (m_texts.isEmpty()) {
            p.setPen(t.text3);
            p.drawText(rect(), Qt::AlignVCenter | Qt::AlignLeft, QStringLiteral("No notes to show"));
            return;
        }
        const int pos = ap.position();
        const bool done = ap.state() == Autoplayer::State::Finished;
        const bool natural = ap.natural();
        const NaturalMode& nm = Preferences::instance().naturalMode();
        const double cw = fm.horizontalAdvance(QLatin1Char('M'));
        const int maxChars = 14;
        double x = 0;
        const double y = (height() - 32) / 2.0;
        // Up to 3 played notes before the next one, then as many upcoming as fit.
        for (int i = std::max(0, std::min(pos, int(m_texts.size()) - 1) - 3); i < m_texts.size(); ++i) {
            const QString& text = m_texts[i];
            const bool cut = text.size() > maxChars;
            const int shown = cut ? maxChars - 1 : int(text.size());
            const double w = (shown + (cut ? 1 : 0)) * cw + 20.0;
            if (x + w > width()) break;
            const bool played = i < pos || done, next = i == pos && !done;
            const bool hovered = i == m_hover;
            const QRectF chip(x + 0.5, y + 0.5, w - 1, 31);
            m_hits.push_back({chip, i});
            const QColor hoverFill = withAlpha(t.text, (t.dark ? 0.08 : 0.06) * (hovered ? m_hoverAmount : 0.0));
            // Natural: how the note went (only what Visual Feedback shows).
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
            if (mark.isValid() && next) roundRect(p, chip, 8, withAlpha(mark, 0.14), mark);
            else if (next) roundRect(p, chip, 8, mix(withAlpha(t.accent, 0.10), t.hover, hovered ? 0.4 * m_hoverAmount : 0), t.accent);
            else if (mark.isValid()) roundRect(p, chip, 8, withAlpha(mark, 0.10), withAlpha(mark, 0.7));
            else roundRect(p, chip, 8, played ? hoverFill : mix(t.raised, t.hover, hovered ? m_hoverAmount : 0),
                           played ? mix(t.border, t.borderStrong, hovered ? m_hoverAmount : 0)
                                  : mix(t.borderStrong, t.borderHover, hovered ? m_hoverAmount : 0));
            if (ap.hasLoop() && i >= ap.loopFirst() && i <= ap.loopLast()) {
                const QColor lc = ap.loopEnabled() ? t.info : t.text3;
                p.fillRect(QRectF(chip.left() + 8, chip.bottom() + 3, chip.width() - 16, 2), withAlpha(lc, 0.8));
            }
            double cx = chip.left() + 10;
            for (int c = 0; c < shown; ++c) {
                QColor col = syntaxColor(m_kinds[i].value(c, Notation::Syntax::Note));
                if (played) col = withAlpha(col, 0.45);
                p.setPen(col);
                p.drawText(QRectF(cx, chip.top(), cw, chip.height()), Qt::AlignVCenter | Qt::AlignLeft, QString(text[c]));
                cx += cw;
            }
            if (cut) {
                p.setPen(t.text3);
                p.drawText(QRectF(cx, chip.top(), cw, chip.height()), Qt::AlignVCenter | Qt::AlignLeft, QStringLiteral("…"));
            }
            if (natural && mark.isValid() && ap.noteStatus(i) == Autoplayer::NoteStatus::Skipped)
                p.fillRect(QRectF(chip.left() + 8, chip.center().y(), chip.width() - 16, 1.2), withAlpha(t.text3, 0.8));   // struck through
            x += w + 8;
        }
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
    QStringList m_texts;
    QVector<QVector<Notation::Syntax>> m_kinds;
    QVector<QPair<QRectF, int>> m_hits;
    int m_hover = -1;
    double m_hoverAmount = 0;
    Tween* m_hoverTween;
};

// --------------------------------------------------------- StartStopButton
// The one big control. Start: a solid accent pill with a play badge and a hint of
// what to do next; it lifts on hover with a light sheen. Stop: a dark pill with a
// red stop badge whose ring pulses gently while shhh is listening.
class StartStopButton : public Interactive {
public:
    StartStopButton() {
        setFixedSize(206, 56);
        setFocusPolicy(Qt::StrongFocus);
        setAccessibleName("Start");
        m_pulse.setInterval(33);
        connect(&m_pulse, &QTimer::timeout, this, qOverload<>(&QWidget::update));
        m_clock.start();
    }
    void setActive(bool a) {
        if (a == m_active) return;
        m_active = a;
        setAccessibleName(a ? "Stop" : "Start");
        if (a && Theme::motion()) m_pulse.start(); else m_pulse.stop();
        update();
    }
    void setCaption(const QString& c) { if (c != m_caption) { m_caption = c; update(); } }
    void setActiveCaption(const QString& c) { if (c != m_activeCaption) { m_activeCaption = c; update(); } }
    // Paused: still in a session (Stop shows), but quiet.
    void setPaused(bool p) {
        if (p == m_paused) return;
        m_paused = p;
        if (p) m_pulse.stop(); else if (m_active && Theme::motion() && isVisible()) m_pulse.start();
        update();
    }
protected:
    void hideEvent(QHideEvent* e) override { m_pulse.stop(); Interactive::hideEvent(e); }
    void showEvent(QShowEvent* e) override { if (m_active && !m_paused && Theme::motion()) m_pulse.start(); Interactive::showEvent(e); }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        begin(p);
        const Palette& t = Theme::p();
        const double lift = isDown() ? 0.5 : -1.0 * m_hover;          // rises on hover, settles when pressed
        const QRectF body = QRectF(4, 3, width() - 8, height() - 9).translated(0, lift);

        // Soft shadow, a little deeper on hover.
        p.setPen(Qt::NoPen);
        for (int i = 0; i < 4; ++i) {
            p.setBrush(withAlpha(Qt::black, (t.dark ? 0.10 : 0.05) * (0.6 + 0.4 * m_hover)));
            p.drawRoundedRect(body.adjusted(1 - i * 0.5, 2 + i, -1 + i * 0.5, 1.5 + i * 1.2), 14, 14);
        }

        QColor fg, sub;
        if (!m_active) {
            const QColor edge = t.dark ? QColor(Qt::black) : QColor(Qt::white);
            QLinearGradient g(body.topLeft(), body.bottomLeft());
            // (While glass is on, a pane of the accent color: as see-through as its label allows.)
            const Glass& glass = Glass::instance();
            g.setColorAt(0, glass.pane(mix(t.accent, t.dark ? QColor(Qt::white) : QColor(0x3A, 0x3B, 0x40), 0.10 * m_hover + (t.dark ? 0 : 0.10)), m_hover, t.onAccent));
            g.setColorAt(1, glass.pane(mix(t.accent, edge, t.dark ? 0.11 : 0.0), m_hover, t.onAccent));
            p.setBrush(g);
            p.setPen(QPen(mix(t.accent, edge, 0.18), 1));
            p.drawRoundedRect(body.adjusted(0.5, 0.5, -0.5, -0.5), 14, 14);
            // Inner top highlight and, on hover, a sheen that sweeps across.
            p.save();
            p.setClipRect(QRectF(body.left(), body.top(), body.width(), 7));
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor(255, 255, 255, t.dark ? 120 : 60), 1));
            p.drawRoundedRect(body.adjusted(1, 1, -1, -1), 13, 13);
            p.restore();
            if (m_hover > 0.01) {
                QPainterPath clip;
                clip.addRoundedRect(body, 14, 14);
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
            fg = t.onAccent;
            sub = withAlpha(t.onAccent, 0.6);
        } else {
            p.setBrush(Glass::instance().pane(mix(t.raised, t.hover, m_hover), m_hover));
            p.setPen(QPen(withAlpha(t.danger, 0.45 + 0.3 * m_hover), 1));
            p.drawRoundedRect(body.adjusted(0.5, 0.5, -0.5, -0.5), 14, 14);
            fg = t.danger;
            sub = t.text3;
        }
        drawFocus(p, body, 14);

        // Badge: play triangle on the accent pill; stop square with a pulsing ring.
        const QPointF c(body.left() + 26, body.center().y());
        p.setPen(Qt::NoPen);
        if (!m_active) {
            p.setBrush(t.onAccent);
            p.drawEllipse(c, 16, 16);
            QPainterPath tri;
            tri.moveTo(c.x() - 4.5, c.y() - 7);
            tri.lineTo(c.x() + 7.5, c.y());
            tri.lineTo(c.x() - 4.5, c.y() + 7);
            tri.closeSubpath();
            p.setBrush(t.accent);
            p.setPen(QPen(t.accent, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPath(tri);
        } else {
            if (Theme::motion() && !m_paused) {
                const double phase = std::fmod(m_clock.elapsed() / 1600.0, 1.0);
                p.setBrush(Qt::NoBrush);
                p.setPen(QPen(withAlpha(t.danger, 0.45 * (1 - phase)), 1.5));
                p.drawEllipse(c, 16 + 7 * phase, 16 + 7 * phase);
            }
            p.setPen(Qt::NoPen);
            p.setBrush(withAlpha(t.danger, 0.16));
            p.drawEllipse(c, 16, 16);
            p.setBrush(t.danger);
            p.drawRoundedRect(QRectF(c.x() - 5.5, c.y() - 5.5, 11, 11), 2.5, 2.5);
        }

        // Title and a short caption beneath it.
        const double tx = c.x() + 26;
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
    QTimer m_pulse;
    QElapsedTimer m_clock;
};


// ---------------------------------------------------------- AutoplayerPage
AutoplayerPage::AutoplayerPage()
    : Page("autoplayer", "Autoplayer", "Start, then press the trigger key in your piano game to play the sheet note by note.") {
    auto& ap = Autoplayer::instance();
    auto& prefs = Preferences::instance();
    auto* library = new Button("Sheets", "sheets", Button::Secondary);
    connect(library, &QAbstractButton::clicked, [] { navigateTo("sheets"); });
    m_importMidi = new Button("Import MIDI", "sound", Button::Secondary);
    m_importMidi->setObjectName("autoplayerImportMidi");
    m_importMidi->setToolTip("Turn a .mid or .midi file into a sheet — notes, chords and timing — save it to your library and play it here");
    connect(m_importMidi, &QAbstractButton::clicked, this, [this] { importMidi(); });
    // The page's layout: the Session box beside the player whenever there's room (Side by side,
    // the default), or under it (Standard: side by side only on very wide windows). Kept.
    m_layoutChoice = new SegmentedControl({"Side by side", "Standard"}, sideBySide() ? 0 : 1);
    m_layoutChoice->setIcons({"layout-side", "layout-stack"});
    m_layoutChoice->setObjectName("autoplayerLayout");
    m_layoutChoice->setAccessibleName("Layout");
    m_layoutChoice->setOptionTips({"Side by side (the default): the Session box next to the player whenever the window has room",
                                   "Standard: the Session box under the player (beside it only on very wide windows)"});
    connect(m_layoutChoice, &SegmentedControl::changed, this, [this](int i) {
        Paths::settings().setValue("autoplayer/layout", i == 0 ? "side" : "standard");
        applyLayout(true);
    });
    header()->add(m_layoutChoice);
    header()->add(m_importMidi);
    header()->add(library);
    setAcceptDrops(true);
    // Shown while files are dragged over the page.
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
    drop->hide();
    m_dropHint = drop;
    body()->addWidget(drop);

    // Side by side only once the player has room for its toolbar and controls on one line each.
    m_row = new ResponsiveRow(1180, 16);

    // ================================================================ player
    auto* player = new Card(QMargins(24, 22, 24, 20), false, 0);
    player->setObjectName("playerBox");
    auto* top = new QHBoxLayout;
    auto* titleBox = new QVBoxLayout;
    titleBox->setSpacing(0);
    m_state = new Tag("Stopped", Tag::Neutral, true);
    {
        // While Auto Resume waits for the target to be back: a pause of your own instead.
        auto* stateRow = new QHBoxLayout;
        stateRow->setSpacing(8);
        stateRow->addWidget(m_state, 0, Qt::AlignVCenter);
        m_stayPaused = new Button("Stay paused", "pause", Button::Ghost, true);
        m_stayPaused->setObjectName("stayPaused");
        m_stayPaused->setToolTip("Paused because the target window lost focus — Auto Resume plays on once it's back.\n"
                                 "Stay paused keeps it paused until you press Resume.");
        connect(m_stayPaused, &QAbstractButton::clicked, [] { Autoplayer::instance().pause(); });
        m_stayPaused->hide();
        stateRow->addWidget(m_stayPaused, 0, Qt::AlignVCenter);
        stateRow->addStretch();
        titleBox->addLayout(stateRow);
    }
    titleBox->addSpacing(10);
    auto* nameLine = new QHBoxLayout;
    nameLine->setSpacing(6);
    // However long the name, it takes the room there is and ends in "…" (the whole name in its
    // tooltip): it never widens the player or pushes its buttons along.
    auto* sheetName = new ElidedLabel;
    sheetName->setElideMode(Qt::ElideRight);
    sheetName->setObjectName("autoplayerSheetName");
    sheetName->setFont(uiFont(22, QFont::DemiBold, true, -0.3));
    sheetName->setMinimumHeight(QFontMetrics(sheetName->font()).height() + 2);
    m_sheetName = sheetName;
    nameLine->addWidget(m_sheetName, 1);
    auto* copySheet = new IconButton("copy", "Copy sheet — the notation, to paste anywhere", 30, 15);
    copySheet->setObjectName("copySheet");
    connect(copySheet, &QAbstractButton::clicked, this, [] {
        const auto& a = Autoplayer::instance();
        Library::copyNotation(a.text(), a.sheetName());
    });
    nameLine->addWidget(copySheet, 0, Qt::AlignVCenter);
    auto* star = new StarButton(ap.sheetId(), 30);
    star->setObjectName("autoplayerStar");
    nameLine->addWidget(star, 0, Qt::AlignVCenter);
    titleBox->addLayout(nameLine);
    titleBox->addSpacing(4);
    m_sheetMeta = makeLabel("", 13, QFont::Normal, "2", true);
    titleBox->addWidget(m_sheetMeta);
    top->addLayout(titleBox, 1);
    top->addSpacing(16);

    // Trigger key display with a shortcut to its setting.
    m_keyBox = new QWidget;
    auto* keyBox = new QVBoxLayout(m_keyBox);
    keyBox->setContentsMargins(0, 0, 0, 0);
    keyBox->setSpacing(6);
    auto* keyHead = new QHBoxLayout;
    keyHead->addStretch();
    m_keyTitle = makeLabel("TRIGGER KEY", 11, QFont::DemiBold, "3", false, false, 0.8);
    keyHead->addWidget(m_keyTitle);
    keyBox->addLayout(keyHead);
    auto* keyRow = new QHBoxLayout;
    keyRow->setSpacing(8);
    keyRow->addStretch();
    m_keyCaps = new QWidget;
    auto* caps = new QHBoxLayout(m_keyCaps);
    caps->setContentsMargins(0, 0, 0, 0);
    caps->setSpacing(6);
    keyRow->addWidget(m_keyCaps, 0, Qt::AlignVCenter);
    auto* editKey = new Button("Edit", "pen", Button::Ghost, true);
    editKey->setObjectName("editKey");
    // The key shown is the one edited: the trigger key in Manual, the pause key in Automatic.
    connect(editKey, &QAbstractButton::clicked, [] {
        navigateTo("settings");
        emit Bus::instance().revealSetting(Autoplayer::instance().automatic() ? "pause" : "trigger");
    });
    keyRow->addWidget(editKey, 0, Qt::AlignVCenter);
    keyBox->addLayout(keyRow);
    top->addWidget(m_keyBox, 0, Qt::AlignTop);
    player->body()->addLayout(top);
    player->body()->addSpacing(16);

    // The toolbar, in two groups that wrap onto lines of their own when the player is narrow
    // (each keeps its size, so nothing ever overlaps): the playback mode (and Natural's
    // settings); then the view's tools together — Float, Focus, Edit sheet, Partial / Full.
    auto* toolbar = new ChipFlow;
    toolbar->setObjectName("autoplayerToolbar");
    toolbar->setSpacing(16, 10);
    m_toolbar = toolbar;
    auto* modeGroup = new QWidget;
    modeGroup->setObjectName("autoplayerModeGroup");
    auto* tb = new QHBoxLayout(modeGroup);
    tb->setContentsMargins(0, 0, 0, 0);
    tb->setSpacing(6);
    tb->setSizeConstraint(QLayout::SetFixedSize);
    auto* toolGroup = new QWidget;
    toolGroup->setObjectName("autoplayerViewTools");
    auto* tbr = new QHBoxLayout(toolGroup);
    tbr->setContentsMargins(0, 0, 0, 0);
    tbr->setSpacing(6);
    tbr->setSizeConstraint(QLayout::SetFixedSize);
    m_viewMode = new SegmentedControl({"Partial", "Full"}, 0);
    m_viewMode->setObjectName("autoplayerViewMode");
    m_viewMode->setToolTip("How much of the sheet to show. Click any note to play from there.");
    connect(m_viewMode, &SegmentedControl::changed, this, [this](int i) { setFullView(i == 1); });
    // Automatic first (the default), then Manual and Natural.
    m_playMode = new SegmentedControl({"Automatic", "Manual", "Natural"}, modeIndex(ap.mode()));
    m_playMode->setObjectName("playMode");
    m_playMode->setOptionTips({"Automatic (the default): shhh plays the whole sheet by itself",
                               "Manual: each press of the trigger key plays the next note",
                               "Natural: you play the sheet yourself and shhh follows along"});
    connect(m_playMode, &SegmentedControl::changed, this, [](int i) {
        auto& a = Autoplayer::instance();
        const bool wasPlaying = a.inSession();
        const auto mode = modeAt(i);
        a.setMode(mode);
        notifyInfo(QStringLiteral("%1 playback%2").arg(Preferences::modeName(mode), wasPlaying ? " — the session was stopped" : QString()),
                   mode == Autoplayer::Mode::Automatic ? "play" : mode == Autoplayer::Mode::Natural ? "piano" : "keyboard");
    });
    tb->addWidget(m_playMode);
    // Natural: its settings, a click away.
    m_naturalSettings = new IconButton("settings", "Natural settings — recognition, wrong notes, skipping and Note Assist "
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
    floating->setToolTip("Open the floating viewer: stays on top of your game");
    connect(floating, &QAbstractButton::clicked, [] { emit Bus::instance().openFloatingViewer(); });
    tbr->addWidget(floating);
    m_focusButton = new Button("Focus", "focus", Button::Ghost, true);
    m_focusButton->setObjectName("autoplayerFocus");
    auto focusTip = [this] {
        const QString key = AppShortcuts::instance().hint("focus");
        m_focusButton->setToolTip(QStringLiteral("Focus Mode: just the sheet and the playback controls") + (key.isEmpty() ? QString() : QStringLiteral("  (%1)").arg(key)));
    };
    focusTip();
    connect(&AppShortcuts::instance(), &AppShortcuts::changed, m_focusButton, focusTip);
    connect(m_focusButton, &QAbstractButton::clicked, [] { emit Bus::instance().setFocusMode(true); });
    tbr->addWidget(m_focusButton);
    tbr->addWidget(m_exitFocus);
    m_editButton = new Button("Edit sheet", "pen", Button::Secondary, true);
    m_editButton->setObjectName("autoplayerEditSheet");
    m_editButton->setToolTip("Paste or edit notation right here");
    connect(m_editButton, &QAbstractButton::clicked, this, &AutoplayerPage::openEditor);
    tbr->addWidget(m_editButton);
    tbr->addSpacing(4);
    tbr->addWidget(m_viewMode);
    toolbar->add(modeGroup);
    toolbar->add(toolGroup);
    player->body()->addWidget(m_toolbar);
    player->body()->addSpacing(12);

    // Viewer: the Partial strip or the Full code view; the box height animates between them.
    m_viewer = new QWidget;
    auto* vv = new QVBoxLayout(m_viewer);
    vv->setContentsMargins(0, 0, 0, 0);
    vv->setSpacing(0);
    m_strip = new EventStrip;
    m_strip->setObjectName("partialView");
    m_strip->contextMenu = [this](int i, const QPoint& g) { noteMenu(i, g); };
    vv->addWidget(m_strip);
    m_fullView = new SheetEditor;
    m_fullView->setObjectName("fullView");
    m_fullView->setViewer(true);
    m_fullView->setPlaceholderText("No sheet loaded");
    // Clickable notes: the note under the pointer comes from the same events playback uses.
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
    vv->addWidget(m_fullView);
    player->body()->addWidget(m_viewer);
    // Natural and any keys: what shhh heard you play, and how it counted.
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
        player->body()->addLayout(heardRow);
    }
    m_viewerTween = new Tween(this, [this](double t) { setViewerHeight(t); }, 240);
    connect(m_viewerTween, &Tween::finished, this, [this] {
        m_strip->setGraphicsEffect(nullptr);
        m_fullView->setGraphicsEffect(nullptr);
        if (m_focus && m_full && std::abs(m_viewerHeight - fullHeight()) > 1) {   // the window settled meanwhile
            m_animFrom = m_animTo = fullHeight();
            setViewerHeight(1.0);
        }
    });

    // Integrated editor (replaces the viewer while open).
    m_editorPanel = new QWidget;
    auto* ed = new QVBoxLayout(m_editorPanel);
    ed->setContentsMargins(0, 0, 0, 0);
    ed->setSpacing(10);
    m_editor = new SheetEditor;
    m_editor->setPlaceholderText("Paste a whole sheet here, e.g.  [tu] u i o | o i u y | {tuo} …");
    m_editor->setMinimumHeight(320);
    connect(m_editor, &SheetEditor::cleaned, this, [this](int n) {
        m_cleanNote = QStringLiteral("Removed %1 unsupported character%2").arg(n).arg(n == 1 ? "" : "s");
        m_cleanTimer.start();
        validateEditor();
    });
    ed->addWidget(m_editor);
    m_editorStatus = makeLabel("", 12, QFont::Normal, "2", true);
    ed->addWidget(m_editorStatus);
    // Cancel throws the edits away; Save stores them in the library; Done uses them now.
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
    player->body()->addWidget(m_editorPanel);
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

    // Position above the timeline; the section loop's controls just below it.
    player->body()->addSpacing(14);
    auto* posRow = new QHBoxLayout;
    m_position = makeLabel("", 12, QFont::Medium, "2");
    m_elapsed = makeLabel("", 12, QFont::Medium, "3");
    posRow->addWidget(m_position);
    posRow->addStretch();
    posRow->addWidget(m_elapsed);
    player->body()->addLayout(posRow);
    player->body()->addSpacing(2);
    m_timeline = new Timeline;
    m_timeline->setObjectName("timeline");
    player->body()->addWidget(m_timeline);
    player->body()->addSpacing(2);

    auto* loopRow = new QHBoxLayout;
    loopRow->setSpacing(4);
    // Section loop: toggle it, set its ends from the current position, or clear it.
    m_loopButton = new Button("Loop section", "repeat", Button::Ghost, true);
    m_loopButton->setCheckable(true);
    m_loopButton->setToolTip("Repeat a section of the sheet. Set its start and end here, drag them on the timeline, "
                             "or right-click a note.");
    connect(m_loopButton, &QAbstractButton::clicked, this, [this] {
        auto& a = Autoplayer::instance();
        a.setLoopEnabled(!a.loopEnabled());
        if (a.loopEnabled()) toast(QStringLiteral("Looping notes %1–%2").arg(a.loopFirst() + 1).arg(a.loopLast() + 1), "repeat");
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
    connect(m_loopClear, &QAbstractButton::clicked, this, [] { Autoplayer::instance().clearLoop(); });
    loopRow->addWidget(m_loopButton);
    loopRow->addWidget(m_loopStart);
    loopRow->addWidget(m_loopEnd);
    loopRow->addWidget(m_loopClear);
    loopRow->addStretch(1);
    m_loopLabel = makeLabel("", 12, QFont::Medium, "3");
    loopRow->addWidget(m_loopLabel);
    player->body()->addLayout(loopRow);
    player->body()->addSpacing(16);

    auto* controls = new QHBoxLayout;
    controls->setSpacing(8);
    m_startStop = new StartStopButton;
    connect(m_startStop, &QAbstractButton::clicked, this, &AutoplayerPage::toggle);
    controls->addWidget(m_startStop);
    controls->addSpacing(4);
    m_pause = new Button("Pause", "pause", Button::Secondary);
    m_pause->setToolTip("Stop listening for a moment without losing your place");
    connect(m_pause, &QAbstractButton::clicked, this, &AutoplayerPage::togglePause);
    controls->addWidget(m_pause, 0, Qt::AlignVCenter);
    m_restart = new IconButton("skip-back", "Back to the first note (or the loop start)", 36, 18);
    connect(m_restart, &QAbstractButton::clicked, this, [] { Autoplayer::instance().restart(); });
    controls->addWidget(m_restart, 0, Qt::AlignVCenter);
    m_resume = new Button("Resume", "flag", Button::Ghost, true);
    m_resume->setObjectName("resumeLast");
    connect(m_resume, &QAbstractButton::clicked, this, [] {
        auto& a = Autoplayer::instance();
        const int at = a.lastPosition();
        if (at > 0 && a.seek(at)) toast(QStringLiteral("Next: note %1, where you stopped").arg(at + 1), "flag");
    });
    // Automatic: scheduling — a countdown before the first note, the start delay and Schedule. On
    // by default; this check box turns it off (Start then plays at once).
    m_scheduling = new Button("Scheduling", {}, Button::Ghost, true);
    m_scheduling->setObjectName("autoScheduling");
    m_scheduling->setCheckStyle(true);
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
    // Natural: pass over the note you're on (the trigger key does the same).
    m_skip = new Button("Skip", "skip-forward", Button::Ghost, true);
    m_skip->setObjectName("naturalSkip");
    connect(m_skip, &QAbstractButton::clicked, this, [] {
        QString err;
        if (!Autoplayer::instance().skip(&err) && !err.isEmpty()) notifyInfo(err);
    });
    // The secondary controls wrap onto another line when the window is narrow, so the row never
    // runs wider than the page.
    auto* extras = new ChipFlow;
    extras->setObjectName("autoplayerControlsMore");
    for (QWidget* b : {static_cast<QWidget*>(m_resume), static_cast<QWidget*>(m_scheduling), static_cast<QWidget*>(m_schedule),
                       static_cast<QWidget*>(m_skip)})
        extras->add(b);
    controls->addWidget(extras, 1, Qt::AlignVCenter);
    player->body()->addLayout(controls);
    // What to do next, on a line of its own under the controls: it never gets squeezed into a
    // narrow, tall column beside them (the Full view, Focus Mode, narrow windows).
    player->body()->addSpacing(12);
    m_hint = makeLabel("", 13, QFont::Normal, "2", true);
    m_hint->setObjectName("autoplayerHint");
    player->body()->addWidget(m_hint);
    // The player keeps the height of what it holds: beside a taller Session card it doesn't
    // stretch into empty space (the room below it stays outside the card).
    auto* playerColumn = new QWidget;
    m_playerColumn = playerColumn;
    auto* pc = new QVBoxLayout(playerColumn);
    pc->setContentsMargins(0, 0, 0, 0);
    pc->setSpacing(0);
    pc->addWidget(player);
    pc->addStretch(1);
    m_row->box()->addWidget(playerColumn, 3);

    // =============================================================== session
    // The session's settings in four tabs: the sheet (and preset, and the queue), where notes go,
    // how they're played, and their speed and pitch. The box keeps one height, whichever tab is
    // open and whatever it shows; a tab with more than fits scrolls.
    auto* session = new Card(QMargins(20, 18, 20, 16), false, 0);
    session->setObjectName("sessionBox");
    session->setFixedHeight(kSessionHeight);
    m_session = session;
    session->body()->addWidget(new SectionLabel("Session"));
    session->body()->addSpacing(6);
    // Tabs, in this order: Playing, Sound, Sheet, Target.
    m_sessionTabs = new TabBar({"Playing", "Sound", "Sheet", "Target"}, 0);
    m_sessionTabs->setObjectName("sessionTabs");
    m_sessionTabs->setFill(true);
    m_sessionTabs->setToolTip("Playing: how notes are played · Sound: speed, tempo, transpose and octave · "
                              "Sheet: the sheet, presets and the queue · Target: where notes go");
    connect(m_sessionTabs, &TabBar::changed, this, [this](int i) { showSessionTab(i, true); });
    session->body()->addWidget(m_sessionTabs);
    session->body()->addSpacing(16);
    m_sessionPages = new QStackedWidget;
    m_sessionPages->setObjectName("sessionPages");
    auto tabPage = [this](const char* name) {
        auto* w = new QWidget;
        w->setObjectName(QString::fromLatin1(name));
        auto* v = new QVBoxLayout(w);
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(0);
        m_sessionPages->addWidget(new TabScroll(w));
        return v;
    };
    QVBoxLayout* playingBox = tabPage("sessionTabPlaying");
    QVBoxLayout* soundBox = tabPage("sessionTabSound");
    QVBoxLayout* sheetBox = tabPage("sessionTabSheet");
    QVBoxLayout* targetBox = tabPage("sessionTabTarget");
    session->body()->addWidget(m_sessionPages, 1);

    sheetBox->addWidget(makeLabel("Sheet", 12, QFont::Medium, "2"));
    sheetBox->addSpacing(6);
    auto* sheetRow = new QHBoxLayout;
    sheetRow->setSpacing(6);
    m_sheets = new Dropdown({}, {}, "sheets");
    m_sheets->setPlaceholder("Choose a sheet");
    m_sheets->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(m_sheets, &Dropdown::aboutToOpen, this, &AutoplayerPage::refreshSheets);
    connect(m_sheets, &Dropdown::changed, this, [this] {
        const int i = m_sheets->currentIndex();
        if (i < 0) return;
        if (!Library::loadIntoAutoplayer(m_sheetIds[i], this, false)) refreshSheets();
    });
    sheetRow->addWidget(m_sheets, 1);
    auto* library2 = new IconButton("sheets", "Open in Sheets");
    connect(library2, &QAbstractButton::clicked, [] {
        navigateTo("sheets");
        if (!Autoplayer::instance().sheetId().isEmpty()) emit Bus::instance().openSheet(Autoplayer::instance().sheetId());
    });
    sheetRow->addWidget(library2);
    sheetBox->addLayout(sheetRow);
    sheetBox->addSpacing(18);

    // Preset: a saved combination of playback settings.
    auto* presetHead = new QHBoxLayout;
    presetHead->addWidget(makeLabel("Preset", 12, QFont::Medium, "2"));
    presetHead->addStretch();
    auto* managePresets = new Button("Manage", {}, Button::Ghost, true);
    managePresets->setToolTip("Rename, update and delete presets in Settings");
    connect(managePresets, &QAbstractButton::clicked, [] {
        navigateTo("settings");
        emit Bus::instance().revealSetting("presets");
    });
    presetHead->addWidget(managePresets);
    sheetBox->addLayout(presetHead);
    sheetBox->addSpacing(4);
    auto* presetRow = new QHBoxLayout;
    presetRow->setSpacing(6);
    m_preset = new Dropdown({}, {}, "layers");
    m_preset->setObjectName("preset");
    m_preset->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(m_preset, &Dropdown::aboutToOpen, this, &AutoplayerPage::refreshPresets);
    connect(m_preset, &Dropdown::changed, this, [this] {
        const int i = m_preset->currentIndex();
        if (i < 0 || i >= m_presetIds.size()) return;
        const QString name = m_preset->current();
        const QStringList missing = PresetStore::instance().apply(m_presetIds[i]);
        if (missing.isEmpty()) toast(QStringLiteral("Preset: %1").arg(name), "layers");
        else notifyInfo(QStringLiteral("Preset %1 applied, except %2 (deleted) — the current one was kept").arg(name, missing.join(", ")));
        refreshPresets();
    });
    presetRow->addWidget(m_preset, 1);
    auto* savePreset = new IconButton("plus", "Save these settings as a preset");
    savePreset->setObjectName("savePresetHere");
    connect(savePreset, &QAbstractButton::clicked, this, [this] {
        const auto name = Library::askText(this, "Save preset", "Name", PresetStore::instance().uniqueName("My preset"), "Save");
        if (!name || name->trimmed().isEmpty()) return;
        PresetStore::instance().add(PresetStore::capture(*name));
        toast("Preset saved", "save");
    });
    presetRow->addWidget(savePreset);
    sheetBox->addLayout(presetRow);
    sheetBox->addSpacing(18);

    // Queue: what's playing now and the sheets that follow it (QueuePanel).
    auto* queue = new QueuePanel;
    sheetBox->addWidget(queue);
    sheetBox->addSpacing(18);
    targetBox->addWidget(makeLabel("Send notes to", 12, QFont::Medium, "2"));
    targetBox->addSpacing(6);
    m_mode = new SegmentedControl({"System-wide", "Target window"},
                                  prefs.targetMode() == Preferences::TargetMode::Window ? 1 : 0);
    connect(m_mode, &SegmentedControl::changed, this, [](int i) {
        Preferences::instance().setTargetMode(i == 1 ? Preferences::TargetMode::Window : Preferences::TargetMode::SystemWide);
        toast(i == 1 ? "Notes go only to the target window" : "Notes go to whichever window is focused", "target");
    });
    targetBox->addWidget(m_mode, 0, Qt::AlignLeft);
    targetBox->addSpacing(8);
    m_targetBox = new QWidget;
    auto* tbox = new QVBoxLayout(m_targetBox);
    tbox->setContentsMargins(0, 0, 0, 0);
    tbox->setSpacing(0);
    m_target = new Dropdown({}, {}, "target");
    m_target->setPlaceholder("Choose the piano game window");
    m_target->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(m_target, &Dropdown::aboutToOpen, this, &AutoplayerPage::refreshTargets);
    connect(m_target, &Dropdown::changed, this, [this] {
        const int i = m_target->currentIndex();
        if (i < 0) return;
        Preferences::instance().setTarget(m_targetExes[i], m_targetTitles[i]);
        toast(QStringLiteral("Notes will go to %1").arg(m_targetExes[i]), "target");
    });
    tbox->addWidget(m_target);
    tbox->addSpacing(8);
    {
        // Background playing: Automatic notes keep going to the target while you're elsewhere.
        auto* bgRow = new QHBoxLayout;
        bgRow->setSpacing(10);
        m_background = new Toggle(prefs.backgroundTarget());
        m_background->setObjectName("backgroundTarget");
        m_background->setToolTip("Automatic playback keeps sending notes to this window while another one is in front.\n"
                                 "They go as window messages, without bringing it forward. Many games read the keyboard\n"
                                 "directly and ignore these — shhh can't tell, so if nothing plays, turn this off.");
        connect(m_background, &QAbstractButton::toggled, this, [](bool on) {
            Preferences::instance().setBackgroundTarget(on);
            toast(on ? "Automatic playback keeps going when the window isn't in front (if the app accepts background keys)"
                     : "Playback pauses when the window isn't in front", "target");
        });
        bgRow->addWidget(m_background);
        bgRow->addWidget(makeLabel("Keep playing when it isn't in front", 13, QFont::Normal, "1"), 1);
        tbox->addLayout(bgRow);
    }
    targetBox->addWidget(m_targetBox);
    targetBox->addSpacing(6);
    m_targetNote = makeLabel("", 12, QFont::Normal, "3", true);
    targetBox->addWidget(m_targetNote);
    targetBox->addSpacing(14);
    {
        // Auto Resume: Automatic, paused because the game lost focus, plays on once it's back.
        auto* row = new QHBoxLayout;
        row->setSpacing(10);
        m_autoResume = new Toggle(prefs.autoResume());
        m_autoResume->setObjectName("autoResume");
        connect(m_autoResume, &QAbstractButton::toggled, this, [](bool on) {
            Preferences::instance().setAutoResume(on);
            toast(on ? "Playback paused by leaving the game plays on when you're back"
                     : "Playback paused by leaving the game waits for Resume", "play");
        });
        row->addWidget(m_autoResume, 0, Qt::AlignTop);
        auto* text = new QVBoxLayout;
        text->setSpacing(2);
        text->addWidget(makeLabel("Auto Resume", 13, QFont::Medium, "1"));
        text->addWidget(makeLabel("Automatic: when playback paused because you left the game's window, it plays on once you're back. "
                                  "A pause or stop of your own is never undone.", 12, QFont::Normal, "3", true));
        row->addLayout(text, 1);
        targetBox->addLayout(row);
    }
    targetBox->addSpacing(18);

    // Playback profile: how each note is performed.
    auto* profHead = new QHBoxLayout;
    profHead->addWidget(makeLabel("Playback profile", 12, QFont::Medium, "2"));
    profHead->addStretch();
    // Every profile in a dialog of its own: what each does, the one in use marked, yours too.
    auto* manage = new Button("Choose…", "activity", Button::Ghost, true);
    manage->setObjectName("profileChoose");
    manage->setToolTip("All your playback profiles, with what each does — choose one, or open one to edit");
    connect(manage, &QAbstractButton::clicked, this, [this] { ProfilePicker::choose(this); });
    profHead->addWidget(manage);
    playingBox->addLayout(profHead);
    playingBox->addSpacing(4);
    m_profile = new Dropdown({}, {}, "activity");
    m_profile->setObjectName("profile");
    m_profile->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(m_profile, &Dropdown::aboutToOpen, this, &AutoplayerPage::refreshProfiles);
    connect(m_profile, &Dropdown::changed, this, [this] {
        const int i = m_profile->currentIndex();
        if (i < 0 || i >= m_profileIds.size()) return;
        Preferences::instance().setActiveProfile(m_profileIds[i]);
        toast(QStringLiteral("Profile: %1").arg(Preferences::instance().activeProfile().name), "activity");
    });
    playingBox->addWidget(m_profile);
    playingBox->addSpacing(6);
    m_profileNote = makeLabel("", 12, QFont::Normal, "3", true);
    playingBox->addWidget(m_profileNote);
    playingBox->addSpacing(14);
    // Timing: the Humanizer's, or the sheet's own — switched live, even while playing.
    auto* timingHead = new QHBoxLayout;
    timingHead->addWidget(makeLabel("Timing", 12, QFont::Medium, "2"));
    timingHead->addStretch();
    m_timingMode = new SegmentedControl({"Configured", "Original"}, prefs.originalTiming() ? 1 : 0);
    m_timingMode->setObjectName("autoplayerTiming");
    m_timingMode->setToolTip("Configured: timed by Note Configuration of this playback mode · Original: the sheet's own timing, "
                             "without Note Configuration. Switches at once, even while playing.");
    connect(m_timingMode, &SegmentedControl::changed, this, [](int i) {
        Preferences::instance().setOriginalTiming(i == 1);
        toast(i == 1 ? QStringLiteral("Original timing — Note Configuration is off") : QStringLiteral("Configured timing"), "sparkle");
    });
    timingHead->addWidget(m_timingMode);
    playingBox->addLayout(timingHead);
    playingBox->addSpacing(8);
    // How each note's keys are pressed, in both modes: held for their length, or tapped.
    auto* pressHead = new QHBoxLayout;
    pressHead->addWidget(makeLabel("Key presses", 12, QFont::Medium, "2"));
    pressHead->addStretch();
    m_pressMode = new SegmentedControl({"Hold", "Instant"}, prefs.instantPress() ? 1 : 0);
    m_pressMode->setObjectName("pressMode");
    m_pressMode->setToolTip("Hold: each note's keys stay down for their length (playback profile, Note Configuration) · "
                            "Instant: every key is pressed and let go at once. The timing between notes doesn't change.");
    connect(m_pressMode, &SegmentedControl::changed, this, [](int i) {
        Preferences::instance().setInstantPress(i == 1);
        toast(i == 1 ? QStringLiteral("Keys are pressed and let go at once") : QStringLiteral("Keys are held for each note's length"), "keyboard");
    });
    pressHead->addWidget(m_pressMode);
    playingBox->addLayout(pressHead);
    playingBox->addSpacing(8);
    // "Hold \\ to play" (the pause key's name), a check box — not how keys are pressed, above, which
    // has a Hold of its own: Automatic plays only while the pause key is held; Manual plays
    // on through the notes in their own time while it's held. Each mode keeps its own setting.
    m_holdToRun = new Button(holdToPlayText(), {}, Button::Ghost, true);
    m_holdToRun->setObjectName("holdToRun");
    m_holdToRun->setCheckStyle(true);
    m_holdToRun->setChecked(prefs.holdToPlay(Autoplayer::instance().mode()));
    connect(m_holdToRun, &QAbstractButton::clicked, this, [this](bool on) {
        auto& p = Preferences::instance();
        const bool automatic = Autoplayer::instance().automatic();
        if (automatic) p.setHoldToRun(on);
        else p.setManualHoldToPlay(on);
        const QString key = p.keyNames(Preferences::Action::Pause);
        const QString held = key.isEmpty() ? QStringLiteral("the pause key") : key;
        if (automatic)
            toast(on ? QStringLiteral("Automatic plays only while %1 is held").arg(held)
                     : QStringLiteral("Automatic plays the whole sheet by itself again"), "keyboard");
        else
            toast(on ? QStringLiteral("Manual: hold %1 and the notes play on in their own time").arg(held)
                     : QStringLiteral("Manual: %1 pauses again").arg(held), "keyboard");
        refresh();
    });
    m_holdRow = new QWidget;
    auto* holdLine = new QHBoxLayout(m_holdRow);
    holdLine->setContentsMargins(0, 0, 0, 8);
    holdLine->addWidget(m_holdToRun);
    holdLine->addStretch();
    playingBox->addWidget(m_holdRow);
    // Manual: play with any keys (the same setting as Settings › Playback).
    m_anyKeysRow = new QWidget;
    auto* anyLine = new QHBoxLayout(m_anyKeysRow);
    anyLine->setContentsMargins(0, 0, 0, 0);
    auto* anyLabel = makeLabel("Play with any keys", 12, QFont::Medium, "2");
    anyLine->addWidget(anyLabel);
    anyLine->addStretch();
    auto* anyMore = new IconButton("settings", "Which keys, and how chords are recognized — Settings › Playback", 26, 14);
    anyMore->setObjectName("anyKeysSettings");
    connect(anyMore, &QAbstractButton::clicked, [] {
        navigateTo("settings");
        emit Bus::instance().revealSetting("anyKeys");
    });
    anyLine->addWidget(anyMore);
    m_anyKeys = new Toggle(prefs.anyKeys().enabled);
    m_anyKeys->setObjectName("autoplayerAnyKeys");
    m_anyKeys->setToolTip("Your own keys stand in for the trigger: keys pressed together play the next note or chord — "
                          "Q, I, P and S at once play [qet]. The keys don't reach the game while shhh listens.");
    connect(m_anyKeys, &QAbstractButton::toggled, this, [](bool on) {
        AnyKeyInput a = Preferences::instance().anyKeys();
        a.enabled = on;
        Preferences::instance().setAnyKeys(a);
        toast(on ? QStringLiteral("Any keys play the next note") : QStringLiteral("Only the trigger keys play notes"), "keyboard");
    });
    anyLine->addWidget(m_anyKeys);
    playingBox->addWidget(m_anyKeysRow);
    playingBox->addSpacing(6);
    auto* hum = new QHBoxLayout;
    m_humanizerNote = makeLabel("", 12, QFont::Normal, "3", true);
    hum->addWidget(m_humanizerNote, 1);
    auto* editHum = new Button("Note Configuration", "settings", Button::Ghost, true);
    editHum->setToolTip("Shape the timing of this playback mode (Natural: how your playing is followed)");
    connect(editHum, &QAbstractButton::clicked, [] {
        if (Autoplayer::instance().natural()) emit Bus::instance().openNaturalSettings();
        else navigateTo("humanizer");
    });
    hum->addWidget(editHum, 0, Qt::AlignTop);
    playingBox->addLayout(hum);
    playingBox->addSpacing(18);

    // Speed: scales the timing live, never the sheet.
    soundBox->addWidget(makeLabel("Speed", 12, QFont::Medium, "2"));
    soundBox->addSpacing(6);
    auto* speedRow = new QHBoxLayout;
    speedRow->setSpacing(6);
    auto* slower = new IconButton("minus", "Slower  (−5%)", 30, 15);
    m_speed = new QSpinBox;
    m_speed->setObjectName("speed");
    m_speed->setRange(Preferences::kSpeedMin, Preferences::kSpeedMax);
    m_speed->setSingleStep(5);
    m_speed->setValue(prefs.speedPercent());
    m_speed->setSuffix("%");
    m_speed->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_speed->setAlignment(Qt::AlignCenter);
    m_speed->setFixedWidth(72);
    m_speed->setKeyboardTracking(false);
    m_speed->setToolTip("Playback speed: 200% plays twice as fast. Applies at once, even while playing.");
    connect(m_speed, &QSpinBox::valueChanged, this, [](int v) { Preferences::instance().setSpeedPercent(v); });
    auto* faster = new IconButton("plus", "Faster  (+5%)", 30, 15);
    connect(slower, &QAbstractButton::clicked, this, [this] { m_speed->setValue(m_speed->value() - 5); });
    connect(faster, &QAbstractButton::clicked, this, [this] { m_speed->setValue(m_speed->value() + 5); });
    m_speedReset = new Button("Normal", "undo", Button::Ghost, true);
    m_speedReset->setObjectName("speedReset");
    m_speedReset->setToolTip("Back to 100%");
    connect(m_speedReset, &QAbstractButton::clicked, this, [this] { m_speed->setValue(100); });
    speedRow->addWidget(slower);
    speedRow->addWidget(m_speed);
    speedRow->addWidget(faster);
    speedRow->addWidget(m_speedReset);
    speedRow->addStretch();
    soundBox->addLayout(speedRow);
    // Tempo (Automatic): the same speed, as beats per minute of this sheet — on a line of its own,
    // so nothing is squeezed when Normal appears beside the speed.
    m_bpm = new QSpinBox;
    m_bpm->setObjectName("bpm");
    m_bpm->setRange(1, 2000);
    m_bpm->setSuffix(" BPM");
    m_bpm->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_bpm->setAlignment(Qt::AlignCenter);
    m_bpm->ensurePolished();
    m_bpm->setFixedWidth(std::max(108, m_bpm->sizeHint().width() + 12));   // "2000 BPM" in full
    m_bpm->setKeyboardTracking(false);
    m_bpm->setToolTip("Tempo of Automatic playback, in beats per minute — a beat being the sheet's most common gap between notes. "
                      "Changing it changes the speed; the sheet itself stays as it is.");
    connect(m_bpm, &QSpinBox::valueChanged, this, [](int v) { Autoplayer::instance().setBpm(v); });
    m_bpmLabel = makeLabel("Tempo", 12, QFont::Medium, "2");
    m_tempoRow = new QWidget;
    auto* tempoRow = new QHBoxLayout(m_tempoRow);
    tempoRow->setContentsMargins(0, 10, 0, 0);
    tempoRow->setSpacing(12);
    tempoRow->addWidget(m_bpmLabel);
    tempoRow->addWidget(m_bpm);
    tempoRow->addStretch();
    soundBox->addWidget(m_tempoRow);
    soundBox->addSpacing(18);

    // Pitch: Transpose and Octave together in one compact block.
    soundBox->addWidget(makeLabel("Pitch", 12, QFont::Medium, "2"));
    soundBox->addSpacing(8);
    auto* pitch = new QWidget;
    auto* grid = new QGridLayout(pitch);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(8);
    m_transpose = new RangeControl(Preferences::kTransposeMin, Preferences::kTransposeMax, prefs.transpose(), 12);
    m_transpose->setObjectName("transpose");
    m_transpose->setToolTip("Shift every note by semitones (−24 to +24)");
    connect(m_transpose, &RangeControl::valueChanged, this, [](int v) { Preferences::instance().setTranspose(v); });
    m_octave = new RangeControl(Preferences::kOctaveMin, Preferences::kOctaveMax, prefs.octave(), 1);
    m_octave->setObjectName("octave");
    m_octave->setToolTip("Shift every note by whole octaves (−4 to +4)");
    connect(m_octave, &RangeControl::valueChanged, this, [](int v) { Preferences::instance().setOctave(v); });
    grid->addWidget(makeLabel("Transpose", 12, QFont::Normal, "3"), 0, 0);
    grid->addWidget(m_transpose, 0, 1);
    grid->addWidget(makeLabel("Octave", 12, QFont::Normal, "3"), 1, 0);
    grid->addWidget(m_octave, 1, 1);
    grid->setColumnStretch(1, 1);
    soundBox->addWidget(pitch);
    soundBox->addSpacing(6);
    m_pitchNote = makeLabel("", 12, QFont::Normal, "3", true);
    soundBox->addWidget(m_pitchNote);
    soundBox->addSpacing(18);

    // Each tab ends with its last setting (no gap left after it), then the room that's left.
    for (QVBoxLayout* box : {sheetBox, targetBox, playingBox, soundBox}) {
        if (box->count() > 0 && box->itemAt(box->count() - 1)->spacerItem()) delete box->takeAt(box->count() - 1);
        box->addStretch(1);
    }
    session->body()->addSpacing(12);
    session->body()->addWidget(new Divider);
    session->body()->addSpacing(12);
    m_restartNote = makeLabel("", 12, QFont::Normal, "3", true);
    session->body()->addWidget(m_restartNote);
    // In a column of its own, like the player: at the top, level with it, when the player is the taller one.
    auto* sessionColumn = new QWidget;
    auto* sc = new QVBoxLayout(sessionColumn);
    sc->setContentsMargins(0, 0, 0, 0);
    sc->setSpacing(0);
    sc->addWidget(session);
    sc->addStretch(1);
    m_row->box()->addWidget(sessionColumn, 2);
    body()->addWidget(m_row);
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
    connect(&ap, &Autoplayer::planChanged, this, &AutoplayerPage::refresh);   // the tempo follows the sheet
    connect(&ap, &Autoplayer::scheduleChanged, this, &AutoplayerPage::refresh);
    connect(&ap, &Autoplayer::heard, this, [this] { refreshHeard(); });
    connect(&ap, &Autoplayer::statusChanged, this, [this] { m_strip->update(); refreshHeard(); });
    connect(&PresetStore::instance(), &PresetStore::changed, this, &AutoplayerPage::refreshPresets);
    connect(&HumanizerStore::instance(), &HumanizerStore::changed, this, &AutoplayerPage::refreshPresets);
    connect(&HumanizerStore::instance(), &HumanizerStore::changed, this, &AutoplayerPage::refresh);
    connect(&ap, &Autoplayer::progressChanged, this, [this](int pos) {
        // Every note while playing: the whole page only while it's seen (shown, it catches up).
        if (isVisible()) refresh();
        else m_stale = true;
        if (pos > 0 && Autoplayer::instance().active() && isVisible()) {
            for (KeyCap* c : m_caps) c->setLit(true);
            m_flash.start();
        }
    });
    connect(&ap, &Autoplayer::notice, this, [this](const QString& msg) {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (msg == m_lastNotice && now - m_lastNoticeAt < 2500) return; // don't stack identical notices
        m_lastNotice = msg;
        m_lastNoticeAt = now;
        notifyInfo(msg, msg.startsWith("Looping") ? "repeat" : "info");
    });
    connect(&prefs, &Preferences::changed, this, [this] { refreshKeys(); refreshProfiles(); refreshPresets(); refresh(); });
    connect(&SyntaxColors::instance(), &SyntaxColors::changed, m_strip, qOverload<>(&QWidget::update));
    connect(&SheetStore::instance(), &SheetStore::changed, this, [this] { refreshSheets(); });
    connect(&PlaybackHistory::instance(), &PlaybackHistory::changed, this, &AutoplayerPage::refresh);

    m_full = Paths::settings().value("autoplayer/view").toString() == QStringLiteral("full");
    m_viewMode->setIndex(m_full ? 1 : 0, false);
    m_strip->rebuild();
    syncFullText();
    refreshKeys();
    refreshSheets();
    refreshTargets();
    refreshProfiles();
    refreshPresets();
    // The tab open last time (kept by name, so a new order never opens the wrong one).
    QString lastTab = Paths::settings().value("autoplayer/sessionTabName").toString();
    if (lastTab.isEmpty() && Paths::settings().contains("autoplayer/sessionTab"))   // kept by place before (Sheet, Target, Playing, Sound)
        lastTab = QStringList{"Sheet", "Target", "Playing", "Sound"}.value(Paths::settings().value("autoplayer/sessionTab").toInt());
    int openTab = 0;
    for (int i = 0; i < m_sessionTabs->count(); ++i)
        if (m_sessionTabs->tabText(i) == lastTab) openTab = i;
    showSessionTab(openTab, false);
    applyLayout(false);
    updateLayout();
    refresh();
}

// Standard: the Session box under the player, beside it only on very wide windows (as it always
// was). Side by side: beside the player whenever there's room, as a column of its own width.
// Side by side: the Session box beside the player whenever both fit — the player keeping room
// for its controls (each group of them on a line of its own if need be), the box between 300 and
// 400 px — so it works in a window that isn't maximized; narrower, the box goes under the player.
// Standard: under it, unless the window is very wide.
void AutoplayerPage::applyLayout(bool animate) {
    const bool side = sideBySide();
    if (m_layoutChoice->index() != (side ? 0 : 1)) m_layoutChoice->setIndex(side ? 0 : 1, false);
    const bool wasBeside = m_row->horizontal();
    m_row->setBreakpoint(side ? kSideBySideMin : 1180);
    m_row->setItemStretch(m_playerColumn, side ? 1 : 3);
    QWidget* sessionColumn = m_session->parentWidget();
    m_row->setItemStretch(sessionColumn, side ? 0 : 2);
    const bool beside = m_row->horizontal();
    sessionColumn->setMinimumWidth(beside && side ? 300 : 0);
    sessionColumn->setMaximumWidth(beside && side ? 400 : QWIDGETSIZE_MAX);
    m_playerColumn->setMinimumWidth(beside ? kPlayerMin : 0);
    // Switched by hand: the Session box fades into its new place.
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

// One tab of the Session box at a time; it fades in.
void AutoplayerPage::showSessionTab(int i, bool animate) {
    i = std::clamp(i, 0, m_sessionPages->count() - 1);
    if (m_sessionTabs->index() != i) m_sessionTabs->setIndex(i, false);
    m_sessionPages->setCurrentIndex(i);
    Paths::settings().setValue("autoplayer/sessionTabName", m_sessionTabs->tabText(i));
    QWidget* page = m_sessionPages->widget(i);
    if (!animate || !Theme::motion()) return;
    auto* fx = new QGraphicsOpacityEffect(page);
    fx->setOpacity(0.0);
    page->setGraphicsEffect(fx);
    auto* fade = new QPropertyAnimation(fx, "opacity", page);
    fade->setDuration(150);
    fade->setStartValue(0.0);
    fade->setEndValue(1.0);
    fade->setEasingCurve(QEasingCurve::OutCubic);
    connect(fade, &QPropertyAnimation::finished, page, [page] { page->setGraphicsEffect(nullptr); });   // crisp text once it's in
    fade->start(QAbstractAnimation::DeleteWhenStopped);
}

// ----------------------------------------------------------- view & editor
void AutoplayerPage::setFullView(bool full) {
    if (full == m_full) return;
    if (m_focus && !full) { m_viewMode->setIndex(1, false); return; }   // Focus Mode always shows the whole sheet
    m_full = full;
    m_viewMode->setIndex(full ? 1 : 0, false);
    if (!m_focus) Paths::settings().setValue("autoplayer/view", full ? "full" : "partial");
    // Grow/shrink the viewer box while the incoming view fades in; the sheet and position are untouched.
    QWidget* incoming = full ? static_cast<QWidget*>(m_fullView) : m_strip;
    m_strip->setVisible(!full);
    m_fullView->setVisible(full);
    auto* fx = new QGraphicsOpacityEffect(incoming);
    fx->setOpacity(0.0);
    incoming->setGraphicsEffect(fx);
    m_animFrom = m_viewerHeight;
    m_animTo = full ? fullHeight() : kPartialHeight;
    m_viewerTween->to(0.0, 1.0);
    showCurrentNote();
    refresh();
}

int AutoplayerPage::fullHeight() const {
    if (!m_focus) return kFullHeight;
    // Focus Mode: as much of the window as the controls leave.
    return std::max(kFullHeight, viewport()->height() - 400);
}

void AutoplayerPage::resizeEvent(QResizeEvent* e) {
    Page::resizeEvent(e);
    // In Focus Mode the sheet takes the room the sidebar and top bar give up as they slide away.
    if (m_focus && m_full && !m_editing && !m_viewerTween->isRunning()) {
        m_animFrom = m_animTo = fullHeight();
        setViewerHeight(1.0);
    }
}

void AutoplayerPage::setFocusMode(bool on) {
    if (on == m_focus) return;
    if (on && m_editing && !cancelEditing()) return;
    m_focus = on;
    header()->setVisible(!on);
    m_session->parentWidget()->setVisible(!on);
    m_keyBox->setVisible(!on);
    m_sheetMeta->setVisible(!on);
    m_hint->setVisible(!on);
    m_editButton->setVisible(!on);
    m_focusButton->setVisible(!on);
    m_exitFocus->setVisible(on);
    if (on) {
        m_full = false;           // so setFullView animates into the taller Full view
        setFullView(true);
    } else {
        const bool wasFull = Paths::settings().value("autoplayer/view").toString() == QStringLiteral("full");
        m_full = !wasFull;
        setFullView(wasFull);
    }
    refresh();
}

void AutoplayerPage::setViewerHeight(double t) {
    // t is the animation progress (0..1) between m_animFrom and m_animTo.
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
    m_animFrom = m_animTo = m_full ? fullHeight() : kPartialHeight;
    setViewerHeight(1.0);
    showCurrentNote();
}

// The Full view shows the sheet as it is played (transpose + octave applied). A pitch
// change swaps the text in place, keeping the scroll position, even mid-session.
void AutoplayerPage::syncFullText() {
    const QString shown = Autoplayer::instance().displayText();
    if (m_fullView->toPlainText() == shown) return;
    const int scroll = m_fullView->verticalScrollBar()->value();
    m_fullView->setPlainText(shown);
    m_fullView->verticalScrollBar()->setValue(scroll);
    showCurrentNote();
}

void AutoplayerPage::showCurrentNote() {
    const auto& ap = Autoplayer::instance();
    const bool finished = ap.state() == Autoplayer::State::Finished;
    const bool hasNext = ap.total() > 0 && !finished && ap.position() < ap.total();
    // Everything before the next note has been played and is shown greyer.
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
    m_editor->setPlainText(ap.text());   // no name needed until the sheet is saved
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
    m_editor->setPlainText(d.text);   // recovered edits, unsaved until Save or Done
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
    // Only now, when saving, is a name needed.
    const auto answer = askSheetName ? askSheetName(suggestion) : std::optional<QString>();
    if (!answer) return false;
    const QString name = answer->simplified();
    if (name.isEmpty()) {
        notifyInfo("Give the sheet a name");
        return false;
    }
    const QString text = m_editor->toPlainText(); // already limited to supported notation
    QString err, id;
    if (origin && origin->name.compare(name, Qt::CaseInsensitive) == 0) {
        // Same sheet, same name: update it in place (the previous text is kept in its history).
        if (store.editor(origin->id)) {
            notifyInfo(QStringLiteral("“%1” is being edited elsewhere — save it under another name").arg(origin->name));
            return false;
        }
        if (!store.update(origin->id, name, text, &err)) { notifyError(err); return false; }
        id = origin->id;
    } else {
        // New name (or a sheet that isn't in the library yet): save a new sheet, leaving any original intact.
        id = store.create(store.uniqueName(name), text, &err);
        if (id.isEmpty()) { notifyError(err); return false; }
    }
    ap.loadSheet(id);
    Recovery::instance().drop(QStringLiteral("autoplayer"));   // saved: nothing left to recover
    toast(QStringLiteral("Saved “%1” to your library").arg(ap.sheetName()), "save");
    refresh();
    return true;
}

// How much of the text changed: everything outside the common start and end.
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
    // A few stray characters go without asking; real work gets a confirmation.
    const int changed = changedChars(m_editor->toPlainText(), Autoplayer::instance().text());
    if (changed > kConfirmDiscardChars && confirmDiscard && !confirmDiscard()) return false;
    m_editor->setPlainText(Autoplayer::instance().text());
    m_editing = false;          // the session's sheet was never touched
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

// --------------------------------------------------------------- refreshes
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
        toast(QStringLiteral("Starting in %1 s — switch to %2").arg(ap.scheduledIn()).arg(where), "clock");
        return;
    }
    if (ap.automatic()) {
        toast(ap.countdown() > 0 ? QStringLiteral("Switch to %1 — playing in %2 s").arg(where).arg(ap.countdown())
                                 : QStringLiteral("Playing into %1").arg(where), "play");
        return;
    }
    if (ap.natural()) {
        toast(from > 0 ? QStringLiteral("Following you from note %1 — play it in %2").arg(from + 1).arg(where)
                       : QStringLiteral("Following you — play the sheet in %1").arg(where), "piano");
        return;
    }
    toast(from > 0 ? QStringLiteral("Listening from note %1 — press %2 in %3").arg(from + 1).arg(p.keyNames(Preferences::Action::Trigger), where)
                   : QStringLiteral("Listening — press %1 in %2").arg(p.keyNames(Preferences::Action::Trigger), where),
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

void AutoplayerPage::refreshPresets() {
    if (!m_preset) return;
    m_presetIds.clear();
    QStringList names;
    for (const auto& p : PresetStore::instance().all()) { m_presetIds << p.id; names << p.name; }
    const QString match = PresetStore::instance().matching();
    const int cur = int(m_presetIds.indexOf(match));
    m_preset->setPlaceholder(names.isEmpty() ? QStringLiteral("No presets yet — + saves these settings") : QStringLiteral("Custom settings"));
    m_preset->setOptions(names, cur >= 0 ? names[cur] : QString());
    m_preset->setToolTip(cur >= 0 ? PresetStore::instance().find(match)->summary()
                                  : QStringLiteral("The settings in use don't match a preset. Choose one to switch to it."));
}

void AutoplayerPage::togglePause() {
    auto& ap = Autoplayer::instance();
    if (ap.active()) {
        ap.pause();
        notifyInfo(QStringLiteral("Paused at note %1 — trigger keys reach your game normally").arg(ap.position() + 1), "pause");
    } else if (ap.paused()) {
        QString err;
        if (ap.resume(&err)) toast(QStringLiteral("Listening again from note %1").arg(ap.position() + 1), "play");
        else notifyError(err);
    }
}

void AutoplayerPage::refreshKeys() {
    // Manual playback shows the keys that play notes; Automatic shows the one that pauses;
    // Natural the trigger keys, which skip a note there.
    const bool automatic = Autoplayer::instance().automatic();
    const bool natural = Autoplayer::instance().natural();
    const auto action = automatic ? Preferences::Action::Pause : Preferences::Action::Trigger;
    m_keyTitle->setText(automatic ? "PAUSE KEY" : natural ? "SKIP KEY" : "TRIGGER KEY");
    if (auto* edit = findChild<QAbstractButton*>("editKey"))
        edit->setToolTip(automatic ? "Change the pause key in Settings" : natural ? "The trigger keys skip a note in Natural playback — change them in Settings"
                                                                                  : "Change the trigger key in Settings");
    const auto& keys = Preferences::instance().keys(action);
    Library::clearLayout(m_keyCaps->layout());
    m_caps.clear();
    for (int i = 0; i < keys.size(); ++i) {
        if (i == 3) { // keep the display tidy with many bindings
            m_keyCaps->layout()->addWidget(makeLabel(QStringLiteral("+%1").arg(keys.size() - 3), 13, QFont::DemiBold, "2"));
            break;
        }
        auto* cap = new KeyCap(Keys::name(keys[i]), 44);
        cap->setToolTip(QStringLiteral("%1: %2").arg(Preferences::actionName(action), Preferences::instance().keyNames(action)));
        m_keyCaps->layout()->addWidget(cap);
        m_caps << cap;
    }
}

void AutoplayerPage::refreshSheets() {
    m_sheetIds.clear();
    QStringList names;
    for (const auto& s : SheetStore::instance().all()) {
        m_sheetIds << s.id;
        names << s.name;
    }
    const auto& ap = Autoplayer::instance();
    const int cur = int(m_sheetIds.indexOf(ap.sheetId()));
    m_sheets->setPlaceholder(ap.hasDraft() ? QStringLiteral("Unsaved: %1").arg(ap.sheetName()) : QStringLiteral("Choose a sheet"));
    m_sheets->setOptions(names, cur >= 0 && !ap.hasDraft() ? names[cur] : QString());
}

void AutoplayerPage::refreshProfiles() {
    const auto& prefs = Preferences::instance();
    m_profileIds.clear();
    QStringList names;
    for (const auto& p : prefs.profiles()) {
        m_profileIds << p.id;
        names << p.name;
    }
    const PlaybackProfile active = prefs.activeProfile();
    m_profile->setOptions(names, active.name);
    m_profileNote->setText(QStringLiteral("Keys held %1 ms · struck %2. Timing between and inside notes is Note Configuration's.")
                               .arg(active.holdMs)
                               .arg(active.repeat == 1 ? QStringLiteral("once") : QStringLiteral("%1 times").arg(active.repeat)));
}

void AutoplayerPage::refreshTargets() {
    const auto& prefs = Preferences::instance();
    m_targetExes.clear();
    m_targetTitles.clear();
    QStringList labels;
    QString current;
    for (const WindowInfo& w : Windows::list()) {
        if (m_targetExes.contains(w.exe, Qt::CaseInsensitive)) continue; // one entry per program
        const QString label = QStringLiteral("%1 — %2").arg(w.title.left(40), w.exe);
        m_targetExes << w.exe;
        m_targetTitles << w.title;
        labels << label;
        if (w.exe.compare(prefs.targetExe(), Qt::CaseInsensitive) == 0) current = label;
    }
    // Keep the saved target selectable even when it isn't running right now.
    if (current.isEmpty() && !prefs.targetExe().isEmpty()) {
        current = QStringLiteral("%1 — %2 (not running)").arg(prefs.targetTitle().left(40), prefs.targetExe());
        m_targetExes.prepend(prefs.targetExe());
        m_targetTitles.prepend(prefs.targetTitle());
        labels.prepend(current);
    }
    m_target->setOptions(labels, current);
}

// A MIDI file becomes a sheet in the library (the import dialog shows the tracks, options and
// the result first), then loads here — asking first if that would end a session or drop edits.
void AutoplayerPage::importMidi(const QString& chosen) {
    if (m_editing) { notifyInfo("Press Done or Cancel in the editor first"); return; }
    QString path = chosen;
    if (path.isEmpty())
        path = QFileDialog::getOpenFileName(window(), "Import MIDI", QStandardPaths::writableLocation(QStandardPaths::DownloadLocation),
                                            "MIDI files (*.mid *.midi)");
    if (path.isEmpty()) return;
    MidiImportDialog dlg(path, window());
    if (!dlg.loaded()) {
        notifyError(QStringLiteral("%1: %2").arg(QFileInfo(path).fileName(), dlg.error()));
        return;
    }
    const QString id = runMidiImport ? runMidiImport(dlg) : (dlg.exec() == QDialog::Accepted ? dlg.importedId() : QString());
    if (id.isEmpty()) return;
    const SheetEntry* e = SheetStore::instance().find(id);
    if (!e) return;
    const QString name = e->name;
    if (!Library::loadIntoAutoplayer(id, this, false)) {
        notifyInfo(QStringLiteral("“%1” was added to your library; the sheet here stays as it was").arg(name));
        return;
    }
    const bool timed = Autoplayer::instance().hasSourceTiming();
    toast(timed && !Autoplayer::instance().automatic() ? QStringLiteral("“%1” imported — Automatic playback follows the file's timing").arg(name)
                                                       : QStringLiteral("“%1” imported and ready").arg(name), "sound");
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
    // After the drop has finished: the MIDI import opens a dialog of its own.
    QTimer::singleShot(0, this, [this, paths] { importDropped(paths); });
}

void AutoplayerPage::refresh() {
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
    m_stayPaused->setVisible(ap.paused() && ap.interrupted() && prefs.autoResume());
    if (m_autoResume->isChecked() != prefs.autoResume()) m_autoResume->setCheckedSilently(prefs.autoResume());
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
        : QStringLiteral("Off: Start plays at once — no countdown, no start delay, no Schedule. Tick to turn scheduling on."));
    m_schedule->setVisible(!ap.inSession() && !m_editing && ap.schedulingAllowed());
    m_schedule->setText(ap.scheduled() ? QStringLiteral("Starts in %1").arg(clockText(ap.scheduledIn())) : QStringLiteral("Schedule"));
    const QString pauseName = prefs.keyNames(Preferences::Action::Pause);
    m_holdRow->setVisible(!ap.natural());
    m_holdToRun->setText(holdToPlayText());
    m_holdToRun->setChecked(prefs.holdToPlay(ap.mode()));
    m_holdToRun->setToolTip(pauseName.isEmpty()
        ? QStringLiteral("Play while the pause key is held — bind one in Settings › Keyboard Shortcuts first")
        : ap.automatic()
            ? QStringLiteral("On: Automatic plays only while %1 is held — letting go stops the notes at once, holding it again carries on").arg(pauseName)
            : QStringLiteral("On: hold %1 and the notes play on in their own time, stopping the moment you let go; %2 still plays one note "
                             "at a time").arg(pauseName, keys));
    m_pressMode->setIndex(prefs.instantPress() ? 1 : 0, false);
    if (m_speed->value() != prefs.speedPercent()) { const QSignalBlocker b(m_speed); m_speed->setValue(prefs.speedPercent()); }
    m_speedReset->setVisible(prefs.speedPercent() != 100);
    {
        const double base = ap.writtenBpm();
        const bool tempo = ap.automatic() && base > 0;
        m_tempoRow->setVisible(tempo);
        if (tempo) {
            const QSignalBlocker b(m_bpm);
            m_bpm->setRange(std::max(1, int(std::ceil(base * Preferences::kSpeedMin / 100.0))), int(base * Preferences::kSpeedMax / 100.0));
            m_bpm->setValue(ap.bpm());
        }
    }
    m_playMode->setIndex(modeIndex(ap.mode()), false);
    m_naturalSettings->setVisible(ap.natural());
    m_skip->setVisible(ap.natural() && !m_editing);
    m_skip->setEnabled(ap.active() && prefs.naturalMode().allowSkip && ap.position() < ap.total());
    m_skip->setToolTip(!prefs.naturalMode().allowSkip ? QStringLiteral("Skipping is off — turn it on in Note Configuration › Natural")
                       : QStringLiteral("Pass over the note you're on; it's marked skipped  (%1)").arg(keys));
    header()->subtitle()->setText(ap.automatic() ? QStringLiteral("Press Start and shhh plays the whole sheet in your piano game, timed by the Automatic Configuration.")
                                  : ap.natural() ? QStringLiteral("Press Start, then play the sheet yourself in your piano game: shhh follows along and marks every note.")
                                                 : QStringLiteral("Start, then press the trigger key in your piano game to play the sheet note by note."));
    const int last = ap.lastPosition();
    m_resume->setVisible(ap.state() == Autoplayer::State::Stopped && ap.position() == 0 && last > 0);
    m_resume->setText(QStringLiteral("Resume at note %1").arg(last + 1));
    m_resume->setToolTip("Continue where your last session of this sheet stopped");
    m_timingMode->setIndex(prefs.originalTiming() ? 1 : 0, false);
    m_anyKeys->setCheckedSilently(prefs.anyKeys().enabled);
    m_anyKeysRow->setVisible(ap.mode() == Autoplayer::Mode::Manual);
    m_humanizerNote->setText(ap.natural()
        ? QStringLiteral("Natural: you play, shhh follows. Wrong notes, skipping and Note Assist (%1) are set in Note Configuration › Natural.")
              .arg(prefs.naturalMode().assist.enabled ? QStringLiteral("on") : QStringLiteral("off"))
        : prefs.originalTiming()
        ? QStringLiteral("Original timing: the sheet as written, no Note Configuration (the playback profile still sets key hold).")
        : QStringLiteral("%1 Configuration: %2").arg(ap.automatic() ? "Automatic" : "Manual",
              ap.automatic() ? HumanizerStore::instance().automatic().name : HumanizerStore::instance().manual().name));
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
    m_sheets->setEnabled(!ap.inSession() && !m_editing);
    m_sheets->setToolTip(ap.inSession() ? QStringLiteral("Stop the autoplayer to switch sheets")
                         : m_editing ? QStringLiteral("Press Done first") : QString());

    // Sheet
    const auto& sheet = ap.sheet();
    m_sheetName->setText(ap.sheetName().isEmpty() ? QStringLiteral("No sheet loaded") : ap.sheetName());
    m_sheetName->setToolTip(ap.sheetName());   // the whole name, however long
    QString meta;
    if (ap.sheetName().isEmpty() && ap.text().isEmpty()) meta = "Choose a sheet, or press Edit sheet to paste one.";
    else if (sheet.errorCount())
        meta = QStringLiteral("%1 notation error%2 — press Edit sheet to fix").arg(sheet.errorCount()).arg(sheet.errorCount() == 1 ? "" : "s");
    else {
        meta = QStringLiteral("%1 notes · %2 keys").arg(ap.total()).arg(sheet.noteCount);
        // How long it plays: the same estimate as the sheet's details in Sheets.
        const qint64 est = ap.estimateMs(ap.hasDraft() ? QString() : ap.sheetId());
        const qint64 shown = est >= 0 ? est : ap.plan().totalMs;
        if (shown > 0) meta += QStringLiteral(" · about %1 to play").arg(Autoplayer::formatEstimate(shown));
    }
    QStringList pitch;
    if (prefs.octave()) pitch << QStringLiteral("octave %1%2").arg(prefs.octave() > 0 ? "+" : "").arg(prefs.octave());
    if (prefs.transpose()) pitch << QStringLiteral("transposed %1%2").arg(prefs.transpose() > 0 ? "+" : "").arg(prefs.transpose());
    if (!pitch.isEmpty()) meta += QStringLiteral(" · ") + pitch.join(QStringLiteral(", "));
    if (ap.hasDraft()) meta += QStringLiteral(" · edited here, not saved to your library");
    m_sheetMeta->setText(meta);

    // Position, time and loop
    const int total = ap.total();
    const bool finished = ap.state() == Autoplayer::State::Finished;
    const int pos = finished ? total : ap.position();
    m_timeline->sync();
    m_position->setText(!total ? QStringLiteral("—")
                        : finished ? QStringLiteral("All %1 notes played").arg(total)
                        : pos == 0 ? QStringLiteral("Next: note 1 of %1").arg(total)
                                   : QStringLiteral("Next: note %1 of %2 · %3% played").arg(pos + 1).arg(total).arg(qRound(100.0 * pos / total)));
    QStringList timing;
    if (ap.inSession()) timing << QStringLiteral("%1 listening").arg(PlaybackHistory::formatDuration(ap.elapsedMs()));
    if (const PlaybackSession* last = PlaybackHistory::instance().lastCompletedFor(ap.sheetId()))
        timing << QStringLiteral("last full play %1").arg(PlaybackHistory::formatDuration(last->activeMs));
    m_elapsed->setText(timing.join(QStringLiteral(" · ")));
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
    m_loopLabel->setText(hasLoop ? QStringLiteral("Loop: notes %1–%2%3").arg(ap.loopFirst() + 1).arg(ap.loopLast() + 1)
                                       .arg(ap.loopEnabled() ? QString() : QStringLiteral(" (off)"))
                                 : QString());

    // Hint
    const QString where = windowMode ? (prefs.targetExe().isEmpty() ? QString() : prefs.targetExe()) : QStringLiteral("your piano game");
    const QString pauseKey = prefs.keyNames(Preferences::Action::Pause);
    if (ap.scheduled()) {
        m_hint->setText(QStringLiteral("Playback starts by itself in %1 — switch to %2. Press Cancel to call it off, or Start now (Schedule menu).")
                            .arg(clockText(ap.scheduledIn()), where.isEmpty() ? QStringLiteral("the target window") : where));
    } else if (ap.automatic() && prefs.holdToRun()) {
        // Hold to play: the pause key is held while notes play.
        const QString target = where.isEmpty() ? QStringLiteral("the target window") : where;
        const QString key = pauseKey.isEmpty() ? QStringLiteral("the pause key (bind it in Settings › Keyboard Shortcuts)") : pauseKey;
        switch (ap.state()) {
        case Autoplayer::State::Active:
            m_hint->setText(ap.armed() ? QStringLiteral("Ready. Switch to %1 and hold %2 — notes play only while it's held.").arg(target, key)
                                       : QStringLiteral("Playing while %1 is held — let go to stop at once. %2 ends playback.").arg(key, keys));
            break;
        case Autoplayer::State::Paused:
            m_hint->setText(QStringLiteral("Stopped at note %1. Hold %2 to carry on from there.").arg(ap.position() + 1).arg(key));
            break;
        case Autoplayer::State::Finished:
            m_hint->setText(QStringLiteral("Played to the end. Press Start to play it again, or click a note to start from there."));
            break;
        case Autoplayer::State::Stopped:
            m_hint->setText(m_editing ? QStringLiteral("Press Done to play your edits.")
                                      : QStringLiteral("Press Start, switch to %1, then hold %2: shhh plays while it's held, and stops when you let go.")
                                            .arg(target, key));
            break;
        }
    } else if (ap.automatic()) {
        const int countdown = prefs.autoScheduling() ? prefs.autoCountdownSec() : 0;
        switch (ap.state()) {
        case Autoplayer::State::Active:
            if (ap.armed()) {
                m_hint->setText(QStringLiteral("Ready. Switch to %1 and press %2 — playback begins at once. %3 stops.")
                                    .arg(where.isEmpty() ? QStringLiteral("the target window") : where, pauseKey, keys));
                break;
            }
            m_hint->setText(ap.countdown() > 0 ? QStringLiteral("Switch to %1 now — playback starts in %2 s.").arg(where.isEmpty() ? QStringLiteral("the target window") : where).arg(ap.countdown())
                                               : QStringLiteral("Playing every note into %1. %2 pauses, %3 stops; click a note to jump to it.")
                                        .arg(where, pauseKey, keys));
            break;
        case Autoplayer::State::Paused:
            m_hint->setText(QStringLiteral("Paused at note %1. Press Resume or %2 to carry on.").arg(ap.position() + 1).arg(pauseKey));
            break;
        case Autoplayer::State::Finished:
            m_hint->setText(QStringLiteral("Played to the end. Press Start to play it again, or click a note to start from there."));
            break;
        case Autoplayer::State::Stopped:
            m_hint->setText(m_editing ? QStringLiteral("Press Done to play your edits.")
                            : prefs.pauseKeyStarts()
                            ? QStringLiteral("Press Start, switch to %1, then press %2: shhh plays the whole sheet from that moment.")
                                  .arg(where.isEmpty() ? QStringLiteral("the target window") : where, pauseKey)
                            : QStringLiteral("Press Start, then switch to %1%2. shhh plays the whole sheet; no keys needed.")
                                  .arg(where.isEmpty() ? QStringLiteral("the target window") : where)
                                  .arg(countdown ? QStringLiteral(" during the %1 s countdown").arg(countdown) : QString()));
            break;
        }
    } else if (ap.natural()) {
        const NaturalMode& nm = prefs.naturalMode();
        switch (ap.state()) {
        case Autoplayer::State::Active:
            m_hint->setText(QStringLiteral("Play the sheet in %1 — shhh never plays it for you. %2%3Click a note to move your place.")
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
            m_hint->setText(m_editing ? QStringLiteral("Press Done to play your edits.")
                            : QStringLiteral("Press Start, then play the sheet yourself in %1. Your keys reach the game as they are; shhh marks "
                                             "each note right or wrong and keeps your place.")
                                  .arg(where.isEmpty() ? QStringLiteral("the target window") : where));
            break;
        }
    } else switch (ap.state()) {
    case Autoplayer::State::Active: {
        // Hold to play (Manual): what the pause key does now, said with the rest.
        const QString holdPart = !prefs.manualHoldToPlay() || pauseKey.isEmpty() ? QString()
            : ap.holdPlaying() ? QStringLiteral(" Playing on while %1 is held — let go to stop.").arg(pauseKey)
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
        m_hint->setText(m_editing ? QStringLiteral("Press Done to play your edits.")
                        : where.isEmpty() ? QStringLiteral("Choose a target window, then press Start.")
                                          : (windowMode ? QStringLiteral("Notes go only to %1, while it's focused. Click a note to start from it.").arg(where)
                                                        : QStringLiteral("Then switch to your piano game. Each press plays the next note; click a note to start from it.")));
        break;
    }

    // Targeting
    m_mode->setIndex(windowMode ? 1 : 0, false);
    m_targetBox->setVisible(windowMode);
    m_targetNote->setText(!windowMode
        ? QStringLiteral("System-wide: the trigger works in any app, and notes go to whichever window is focused (never to shhh).")
        : prefs.targetExe().isEmpty()
            ? QStringLiteral("Notes are only sent to this window, and only while it's focused.")
        : prefs.backgroundTarget()
            ? QStringLiteral("Automatic: notes keep going to %1 when it isn't in front, as window messages — some games ignore "
                             "those. Manual and Natural play only while it's focused.").arg(prefs.targetExe())
            : QStringLiteral("Notes go to %1 only while it's the focused window.").arg(prefs.targetExe()));
    if (m_background && m_background->isChecked() != prefs.backgroundTarget()) m_background->setCheckedSilently(prefs.backgroundTarget());

    // Pitch
    if (m_transpose->value() != prefs.transpose()) m_transpose->setValue(prefs.transpose());
    if (m_octave->value() != prefs.octave()) m_octave->setValue(prefs.octave());
    m_pitchNote->setText(ap.droppedNotes()
        ? QStringLiteral("%1 key%2 fall outside the 61-key range and are skipped (Settings › Playback can keep them in range).")
              .arg(ap.droppedNotes()).arg(ap.droppedNotes() == 1 ? "" : "s")
        : ap.foldedNotes()
        ? QStringLiteral("%1 key%2 past the 61-key range move by octaves into it, so no note is skipped.")
              .arg(ap.foldedNotes()).arg(ap.foldedNotes() == 1 ? "" : "s")
        : QStringLiteral("Both apply from the next note played."));
    QStringList keyTips;
    auto tip = [&](Preferences::Action a, const QString& what) {
        if (!prefs.keys(a).isEmpty()) keyTips << QStringLiteral("%1 %2").arg(prefs.keyNames(a, QStringLiteral("/")), what);
    };
    tip(Preferences::Action::Restart, QStringLiteral("starts over"));
    if (ap.natural() && prefs.naturalMode().allowSkip) tip(Preferences::Action::Trigger, QStringLiteral("skips a note"));
    if (ap.mode() == Autoplayer::Mode::Manual)
        tip(Preferences::Action::Repeat, prefs.keyRepeater().enabled && prefs.keyRepeater().bracket ? QStringLiteral("repeats the last note while held")
                                                                                                     : QStringLiteral("strikes the last note again"));
    tip(Preferences::Action::Previous, prefs.previousPlays() && !ap.natural() ? QStringLiteral("plays the note before") : QStringLiteral("goes back one note"));
    tip(Preferences::Action::Pause, prefs.holdToPlay(ap.mode()) ? QStringLiteral("plays while held") : QStringLiteral("pauses"));
    m_restartNote->setText(keyTips.isEmpty() ? QStringLiteral("Bind keys in Settings to restart, go back or pause from your game.")
                                             : keyTips.join(QStringLiteral(" · ")) + QStringLiteral("."));

    const int cur = int(m_sheetIds.indexOf(ap.sheetId()));
    if ((cur >= 0 && !ap.hasDraft() && m_sheets->currentIndex() != cur) || (ap.hasDraft() && m_sheets->currentIndex() >= 0))
        refreshSheets();
    refreshHeard();
}

// Natural and any keys: what shhh heard last, and (Natural) how the sheet is going so far.
void AutoplayerPage::refreshHeard() {
    const auto& ap = Autoplayer::instance();
    const NaturalMode& nm = Preferences::instance().naturalMode();
    const bool listening = ap.natural() || ap.anyKeysActive();
    const auto& st = ap.naturalStats();
    const bool any = st.correct + st.wrong + st.assisted + st.skipped > 0;
    const bool tried = any || st.mistakes > 0;
    m_naturalStats->setVisible(ap.natural() && tried);
    // Mistakes: every wrong attempt (a note you then got right too); wrong notes are among them.
    if (ap.natural() && tried)
        m_naturalStats->setText(QStringLiteral("%1 right · %2 mistake%3%4%5").arg(st.correct).arg(st.mistakes).arg(st.mistakes == 1 ? "" : "s")
                                    .arg(st.assisted ? QStringLiteral(" · %1 assisted").arg(st.assisted) : QString())
                                    .arg(st.skipped ? QStringLiteral(" · %1 skipped").arg(st.skipped) : QString()));
    const Autoplayer::Heard& h = ap.lastHeard();
    const bool show = listening && (ap.natural() ? nm.showInput : true) && ap.inSession();
    m_heard->setVisible(show);
    if (!show) return;
    const Palette& t = Theme::p();
    auto colored = [](const QColor& c, const QString& text) {
        return QStringLiteral("<span style=\"color:%1\">%2</span>").arg(c.name(), text.toHtmlEscaped());
    };
    auto keysText = [](const QString& k) { return QStringLiteral("<b>%1</b>").arg(k.toHtmlEscaped()); };
    QString text;
    switch (h.kind) {
    case Autoplayer::Heard::None:
        text = ap.natural() ? QStringLiteral("Play note %1 — the keys you press show here").arg(std::min(ap.position() + 1, std::max(1, ap.total())))
                            : QStringLiteral("Press any keys — they show here");
        break;
    case Autoplayer::Heard::Played:
        text = QStringLiteral("Heard %1 → played %2").arg(keysText(h.pressed), keysText(h.expected));
        break;
    case Autoplayer::Heard::Ignored:
        text = ap.natural()   // Ignore wrong notes: kept from the game, not counted
            ? QStringLiteral("You played %1 — %2").arg(keysText(h.pressed), colored(t.text3, QStringLiteral("ignored, not played; the note is %1").arg(h.expected)))
            : colored(t.warning, QStringLiteral("Heard %1 key%2 — %3 needs more pressed together").arg(h.count).arg(h.count == 1 ? "" : "s").arg(h.expected));
        break;
    case Autoplayer::Heard::Correct:
        text = h.assisted.isEmpty()
            ? QStringLiteral("You played %1 — %2").arg(keysText(h.pressed), colored(t.success, QStringLiteral("right")))
            : QStringLiteral("You played %1 — %2 %3").arg(keysText(h.pressed), colored(t.success, QStringLiteral("right;")),
                                                          colored(t.info, QStringLiteral("Note Assist played %1 in its place").arg(h.assisted)));
        break;
    case Autoplayer::Heard::Partial:
        text = QStringLiteral("You played %1 — %2").arg(keysText(h.pressed), colored(t.warning, QStringLiteral("part of %1, play the rest").arg(h.expected)));
        if (!h.assisted.isEmpty())
            text += QStringLiteral(" · ") + colored(t.info, QStringLiteral("%1 played in the sheet's case").arg(h.assisted));
        break;
    case Autoplayer::Heard::Wrong:
        text = QStringLiteral("You played %1 — %2").arg(keysText(h.pressed), colored(t.danger, QStringLiteral("the note is %1").arg(h.expected)));
        break;
    case Autoplayer::Heard::Assisted:
        text = QStringLiteral("You played %1 — %2").arg(keysText(h.pressed),
                                                       colored(t.info, h.caseForced ? QStringLiteral("the sheet's case played: %1").arg(h.assisted)
                                                                                    : QStringLiteral("Note Assist played %1").arg(h.assisted)));
        break;
    case Autoplayer::Heard::Ahead:
        text = QStringLiteral("You played %1 — %2").arg(keysText(h.pressed), colored(t.success, QStringLiteral("ahead: right, the notes before it missed")));
        break;
    case Autoplayer::Heard::Skipped:
        text = QStringLiteral("Skipped %1").arg(keysText(h.expected));
        break;
    }
    m_heard->setText(text);
}

// Shown again — another page left, or the window back from the tray: what playback did
// meanwhile shows at once.
void AutoplayerPage::showEvent(QShowEvent* e) {
    Page::showEvent(e);
    if (!m_stale) return;
    m_stale = false;
    refresh();
}
