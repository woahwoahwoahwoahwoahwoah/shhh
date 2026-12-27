#include "TopBar.h"
#include "AboutDialog.h"
#include "ControlPanel.h"
#include "UpdateDialog.h"
#include "core/update/Updater.h"
#include "ui/Glass.h"

#include <QPointer>
#include "ui/AppShortcuts.h"
#include "MainWindow.h"
#include "ui/viewer/FloatingViewer.h"
#include "core/Bus.h"
#include "core/SheetStore.h"
#include "core/WorkspaceStore.h"
#include "ui/library/LibraryWidgets.h"
#include "core/Keys.h"
#include "core/Paths.h"
#include "core/Preferences.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/pages/Pages.h"

#include <QApplication>
#include <QDesktopServices>
#include <QHBoxLayout>
#include <QPainter>
#include <QSignalBlocker>
#include <QUrl>

QString shortcutsText() {
    const AppShortcuts& k = AppShortcuts::instance();
    QStringList parts{QStringLiteral("%1 plays the next note").arg(Preferences::instance().keyNames(Preferences::Action::Trigger))};
    const QList<QPair<const char*, const char*>> shown = {{"palette", "commands"}, {"pages", "pages"}, {"focus", "focus"},
                                                          {"newSheet", "new sheet"}, {"sidebar", "sidebar"}, {"settings", "settings"}};
    for (const auto& [id, what] : shown)
        if (const QString h = k.hint(QString::fromLatin1(id)); !h.isEmpty()) parts << h + QLatin1Char(' ') + QString::fromLatin1(what);
    return parts.join(QStringLiteral(" · "));
}

class PaletteButton : public Interactive {
public:
    PaletteButton() {
        setFixedHeight(34);
        setCursor(Qt::IBeamCursor);
        setAccessibleName("Search or run a command");
        setToolTip("Search pages, sheets, collections, settings and actions  (Ctrl+K)");
        connect(this, &QAbstractButton::clicked, [] { emit Bus::instance().openPalette(); });
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        begin(p);
        const Palette& t = Theme::p();
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        fieldBody(p, r, Corner::Field, this, m_hover);
        drawFocus(p, r, Corner::Field);
        const bool iconOnly = width() < 96;
        Icons::draw(p, "search", mix(t.text3, t.text2, m_hover), iconOnly ? (width() - 16) / 2.0 : 11, (height() - 16) / 2.0, 16);
        if (iconOnly) return;
        const bool keys = width() >= 250;
        p.setFont(uiFont(13));
        p.setPen(t.text3);
        const QRectF words(36, 0, width() - (keys ? 100 : 46), height());
        const QString full = QStringLiteral("Search or run a command…");
        p.drawText(words, Qt::AlignVCenter, QFontMetrics(p.font()).horizontalAdvance(full) <= words.width() ? full : QStringLiteral("Search"));
        if (!keys) return;
        const QFont kf = uiFont(11, QFont::Medium);
        p.setFont(kf);
        const QString k1 = "Ctrl", k2 = "K";
        const int w1 = QFontMetrics(kf).horizontalAdvance(k1) + 12, w2 = QFontMetrics(kf).horizontalAdvance(k2) + 12;
        double x = width() - 8 - w2;
        for (const auto& [k, w] : {std::pair{k2, w2}, std::pair{k1, w1}}) {
            const QRectF cap(x, (height() - 20) / 2.0, w, 20);
            keyCap(p, cap.adjusted(0.5, 0.5, -0.5, -0.5));
            p.setPen(t.text2);
            p.drawText(cap.adjusted(0, 0, 0, -2), Qt::AlignCenter, k);
            x -= w1 + 4;
        }
    }
};

TopBar::TopBar(QWidget* parent) : QWidget(parent) {
    setFixedHeight(52);
    auto* h = new QHBoxLayout(this);
    h->setContentsMargins(18, 0, 14, 0);
    h->setSpacing(6);

    m_left = new QWidget;
    auto* lh = new QHBoxLayout(m_left);
    lh->setContentsMargins(0, 0, 0, 0);
    lh->setSpacing(8);
    lh->addWidget(new LogoMark(26));
    lh->addWidget(makeLabel("shhh", 16, QFont::DemiBold, "1", false, true, -0.2));
    h->addWidget(m_left);
    h->addStretch(1);

    m_recent = new IconButton("clock", "Recent sheets");
    m_recent->setObjectName("recentSheets");
    m_layouts = new IconButton("layout", "Layouts: switch how the window and panels are arranged");
    m_layouts->setObjectName("layoutsMenu");
    m_pin = new IconButton("pin", "Keep shhh on top of other windows");
    m_pin->setObjectName("alwaysOnTop");
    m_pin->setCheckable(true);
    m_pin->setChecked(Preferences::instance().alwaysOnTop());
    m_compact = new IconButton("compact", "Compact window: a small player with just the essentials  (Ctrl+Shift+M)");
    m_compact->setObjectName("compactWindow");
    m_help = new IconButton("help", "Help");
    m_settings = new IconButton("gear", "Settings  (Ctrl+,)");
    m_avatar = new Avatar;
    m_avatar->setObjectName("controlPanelButton");
    m_avatar->setToolTip("Control Panel: now playing, recording, floating viewers, quick actions");
    m_right = new QWidget;
    auto* rh = new QHBoxLayout(m_right);
    rh->setContentsMargins(0, 0, 0, 0);
    rh->setSpacing(4);
    m_update = new UpdateButton;
    rh->addWidget(m_update);
    rh->addSpacing(4);
    rh->addWidget(m_recent);
    rh->addWidget(m_layouts);
    rh->addWidget(m_pin);
    rh->addWidget(m_compact);
    rh->addWidget(m_help);
    rh->addWidget(m_settings);
    rh->addSpacing(6);
    auto* div = new Divider(true);
    div->setFixedHeight(20);
    rh->addWidget(div);
    rh->addSpacing(6);
    rh->addWidget(m_avatar);
    h->addWidget(m_right);

    m_search = new PaletteButton;
    m_search->setParent(this);

    connect(&Updater::instance(), &Updater::changed, this, [this] {
        layout()->activate();
        positionSearch();
    });
    connect(m_help, &QAbstractButton::clicked, this, &TopBar::helpMenu);
    connect(m_recent, &QAbstractButton::clicked, this, &TopBar::recentMenu);
    connect(m_layouts, &QAbstractButton::clicked, this, &TopBar::layoutMenu);
    connect(m_compact, &QAbstractButton::clicked, this, [] { emit Bus::instance().setCompactWindow(true); });
    connect(m_pin, &QAbstractButton::toggled, this, [this](bool on) {
        if (on == Preferences::instance().alwaysOnTop()) return;
        Preferences::instance().setAlwaysOnTop(on);
        toast(on ? "shhh stays on top of other windows" : "shhh no longer stays on top", "pin");
    });
    auto syncPin = [this] {
        const bool on = Preferences::instance().alwaysOnTop();
        if (m_pin->isChecked() != on) { const QSignalBlocker b(m_pin); m_pin->setChecked(on); }
        m_pin->setToolTip(on ? "On top of other windows. Click to stop" : "Keep shhh on top of other windows");
    };
    connect(&Preferences::instance(), &Preferences::changed, this, syncPin);
    syncPin();
    connect(m_settings, &QAbstractButton::clicked, [] { navigateTo("settings"); });
    connect(m_avatar, &QAbstractButton::clicked, this, [this] { openControlPanel(); });
}

void TopBar::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    positionSearch();
}

void TopBar::showEvent(QShowEvent* e) {
    QWidget::showEvent(e);
    layout()->activate();
    positionSearch();
}

void TopBar::positionSearch() {
    m_update->setBrief(width() < 720);
    const int leftEnd = m_left->geometry().right() + 32;
    const int rightStart = m_right->geometry().left() - 32;
    const int room = rightStart - leftEnd + 24;
    const int w = std::clamp(room, 40, 440);
    const int x = std::clamp((width() - w) / 2, leftEnd - 12, std::max(leftEnd - 12, rightStart + 12 - w));
    m_search->setGeometry(x, (height() - m_search->height()) / 2, w, m_search->height());
    m_search->setVisible(room >= 40);
}

void TopBar::recentMenu() {
    QVector<SheetEntry> recent;
    for (const SheetEntry& e : SheetStore::instance().all()) if (e.lastOpened.isValid()) recent << e;
    std::sort(recent.begin(), recent.end(), [](const SheetEntry& a, const SheetEntry& b) { return a.lastOpened > b.lastOpened; });
    Menu m(this);
    auto* head = makeLabel("Recent sheets", 12, QFont::DemiBold, "2");
    head->setContentsMargins(8, 5, 8, 5);
    m.addWidget(head);
    if (recent.isEmpty()) {
        auto* none = makeLabel("Sheets you open show up here.", 12, QFont::Normal, "3");
        none->setContentsMargins(8, 0, 8, 6);
        m.addWidget(none);
    }
    for (int i = 0; i < recent.size() && i < 10; ++i)
        m.add(recent[i].name, recent[i].favorite ? "star-filled" : "sheets", Library::relativeTime(recent[i].lastOpened),
              [this, id = recent[i].id] { Library::loadIntoAutoplayer(id, this); });
    m.addSeparator();
    m.add("All sheets", "sheets", {}, [] { navigateTo("sheets"); });
    m.setMinimumWidth(230);
    m.popupBelow(m_recent, true);
}

void TopBar::layoutMenu() {
    auto* win = qobject_cast<MainWindow*>(window());
    Menu m(this);
    auto* head = makeLabel("Layouts", 12, QFont::DemiBold, "2");
    head->setContentsMargins(8, 5, 8, 5);
    m.addWidget(head);
    const auto& layouts = WorkspaceStore::instance().layouts();
    if (layouts.isEmpty()) {
        auto* none = makeLabel("Arrange the window and panels, then save it here.", 12, QFont::Normal, "3", true);
        none->setContentsMargins(8, 0, 8, 6);
        m.addWidget(none);
    }
    for (const SavedLayout& l : layouts)
        m.add(l.name, "layout", Library::relativeTime(l.saved), [win, name = l.name] { if (win) win->applySavedLayout(name); });
    m.addSeparator();
    m.add("Save current layout…", "plus", {}, [win] { if (win) win->saveLayoutAs(); });
    m.add("Manage layouts", "gear", {}, [] { navigateTo("settings"); emit Bus::instance().revealSetting("workspace"); });
    m.setMinimumWidth(230);
    m.popupBelow(m_layouts, true);
}

void TopBar::helpMenu() {
    Menu m(this);
    m.add("Command palette", "command", AppShortcuts::instance().hint("palette"), [] { emit Bus::instance().openPalette(); });
    m.add("Notation guide", "sheets", {}, [this] { NotationGuideDialog::showFor(this); });
    m.add("Piano key map", "piano", {}, [this] { KeyMapDialog::showFor(this); });
    m.add("Keyboard shortcuts", "keyboard", {}, [] { toast(shortcutsText(), "keyboard"); });
    m.add("Open data folder", "folder", {}, [] { QDesktopServices::openUrl(QUrl::fromLocalFile(Paths::dataDir())); });
    m.addSeparator();
    m.add("How to Use", "help", {}, [this] { AboutDialog::showFor(this, AboutDialog::HowToUse); });
    m.add("What's New", "sparkle", {}, [this] { AboutDialog::showFor(this, AboutDialog::WhatsNew); });
    m.add("About shhh", "info", {}, [this] { AboutDialog::showFor(this, AboutDialog::About); });
    m.popupBelow(m_help, true);
}

ControlPanel* TopBar::openControlPanel() {
    static QPointer<ControlPanel> open;
    if (open && !open->closing()) {
        open->dismiss();
        return nullptr;
    }
    auto* panel = new ControlPanel(m_avatar);
    open = panel;
    panel->popup();
    return panel;
}
