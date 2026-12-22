#include "Splash.h"
#include "core/library/SheetLibrary.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

#include <QEventLoop>
#include <QGuiApplication>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QScreen>
#include <QVariantAnimation>
#include <cmath>
#include <memory>

namespace {
const QColor kCardTop(0x12, 0x13, 0x16), kCardBottom(0x0A, 0x0A, 0x0C), kBorder(0x22, 0x24, 0x29);
const QColor kInk(0xF5, 0xF5, 0xF6), kMuted(0x8E, 0x91, 0x98), kFaint(0x4D, 0x50, 0x58);
constexpr int kMargin = 28;
constexpr double kCardW = 420, kCardH = 300;
constexpr qint64 kIntroMs = 1400;

double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
double easeInOutCubic(double t) { t = clamp01(t); return t < 0.5 ? 4 * t * t * t : 1 - std::pow(-2 * t + 2, 3) / 2; }
double easeOutCubic(double t) { t = clamp01(t); return 1 - std::pow(1 - t, 3); }
double easeOutBack(double t) {
    t = clamp01(t);
    const double c1 = 1.70158, c3 = c1 + 1;
    return 1 + c3 * std::pow(t - 1, 3) + c1 * std::pow(t - 1, 2);
}
}

SplashWindow::SplashWindow() {
    setWindowFlags(Qt::SplashScreen | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_DeleteOnClose, false);
    setFixedSize(int(kCardW) + 2 * kMargin, int(kCardH) + 2 * kMargin);
    setWindowTitle("shhh");
    setWindowIcon(QIcon(Logo::appIcon(256)));
    m_motion = Theme::motion();
    if (QScreen* s = QGuiApplication::primaryScreen()) move(s->availableGeometry().center() - rect().center());
    m_frame.setInterval(16);
    connect(&m_frame, &QTimer::timeout, this, qOverload<>(&QWidget::update));
    m_clock.start();
    m_frame.start();
}

void SplashWindow::setStatus(const QString& status) {
    if (status == m_status) return;
    m_previous = m_status;
    m_status = status;
    m_statusAt = m_clock.elapsed();
    update();
}

void SplashWindow::wait(int ms) {
    if (ms <= 0) return;
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

void SplashWindow::setProgress(const QString& stage, int done, int total) {
    if (stage != m_stage) m_filled = 0;
    m_stage = stage;
    m_done = done;
    m_total = total;
    update();
}

bool SplashWindow::waitForLibrary(int answerMs, int quietMs) {
    auto& lib = SheetLibrary::instance();
    setStatus(QStringLiteral("Loading the Sheet Library"));
    auto read = std::make_shared<bool>(false);
    lib.loadAsync([read] { *read = true; });
    while (!*read && isVisible()) wait(20);
    if (!lib.loaded()) return false;
    if (!lib.needsFirstRead()) return true;
    if (!lib.busy() && !lib.refresh()) return false;
    setStatus(QStringLiteral("Getting the Sheet Library. The first time takes a few minutes"));
    QString stage;
    int done = 0;
    bool answered = false;
    QElapsedTimer quiet;
    quiet.start();
    while (lib.busy() && isVisible() && quiet.elapsed() < (answered ? quietMs : answerMs)) {
        const SheetLibrary::Progress p = lib.progress();
        if (p.stage != stage || p.done != done) {
            answered |= p.done > 0;
            stage = p.stage;
            done = p.done;
            quiet.restart();
        }
        setProgress(p.stage, p.done, p.total);
        wait(40);
    }
    setProgress({}, 0, 0);
    return !lib.busy() && !lib.needsFirstRead();
}

void SplashWindow::finishInto(QWidget* window) {
    const qint64 intro = m_motion ? kIntroMs : 300;
    wait(int(std::max<qint64>(0, intro - m_clock.elapsed())));
    m_doneAt = m_clock.elapsed();
    wait(m_motion ? 240 : 0);

    window->setWindowOpacity(0.0);
    window->show();
    window->raise();
    window->activateWindow();
    const QPoint start = pos();
    QVariantAnimation fade;
    fade.setDuration(m_motion ? 380 : 1);
    fade.setStartValue(0.0);
    fade.setEndValue(1.0);
    fade.setEasingCurve(QEasingCurve::InOutCubic);
    QObject::connect(&fade, &QVariantAnimation::valueChanged, this, [this, window, start](const QVariant& v) {
        const double t = v.toDouble();
        setWindowOpacity(1.0 - t);
        move(start - QPoint(0, int(std::round(6 * t))));
        window->setWindowOpacity(std::min(1.0, t * 1.15));
    });
    QEventLoop loop;
    QObject::connect(&fade, &QVariantAnimation::finished, &loop, &QEventLoop::quit);
    fade.start();
    loop.exec();
    window->setWindowOpacity(1.0);
    m_frame.stop();
    hide();
}

void SplashWindow::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    const double t = m_motion ? double(m_clock.elapsed()) : 100000.0;
    const QRectF card(kMargin, kMargin, kCardW, kCardH);

    p.setPen(Qt::NoPen);
    for (int i = kMargin; i > 0; i -= 3) {
        p.setBrush(QColor(0, 0, 0, 7));
        p.drawRoundedRect(card.adjusted(-i * 0.6, -i * 0.4, i * 0.6, i * 0.9), 20 + i * 0.5, 20 + i * 0.5);
    }
    QLinearGradient bg(card.topLeft(), card.bottomLeft());
    bg.setColorAt(0, kCardTop);
    bg.setColorAt(1, kCardBottom);
    p.setBrush(bg);
    p.setPen(QPen(kBorder, 1));
    p.drawRoundedRect(card.adjusted(0.5, 0.5, -0.5, -0.5), 20, 20);
    p.save();
    p.setClipRect(QRectF(card.left(), card.top(), card.width(), 10));
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(255, 255, 255, 14), 1));
    p.drawRoundedRect(card.adjusted(0.5, 0.5, -0.5, -0.5), 20, 20);
    p.restore();

    paintSerpent(p, card, t);
    paintWordmark(p, card, t);
    paintStatus(p, card, t);

    QFont small = uiFont(10, QFont::Medium);
    small.setStyleStrategy(QFont::StyleStrategy(QFont::PreferAntialias | QFont::NoSubpixelAntialias));
    p.setFont(small);
    p.setPen(kFaint);
    p.drawText(card.adjusted(0, 0, -16, -12), Qt::AlignRight | Qt::AlignBottom, QStringLiteral("v%1").arg(SHHH_VERSION));
}

void SplashWindow::paintSerpent(QPainter& p, const QRectF& card, double t) {
    const double size = 104;
    const double settle = easeOutCubic((t - 900) / 600);
    const double bob = settle * std::sin(t / 1000.0 * 1.4) * 1.6;
    const QRectF box(card.center().x() - size / 2, card.top() + 34 + bob, size, size);

    const double breath = 0.75 + 0.25 * std::sin(t / 1000.0 * 1.8);
    QRadialGradient halo(box.center(), 118);
    halo.setColorAt(0, QColor(255, 255, 255, int(16 * breath * easeOutCubic(t / 700))));
    halo.setColorAt(1, QColor(255, 255, 255, 0));
    p.setPen(Qt::NoPen);
    p.setBrush(halo);
    p.drawEllipse(box.center(), 118, 118);

    Logo::SerpentPose pose;
    pose.reveal = easeInOutCubic(t / 900);
    pose.head = easeOutBack((t - 800) / 320);
    pose.waveAmp = 0.42 * easeOutCubic((t - 1000) / 600);
    pose.wavePhase = t / 1000.0 * 2 * M_PI * 0.55;
    pose.tongue = 0;
    if (t > 1080) {
        const double local = std::fmod(t - 1080, 2200);
        if (local < 280) pose.tongue = std::sin(M_PI * local / 280);
    }
    Logo::paintAnimated(p, box, kInk, kCardTop, pose);
}

void SplashWindow::paintWordmark(QPainter& p, const QRectF& card, double t) {
    const QString word = QStringLiteral("Shhh");
    const double appear[4] = {360, 420, 760, 1060};
    const double dur = 340;
    QFont f = uiFont(34, QFont::DemiBold, true, 0.5);
    f.setStyleStrategy(QFont::StyleStrategy(QFont::PreferAntialias | QFont::NoSubpixelAntialias));
    p.setFont(f);
    const QFontMetricsF fm(f);
    auto prefix = [&](int n) { return fm.horizontalAdvance(word.left(n)); };
    double width = 0;
    for (int i = 0; i < 4; ++i) {
        const double k = easeOutCubic((t - appear[i]) / dur);
        width += (prefix(i + 1) - prefix(i)) * k;
    }
    const double baseline = card.top() + 196;
    const double x0 = card.center().x() - width / 2;
    for (int i = 0; i < 4; ++i) {
        const double k = easeOutCubic((t - appear[i]) / dur);
        if (k <= 0) continue;
        QColor c = kInk;
        c.setAlphaF(float(k));
        p.setPen(c);
        p.drawText(QPointF(x0 + prefix(i) - 10 * (1 - k), baseline + 5 * (1 - k)), QString(word[i]));
    }
}

void SplashWindow::paintStatus(QPainter& p, const QRectF& card, double t) {
    const double y = card.top() + 236;
    QFont f = uiFont(12, QFont::Medium);
    f.setStyleStrategy(QFont::StyleStrategy(QFont::PreferAntialias | QFont::NoSubpixelAntialias));
    p.setFont(f);
    const double k = easeOutCubic((t - m_statusAt) / 240);
    auto line = [&](const QString& text, double alpha, double dy) {
        if (text.isEmpty() || alpha <= 0) return;
        QColor c = kMuted;
        c.setAlphaF(float(alpha * easeOutCubic(t / 500)));
        p.setPen(c);
        p.drawText(QRectF(card.left(), y + dy, card.width(), 18), Qt::AlignHCenter | Qt::AlignVCenter, text);
    };
    line(m_previous, 1 - k, -5 * k);
    line(m_status, k, 5 * (1 - k));

    const QRectF track(card.center().x() - 64, y + 30, 128, 2);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0x22, 0x24, 0x29));
    p.drawRoundedRect(track, 1, 1);
    QColor glow = kInk;
    if (m_doneAt >= 0) {
        const double fill = easeOutCubic((t - m_doneAt) / 220);
        glow.setAlphaF(0.75f);
        p.setBrush(glow);
        p.drawRoundedRect(QRectF(track.left(), track.top(), track.width() * std::max(0.25, fill), track.height()), 1, 1);
        return;
    }
    if (m_total > 0) {
        const double target = clamp01(double(m_done) / m_total);
        m_filled = m_motion ? m_filled + (target - m_filled) * 0.12 : target;
        glow.setAlphaF(0.75f);
        p.setBrush(glow);
        if (m_filled > 0.005) p.drawRoundedRect(QRectF(track.left(), track.top(), track.width() * m_filled, track.height()), 1, 1);
        p.setFont(uiFont(11));
        p.setPen(kMuted);
        p.drawText(QRectF(card.left(), track.bottom() + 5, card.width(), 16), Qt::AlignHCenter | Qt::AlignVCenter,
                   QStringLiteral("%1 · %2 of %3").arg(m_stage).arg(m_done).arg(m_total));
        return;
    }
    const double phase = std::fmod(t, 1300) / 1300;
    const double head = easeInOutCubic(phase);
    const double segW = 38;
    const double x = track.left() - segW + (track.width() + segW) * head;
    QLinearGradient g(x, 0, x + segW, 0);
    glow.setAlphaF(0);
    g.setColorAt(0, glow);
    glow.setAlphaF(0.7f);
    g.setColorAt(0.7, glow);
    glow.setAlphaF(0);
    g.setColorAt(1, glow);
    p.save();
    p.setClipRect(track);
    p.setBrush(g);
    p.drawRect(QRectF(x, track.top(), segW, track.height()));
    p.restore();
}
