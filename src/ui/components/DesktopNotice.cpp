#include "DesktopNotice.h"
#include "Controls.h"
#include "Feedback.h"
#include "core/Bus.h"
#include "core/Paths.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/viewer/Floaters.h"
#include "ui/Glass.h"

#include <QGuiApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QPropertyAnimation>
#include <QScreen>

namespace {
constexpr int kPad = 14;          // inside the card
constexpr int kMark = 16;         // shhh's mark, as tall as the line beside it
constexpr int kTextLeft = 58;     // the text, right of the icon
constexpr int kTextRight = 34;    // room for the close mark
constexpr int kGap = 10;          // between notifications
constexpr int kMargin = 14;       // from the screen's edges

QFont messageFont() { return uiFont(13, QFont::Medium); }
QFont headFont() { return uiFont(11, QFont::DemiBold); }

QColor toneOf(int kind) {
    const Palette& t = Theme::p();
    return kind == Bus::Success ? t.success : kind == Bus::Warning ? t.warning : kind == Bus::Error ? t.danger : t.accent;
}
} // namespace

// ================================================================ one notice
DesktopNotice::DesktopNotice(int kind, const QString& message, const QString& icon, const QString& title)
    : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus),
      m_kind(kind), m_message(message), m_icon(icon), m_title(title) {
    if (m_icon.isEmpty()) m_icon = kind == Bus::Success ? "check" : kind == Bus::Error ? "x" : "info";
    setObjectName("desktopNotice");
    setProperty("shhhNotice", true);
    setWindowTitle(QStringLiteral("shhh"));
    setAccessibleName(message);
    setAttribute(Qt::WA_ShowWithoutActivating);   // never takes the focus from the game
    setFocusPolicy(Qt::NoFocus);
    setCursor(Qt::PointingHandCursor);
    // Hidden from capture: drawn opaque from the start (Windows can't hide a see-through window).
    const bool hide = !DesktopNotices::instance().streamable() && DesktopNotices::captureHidingSupported();
    setAttribute(Qt::WA_TranslucentBackground, !hide);
    const QFontMetrics fm(messageFont());
    const int textW = kWidth - kTextLeft - kTextRight;
    const int textH = fm.boundingRect(QRect(0, 0, textW, 10000), Qt::TextWordWrap, message).height();
    m_cardHeight = std::max(64, kPad + 16 + 4 + textH + kPad);
    refit();
    // Gone after a while; pointing at it holds it open.
    m_life.setSingleShot(true);
    m_life.setInterval(ToastHost::lifetime(kind) + 2200);
    connect(&m_life, &QTimer::timeout, this, &DesktopNotice::dismiss);
    connect(&Theme::instance(), &Theme::changed, this, qOverload<>(&QWidget::update));
}

QRectF DesktopNotice::card() const {
    const int m = margin();
    return QRectF(rect()).adjusted(m, m, -m, -m);
}

void DesktopNotice::refit() {
    const QSize size(kWidth + 2 * margin(), m_cardHeight + 2 * margin());
    if (this->size() != size) setFixedSize(size);
}

bool DesktopNotice::hiddenFromCapture() const { return CaptureExclusion::isExcluded(const_cast<DesktopNotice*>(this)); }

void DesktopNotice::showEvent(QShowEvent* e) {
    QWidget::showEvent(e);
    QString why;
    if (!DesktopNotices::instance().streamable()) CaptureExclusion::apply(this, true, &why);
    refit();
    if (!m_life.isActive() && !m_hover && !m_dismissing) m_life.start();
}

void DesktopNotice::moveTo(const QPoint& at, bool animate) {
    if (!animate || !Theme::motion() || !isVisible()) {
        if (m_move) m_move->stop();
        move(at);
        return;
    }
    if (!m_move) {
        m_move = new QPropertyAnimation(this, "pos", this);
        m_move->setDuration(180);
        m_move->setEasingCurve(QEasingCurve::OutCubic);
    }
    m_move->stop();
    m_move->setStartValue(pos());
    m_move->setEndValue(at);
    m_move->start();
}

void DesktopNotice::dismiss() {
    if (m_dismissing) return;
    m_dismissing = true;
    m_life.stop();
    auto finish = [this] {
        hide();
        emit gone(this);
        deleteLater();
    };
    if (!Theme::motion() || !isVisible()) { finish(); return; }
    auto* fade = new QPropertyAnimation(this, "windowOpacity", this);
    fade->setDuration(160);
    fade->setStartValue(windowOpacity());
    fade->setEndValue(0.0);
    connect(fade, &QPropertyAnimation::finished, this, finish);
    fade->start(QAbstractAnimation::DeleteWhenStopped);
}

void DesktopNotice::mousePressEvent(QMouseEvent* e) {
    if (e->button() == Qt::LeftButton) dismiss();
}

void DesktopNotice::enterEvent(QEnterEvent* e) {
    m_hover = true;
    if (m_life.isActive()) { m_remaining = m_life.remainingTime(); m_life.stop(); }
    update();
    QWidget::enterEvent(e);
}

void DesktopNotice::leaveEvent(QEvent* e) {
    m_hover = false;
    if (!m_dismissing) m_life.start(int(std::max<qint64>(1500, m_remaining)));
    update();
    QWidget::leaveEvent(e);
}

void DesktopNotice::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    const QRectF body = card();
    const QColor tone = toneOf(m_kind);
    if (testAttribute(Qt::WA_TranslucentBackground)) {
        // A soft shadow, as a window of its own has.
        p.setPen(Qt::NoPen);
        for (int i = kShadow; i > 0; i -= 2) {
            p.setBrush(withAlpha(Qt::black, t.dark ? 0.045 : 0.02));
            p.drawRoundedRect(body.adjusted(-i, -i + 3, i, i + 3), 12 + i, 12 + i);
        }
        Glass::instance().paint(p, this, body.adjusted(0.5, 0.5, -0.5, -0.5), 12, t.menu, mix(t.borderStrong, tone, 0.25), Glass::Layer::Floating);
    } else {
        // Hidden from capture, drawn opaque (Windows 11 rounds its corners and adds the shadow).
        Glass::instance().paint(p, this, body, 0, t.menu, QColor(), Glass::Layer::Floating);
        p.setPen(mix(t.borderStrong, tone, 0.25));
        p.setBrush(Qt::NoBrush);
        p.drawRect(body.adjusted(0.5, 0.5, -0.5, -0.5));
    }
    // The kind: a line of its color down the left edge, and the icon in it.
    p.setPen(Qt::NoPen);
    p.setBrush(tone);
    p.drawRoundedRect(QRectF(body.left() + 5, body.top() + 12, 3, body.height() - 24), 1.5, 1.5);
    const QPointF c(body.left() + 33, body.top() + kPad + 20);
    p.setBrush(withAlpha(tone, 0.16));
    p.drawEllipse(c, 15, 15);
    Icons::draw(p, m_icon, tone, c.x() - 9, c.y() - 9, 18, 1.9);
    // shhh, and what it's about.
    const double x = body.left() + kTextLeft, w = body.width() - kTextLeft - kTextRight;
    // (The mark's ink starts a little inside its box: set so it lines up with the message's left edge,
    // and centered on the line beside it.)
    Logo::draw(p, QRectF(x - 3, body.top() + kPad - 1, kMark, kMark), t.text2);
    p.setFont(headFont());
    p.setPen(t.text3);
    const QString head = m_title.isEmpty() ? QStringLiteral("shhh") : QStringLiteral("shhh · %1").arg(m_title);
    const double textX = x + kMark + 1, textW = w - kMark - 1 - (m_hover ? 12 : 0);
    p.drawText(QRectF(textX, body.top() + kPad - 1, textW, kMark), Qt::AlignLeft | Qt::AlignVCenter,
               QFontMetricsF(headFont()).elidedText(head, Qt::ElideRight, textW));
    p.setFont(messageFont());
    p.setPen(t.text);
    p.drawText(QRectF(x, body.top() + kPad + 20, w, body.height() - kPad - 20 - kPad + 2), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, m_message);
    // Pointed at: the close mark (a click anywhere closes it).
    if (m_hover) Icons::draw(p, "x", t.text2, body.right() - 26, body.top() + 10, 14, 1.8);
}

// ================================================================ all of them
DesktopNotices& DesktopNotices::instance() {
    static DesktopNotices n;
    return n;
}

bool DesktopNotices::enabled() const { return Paths::settings().value("notifications/desktop", true).toBool(); }

void DesktopNotices::setEnabled(bool on) {
    if (on == enabled()) return;
    Paths::settings().setValue("notifications/desktop", on);
    if (!on) closeAll();
    emit changed();
}

bool DesktopNotices::streamable() const { return Paths::settings().value("notifications/streamable", true).toBool(); }

void DesktopNotices::setStreamable(bool on) {
    if (on == streamable()) return;
    Paths::settings().setValue("notifications/streamable", on);
    // Those showing now follow at once (drawn opaque while hidden, so without the shadow's margin).
    for (DesktopNotice* n : shown()) {
        CaptureExclusion::apply(n, !on);
        n->refit();
    }
    relayout(false);
    emit changed();
}

bool DesktopNotices::captureHidingSupported() { return CaptureExclusion::supported(); }

QString DesktopNotices::captureNote() {
    if (!captureHidingSupported()) return CaptureExclusion::unsupportedReason();
    return QStringLiteral("Hidden using Windows' capture exclusion: apps that record or stream through Windows — OBS, Discord, Teams, "
                          "the Snipping Tool, Xbox Game Bar — show what's behind them. A capture card, a camera pointed at the screen "
                          "or a remote desktop session still show them, and so may other tools that capture differently.");
}

QVector<DesktopNotice*> DesktopNotices::shown() const {
    QVector<DesktopNotice*> out;
    for (const auto& n : m_shown) if (n && !n->dismissing()) out << n.data();
    return out;
}

bool DesktopNotices::show(int kind, const QString& message, const QString& icon, const QString& title) {
    if (!enabled() || message.trimmed().isEmpty()) return false;
    // The same message again while it's showing: it isn't stacked twice.
    for (DesktopNotice* n : shown())
        if (n->message() == message && n->kind() == kind) return true;
    auto* n = new DesktopNotice(kind, message, icon, title);
    m_shown << n;
    connect(n, &DesktopNotice::gone, this, [this](DesktopNotice* gone) {
        m_shown.removeAll(gone);
        relayout(true);
    });
    // At most a few at once: the oldest makes way.
    QVector<DesktopNotice*> live = shown();
    while (live.size() > kMaxShown) { live.first()->dismiss(); live.removeFirst(); }
    relayout(true);
    // In from the side, fading in.
    const QPoint at = n->pos();
    if (Theme::motion()) {
        n->setWindowOpacity(0.0);
        n->move(at + QPoint(28, 0));
        n->show();
        auto* fade = new QPropertyAnimation(n, "windowOpacity", n);
        fade->setDuration(200);
        fade->setStartValue(0.0);
        fade->setEndValue(1.0);
        fade->setEasingCurve(QEasingCurve::OutCubic);
        fade->start(QAbstractAnimation::DeleteWhenStopped);
        n->moveTo(at, true);
    } else {
        n->show();
    }
    return true;
}

bool DesktopNotices::route(int kind, const QString& message, const QString& icon) {
    if (!enabled()) return false;
    if (windowInFront && windowInFront()) return false;
    return show(kind, message, icon);
}

// Bottom right of the main screen, above the taskbar: the newest lowest, the older ones above it.
void DesktopNotices::relayout(bool animate) {
    QScreen* screen = QGuiApplication::primaryScreen();
    if (!screen) return;
    const QRect area = screen->availableGeometry();
    int bottom = area.bottom() - kMargin;   // where the lowest card ends
    const QVector<DesktopNotice*> live = shown();
    for (int i = int(live.size()) - 1; i >= 0; --i) {
        DesktopNotice* n = live[i];
        const int m = n->margin();
        const int cardHeight = n->height() - 2 * m;
        const QPoint at(area.right() - kMargin - DesktopNotice::kWidth - m + 1, bottom - cardHeight - m + 1);
        n->moveTo(at, animate && n->isVisible());
        bottom -= cardHeight + kGap;
    }
}

void DesktopNotices::closeAll() {
    for (DesktopNotice* n : shown()) n->dismiss();
}
