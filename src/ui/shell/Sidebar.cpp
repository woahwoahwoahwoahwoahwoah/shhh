#include "Sidebar.h"
#include "core/Bus.h"
#include "core/Autoplayer.h"
#include "core/Keys.h"
#include "core/Preferences.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"

#include <QButtonGroup>
#include <QFontMetrics>
#include <QLinearGradient>
#include <QPainter>
#include <cmath>
#include <QTimer>
#include <QScrollBar>
#include <QScrollArea>
#include <QVBoxLayout>

namespace {
// Labels fade in over the last part of the expansion so text never squashes.
double fade(double t) { return std::clamp((t - 0.45) / 0.55, 0.0, 1.0); }
constexpr double IconX = 11;
} // namespace

// ------------------------------------------------------------------ NavItem
NavItem::NavItem(const QString& key, const QString& text, const QString& icon, bool checkable, QWidget* parent)
    : Interactive(parent), m_key(key), m_icon(icon) {
    setText(text);
    setAccessibleName(text);
    setCheckable(checkable);
    setFixedHeight(32);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void NavItem::setProgress(double t) {
    m_t = t;
    setToolTip(t < 0.5 ? text() : QString());
    update();
}

void NavItem::paintEvent(QPaintEvent*) {
    QPainter p(this);
    begin(p);
    const Palette& th = Theme::p();
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const bool active = isChecked();
    if (m_danger) {
        // Exit: always red, with a faint red edge so it never reads as ordinary navigation.
        roundRect(p, r, 7, withAlpha(th.danger, 0.05 + 0.11 * m_hover), withAlpha(th.danger, 0.22 + 0.25 * m_hover));
        drawFocus(p, r, 7);
        Icons::draw(p, m_icon, th.danger, IconX, (height() - 18) / 2.0, 18, 1.8);
        const double a = fade(m_t);
        if (a > 0) {
            p.setOpacity(a);
            const QFont f = uiFont(13, QFont::DemiBold);
            p.setFont(f);
            p.setPen(th.danger);
            const int avail = std::max(0, width() - 54);
            p.drawText(QRectF(40, 0, avail, height()), Qt::AlignVCenter,
                       QFontMetrics(f).elidedText(text(), Qt::ElideRight, avail));
        }
        return;
    }
    if (active) roundRect(p, r, 7, th.raised, th.dark ? withAlpha(Qt::white, 0.05) : th.border);
    else roundRect(p, r, 7, withAlpha(th.hover, 0.75 * m_hover));
    drawFocus(p, r, 7);
    Icons::draw(p, m_icon, active ? th.accent : mix(th.text3, th.text, m_hover), IconX, (height() - 18) / 2.0, 18);

    const double a = fade(m_t);
    int badgeW = 0;
    if (m_badge && a > 0) {
        const QFont bf = uiFont(11, QFont::DemiBold);
        p.setFont(bf);
        const QString txt = QString::number(m_badge);
        badgeW = QFontMetrics(bf).horizontalAdvance(txt) + 12;
        const QRectF br(width() - badgeW - 8, (height() - 18) / 2.0, badgeW, 18);
        p.setOpacity(a);
        roundRect(p, br, 6, withAlpha(th.accent, 0.12));
        p.setPen(th.accent);
        p.drawText(br, Qt::AlignCenter, txt);
    }
    if (a > 0) {
        p.setOpacity(a);
        const QFont f = uiFont(13, QFont::Medium);
        p.setFont(f);
        p.setPen(active ? th.text : mix(th.text2, th.text, m_hover));
        const int avail = std::max(0, width() - 40 - badgeW - 14);
        const QString shown = QFontMetrics(f).elidedText(text(), Qt::ElideRight, avail);
        p.drawText(QRectF(40, 0, avail, height()), Qt::AlignVCenter, shown);
        // A name too long for the sidebar: whole in the tooltip.
        const QString tip = m_t < 0.5 || shown != text() ? text() : QString();
        if (toolTip() != tip) setToolTip(tip);
    }
    if (m_badge && a < 1) {
        p.setOpacity(1 - a);
        p.setPen(QPen(th.bg, 2));
        p.setBrush(th.accent);
        p.drawEllipse(QRectF(IconX + 13, 6, 7, 7));
    }
}

// --------------------------------------------------------------- StatusChip
StatusChip::StatusChip(QWidget* parent) : Interactive(parent) {
    setFixedHeight(44);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setAccessibleName("Autoplayer status");
    connect(this, &QAbstractButton::clicked, [] { navigateTo("autoplayer"); });
    auto& ap = Autoplayer::instance();
    connect(&ap, &Autoplayer::stateChanged, this, qOverload<>(&QWidget::update));
    connect(&ap, &Autoplayer::progressChanged, this, qOverload<>(&QWidget::update));
    connect(&ap, &Autoplayer::sheetChanged, this, qOverload<>(&QWidget::update));
    connect(&ap, &Autoplayer::scheduleChanged, this, qOverload<>(&QWidget::update));
}

void StatusChip::setProgress(double t) {
    m_t = t;
    setToolTip(t < 0.5 ? (Autoplayer::instance().active() ? "Autoplayer active" : "Autoplayer stopped") : QString());
    update();
}

void StatusChip::paintEvent(QPaintEvent*) {
    QPainter p(this);
    begin(p);
    const Palette& th = Theme::p();
    const auto& ap = Autoplayer::instance();
    const bool active = ap.active();
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    roundRect(p, r, 8, withAlpha(th.hover, 0.75 * m_hover));
    drawFocus(p, r, 8);
    const QRectF tile(6, 8, 28, 28);
    roundRect(p, tile.adjusted(0.5, 0.5, -0.5, -0.5), 8, th.raised, th.borderStrong);
    const QColor dot = active ? th.success : ap.paused() ? th.warning : ap.scheduled() ? th.info : th.text3;
    p.setPen(Qt::NoPen);
    p.setBrush(withAlpha(dot, 0.22));
    p.drawEllipse(tile.center(), 6.5, 6.5);
    p.setBrush(dot);
    p.drawEllipse(tile.center(), 3.5, 3.5);

    const double a = fade(m_t);
    if (a <= 0) return;
    p.setOpacity(a);
    p.setFont(uiFont(13, QFont::DemiBold));
    p.setPen(th.text);
    const QString title = ap.scheduled() ? QStringLiteral("Starts in %1:%2").arg(ap.scheduledIn() / 60).arg(ap.scheduledIn() % 60, 2, 10, QLatin1Char('0'))
                        : active ? (ap.natural() ? QStringLiteral("Following you") : QStringLiteral("Listening"))
                        : ap.paused() ? QStringLiteral("Paused")
                        : ap.state() == Autoplayer::State::Finished ? QStringLiteral("Finished") : QStringLiteral("Stopped");
    p.drawText(QRectF(44, 7, width() - 56, 17), Qt::AlignVCenter, title);
    p.setFont(uiFont(11));
    p.setPen(th.text3);
    const auto& prefs = Preferences::instance();
    const QString where = prefs.targetMode() == Preferences::TargetMode::Window ? prefs.targetExe() : QStringLiteral("system-wide");
    const QString sub = ap.inSession() ? QStringLiteral("Note %1 of %2 · %3").arg(std::min(ap.position() + 1, ap.total())).arg(ap.total()).arg(where)
                               : (ap.sheetName().isEmpty() ? QStringLiteral("No sheet loaded") : ap.sheetName());
    p.drawText(QRectF(44, 23, width() - 56, 15), Qt::AlignVCenter,
               QFontMetrics(p.font()).elidedText(sub, Qt::ElideRight, width() - 56));
}

// ----------------------------------------------------------- SidebarHeading
SidebarHeading::SidebarHeading(const QString& text, bool first, QWidget* parent) : QWidget(parent), m_text(text.toUpper()) {
    setAccessibleName(text);
    // Room above a group (less above the first), so each reads as the start of a section.
    setFixedHeight(first ? 24 : 34);
}

// A section title: small, tracked capitals set apart from the items below by weight and tone,
// with a fine rule running on from it that fades out toward the edge. Collapsed, a short dash.
void SidebarHeading::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& th = Theme::p();
    const double a = fade(m_t);
    constexpr double kLeft = 12, kBottom = 7;
    if (a > 0) {
        p.setOpacity(a);
        const QFont f = uiFont(10, QFont::Bold, false, 1.5);
        p.setFont(f);
        const QFontMetricsF fm(f);
        const QRectF textBox(kLeft, 0, width() - kLeft - 8, height() - kBottom);
        p.setPen(mix(th.text3, th.text2, 0.3));
        p.drawText(textBox, Qt::AlignLeft | Qt::AlignBottom, m_text);
        // The rule: from just after the title to near the edge, on the capitals' middle.
        const double x0 = kLeft + fm.horizontalAdvance(m_text) + 10, x1 = width() - 12;
        if (x1 - x0 > 12) {
            const double y = height() - kBottom - fm.descent() - fm.capHeight() / 2.0;
            QLinearGradient rule(x0, 0, x1, 0);
            rule.setColorAt(0, withAlpha(th.borderStrong, 0.9));
            rule.setColorAt(1, withAlpha(th.borderStrong, 0.0));
            p.fillRect(QRectF(x0, std::round(y), x1 - x0, 1), rule);
        }
    }
    if (a < 1) {
        p.setOpacity(1 - a);
        p.fillRect(QRectF(13, height() - kBottom - 4, 14, 1), th.borderStrong);
    }
}

// ------------------------------------------------------------------ Sidebar
Sidebar::Sidebar(QWidget* parent) : QWidget(parent) {
    setFixedWidth(Expanded);
    m_tween = new Tween(this, [this](double w) { applyWidth(w); }, 240);
    m_group = new QButtonGroup(this);
    m_group->setExclusive(true);

    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(12, 10, 12, 12);
    v->setSpacing(2);
    m_status = new StatusChip;
    v->addWidget(m_status);
    v->addSpacing(6);
    // Dashboard and the app's own controls (bottom) stay put; the categorized pages between
    // them scroll when the window is short. A hairline separates each fixed group.
    v->addWidget(addNav("dashboard", "Dashboard", "dashboard"));
    v->addSpacing(6);
    v->addWidget(new Divider(false, 4));
    v->addSpacing(2);
    m_scroll = new QScrollArea;
    m_scroll->setObjectName("sidebarPages");
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_scroll->viewport()->setAutoFillBackground(false);
    m_scroll->setStyleSheet(QStringLiteral("QScrollArea { background: transparent; } QScrollBar:vertical { width: 4px; }"));
    auto* pages = new QWidget;
    pages->setAutoFillBackground(false);
    auto* pv = new QVBoxLayout(pages);
    pv->setContentsMargins(0, 0, 0, 0);
    pv->setSpacing(2);
    pv->addWidget(addHeading("Play"));
    pv->addWidget(addNav("autoplayer", "Autoplayer", "play"));
    pv->addWidget(addNav("viewer", "Visual Viewer", "eye"));
    pv->addWidget(addNav("piano", "Piano Visualizer", "piano"));
    pv->addWidget(addNav("humanizer", "Note Configuration", "settings"));
    pv->addWidget(addHeading("Library"));
    pv->addWidget(addNav("library", "Sheet Library", "grid"));
    pv->addWidget(addNav("sheets", "Sheets", "sheets"));
    pv->addWidget(addNav("collections", "Collections", "layers"));
    pv->addWidget(addHeading("Transcribe"));
    pv->addWidget(addNav("midi", "MIDI Importer", "sound"));
    pv->addWidget(addNav("transcribe", "PDF Transcriber", "transcribe"));
    pv->addWidget(addNav("audio", "Audio Reader", "waveform"));
    pv->addWidget(addNav("video", "Synthesia Video Reader", "film"));
    pv->addWidget(addHeading("Insights"));
    pv->addWidget(addNav("history", "Playback History", "history"));
    pv->addWidget(addNav("statistics", "Statistics", "chart"));
    pv->addStretch(1);
    m_scroll->setWidget(pages);
    v->addWidget(m_scroll, 1);
    connect(m_scroll->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] { placeIndicator(false); });
    v->addSpacing(2);
    v->addWidget(new Divider(false, 4));
    v->addSpacing(6);
    v->addWidget(addNav("settings", "Settings", "gear"));
    m_toggle = new NavItem("collapse", "Collapse sidebar", "sidebar", false);
    connect(m_toggle, &QAbstractButton::clicked, this, [this] { setCollapsed(!m_collapsed); });
    m_allItems << m_toggle;
    v->addWidget(m_toggle);

    // Exit: set apart at the very bottom — the one control that ends shhh entirely.
    v->addSpacing(8);
    v->addWidget(new Divider(false, 4));
    v->addSpacing(8);
    m_exit = new NavItem("exit", "Exit shhh", "power", false);
    m_exit->setDanger(true);
    connect(m_exit, &QAbstractButton::clicked, this, [] { emit Bus::instance().requestExit(); });
    m_allItems << m_exit;
    v->addWidget(m_exit);

    m_indicator = new QWidget(this);
    m_indicator->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_indicator->setFixedSize(3, 16);
    m_indicator->hide();
    m_indicatorTween = new Tween(this, [this](double y) {
        m_indicatorY = y;
        m_indicator->move(m_indicator->x(), qRound(y));
    }, 200);
    auto paintBar = [this] {
        QPalette pal = m_indicator->palette();
        pal.setColor(QPalette::Window, Theme::p().accent);
        m_indicator->setPalette(pal);
        m_indicator->setAutoFillBackground(true);
    };
    paintBar();
    connect(&Theme::instance(), &Theme::changed, this, paintBar);

    connect(&Bus::instance(), &Bus::badge, this, [this](const QString& k, int n) {
        if (auto* it = m_items.value(k)) it->setBadge(n);
    });
    connect(&Bus::instance(), &Bus::requestSidebarCollapsed, this, [this](bool c) { setCollapsed(c); });
}

SidebarHeading* Sidebar::addHeading(const QString& text) {
    auto* h = new SidebarHeading(text, m_headings.isEmpty());
    m_headings << h;
    return h;
}

void Sidebar::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    placeIndicator(false);
}

void Sidebar::placeIndicator(bool animate) {
    NavItem* it = m_items.value(m_active);
    if (!it || !it->isVisible()) { m_indicator->hide(); return; }
    // A page scrolled out of the list has no bar beside it.
    if (m_scroll->isAncestorOf(it)) {
        const QPoint inView = it->mapTo(m_scroll->viewport(), QPoint(0, 0));
        if (inView.y() + it->height() / 2 < 0 || inView.y() + it->height() / 2 > m_scroll->viewport()->height()) { m_indicator->hide(); return; }
    }
    const QPoint at = it->mapTo(this, QPoint(0, 0));
    const double y = at.y() + (it->height() - m_indicator->height()) / 2.0;
    m_indicator->move(at.x() - 7, m_indicator->y());
    m_indicator->show();
    m_indicator->raise();
    if (animate && m_indicatorY >= 0) m_indicatorTween->to(m_indicatorY, y);
    else {
        m_indicatorTween->to(y, y, 0);   // settles any glide still running
        m_indicatorY = y;
        m_indicator->move(at.x() - 7, qRound(y));
    }
}

NavItem* Sidebar::addNav(const QString& key, const QString& text, const QString& icon) {
    auto* item = new NavItem(key, text, icon);
    connect(item, &QAbstractButton::clicked, this, [this, key] { emit navigated(key); });
    m_group->addButton(item);
    m_items.insert(key, item);
    m_allItems << item;
    return item;
}

void Sidebar::setActive(const QString& key) {
    if (auto* it = m_items.value(key)) it->setChecked(true);
    const bool animate = !m_active.isEmpty() && isVisible();
    m_active = key;
    if (auto* it = m_items.value(key); it && m_scroll->isAncestorOf(it)) m_scroll->ensureWidgetVisible(it, 0, 8);
    // Laid out first, so the bar lands on the item's final position.
    QTimer::singleShot(0, this, [this, animate] { placeIndicator(animate); });
}

void Sidebar::setCollapsed(bool collapsed, bool animate) {
    if (collapsed == m_collapsed) return;
    m_collapsed = collapsed;
    m_toggle->setText(collapsed ? "Expand sidebar" : "Collapse sidebar");
    m_tween->to(width(), collapsed ? Collapsed : Expanded, animate ? -1 : 0);
    emit Bus::instance().sidebarCollapsed(collapsed);
}

void Sidebar::applyWidth(double w) {
    setFixedWidth(qRound(w));
    const double t = (w - Collapsed) / double(Expanded - Collapsed);
    for (auto* it : m_allItems) it->setProgress(t);
    m_status->setProgress(t);
    for (auto* h : m_headings) h->setProgress(t);
}
