#include "Tray.h"
#include "UpdateDialog.h"
#include "core/update/Updater.h"
#include "ui/Pacer.h"
#include "TopBar.h"
#include "core/Autoplayer.h"
#include "core/Preferences.h"
#include "core/Bus.h"
#include "core/Paths.h"
#include "ui/viewer/FloatingViewer.h"
#include "core/SheetStore.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"

#include <QHBoxLayout>
#include <algorithm>
#include <QPainter>
#include <QSystemTrayIcon>

namespace {
constexpr int kWidth = 192, kIconX = 8, kTextX = 32;

QIcon trayIcon(bool listening) {
    QPixmap pm = Logo::appIcon(64);
    if (listening) {
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(QColor(0x0F, 0x10, 0x12), 5));
        p.setBrush(QColor(0x7D, 0xD3, 0xA0));
        p.drawEllipse(QPointF(50, 50), 10, 10);
    }
    return QIcon(pm);
}

QString statusLine() {
    const auto& ap = Autoplayer::instance();
    const auto& prefs = Preferences::instance();
    if (ap.scheduled())
        return QStringLiteral("Starts in %1:%2 · %3").arg(ap.scheduledIn() / 60).arg(ap.scheduledIn() % 60, 2, 10, QLatin1Char('0'))
            .arg(ap.sheetName().isEmpty() ? QStringLiteral("no sheet loaded") : ap.sheetName());
    if (ap.active() && ap.natural())
        return QStringLiteral("Following you · note %1 of %2").arg(std::min(ap.position() + 1, ap.total())).arg(ap.total());
    if (ap.active())
        return QStringLiteral("Listening · note %1 of %2 · press %3").arg(ap.position()).arg(ap.total())
            .arg(prefs.keyNames(Preferences::Action::Trigger));
    const QString sheet = ap.sheetName().isEmpty() ? QStringLiteral("no sheet loaded") : ap.sheetName();
    if (ap.paused()) return QStringLiteral("Paused · note %1 of %2 · %3").arg(ap.position() + 1).arg(ap.total()).arg(sheet);
    return (ap.state() == Autoplayer::State::Finished ? QStringLiteral("Finished · ") : QStringLiteral("Stopped · ")) + sheet;
}

class ExitRow : public Interactive {
public:
    ExitRow() {
        setFixedHeight(std::max(QFontMetrics(uiFont(13)).height(), 16) + 9);
        setMinimumWidth(kTextX + QFontMetrics(uiFont(13)).horizontalAdvance("Exit shhh") + 12);
        setAccessibleName("Exit shhh");
        setText("Exit shhh");
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        begin(p);
        const Palette& t = Theme::p();
        const QRectF r = QRectF(rect());
        roundRect(p, r, Corner::MenuRow, withAlpha(t.danger, 0.16 * m_hover));
        Icons::draw(p, "power", t.danger, kIconX, r.center().y() - 8, 16, 1.8);
        p.setFont(uiFont(13));
        p.setPen(t.danger);
        p.drawText(r.adjusted(kTextX, -1, 0, 0), Qt::AlignVCenter | Qt::AlignLeft, text());
    }
};

QWidget* header() {
    auto* w = new QWidget;
    auto* h = new QHBoxLayout(w);
    h->setContentsMargins(kIconX - 3, 4, 8, 4);
    h->setSpacing(kTextX - kIconX - 22 + 3);
    h->addWidget(new LogoMark(22), 0, Qt::AlignVCenter);
    auto* text = new QVBoxLayout;
    text->setSpacing(0);
    text->addWidget(makeLabel("shhh", 13, QFont::DemiBold, "1", false, true));
    auto* status = new ElidedLabel;
    status->setFont(uiFont(11));
    status->setProperty("tone", "3");
    status->setElideMode(Qt::ElideRight);
    status->setFullText(statusLine());
    status->setFixedHeight(QFontMetrics(status->font()).height());
    text->addWidget(status);
    h->addLayout(text, 1);
    return w;
}
}

Tray::Tray(QObject* parent) : QObject(parent) {
    m_icon = new QSystemTrayIcon(trayIcon(false), this);
    m_menu = new Menu;
    m_menu->setMinimumWidth(kWidth);
    m_icon->setContextMenu(m_menu);
    connect(m_menu, &QMenu::aboutToShow, this, &Tray::rebuildMenu);
    connect(m_icon, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason r) {
        if (r == QSystemTrayIcon::Trigger || r == QSystemTrayIcon::DoubleClick) emit openWindow();
    });
    auto& ap = Autoplayer::instance();
    connect(&ap, &Autoplayer::stateChanged, this, &Tray::refreshIcon);
    Pacer::onNotes(this, [this] { refreshIcon(); }, 500);
    connect(&ap, &Autoplayer::sheetChanged, this, &Tray::refreshIcon);
    connect(&ap, &Autoplayer::scheduleChanged, this, &Tray::refreshIcon);
    refreshIcon();
    rebuildMenu();
}

Tray::~Tray() {
    m_icon->setContextMenu(nullptr);
    delete m_menu;
}

bool Tray::available() const { return QSystemTrayIcon::isSystemTrayAvailable(); }
void Tray::show() { m_icon->show(); }
void Tray::hide() { m_icon->hide(); }
bool Tray::visible() const { return m_icon->isVisible(); }
void Tray::notify(const QString& title, const QString& message) {
    m_icon->showMessage(title, message, trayIcon(m_listening), 4000);
}

void Tray::refreshIcon() {
    const bool listening = Autoplayer::instance().active();
    if (listening != m_listening) {
        m_listening = listening;
        m_icon->setIcon(trayIcon(listening));
    }
    m_icon->setToolTip(QStringLiteral("shhh: ") + statusLine());
}

void Tray::rebuildMenu() {
    auto& ap = Autoplayer::instance();
    m_menu->clear();
    if (m_sheetMenu) m_sheetMenu->deleteLater();
    m_menu->addWidget(header());
    m_menu->addSeparator();
    m_menu->add("Open shhh", "arrow-up-right", {}, [this] { emit openWindow(); });
    {
        const bool compact = Paths::settings().value(QStringLiteral("window/compact"), false).toBool();
        m_menu->add(compact ? "Full window" : "Compact window", compact ? "expand" : "compact", {}, [this, compact] {
            emit openWindow();
            emit Bus::instance().setCompactWindow(!compact);
        });
    }
    if (const Updater& u = Updater::instance(); u.state() != Updater::State::None)
        m_menu->add(QStringLiteral("Update to shhh %1").arg(u.release().version), "download", {}, [] { UpdateDialog::showFor(nullptr); });
    m_menu->addSeparator();

    const QString keys = Preferences::instance().keyNames(Preferences::Action::Trigger, QStringLiteral(" / "));
    if (ap.inSession()) {
        if (ap.active()) m_menu->add("Pause", "pause", {}, [] { Autoplayer::instance().pause(); });
        else m_menu->add("Resume listening", "play", {}, [this] {
            QString err;
            if (!Autoplayer::instance().resume(&err)) notify("shhh", err);
        });
        m_menu->add("Stop listening", "stop", {}, [] { Autoplayer::instance().stop(); });
        m_menu->add("Back to first note", "undo", {}, [] { Autoplayer::instance().restart(); });
    } else if (ap.scheduled()) {
        m_menu->add("Start now", "play", {}, [this] {
            QString err;
            if (!Autoplayer::instance().startNow(&err)) notify("shhh", err);
        });
        m_menu->add("Cancel scheduled start", "x", {}, [] { Autoplayer::instance().cancelSchedule(); });
    } else {
        m_menu->add("Start listening", "play", keys, [this] {
            QString err;
            if (!Autoplayer::instance().start(&err)) notify("shhh", err);
        });
    }
    auto* sheets = new Menu(m_menu);
    m_sheetMenu = sheets;
    sheets->setTitle("Sheet");
    sheets->setIcon(Icons::icon("sheets", Theme::p().text2, 16));
    const auto& all = SheetStore::instance().all();
    if (all.isEmpty()) {
        sheets->addAction("No sheets yet")->setEnabled(false);
    } else {
        for (int i = 0; i < std::min<qsizetype>(all.size(), 12); ++i) {
            const QString id = all[i].id;
            sheets->add(all[i].name, id == ap.sheetId() && !ap.hasDraft() ? "check" : QString(), {},
                        [id] {
                            if (Autoplayer::instance().hasDraft()) return;
                            Autoplayer::instance().loadSheet(id);
                        }, false, true);
        }
    }
    sheets->menuAction()->setEnabled(!ap.inSession() && !ap.hasDraft() && !all.isEmpty());
    m_menu->addMenu(sheets);
    m_menu->add("Autoplayer", "play", {}, [this] { emit openPage("autoplayer"); });
    auto* modes = new Menu(m_menu);
    modes->setTitle(QStringLiteral("Playback: %1").arg(Preferences::modeName(ap.mode())));
    modes->setIcon(Icons::icon(ap.automatic() ? "play" : ap.natural() ? "piano" : "keyboard", Theme::p().text2, 16));
    for (const auto m : {Autoplayer::Mode::Manual, Autoplayer::Mode::Automatic, Autoplayer::Mode::Natural})
        modes->add(Preferences::modeName(m), ap.mode() == m ? "check" : QString(), {}, [m] { Autoplayer::instance().setMode(m); });
    m_menu->addMenu(modes);
    const bool floatingOpen = !VisualViewers::all().isEmpty();
    m_menu->add(floatingOpen ? "Close floating viewer" : "Floating viewer", "eye", {}, [floatingOpen] {
        if (floatingOpen) emit Bus::instance().closeFloatingViewer();
        else emit Bus::instance().openFloatingViewer();
    });
    if (FloatingSettings::load().clickThrough)
        m_menu->add("Let the viewer take clicks", "cursor", {}, [] {
            FloatingSettings f = FloatingSettings::load();
            f.clickThrough = false;
            f.save();
            emit Bus::instance().floatingSettingsChanged();
        });
    m_menu->addSeparator();

    m_menu->add("Dashboard", "dashboard", {}, [this] { emit openPage("dashboard"); });
    m_menu->add("Sheets", "sheets", {}, [this] { emit openPage("sheets"); });
    m_menu->add("Settings", "gear", {}, [this] { emit openPage("settings"); });
    m_menu->addSeparator();
    auto* exitRow = new ExitRow;
    connect(exitRow, &QAbstractButton::clicked, this, [this] {
        m_menu->close();
        emit exitRequested();
    });
    m_menu->addWidget(exitRow);
    m_menu->settleIcons();
}
