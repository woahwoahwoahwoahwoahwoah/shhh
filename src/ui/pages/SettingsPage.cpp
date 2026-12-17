#include "Pages.h"
#include "ProfilePicker.h"
#include "GlassSection.h"
#include "ui/recording/RecordingDialogs.h"
#include "core/Recorder.h"
#include "ui/Glass.h"

#include <QKeySequenceEdit>
#include "core/PlaybackHistory.h"
#include "ui/viewer/Floaters.h"
#include "core/Autoplayer.h"
#include "core/Backups.h"
#include "core/Configurations.h"
#include "core/WorkspaceStore.h"
#include "ui/shell/MainWindow.h"
#include "ui/AppShortcuts.h"
#include "ui/SheetEditor.h"
#include "core/Bus.h"
#include "ui/components/DesktopNotice.h"
#include "core/Extensions.h"
#include "core/Keys.h"
#include "core/Paths.h"
#include "core/Preferences.h"
#include "core/Presets.h"
#include <QSignalBlocker>
#include "core/Humanizer.h"
#include "core/SheetStore.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/library/LibraryWidgets.h"
#include "ui/viewer/FloatingViewer.h"
#include "ui/components/ColorPicker.h"
#include "ui/viewer/ViewerStyle.h"

#include <QCoreApplication>
#include <QDialog>
#include <QGraphicsOpacityEffect>
#include <QPainter>
#include <QScrollArea>
#include <QScrollBar>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QPointer>
#include <QSettings>
#include <QSpinBox>
#include <QTimer>
#include <QUrl>

namespace {
// Per-user startup entry (HKCU\...\Run): the documented, non-elevated way to start with Windows.
const char* kRunKey = "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run";

bool startupEnabled() {
    QSettings run(kRunKey, QSettings::NativeFormat);
    return run.contains("shhh");
}

void setStartup(bool on) {
    QSettings run(kRunKey, QSettings::NativeFormat);
    if (on) run.setValue("shhh", QStringLiteral("\"%1\"").arg(QDir::toNativeSeparators(QCoreApplication::applicationFilePath())));
    else run.remove("shhh");
}

// One of shhh's own shortcuts: record new keys, put the default back or remove it. A clash or
// a combination that can't work is refused, and the reason stays under it until the next change.
class ShortcutEditor : public QWidget {
public:
    explicit ShortcutEditor(const QString& id) : m_id(id) {
        setFixedWidth(220);
        auto* v = new QVBoxLayout(this);
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(4);
        auto* row = new QHBoxLayout;
        row->setSpacing(6);
        m_rec = new KeyRecorder(true);
        m_rec->setCombos(true);
        m_rec->setFixedWidth(140);
        m_rec->setObjectName(QStringLiteral("shortcut:") + id);
        m_rec->setToolTip("Click, then press the new keys (Backspace removes it, Esc cancels)");
        row->addWidget(m_rec);
        m_reset = new IconButton("undo", "Back to the default", 32, 16);
        row->addWidget(m_reset);
        m_remove = new IconButton("x", "Remove this shortcut", 32, 16);
        row->addWidget(m_remove);
        row->addStretch();
        v->addLayout(row);
        m_error = makeLabel({}, 12, QFont::Normal, "2", true);
        m_error->setObjectName(QStringLiteral("shortcutError:") + id);
        m_error->hide();
        v->addWidget(m_error);
        auto& keys = AppShortcuts::instance();
        connect(m_rec, &KeyRecorder::recordedKeys, this, [this](const QKeySequence& k) {
            report(AppShortcuts::instance().set(m_id, k));
        });
        connect(m_rec, &KeyRecorder::cleared, this, [this] { report(AppShortcuts::instance().set(m_id, {}), true); });
        connect(m_remove, &QAbstractButton::clicked, this, [this] { report(AppShortcuts::instance().set(m_id, {}), true); });
        connect(m_reset, &QAbstractButton::clicked, this, [this] { report(AppShortcuts::instance().reset(m_id)); });
        connect(&keys, &AppShortcuts::changed, this, [this](const QString& which) { if (which.isEmpty() || which == m_id) refresh(); });
        refresh();
    }

private:
    void report(const QString& err, bool removed = false) {
        const AppShortcuts::Def* d = AppShortcuts::find(m_id);
        m_error->setText(err);
        m_error->setVisible(!err.isEmpty());
        if (!err.isEmpty()) { toast(err, "info"); return; }
        const QString now = AppShortcuts::instance().caps(m_id).replace(QLatin1Char(' '), QLatin1Char('+'));
        toast(removed || now.isEmpty() ? QStringLiteral("“%1” has no shortcut now").arg(d->title)
                                       : QStringLiteral("“%1” is now %2").arg(d->title, now), "keyboard");
    }
    void refresh() {
        const AppShortcuts& keys = AppShortcuts::instance();
        const AppShortcuts::Def* d = AppShortcuts::find(m_id);
        const QString caps = keys.caps(m_id);
        m_rec->setKeyName(caps.isEmpty() ? QStringLiteral("None") : caps);
        m_reset->setEnabled(!keys.isDefault(m_id));
        m_remove->setEnabled(!d->required && !keys.get(m_id).isEmpty());
        m_remove->setToolTip(d->required ? QStringLiteral("This one always has a shortcut — change it instead") : QStringLiteral("Remove this shortcut"));
    }
    QString m_id;
    KeyRecorder* m_rec;
    IconButton* m_reset;
    IconButton* m_remove;
    QLabel* m_error;
};

// Every key bound to one action: change or remove each, or add another.
class BindingEditor : public QWidget {
public:
    explicit BindingEditor(Preferences::Action action) : m_action(action) {
        setFixedWidth(220);
        m_layout = new QVBoxLayout(this);
        m_layout->setContentsMargins(0, 0, 0, 0);
        m_layout->setSpacing(6);
        // Rebuild only when this action's keys actually changed (other settings change often).
        connect(&Preferences::instance(), &Preferences::changed, this, [this] {
            if (!m_adding && Preferences::instance().keys(m_action) != m_shown) rebuild();
        });
        rebuild();
    }

private:
    void report(const QString& err, const QString& ok) { toast(err.isEmpty() ? ok : err, err.isEmpty() ? "keyboard" : "info"); }

    void rebuild() {
        while (QLayoutItem* it = m_layout->takeAt(0)) {
            if (it->widget()) it->widget()->deleteLater();
            else if (it->layout()) {
                while (QLayoutItem* sub = it->layout()->takeAt(0)) { if (sub->widget()) sub->widget()->deleteLater(); delete sub; }
            }
            delete it;
        }
        auto& prefs = Preferences::instance();
        const QList<quint32> keys = prefs.keys(m_action);
        m_shown = keys;
        const QString what = Preferences::actionName(m_action);
        for (int i = 0; i < keys.size(); ++i) {
            auto* row = new QHBoxLayout;
            row->setSpacing(6);
            auto* rec = new KeyRecorder(false);
            rec->setKeyName(Keys::name(keys[i]));
            rec->setFixedWidth(176);
            rec->setToolTip("Click, then press a new key");
            connect(rec, &KeyRecorder::recorded, this, [this, i, what](quint32 vk) {
                report(Preferences::instance().replaceKey(m_action, i, vk), QStringLiteral("%1 key set to %2").arg(what, Keys::name(vk)));
            });
            row->addWidget(rec);
            auto* remove = new IconButton("x", QStringLiteral("Remove %1").arg(Keys::name(keys[i])), 32, 16);
            const bool last = m_action == Preferences::Action::Trigger && keys.size() == 1;
            remove->setEnabled(!last);
            if (last) remove->setToolTip("Playback needs at least one trigger key");
            connect(remove, &QAbstractButton::clicked, this, [this, i, what, name = Keys::name(keys[i])] {
                report(Preferences::instance().removeKey(m_action, i), QStringLiteral("Removed %1 from %2").arg(name, what));
            });
            row->addWidget(remove);
            m_layout->addLayout(row);
        }
        if (keys.isEmpty()) m_layout->addWidget(makeLabel("No keys bound", 12, QFont::Normal, "3"));
        auto* add = new Button("Add bind", "plus", Button::Ghost, true);
        add->setToolTip(QStringLiteral("Bind another key to %1").arg(what));
        if (keys.size() >= Preferences::kMaxKeys) {
            // At the limit: say so instead of offering another slot.
            add->setEnabled(false);
            add->setToolTip(QStringLiteral("%1 can have up to %2 keys").arg(what).arg(Preferences::kMaxKeys));
            m_layout->addWidget(makeLabel(QStringLiteral("Maximum of %1 keys reached").arg(Preferences::kMaxKeys),
                                          12, QFont::Normal, "3"), 0, Qt::AlignLeft);
        }
        connect(add, &QAbstractButton::clicked, this, [this, add, what] {
            // A fresh recorder in place of the button; a cancelled recording leaves things as they were.
            m_adding = true;
            add->hide();
            auto* rec = new KeyRecorder(false);
            rec->setFixedWidth(176);
            m_layout->addWidget(rec, 0, Qt::AlignLeft);
            QPointer<KeyRecorder> guard(rec);
            connect(rec, &KeyRecorder::recorded, this, [this, what](quint32 vk) {
                m_adding = false;
                const QString err = Preferences::instance().addKey(m_action, vk);
                report(err, QStringLiteral("Added %1 as a %2 key").arg(Keys::name(vk), what));
                if (!err.isEmpty()) QTimer::singleShot(0, this, [this] { rebuild(); });
            });
            connect(rec, &KeyRecorder::cancelled, this, [this] {
                m_adding = false;
                QTimer::singleShot(0, this, [this] { rebuild(); });
            });
            rec->startRecording();
        });
        m_layout->addWidget(add, 0, Qt::AlignLeft);
    }

    Preferences::Action m_action;
    QVBoxLayout* m_layout;
    QList<quint32> m_shown;
    bool m_adding = false;
};


QSpinBox* spin(int min, int max, int value, const QString& suffix) {
    auto* s = new QSpinBox;
    s->setRange(min, max);
    s->setValue(value);
    s->setSuffix(suffix);
    s->setButtonSymbols(QAbstractSpinBox::NoButtons);
    s->setFixedWidth(96);
    s->setAlignment(Qt::AlignRight);
    return s;
}

QString profileSummary(const PlaybackProfile& p) { return ProfilePicker::summary(p); }

QString formatBytes(qint64 b) {
    if (b < 1024) return QStringLiteral("%1 B").arg(b);
    if (b < 1024 * 1024) return QStringLiteral("%1 KB").arg(b / 1024);
    return QStringLiteral("%1 MB").arg(double(b) / (1024 * 1024), 0, 'f', 1);
}

// One category of settings: a header (icon, title, what's in it) over its groups.
class SettingsCategory : public QWidget {
public:
    SettingsCategory(const QString& key, const QString& title, const QString& icon, const QString& text) {
        setObjectName("category-" + key);
        auto* v = new QVBoxLayout(this);
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(20);
        auto* head = new QHBoxLayout;
        head->setSpacing(14);
        head->addWidget(new IconTile(icon, 40, 20), 0, Qt::AlignVCenter);
        auto* titles = new QVBoxLayout;
        titles->setSpacing(2);
        titles->addWidget(makeLabel(title, 19, QFont::DemiBold, "1", false, true, -0.3));
        titles->addWidget(makeLabel(text, 12, QFont::Normal, "3", true));
        head->addLayout(titles, 1);
        v->addLayout(head);
        m_box = new QVBoxLayout;
        m_box->setContentsMargins(0, 0, 0, 0);
        m_box->setSpacing(24);
        v->addLayout(m_box);
    }
    QVBoxLayout* box() const { return m_box; }
private:
    QVBoxLayout* m_box;
};

// A place in the Settings navigator: icon and name, the current one raised with an accent bar.
class NavRow : public Interactive {
public:
    NavRow(const QString& title, const QString& icon, const QString& tip) : m_icon(icon), m_tip(tip) {
        setText(title);
        setAccessibleName(title);
        setToolTip(tip);
        setCheckable(true);
        setAutoExclusive(true);
        setFixedHeight(36);
        setCursor(Qt::PointingHandCursor);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    // Just its icon, in a narrow window: the name is in the tooltip then.
    void setCompact(bool on) {
        m_compact = on;
        setToolTip(on ? QStringLiteral("%1 — %2").arg(text(), m_tip) : m_tip);
        update();
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        begin(p);
        const Palette& t = Theme::p();
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const bool on = isChecked();
        if (on) roundRect(p, r, 8, controlFill(t.raised, this), t.dark ? withAlpha(Qt::white, 0.05) : t.border);
        else roundRect(p, r, 8, withAlpha(t.hover, 0.75 * m_hover));
        if (on) {
            p.setPen(Qt::NoPen);
            p.setBrush(t.accent);
            p.drawRoundedRect(QRectF(0, 10, 3, height() - 20), 1.5, 1.5);
        }
        drawFocus(p, r, 8);
        Icons::draw(p, m_icon, on ? t.accent : mix(t.text3, t.text, m_hover), 12, (height() - 17) / 2.0, 17);
        if (m_compact) return;
        p.setFont(uiFont(13, on ? QFont::DemiBold : QFont::Medium));
        p.setPen(on ? t.text : mix(t.text2, t.text, m_hover));
        p.drawText(QRectF(40, 0, width() - 48, height()), Qt::AlignVCenter,
                   QFontMetrics(p.font()).elidedText(text(), Qt::ElideRight, width() - 48));
    }
private:
    QString m_icon, m_tip;
    bool m_compact = false;
};

// The navigator: every category in a card that stays in view while the page scrolls.
class SettingsNav : public QFrame {
public:
    explicit SettingsNav(QWidget* parent) : QFrame(parent) {
        auto* v = new QVBoxLayout(this);
        v->setContentsMargins(8, 8, 8, 10);
        v->setSpacing(2);
        // The header lines up with the rows below it: its icon over theirs, its title over their names.
        auto* head = new QWidget;
        head->setObjectName("settingsNavigatorHeader");
        auto* hh = new QHBoxLayout(head);
        hh->setContentsMargins(12, 6, 8, 8);
        hh->setSpacing(11);
        hh->addWidget(new IconView("gear", 17, "2"), 0, Qt::AlignVCenter);
        m_titles = new QWidget;
        auto* titles = new QVBoxLayout(m_titles);
        titles->setContentsMargins(0, 0, 0, 0);
        titles->setSpacing(0);
        titles->addWidget(makeLabel("Settings", 14, QFont::DemiBold, "1", false, true, -0.2));
        titles->addWidget(makeLabel("Pick a category", 11, QFont::Normal, "3"));
        hh->addWidget(m_titles, 1);
        v->addWidget(head);
        v->addWidget(new Divider(false, 4));
        v->addSpacing(6);
        m_box = v;
    }
    void add(NavRow* w) { m_box->addWidget(w); m_rows << w; }
    // Icons only: how wide the column is then (the icons keep their place, with as much beside them on
    // the right), and with the names.
    static constexpr int kWide = 214, kCompact = 57;
    void setCompact(bool on) {
        m_titles->setVisible(!on);
        for (NavRow* r : m_rows) r->setCompact(on);
    }
    // A hairline between groups of categories, inset like the rows.
    void addDivider() {
        m_box->addSpacing(5);
        auto* line = new Divider(false, 12);
        line->setObjectName("settingsNavDivider");
        m_box->addWidget(line);
        m_box->addSpacing(5);
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        Glass::instance().paint(p, this, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 12, t.panel, t.border, Glass::Layer::Card);
    }
private:
    QVBoxLayout* m_box;
    QWidget* m_titles;
    QVector<NavRow*> m_rows;
};

QWidget* group(const QString& title, QWidget** cardBody = nullptr, QMargins padding = QMargins(20, 16, 20, 16)) {
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(12);
    v->addWidget(new SectionLabel(title));
    auto* card = new Card(padding, false, 0);
    v->addWidget(card);
    if (cardBody) *cardBody = card;
    return w;
}
} // namespace

SettingsPage::SettingsPage() : Page("settings", "Settings", "Everything shhh does, by category — themes included. Changes save as you make them.", 1160) {
    auto& prefs = Preferences::instance();
    m_rebuildSoon.setSingleShot(true);
    m_rebuildSoon.setInterval(0);
    connect(&m_rebuildSoon, &QTimer::timeout, this, [this] { rebuildLayouts(); rebuildSheetConfig(); });

    // ------------------------------------------------------------ categories
    struct Cat { const char* key; const char* title; const char* icon; const char* text; };
    static const Cat cats[] = {
        {"application", "Application", "gear", "Windows and the tray, backups, extensions and about."},
        {"playhistory", "History", "history", "Whether your playing sessions are recorded, and how long they're kept."},
        {"workspace", "Workspace", "layout", "Where shhh opens, bringing back the last session, and window layouts."},
        {"configs", "Configurations", "layers", "Presets and their categories, and settings per sheet."},
        {"shortcuts", "Keyboard Shortcuts", "keyboard", "The keys that play, restart, repeat and pause playback — and shhh's own shortcuts."},
        {"appearance", "Themes & Appearance", "appearance", "Pick or make a theme, glass and a background picture, the colors notes are drawn in, and motion."},
        {"playback", "Playback", "play", "How keys are pressed (playback profiles), looping the sheet and the start delay."},
        {"repeater", "Key Repeater", "repeat", "What holding a key down does in Manual playback."},
        {"humanizer", "Note Configuration", "settings", "How much of Note Configuration is shown, playing the original timing, and where to tune it."},
        {"viewer", "Visual Viewer", "eye", "How the notes look, and the floating viewer that stays over your game."},
        {"editing", "Sheet Editing", "pen", "Saving while you edit, and exporting sheets."},
    };
    // The navigator on the left (it rides along as the page scrolls); one category at a time on the right.
    auto* frame = new QWidget;
    auto* fh = new QHBoxLayout(frame);
    fh->setContentsMargins(0, 0, 0, 0);
    fh->setSpacing(28);
    m_navFrame = fh;
    m_navSlot = new QWidget;
    m_navSlot->setObjectName("settingsNavigator");
    m_navSlot->setFixedWidth(SettingsNav::kWide);
    m_navSlot->installEventFilter(this);
    auto* nav = new SettingsNav(m_navSlot);
    m_nav = nav;
    for (const Cat& c : cats) {
        const QString key = QString::fromLatin1(c.key);
        // Three groups: the app and what it keeps · its look · playing.
        if (key == QLatin1String("appearance") || key == QLatin1String("playback")) nav->addDivider();
        auto* row = new NavRow(QString::fromUtf8(c.title), QString::fromLatin1(c.icon), QString::fromUtf8(c.text));
        row->setObjectName("settingsCategory-" + key);
        connect(row, &QAbstractButton::clicked, this, [this, key] { showCategory(key); });
        m_chips.insert(key, row);
        nav->add(row);
    }
    nav->adjustSize();
    // The navigator floats in its slot rather than sitting in a layout, so the slot is made at
    // least as tall as it: beside a short category the column would otherwise cut it off.
    m_navSlot->setMinimumHeight(nav->sizeHint().height() + 16);
    fh->addWidget(m_navSlot);
    m_categoryHost = new QWidget;
    auto* hostBox = new QVBoxLayout(m_categoryHost);
    hostBox->setContentsMargins(0, 0, 0, 0);
    hostBox->setSpacing(0);
    for (const Cat& c : cats) {
        auto* section = new SettingsCategory(QString::fromLatin1(c.key), QString::fromUtf8(c.title), QString::fromLatin1(c.icon), QString::fromUtf8(c.text));
        m_categories.insert(QString::fromLatin1(c.key), section);
        hostBox->addWidget(section);
    }
    hostBox->addStretch(1);
    fh->addWidget(m_categoryHost, 1);
    body()->addWidget(frame);
    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this] { placeNav(); });

    // ------------------------------------------------------------- general
    auto* general = new SettingsGroup("General");
    auto* startup = new Toggle(startupEnabled());
    connect(startup, &QAbstractButton::toggled, this, [](bool on) {
        setStartup(on);
        toast(on ? "shhh will start with Windows" : "shhh won't start with Windows", "power");
    });
    general->add(new SettingRow("Start with Windows", "Launch shhh when you sign in to this Windows account.", startup));
    auto* tray = new Toggle(prefs.closeToTray());
    tray->setObjectName("closeToTray");
    connect(tray, &QAbstractButton::toggled, this, [](bool on) {
        Preferences::instance().setCloseToTray(on);
        toast(on ? "Closing the window keeps shhh in the tray" : "Closing the window now exits shhh", "power");
    });
    general->add(new SettingRow("Keep running in the tray",
        "Closing the window hides shhh to the system tray, and the trigger key keeps working. "
        "Turn off to exit when the window closes. Exit shhh (bottom of the sidebar) always quits.", tray));
    auto* askExit = new Toggle(prefs.confirmExit());
    askExit->setObjectName("confirmExit");
    connect(askExit, &QAbstractButton::toggled, this, [](bool on) { Preferences::instance().setConfirmExit(on); });
    general->add(new SettingRow("Confirm before exiting",
        "Ask before Exit shhh closes everything. shhh always asks while listening or with unsaved edits.", askExit));
    auto* open = new Button("Open folder", "folder", Button::Secondary);
    connect(open, &QAbstractButton::clicked, this, [] { QDesktopServices::openUrl(QUrl::fromLocalFile(Paths::dataDir())); });
    general->add(new SettingRow("Data folder", QDir::toNativeSeparators(Paths::dataDir()), open));
    // Your sheets' own folder: open it, choose another (moved safely), back to the default.
    {
        auto* box = new QWidget;
        auto* bh = new QHBoxLayout(box);
        bh->setContentsMargins(0, 0, 0, 0);
        bh->setSpacing(6);
        auto* openSheets = new Button("Open", "folder", Button::Secondary);
        openSheets->setObjectName("sheetsFolderOpen");
        openSheets->setToolTip("Open your sheets folder in File Explorer");
        auto* change = new Button("Change…", "pen", Button::Secondary);
        change->setObjectName("sheetsFolderChange");
        change->setToolTip("Keep your sheets in another folder (another drive, a synced folder…)");
        auto* back = new Button("Default", "undo", Button::Ghost);
        back->setObjectName("sheetsFolderDefault");
        back->setToolTip("Move your sheets back into shhh's data folder");
        bh->addWidget(openSheets);
        bh->addWidget(change);
        bh->addWidget(back);
        auto* row = new SettingRow("Sheets folder", QString(), box);
        auto sync = [row, back] {
            row->descriptionLabel()->setText(QDir::toNativeSeparators(Paths::sheetsDir()) +
                                             (Paths::sheetsDirIsCustom() ? QString() : QStringLiteral(" (the default, in the data folder)")));
            back->setVisible(Paths::sheetsDirIsCustom());
        };
        connect(openSheets, &QAbstractButton::clicked, this, [] { Library::openSheetsFolder(); });
        connect(change, &QAbstractButton::clicked, this, [this, sync] { if (Library::chooseSheetsFolder(this)) sync(); });
        connect(back, &QAbstractButton::clicked, this, [this, sync] { if (Library::resetSheetsFolder(this)) sync(); });
        connect(&SheetStore::instance(), &SheetStore::changed, row, sync);
        sync();
        general->add(row);
    }
    {   // The recorder: your own keys.
        auto* own = new Dropdown({"In your game", "Anywhere", "Off"},
                                 QStringList{"In your game", "Anywhere", "Off"}.value(int(Recorder::instance().ownKeys())));
        own->setObjectName("recorderOwnKeys");
        own->setDescriptions({"While your piano game (the Autoplayer's target, or any app but shhh) is in front",
                              "In any app but shhh", "Only what shhh plays is recorded"});
        connect(own, &Dropdown::changed, this, [own] { Recorder::instance().setOwnKeys(Recorder::OwnKeys(own->currentIndex())); });
        general->add(new SettingRow("Recording your own keys",
            "The recorder always records what shhh plays. The piano keys you play yourself are recorded too — where this says.", own));
        auto* floater = new Toggle(Recordings::showFloaterOnStart());
        floater->setObjectName("recorderShowFloater");
        connect(floater, &QAbstractButton::toggled, this, [](bool on) { Recordings::setShowFloaterOnStart(on); });
        general->add(new SettingRow("Show the Recorder floater when recording starts",
            "It comes up as recording starts (the one open, never a second), so the time and Stop are at hand over your game.", floater));
    }
    auto* reset = new Button("Reset", "undo", Button::Danger);
    connect(reset, &QAbstractButton::clicked, this, [this] {
        if (!Library::confirm(this, "Reset configuration",
                "Restore the default keys (= and '), System-wide targeting, octave, transpose, playback profile and loop, "
                "with Note Configuration and Humanization off (original timing)?",
                "Your sheets, collections, custom profiles and themes are kept.", "Reset"))
            return;
        Autoplayer::instance().stop();
        Preferences::instance().resetPlayback();
        toast("Configuration reset", "undo");
    });
    general->add(new SettingRow("Reset configuration", "Restore default keys, targeting, pitch and playback settings.", reset));
    m_anchors.insert("general", general);
    place("application", general);

    // ------------------------------------------------------- notifications
    // shhh's own desktop notifications, for when its window isn't in front.
    {
        auto* group = new SettingsGroup("Notifications");
        auto& dn = DesktopNotices::instance();
        auto* on = new Toggle(dn.enabled());
        on->setObjectName("desktopNotifications");
        connect(on, &QAbstractButton::toggled, this, [](bool v) {
            DesktopNotices::instance().setEnabled(v);
            toast(v ? "Desktop notifications are on" : "Desktop notifications are off — notices show in shhh's window only", "bell");
        });
        group->add(new SettingRow("Desktop notifications",
            "While shhh's window isn't in front — minimized, in the tray, or behind your game — its notices (paused, stopped, "
            "finished, the queue moving on, …) show in the corner of the screen instead. They never take the focus from your game; "
            "a click closes one. Off: they show in shhh's window only.", on));
        auto* stream = new Toggle(dn.streamable());
        stream->setObjectName("notificationsStreamable");
        stream->setEnabled(DesktopNotices::captureHidingSupported());
        if (!DesktopNotices::captureHidingSupported()) stream->setToolTip(DesktopNotices::captureNote());
        connect(stream, &QAbstractButton::toggled, this, [](bool v) {
            DesktopNotices::instance().setStreamable(v);
            toast(v ? "Notifications show in screen capture and streams" : "Notifications are hidden from screen capture where Windows can", "shield");
        });
        auto* streamRow = new SettingRow("Show in screen capture and streams",
            QStringLiteral("On (the default): recordings and streams show them, as they show your screen. Off: hidden from them where "
                           "Windows can — %1").arg(DesktopNotices::captureNote()), stream);
        group->add(streamRow);
        auto* test = new Button("Show one", "bell", Button::Secondary);
        test->setObjectName("desktopNotificationTest");
        test->setToolTip("A notification right now, to see how they look and where they appear");
        connect(test, &QAbstractButton::clicked, this, [] {
            if (!DesktopNotices::instance().show(Bus::Info, QStringLiteral("This is how shhh's notifications look. They appear here while "
                                                                          "shhh's window isn't in front."), "bell", QStringLiteral("Notifications")))
                notifyInfo("Desktop notifications are off — turn them on first", "bell");
        });
        group->add(new SettingRow("Try it", "Shows a notification in the corner of the screen now.", test));
        auto sync = [on, stream, test] {
            on->setCheckedSilently(DesktopNotices::instance().enabled());
            stream->setCheckedSilently(DesktopNotices::instance().streamable());
            test->setEnabled(DesktopNotices::instance().enabled());
        };
        connect(&dn, &DesktopNotices::changed, group, sync);
        sync();
        m_anchors.insert("notifications", group);
        place("application", group);
    }

    // ------------------------------------------------------------- startup
    auto* start = new SettingsGroup("Startup");
    m_anchors.insert("startup", start);
    const QStringList pageKeys = {"dashboard", "autoplayer", "sheets", "last"};
    const QStringList pageNames = {"Dashboard", "Autoplayer", "Sheets", "Last opened page"};
    auto* startPage = new Dropdown(pageNames, pageNames[std::max(0, int(pageKeys.indexOf(prefs.startPage())))], "dashboard");
    startPage->setObjectName("startPage");
    connect(startPage, &Dropdown::changed, this, [startPage, pageKeys] {
        Preferences::instance().setStartPage(pageKeys[std::max(0, startPage->currentIndex())]);
        toast(QStringLiteral("shhh will open on %1").arg(startPage->current()), "dashboard");
    });
    start->add(new SettingRow("Open on", "The page shown when shhh starts.", startPage));
    auto* reopen = new Toggle(prefs.reopenLastSheet());
    reopen->setObjectName("reopenLastSheet");
    connect(reopen, &QAbstractButton::toggled, this, [](bool on) { Preferences::instance().setReopenLastSheet(on); });
    start->add(new SettingRow("Reopen the last sheet", "Load the sheet you used last into the Autoplayer when shhh starts.", reopen));
    place("workspace", start);

    // ----------------------------------------------------------------- keys
    auto* keys = new SettingsGroup("Keys");
    m_triggerRow = new SettingRow("Trigger key",
        "Each press plays the next note, chord or run; holding it down plays only one. Any bound key works.",
        new BindingEditor(Preferences::Action::Trigger));
    keys->add(m_triggerRow);
    m_restartRow = new SettingRow("Restart key", "Jumps back to the first note of the sheet (or of the loop). Optional.",
                                  new BindingEditor(Preferences::Action::Restart));
    keys->add(m_restartRow);
    keys->add(new SettingRow("Repeat key", "Manual: strikes the note you just played again. Held, it keeps striking if the Key Repeater allows it.",
                             new BindingEditor(Preferences::Action::Repeat)));
    keys->add(new SettingRow("Previous note", "Goes back to the note before the one just played, in either mode.",
                             new BindingEditor(Preferences::Action::Previous)));
    auto* previousPlays = new Toggle(prefs.previousPlays());
    previousPlays->setObjectName("previousPlays");
    connect(previousPlays, &QAbstractButton::toggled, this, [](bool on) { Preferences::instance().setPreviousPlays(on); });
    connect(&prefs, &Preferences::changed, previousPlays, [previousPlays] { previousPlays->setCheckedSilently(Preferences::instance().previousPlays()); });
    keys->add(new SettingRow("Previous note plays it",
                             "On: the previous-note key goes back and plays that note, and playback carries on from there. "
                             "Off: it only moves back, and the next press plays it.", previousPlays));
    m_pauseRow = new SettingRow("Pause / resume key", "Pauses playback and carries on from the same note, in either mode — the key "
                                "the Autoplayer shows in Automatic playback.", new BindingEditor(Preferences::Action::Pause));
    keys->add(m_pauseRow);
    auto* consume = new Toggle(prefs.consumeTrigger());
    connect(consume, &QAbstractButton::toggled, this, [](bool on) { Preferences::instance().setConsumeTrigger(on); });
    keys->add(new SettingRow("Keep hotkeys from the game",
                             "While notes are being sent, trigger and restart keys aren't passed on to the focused app.", consume));
    place("shortcuts", keys);
    // shhh's own shortcuts: they work while shhh's window is in front. Each can be changed
    // (and most removed); clashes and keys that can't work are refused with the reason.
    auto* builtIn = new SettingsGroup("shhh shortcuts");
    m_anchors.insert("appShortcuts", builtIn);
    for (const AppShortcuts::Def& d : AppShortcuts::all())
        builtIn->add(new SettingRow(d.title, d.where, new ShortcutEditor(d.id)));
    auto* resetKeys = new Button("Reset all", "undo", Button::Secondary);
    resetKeys->setObjectName("shortcutsResetAll");
    connect(resetKeys, &QAbstractButton::clicked, this, [this] {
        if (!Library::confirm(this, "Reset shortcuts", "Put every shhh shortcut back to its default?",
                              "Your playback keys and the floaters' hotkey aren't changed.", "Reset"))
            return;
        AppShortcuts::instance().resetAll();
        toast("Shortcuts reset to their defaults", "keyboard");
    });
    builtIn->add(new SettingRow("All shortcuts", "Click a shortcut, then press the new keys. Backspace removes it, Esc cancels.", resetKeys));
    place("shortcuts", builtIn);

    // --------------------------------------------------------- key repeater
    auto* repeater = new SettingsGroup("Key Repeater");
    m_anchors.insert("repeater", repeater);
    const KeyRepeater kr = prefs.keyRepeater();
    auto changeRepeater = [](const std::function<void(KeyRepeater&)>& fn) {
        KeyRepeater r = Preferences::instance().keyRepeater();
        fn(r);
        Preferences::instance().setKeyRepeater(r);
    };
    auto* krOn = new Toggle(kr.enabled);
    krOn->setObjectName("repeaterEnabled");
    connect(krOn, &QAbstractButton::toggled, this, [changeRepeater](bool on) {
        changeRepeater([on](KeyRepeater& r) { r.enabled = on; });
        toast(on ? "Key Repeater on: held keys repeat" : "Key Repeater off: each press plays once", "repeat");
    });
    repeater->add(new SettingRow("Key Repeater", "Manual playback: what holding a key down does. Off (the default): every press plays "
                                 "once, however long the key is held.", krOn));
    const QStringList holdNames = {"Nothing", "Plays the next notes", "Repeats the same note"};
    auto* holdPick = new Dropdown(holdNames, holdNames[int(kr.hold)], "repeat");
    holdPick->setObjectName("repeaterHold");
    connect(holdPick, &Dropdown::changed, this, [holdPick, changeRepeater] {
        const int i = std::max(0, holdPick->currentIndex());
        changeRepeater([i](KeyRepeater& r) { r.hold = KeyRepeater::Hold(i); });
    });
    auto* holdRow = new SettingRow("Holding a trigger key", "Play on through the sheet, one note per repeat, or strike the note it played again.", holdPick);
    repeater->add(holdRow);
    m_repeaterKeys = new QWidget;
    m_repeaterKeys->setObjectName("repeaterKeys");
    auto* rkLayout = new QHBoxLayout(m_repeaterKeys);
    rkLayout->setContentsMargins(0, 0, 0, 0);
    rkLayout->setSpacing(4);
    auto* keysRow = new SettingRow("Trigger keys that repeat", "Only these keys repeat when held; the others always play once.", m_repeaterKeys);
    repeater->add(keysRow);
    auto* bracket = new Toggle(kr.bracket);
    bracket->setObjectName("repeaterBracket");
    connect(bracket, &QAbstractButton::toggled, this, [changeRepeater](bool on) { changeRepeater([on](KeyRepeater& r) { r.bracket = on; }); });
    auto* bracketRow = new SettingRow("Holding the repeat key", "Keeps striking the current note while the repeat key is held. "
                                      "Off: one strike per press.", bracket);
    repeater->add(bracketRow);
    auto msField = [](int min, int max, int value, const QString& suffix, const QString& special = {}) {
        auto* s = new QSpinBox;
        s->setRange(min, max);
        s->setValue(value);
        s->setSuffix(suffix);
        if (!special.isEmpty()) s->setSpecialValueText(special);
        s->setButtonSymbols(QAbstractSpinBox::NoButtons);
        s->setFixedWidth(120);
        s->setAlignment(Qt::AlignRight);
        s->setKeyboardTracking(false);
        return s;
    };
    auto* krDelay = msField(0, 5000, kr.initialDelayMs, " ms", "At once");
    krDelay->setObjectName("repeaterDelay");
    connect(krDelay, &QSpinBox::valueChanged, this, [changeRepeater](int v) { changeRepeater([v](KeyRepeater& r) { r.initialDelayMs = v; }); });
    auto* delayRow = new SettingRow("Pause before repeating", "How long a key must be held before it starts repeating.", krDelay);
    repeater->add(delayRow);
    auto* krInterval = msField(20, 5000, kr.intervalMs, " ms");
    krInterval->setObjectName("repeaterInterval");
    connect(krInterval, &QSpinBox::valueChanged, this, [changeRepeater](int v) { changeRepeater([v](KeyRepeater& r) { r.intervalMs = v; }); });
    auto* intervalRow = new SettingRow("Time between repeats", "", krInterval);
    repeater->add(intervalRow);
    auto* krMax = msField(0, 600, kr.maxDurationMs / 1000, " s", "While held");
    krMax->setObjectName("repeaterMax");
    connect(krMax, &QSpinBox::valueChanged, this, [changeRepeater](int v) { changeRepeater([v](KeyRepeater& r) { r.maxDurationMs = v * 1000; }); });
    auto* maxRow = new SettingRow("Keep repeating for", "Stop repeating after this long even if the key is still held.", krMax);
    repeater->add(maxRow);
    m_repeaterRows = {holdRow, keysRow, bracketRow, delayRow, intervalRow, maxRow};
    auto syncRepeater = [this, krOn, holdPick, holdNames, bracket, krDelay, krInterval, krMax] {
        const KeyRepeater r = Preferences::instance().keyRepeater();
        krOn->setCheckedSilently(r.enabled);
        holdPick->setCurrent(holdNames[int(r.hold)], false);
        bracket->setCheckedSilently(r.bracket);
        for (QSpinBox* s : {krDelay, krInterval, krMax}) s->blockSignals(true);
        krDelay->setValue(r.initialDelayMs);
        krInterval->setValue(r.intervalMs);
        krMax->setValue(r.maxDurationMs / 1000);
        for (QSpinBox* s : {krDelay, krInterval, krMax}) s->blockSignals(false);
        for (QWidget* w : m_repeaterRows) w->setEnabled(r.enabled);
        rebuildRepeaterKeys();
    };
    connect(&prefs, &Preferences::changed, this, syncRepeater);
    place("repeater", repeater);

    // Holding the trigger key holds the note — works with the Key Repeater on or off.
    auto* holding = new SettingsGroup("Holding the note");
    m_anchors.insert("holdNote", holding);
    auto* holdNote = new Toggle(prefs.holdNote());
    holdNote->setObjectName("holdNote");
    connect(holdNote, &QAbstractButton::toggled, this, [](bool on) {
        Preferences::instance().setHoldNote(on);
        toast(on ? "Holding a trigger key now holds its note" : "Notes are held for their own length again", "keyboard");
    });
    holding->add(new SettingRow("Holding a trigger key holds the note",
                                "Manual playback: the note's keys stay down for as long as you hold the trigger key, and come up "
                                "when you let go — like a real key, the last note of the sheet too. On by default. It comes before "
                                "Note Configuration's note length; a trigger key the Key Repeater makes repeat when held repeats instead.", holdNote));
    auto* keepLength = new Toggle(prefs.holdNoteKeepsLength());
    keepLength->setObjectName("holdNoteKeepsLength");
    connect(keepLength, &QAbstractButton::toggled, this, [](bool on) { Preferences::instance().setHoldNoteKeepsLength(on); });
    auto* keepRow = new SettingRow("Never shorter than the note's own length",
                                   "A quick tap still holds the note for its length (the Manual Configuration's, or the playback "
                                   "profile's key hold); holding longer keeps it down longer.", keepLength);
    holding->add(keepRow);
    auto* chordKeys = new Toggle(prefs.chordKeyLengths());
    chordKeys->setObjectName("chordKeyLengths");
    connect(chordKeys, &QAbstractButton::toggled, this, [](bool on) {
        Preferences::instance().setChordKeyLengths(on);
        toast(on ? "Each key of a chord is held for its own length" : "All keys of a chord are held as long as its longest", "keyboard");
    });
    auto* chordKeysRow = new SettingRow("Keep each chord key's own length",
                                        "Chords and groups from a MIDI file, a transcription or a recording: each key comes up when its own note ends, "
                                        "as the music has it. Off: all of them are held as long as the longest. Applies wherever a note "
                                        "lasts as written — playing, the viewers and exported MIDI files. A sheet made by an earlier "
                                        "version has one length for each chord: import its file again to have every key's.", chordKeys);
    holding->add(chordKeysRow);
    m_anchors.insert("chordKeyLengths", chordKeysRow);
    auto syncHolding = [holdNote, keepLength, keepRow, chordKeys] {
        const Preferences& p = Preferences::instance();
        holdNote->setCheckedSilently(p.holdNote());
        keepLength->setCheckedSilently(p.holdNoteKeepsLength());
        chordKeys->setCheckedSilently(p.chordKeyLengths());
        // Instant key presses let every key go at once, so holding the trigger can't hold the note.
        holdNote->setEnabled(!p.instantPress());
        holdNote->setToolTip(p.instantPress() ? QStringLiteral("Off while Key presses is Instant (Autoplayer)") : QString());
        keepRow->setEnabled(p.holdNote() && !p.instantPress());
    };
    syncHolding();
    connect(&prefs, &Preferences::changed, holding, syncHolding);

    // ------------------------------------------------------------- playback
    QWidget* profilesCard = nullptr;
    auto* playback = group("Playback profiles", &profilesCard);
    m_anchors.insert("profiles", playback);
    auto* pc = static_cast<Card*>(profilesCard);
    auto* intro = new QHBoxLayout;
    intro->setSpacing(16);
    auto* introText = makeLabel("A profile sets how keys are pressed, in both playback modes: how long they stay down and how "
                                "often each note is struck. Timing between and inside notes is Note Configuration's.", 12, QFont::Normal, "3", true);
    introText->setObjectName("profilesIntro");
    introText->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    intro->addWidget(introText, 1, Qt::AlignTop);
    auto* newProfile = new Button("New profile", "plus", Button::Secondary, true);
    connect(newProfile, &QAbstractButton::clicked, this, [this] {
        auto& p = Preferences::instance();
        const QString id = p.createProfile(p.uniqueProfileName("My profile"), p.activeProfile());
        p.setActiveProfile(id);
        m_profileEditor->setProperty("editing", id);
        rebuildProfiles();
        toast("Profile created", "activity");
    });
    intro->addWidget(newProfile, 0, Qt::AlignTop);
    pc->body()->addLayout(intro);
    pc->body()->addSpacing(12);
    auto* profileHost = new QWidget;
    m_profileList = new QVBoxLayout(profileHost);
    m_profileList->setContentsMargins(0, 0, 0, 0);
    m_profileList->setSpacing(2);
    pc->body()->addWidget(profileHost);
    m_profileEditor = new QWidget;   // holds the id being edited as a property; content built in rebuildProfiles
    m_profileEditor->setLayout(new QVBoxLayout);
    m_profileEditor->layout()->setContentsMargins(0, 8, 0, 0);
    pc->body()->addWidget(m_profileEditor);
    place("playback", playback);
    auto* more = new SettingsGroup("Playback");
    auto* loop = new Toggle(prefs.loop());
    loop->setObjectName("loopSheet");
    connect(loop, &QAbstractButton::toggled, this, [](bool on) { Preferences::instance().setLoop(on); });
    more->add(new SettingRow("Loop the whole sheet",
                             "After the last note, start again from the first instead of finishing. A section loop in "
                             "the Autoplayer takes priority.", loop));
    auto* startDelay = new QSpinBox;
    startDelay->setObjectName("startDelay");
    startDelay->setRange(0, Preferences::kStartDelayMax);
    startDelay->setValue(prefs.startDelaySec());
    startDelay->setSuffix(" s");
    startDelay->setSpecialValueText("Off");
    startDelay->setButtonSymbols(QAbstractSpinBox::NoButtons);
    startDelay->setFixedWidth(120);
    startDelay->setAlignment(Qt::AlignRight);
    startDelay->setKeyboardTracking(false);
    connect(startDelay, &QSpinBox::valueChanged, this, [](int v) { Preferences::instance().setStartDelaySec(v); });
    connect(&prefs, &Preferences::changed, startDelay, [startDelay] {
        if (startDelay->value() != Preferences::instance().startDelaySec()) {
            const QSignalBlocker b(startDelay);
            startDelay->setValue(Preferences::instance().startDelaySec());
        }
    });
    // Scheduling is Automatic's (on by default; its switch is beside the Autoplayer's controls):
    // these say how long it waits. Manual and Natural start the moment you press Start.
    auto* startDelayRow = new SettingRow("Start delay", "Automatic, with Scheduling on: Start waits this long, counting down, before playback "
                             "begins — time to switch to your game. Pressing Start again starts at once. The Autoplayer's Schedule button "
                             "sets a one-off delay. Scheduling is turned on and off beside the Autoplayer's controls.", startDelay);
    more->add(startDelayRow);
    m_anchors.insert("startDelay", startDelayRow);
    auto* countdown = new QSpinBox;
    countdown->setObjectName("autoCountdown");
    countdown->setRange(0, 10);
    countdown->setSuffix(" s");
    countdown->setSpecialValueText("None");
    countdown->setValue(prefs.autoCountdownSec());
    countdown->setButtonSymbols(QAbstractSpinBox::NoButtons);
    countdown->setFixedWidth(120);
    countdown->setAlignment(Qt::AlignRight);
    countdown->setKeyboardTracking(false);
    connect(countdown, &QSpinBox::valueChanged, this, [](int v) { Preferences::instance().setAutoCountdownSec(v); });
    auto* countdownRow = new SettingRow("Countdown", "Automatic, with Scheduling on: seconds counted down before playback starts "
                                        "(the Autoplayer's Scheduling switch turns it off).", countdown);
    more->add(countdownRow);
    m_anchors.insert("autoScheduling", countdownRow);   // where "Scheduling settings" lead
    auto* pauseStarts = new Toggle(prefs.pauseKeyStarts());
    pauseStarts->setObjectName("pauseKeyStarts");
    connect(pauseStarts, &QAbstractButton::toggled, this, [](bool on) { Preferences::instance().setPauseKeyStarts(on); });
    auto* pauseStartsRow = new SettingRow("Start Automatic playback with the pause key",
                                          "Automatic: Start gets everything ready without a countdown, and the first note plays the "
                                          "moment you press the pause key in your game. A start delay or Schedule still starts by itself.",
                                          pauseStarts);
    more->add(pauseStartsRow);
    m_anchors.insert("pauseKeyStarts", pauseStartsRow);
    auto* inRange = new Toggle(prefs.keepInRange());
    inRange->setObjectName("keepInRange");
    connect(inRange, &QAbstractButton::toggled, this, [](bool on) {
        Preferences::instance().setKeepInRange(on);
        toast(on ? "Notes out of range move by octaves into it" : "Notes out of range are left out", "sound");
    });
    auto* inRangeRow = new SettingRow("Keep transposed notes in range",
                             "When Transpose or Octave pushes a note past the keyboard, it moves by whole octaves back into range "
                             "instead of being left out — so the melody keeps every note, in its place. Notes already in range never "
                             "change. Applies to the Autoplayer, the Visual Viewer and the sheet editors.", inRange);
    more->add(inRangeRow);
    m_anchors.insert("keepInRange", inRangeRow);
    auto syncMore = [pauseStarts, inRange, pauseStartsRow, countdown, countdownRow, startDelayRow] {
        const Preferences& p = Preferences::instance();
        if (countdown->value() != p.autoCountdownSec()) { const QSignalBlocker b(countdown); countdown->setValue(p.autoCountdownSec()); }
        countdownRow->setEnabled(p.autoScheduling());
        startDelayRow->setEnabled(p.autoScheduling());
        const QString off = p.autoScheduling() ? QString() : QStringLiteral("Scheduling is off — turn it on beside the Autoplayer's controls (Automatic)");
        countdownRow->setToolTip(off);
        startDelayRow->setToolTip(off);
        pauseStarts->setCheckedSilently(p.pauseKeyStarts());
        inRange->setCheckedSilently(p.keepInRange());
        pauseStartsRow->descriptionLabel()->setText(QStringLiteral("Automatic: Start gets everything ready without a countdown, and the first note plays "
                                                      "the moment you press %1 (the pause key) in your game. A start delay or Schedule "
                                                      "still starts by itself.").arg(p.keyNames(Preferences::Action::Pause)));
    };
    syncMore();
    connect(&prefs, &Preferences::changed, more, syncMore);
    place("playback", more);
    place("playback", holding);   // holding notes is part of how keys are played

    // Play with any keys (Manual): your own keys stand in for the trigger, a chord pressed as one.
    auto* anyKeys = new SettingsGroup("Play with any keys");
    m_anchors.insert("anyKeys", anyKeys);
    auto changeAny = [](const std::function<void(AnyKeyInput&)>& fn) {
        AnyKeyInput a = Preferences::instance().anyKeys();
        fn(a);
        Preferences::instance().setAnyKeys(a);
    };
    auto* anyOn = new Toggle(prefs.anyKeys().enabled);
    anyOn->setObjectName("anyKeysEnabled");
    connect(anyOn, &QAbstractButton::toggled, this, [changeAny](bool on) {
        changeAny([on](AnyKeyInput& a) { a.enabled = on; });
        toast(on ? "Any keys play the next note" : "Only the trigger keys play notes", "keyboard");
    });
    anyKeys->add(new SettingRow("Play with any keys",
                                "Manual playback: instead of only the trigger keys, the keys you press play the sheet. Keys pressed "
                                "together are one press and play the next note or chord — with [qet] next, Q, I, P and S at once play "
                                "it, and F then plays e. While shhh listens, these keys don't reach the game. Off by default.", anyOn));
    auto* anySet = new Dropdown(AnyKeyInput::keySetNames(), AnyKeyInput::keySetNames().value(int(prefs.anyKeys().keys)), "keyboard");
    anySet->setObjectName("anyKeysSet");
    anySet->setDescriptions({"The 61 note keys: every letter and digit.", "The 26 letters only — digits reach the game as usual.",
                             "Only the keys you type in the box below."});
    connect(anySet, &Dropdown::changed, this, [anySet, changeAny] {
        const auto k = AnyKeyInput::KeySet(std::clamp(anySet->currentIndex(), 0, 2));
        changeAny([k](AnyKeyInput& a) { a.keys = k; });
    });
    auto* anySetRow = new SettingRow("Keys it listens to", "Keys bound to an action (trigger, restart, pause…) keep their action; "
                                     "shortcuts with Ctrl, Alt or Windows are never taken.", anySet);
    anyKeys->add(anySetRow);
    auto* anyCustom = new QLineEdit(prefs.anyKeys().custom);
    anyCustom->setObjectName("anyKeysCustom");
    anyCustom->setPlaceholderText("e.g. asdfjkl;");
    anyCustom->setMaxLength(64);
    anyCustom->setFixedWidth(200);
    connect(anyCustom, &QLineEdit::editingFinished, this, [anyCustom, changeAny] {
        const QString typed = anyCustom->text();
        changeAny([typed](AnyKeyInput& a) { a.custom = typed; });
        if (anyCustom->text() != Preferences::instance().anyKeys().custom) anyCustom->setText(Preferences::instance().anyKeys().custom);
    });
    auto* anyCustomRow = new SettingRow("Your own keys", "Type each key once. Used when Keys it listens to is Your own keys.", anyCustom);
    anyKeys->add(anyCustomRow);
    auto* anyWindow = new QSpinBox;
    anyWindow->setObjectName("anyKeysWindow");
    anyWindow->setRange(20, 400);
    anyWindow->setSingleStep(5);
    anyWindow->setSuffix(" ms");
    anyWindow->setValue(prefs.anyKeys().chordWindowMs);
    anyWindow->setButtonSymbols(QAbstractSpinBox::NoButtons);
    anyWindow->setFixedWidth(120);
    anyWindow->setAlignment(Qt::AlignRight);
    anyWindow->setKeyboardTracking(false);
    connect(anyWindow, &QSpinBox::valueChanged, this, [changeAny](int v) { changeAny([v](AnyKeyInput& a) { a.chordWindowMs = v; }); });
    auto* anyWindowRow = new SettingRow("Keys pressed together",
                                        "Keys pressed within this long of the first one are one press. A press with as many keys as the "
                                        "next note has plays at once; fewer wait this long for the rest. Later keys are the next note.", anyWindow);
    anyKeys->add(anyWindowRow);
    auto* anyAll = new Toggle(prefs.anyKeys().needAll);
    anyAll->setObjectName("anyKeysNeedAll");
    connect(anyAll, &QAbstractButton::toggled, this, [changeAny](bool on) { changeAny([on](AnyKeyInput& a) { a.needAll = on; }); });
    auto* anyAllRow = new SettingRow("A chord needs as many keys",
                                     "Off (the default): any press plays the next note, chord or run. On: a chord plays only when at least "
                                     "as many keys as it has are pressed together — fewer are ignored, and shhh says so.", anyAll);
    anyKeys->add(anyAllRow);
    auto syncAny = [anyOn, anySet, anyCustom, anyWindow, anyAll, anySetRow, anyCustomRow, anyWindowRow, anyAllRow] {
        const AnyKeyInput& a = Preferences::instance().anyKeys();
        anyOn->setCheckedSilently(a.enabled);
        if (anySet->currentIndex() != int(a.keys)) { const QSignalBlocker b(anySet); anySet->setCurrent(AnyKeyInput::keySetNames().value(int(a.keys))); }
        if (!anyCustom->hasFocus() && anyCustom->text() != a.custom) anyCustom->setText(a.custom);
        if (anyWindow->value() != a.chordWindowMs) { const QSignalBlocker b(anyWindow); anyWindow->setValue(a.chordWindowMs); }
        anyAll->setCheckedSilently(a.needAll);
        for (QWidget* w : std::initializer_list<QWidget*>{anySetRow, anyWindowRow, anyAllRow}) w->setEnabled(a.enabled);
        anyCustomRow->setEnabled(a.enabled && a.keys == AnyKeyInput::KeySet::Custom);
    };
    syncAny();
    connect(&prefs, &Preferences::changed, anyKeys, syncAny);
    place("playback", anyKeys);

    // ------------------------------------------------------- presets
    QWidget* presetsCard = nullptr;
    auto* presets = group("Playback presets", &presetsCard);
    m_anchors.insert("presets", presets);
    auto* prc = static_cast<Card*>(presetsCard);
    auto* pIntro = new QHBoxLayout;
    pIntro->addWidget(makeLabel("A preset keeps a combination of playback settings — mode, speed, both configuration profiles, the playback "
                                "profile, pitch, loop and start delay — so you can switch between whole setups at once (Autoplayer, "
                                "command palette).", 12, QFont::Normal, "3", true), 1);
    auto* savePreset = new Button("Save current", "plus", Button::Secondary, true);
    savePreset->setObjectName("savePreset");
    connect(savePreset, &QAbstractButton::clicked, this, [this] {
        const auto name = Library::askText(this, "Save preset", "Name", PresetStore::instance().uniqueName("My preset"), "Save");
        if (!name || name->trimmed().isEmpty()) return;
        PresetStore::instance().add(PresetStore::capture(*name));
        toast("Preset saved", "save");
    });
    pIntro->addWidget(savePreset, 0, Qt::AlignTop);
    prc->body()->addLayout(pIntro);
    prc->body()->addSpacing(10);
    auto* presetHost = new QWidget;
    m_presetList = new QVBoxLayout(presetHost);
    m_presetList->setContentsMargins(0, 0, 0, 0);
    m_presetList->setSpacing(2);
    prc->body()->addWidget(presetHost);
    place("configs", presets);
    auto* presetTimer = new QTimer(this);
    presetTimer->setSingleShot(true);
    presetTimer->setInterval(0);
    connect(presetTimer, &QTimer::timeout, this, &SettingsPage::rebuildPresets);
    connect(&PresetStore::instance(), &PresetStore::changed, presetTimer, qOverload<>(&QTimer::start));
    connect(&prefs, &Preferences::changed, presetTimer, qOverload<>(&QTimer::start));
    connect(&HumanizerStore::instance(), &HumanizerStore::changed, presetTimer, qOverload<>(&QTimer::start));

    // -------------------------------------------------------------- editing
    // ------------------------------------------------------- detail level
    auto* detail = new SettingsGroup("Detail");
    m_anchors.insert("detail", detail);
    auto* level = new SegmentedControl({"Basic", "Advanced", "Expert"}, int(prefs.detailLevel()));
    level->setObjectName("settingsDetailLevel");
    connect(level, &SegmentedControl::changed, this, [](int i) { Preferences::instance().setDetailLevel(Preferences::DetailLevel(i)); });
    connect(&prefs, &Preferences::changed, level, [level] { level->setIndex(int(Preferences::instance().detailLevel()), false); });
    detail->add(new SettingRow("Settings shown", "Basic keeps things simple; Advanced and Expert show more of Note Configuration and the "
                               "Visual Viewer. Switching only changes what you see — every setting keeps its value, and pages "
                               "change at once.", level));
    place("humanizer", detail);
    auto* human = new SettingsGroup("Note Configuration");
    m_anchors.insert("humanizer", human);
    auto* original = new Toggle(prefs.originalTiming());
    original->setObjectName("settingsOriginalTiming");
    connect(original, &QAbstractButton::toggled, this, [](bool on) {
        Preferences::instance().setOriginalTiming(on);
        toast(on ? "Playing the original timing — Note Configuration is off" : "Playing the configured timing", "sparkle");
    });
    connect(&prefs, &Preferences::changed, original, [original] { original->setCheckedSilently(Preferences::instance().originalTiming()); });
    human->add(new SettingRow("Play the original timing", "No Note Configuration at all: the sheet's own timing, to compare with the configured one.", original));
    auto* tune = new QWidget;
    auto* th = new QHBoxLayout(tune);
    th->setContentsMargins(0, 0, 0, 0);
    th->setSpacing(6);
    for (bool automaticMode : {false, true}) {
        auto* b = new Button(automaticMode ? "Automatic" : "Manual", automaticMode ? "play" : "keyboard", Button::Secondary, true);
        connect(b, &QAbstractButton::clicked, this, [this, automaticMode] {
            navigateTo("humanizer");
            if (auto* win = qobject_cast<MainWindow*>(window()))
                if (auto* h = qobject_cast<HumanizerPage*>(win->page("humanizer"))) h->showAutomatic(automaticMode);
        });
        th->addWidget(b);
    }
    human->add(new SettingRow("Tune Note Configuration", "Profiles, delays, rules and curves are set on the Note Configuration page.", tune));
    place("humanizer", human);

    // ------------------------------------------------- Visual Viewer appearance
    auto* look = new SettingsGroup("Visual Viewer");
    m_anchors.insert("viewer", look);
    const ViewerStyle vs = ViewerStyle::current();
    auto changeStyle = [](const std::function<void(ViewerStyle&)>& fn) {
        ViewerStyle v = ViewerStyle::current();
        fn(v);
        v.save();
    };
    auto* coloring = new Dropdown(ViewerStyle::coloringNames(), ViewerStyle::coloringNames()[int(vs.coloring)], "appearance");
    coloring->setObjectName("viewerColoring");
    connect(coloring, &Dropdown::changed, this, [coloring, changeStyle] {
        changeStyle([&](ViewerStyle& v) { v.coloring = ViewerStyle::Coloring(std::max(0, coloring->currentIndex())); });
    });
    look->add(new SettingRow("Note colors", "Syntax colors: like the sheet editors (chords and runs in their own colors) · "
                             "By pitch: a color for each of the twelve notes · One color: every note alike.", coloring));
    // A color that can follow the theme again.
    auto colorRow = [&](const QString& title, const QString& text, const QColor& value, const char* name, QColor ViewerStyle::* field) {
        auto* w = new QWidget;
        auto* h = new QHBoxLayout(w);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(6);
        auto* swatch = new ColorSwatch(value.isValid() ? value : Theme::p().accent);
        swatch->setObjectName(name);
        auto* reset = new Button("Theme", "undo", Button::Ghost, true);
        reset->setToolTip("Follow the theme's color");
        connect(swatch, &ColorSwatch::picked, this, [changeStyle, field, reset](const QColor& c) {
            changeStyle([&](ViewerStyle& v) { v.*field = c; });
            reset->setVisible(true);
        });
        connect(reset, &QAbstractButton::clicked, this, [changeStyle, field, reset, swatch] {
            changeStyle([&](ViewerStyle& v) { v.*field = QColor(); });
            reset->setVisible(false);
            swatch->setColor(Theme::p().accent);
        });
        h->addWidget(reset);
        h->addWidget(swatch);
        // Only once it has a parent: shown before that, a widget opens as a window of its own.
        if (!value.isValid()) reset->hide();
        look->add(new SettingRow(title, text, w));
    };
    colorRow("One color", "The color used when Note colors is One color.", vs.noteColor, "viewerNoteColor", &ViewerStyle::noteColor);
    colorRow("Background", "Behind the notes. Theme: the page's own.", vs.background, "viewerBackground", &ViewerStyle::background);
    colorRow("Highlight", "The next note, the playhead and the trail of notes just played. Theme: the accent color.",
             vs.highlight, "viewerHighlight", &ViewerStyle::highlight);
    auto* viewDensity = new SegmentedControl(ViewerStyle::densityNames(), int(vs.density));
    viewDensity->setObjectName("viewerDensity");
    connect(viewDensity, &SegmentedControl::changed, this, [changeStyle](int i) { changeStyle([i](ViewerStyle& v) { v.density = ViewerStyle::Density(i); }); });
    look->add(new SettingRow("Density", "Roomy leaves space between notes; Compact fills each row.", viewDensity));
    auto* trail = new Toggle(vs.trail);
    trail->setObjectName("viewerTrail");
    connect(trail, &QAbstractButton::toggled, this, [changeStyle](bool on) { changeStyle([on](ViewerStyle& v) { v.trail = on; }); });
    look->add(new SettingRow("Playback trail", "Notes just played fade from the highlight color, so where playback is stands out.", trail));
    auto* wave = new Toggle(vs.waveform);
    wave->setObjectName("viewerWaveform");
    connect(wave, &QAbstractButton::toggled, this, [changeStyle](bool on) { changeStyle([on](ViewerStyle& v) { v.waveform = on; }); });
    look->add(new SettingRow("Activity timeline", "The whole sheet as a waveform above the notes: busy and quiet passages at a glance. "
                             "Click or drag it to move playback.", wave));
    place("viewer", look);

    // ------------------------------------------------- the Visual Viewer's piano
    auto* piano = new SettingsGroup("Visual Viewer piano");
    m_anchors.insert("pianoKeyboard", piano);
    auto* showKeys = new Toggle(Paths::settings().value("viewer/keyboard", false).toBool());
    showKeys->setObjectName("viewerKeyboardSetting");
    connect(showKeys, &QAbstractButton::toggled, this, [](bool on) {
        Paths::settings().setValue("viewer/keyboard", on);
        emit Bus::instance().viewerStyleChanged();
    });
    connect(&Bus::instance(), &Bus::viewerStyleChanged, showKeys, [showKeys] {
        showKeys->setCheckedSilently(Paths::settings().value("viewer/keyboard", false).toBool());
    });
    piano->add(new SettingRow("Piano beside the notes", "Off by default: the Visual Viewer as it always was. On: a piano along one side "
                              "of its notes, a key on every row, lit as it plays. Floating Visual Viewers turn theirs on in their ⋯ menu.", showKeys));
    auto* side = new SegmentedControl(ViewerStyle::pianoSideNames(), int(vs.pianoSide));
    side->setObjectName("pianoSide");
    connect(side, &SegmentedControl::changed, this, [changeStyle](int i) { changeStyle([i](ViewerStyle& v) { v.pianoSide = ViewerStyle::PianoSide(i); }); });
    piano->add(new SettingRow("Side", "Left: while playing (with Follow on), the notes travel into the keys · Right: the keys close each row.", side));
    auto* pianoWidth = new ValueControl(28, 160, vs.pianoWidth, 56, " px", 28, 160, 2);
    pianoWidth->setObjectName("pianoWidth");
    connect(pianoWidth, &ValueControl::valueChanged, this, [changeStyle](int v) { changeStyle([v](ViewerStyle& s) { s.pianoWidth = v; }); });
    piano->add(new SettingRow("Width", "How wide its keys are. The notes keep the rest of the view.", pianoWidth));
    place("viewer", piano);

    // ----------------------------------------- piano keys (both pianos) and the Piano floater
    auto* keysGroup = new SettingsGroup("Piano keys");
    m_anchors.insert("pianoKeys", keysGroup);
    auto* openPiano = new Button("Open a Piano floater", "piano", Button::Secondary, true);
    openPiano->setObjectName("openPianoFloater");
    connect(openPiano, &QAbstractButton::clicked, this, [] { FloaterManager::instance().open(QStringLiteral("piano")); });
    keysGroup->add(new SettingRow("Piano floater", "Notes falling onto a keyboard of all 61 keys, in a window of its own over your game. "
                                  "Open as many as you like; they're also in the command palette, under Floaters.", openPiano));
    auto* openVisualizer = new Button("Open the Piano Visualizer", "piano", Button::Secondary, true);
    openVisualizer->setObjectName("openPianoVisualizer");
    connect(openVisualizer, &QAbstractButton::clicked, this, [] { navigateTo("piano"); });
    keysGroup->add(new SettingRow("Key styles, glow and motion", "The Piano Visualizer page has the rest: the key style (Realistic, Flat, Glass, "
                                  "Neon, Minimal), colors of your own for the keys, the glow, how the notes fall and the keys move.", openVisualizer));
    auto* keySize = new ValueControl(24, 140, vs.keyboardSize, 56, " px", 24, 140, 2);
    keySize->setObjectName("keyboardSize");
    connect(keySize, &ValueControl::valueChanged, this, [changeStyle](int v) { changeStyle([v](ViewerStyle& s) { s.keyboardSize = v; }); });
    keysGroup->add(new SettingRow("Piano floater keys", "How tall its keys are at most (they take up to 45% of the window); the falling notes get the rest.", keySize));
    auto* motion = new SegmentedControl(ViewerStyle::pianoMotionNames(), int(vs.pianoMotion));
    motion->setObjectName("pianoMotion");
    connect(motion, &SegmentedControl::changed, this, [changeStyle](int i) { changeStyle([i](ViewerStyle& v) { v.pianoMotion = ViewerStyle::PianoMotion(i); }); });
    keysGroup->add(new SettingRow("Piano floater notes", "Falling: the coming notes fall onto their keys. Ascending: each key played rises from it "
                                  "as a bar as long as it was held. Also in the floater's right-click menu.", motion));
    auto* keyOpacity = new ValueControl(30, 100, vs.keyboardOpacity, 100, "%", 30, 100, 5);
    keyOpacity->setObjectName("keyboardOpacity");
    connect(keyOpacity, &ValueControl::valueChanged, this, [changeStyle](int v) { changeStyle([v](ViewerStyle& s) { s.keyboardOpacity = v; }); });
    keysGroup->add(new SettingRow("Opacity", "Lower it to let the keys sit back.", keyOpacity));
    auto* keyColors = new SegmentedControl(ViewerStyle::keyColorNames(), int(vs.keyColors));
    keyColors->setObjectName("keyColors");
    connect(keyColors, &SegmentedControl::changed, this, [changeStyle](int i) { changeStyle([i](ViewerStyle& v) { v.keyColors = ViewerStyle::KeyColors(i); }); });
    keysGroup->add(new SettingRow("Key colors", "Theme: keys in the theme's own light and dark · Classic: ivory and ebony.", keyColors));
    auto* keyLit = new SegmentedControl(ViewerStyle::keyHighlightNames(), int(vs.keyHighlight));
    keyLit->setObjectName("keyHighlight");
    connect(keyLit, &SegmentedControl::changed, this, [changeStyle](int i) { changeStyle([i](ViewerStyle& v) { v.keyHighlight = ViewerStyle::KeyHighlight(i); }); });
    keysGroup->add(new SettingRow("Sounding keys", "Lit in the key light (below), or in the color of their note — notes, "
                                  "chord notes and run notes each in their syntax color.", keyLit));
    // The key light: a swatch (presets, any color), its exact hex, and back to the theme's. One
    // editor for the Visual Viewer's piano (and, unless it has its own, the Piano floater) and
    // one for the floater's own.
    auto keyLightEditor = [this, changeStyle](const char* name, QColor ViewerStyle::* field, std::function<QColor()> shown) {
        auto* w = new QWidget;
        auto* h = new QHBoxLayout(w);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(6);
        auto* hex = new QLineEdit;
        hex->setObjectName(QStringLiteral("%1Hex").arg(QLatin1String(name)));
        hex->setFixedWidth(92);
        hex->setFont(sheetFont(12));
        hex->setAlignment(Qt::AlignCenter);
        hex->setValidator(new QRegularExpressionValidator(QRegularExpression("#?[0-9A-Fa-f]{0,6}"), hex));
        hex->setToolTip("The exact color as #RRGGBB — type it and press Enter");
        auto* swatch = new ColorSwatch(shown());
        swatch->setObjectName(name);
        auto* reset = new Button("Theme", "undo", Button::Ghost, true);
        reset->setObjectName(QStringLiteral("%1Reset").arg(QLatin1String(name)));
        auto sync = [hex, swatch, reset, field, shown] {
            const QColor c = shown();
            swatch->setColor(c);
            if (!hex->hasFocus()) hex->setText(c.name().toUpper());
            reset->setVisible((ViewerStyle::current().*field).isValid());
        };
        auto apply = [changeStyle, field](const QColor& c) { changeStyle([&](ViewerStyle& v) { v.*field = c; }); };
        connect(swatch, &ColorSwatch::picked, w, [apply](const QColor& c) { apply(c); });
        connect(hex, &QLineEdit::editingFinished, w, [hex, apply, sync] {
            QString t = hex->text().trimmed();
            if (!t.startsWith('#')) t.prepend('#');
            const QColor c = QColor::fromString(t);
            if (t.size() == 7 && c.isValid()) apply(c);
            else { sync(); notifyInfo("Type a color as #RRGGBB, e.g. #6FAEF5"); }
        });
        connect(reset, &QAbstractButton::clicked, w, [apply] { apply(QColor()); });
        connect(&Bus::instance(), &Bus::viewerStyleChanged, w, sync);
        connect(&Theme::instance(), &Theme::changed, w, sync);
        h->addWidget(reset);
        h->addWidget(hex);
        h->addWidget(swatch);
        sync();
        return w;
    };
    keysGroup->add(new SettingRow("Key light", "The light on a sounding key, on both pianos. Theme: the theme's own (each theme has one; "
                                  "the Theme editor changes it). It's kept visible on white and black keys alike.",
                                  keyLightEditor("viewerKeyLight", &ViewerStyle::keyLight, [] { return ViewerStyle::current().keyLightFor(false); })));
    {
        auto* own = new Toggle(vs.floaterKeyLight.isValid());
        own->setObjectName("pianoFloaterOwnLight");
        auto* ownColor = keyLightEditor("viewerFloaterKeyLight", &ViewerStyle::floaterKeyLight,
                                        [] { return ViewerStyle::current().keyLightFor(true); });
        // Its Theme button means "the same as the key light" here.
        if (auto* back = ownColor->findChild<QAbstractButton*>("viewerFloaterKeyLightReset")) back->hide();
        auto* w = new QWidget;
        auto* h = new QHBoxLayout(w);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(10);
        h->addWidget(ownColor);
        h->addWidget(own);
        auto syncOwn = [own, ownColor] {
            const bool on = ViewerStyle::current().floaterKeyLight.isValid();
            own->setCheckedSilently(on);
            ownColor->setEnabled(on);
            if (auto* back = ownColor->findChild<QAbstractButton*>("viewerFloaterKeyLightReset")) back->hide();
        };
        connect(own, &QAbstractButton::toggled, w, [changeStyle](bool on) {
            changeStyle([on](ViewerStyle& v) { v.floaterKeyLight = on ? v.keyLightFor(false) : QColor(); });
        });
        connect(&Bus::instance(), &Bus::viewerStyleChanged, w, syncOwn);
        syncOwn();
        keysGroup->add(new SettingRow("Piano floater's own light", "Off: the Piano floater lights its keys in the key light above, like the "
                                      "Visual Viewer's piano. On: in a color of its own.", w));
    }
    auto* keyLabels = new Dropdown(ViewerStyle::keyLabelNames(), ViewerStyle::keyLabelNames()[int(vs.keyLabels)], "font");
    keyLabels->setObjectName("keyLabels");
    keyLabels->setDescriptions({"No labels on the keys.", "The note (C4) and, set apart, the key that plays it (t).",
                                "Only the computer key that plays each one (t, y, u …).", "Only the note on every white key (C4, D4 …)."});
    connect(keyLabels, &Dropdown::changed, this, [keyLabels, changeStyle] {
        changeStyle([&](ViewerStyle& v) { v.keyLabels = ViewerStyle::KeyLabels(std::max(0, keyLabels->currentIndex())); });
    });
    keysGroup->add(new SettingRow("Labels", "What the keys are labelled with, on both pianos (only where there's room).", keyLabels));
    place("viewer", keysGroup);

    // ------------------------------------------------------ floating viewer
    auto* floating = new SettingsGroup("Piano sheet viewer");
    m_anchors.insert("floating", floating);
    const FloatingSettings fs = FloatingSettings::load();
    auto changeFloating = [](const std::function<void(FloatingSettings&)>& fn) {
        FloatingSettings f = FloatingSettings::load();
        fn(f);
        f.save();
        emit Bus::instance().floatingSettingsChanged();
    };
    auto* layout = new Dropdown(FloatingSettings::layoutNames(), FloatingSettings::layoutNames()[int(fs.layout)], "grid");
    connect(layout, &Dropdown::changed, this, [layout, changeFloating] {
        changeFloating([&](FloatingSettings& f) { f.layout = FloatingSettings::Layout(std::max(0, layout->currentIndex())); });
    });
    floating->add(new SettingRow("Layout", "Playback bar: one line · Mini sheet: the notes around the current one · Expanded: the note view.", layout));
    auto* opacity = new QSpinBox;
    opacity->setRange(30, 100);
    opacity->setValue(qRound(fs.opacity * 100));
    opacity->setSuffix("%");
    opacity->setButtonSymbols(QAbstractSpinBox::NoButtons);
    opacity->setFixedWidth(96);
    opacity->setAlignment(Qt::AlignRight);
    opacity->setKeyboardTracking(false);
    connect(opacity, &QSpinBox::valueChanged, this, [changeFloating](int v) { changeFloating([v](FloatingSettings& f) { f.opacity = v / 100.0; }); });
    floating->add(new SettingRow("Opacity", "", opacity));
    auto* density = new SegmentedControl({"Roomy", "Normal", "Dense"}, fs.density);
    connect(density, &SegmentedControl::changed, this, [changeFloating](int i) { changeFloating([i](FloatingSettings& f) { f.density = i; }); });
    floating->add(new SettingRow("Note size", "Dense fits more notes.", density));
    auto floatToggle = [&](const QString& title, const QString& text, bool FloatingSettings::* field, const char* name) {
        auto* t = new Toggle(fs.*field);
        t->setObjectName(name);
        connect(t, &QAbstractButton::toggled, this, [changeFloating, field](bool on) { changeFloating([field, on](FloatingSettings& f) { f.*field = on; }); });
        floating->add(new SettingRow(title, text, t));
        return t;
    };
    floatToggle("Show previous notes", "", &FloatingSettings::showPrevious, "floatPrevious");
    floatToggle("Show upcoming notes", "", &FloatingSettings::showUpcoming, "floatUpcoming");
    floatToggle("Show controls", "Play, pause, previous, next, restart, stop and the playback mode.", &FloatingSettings::showControls, "floatControls");
    floatToggle("Show the mini timeline", "The whole sheet as a small waveform; click or drag it to move through the sheet.",
                &FloatingSettings::showTimeline, "floatTimeline");
    floatToggle("Always on top", "Stay above other windows, including the game.", &FloatingSettings::onTop, "floatOnTop");
    floatToggle("Lock position", "Can't be dragged or resized by accident.", &FloatingSettings::locked, "floatLocked");
    auto* through = floatToggle("Let clicks pass through", "Clicks go to the window underneath. Turn it off here or from the tray menu.",
                                &FloatingSettings::clickThrough, "floatClickThrough");
    connect(&Bus::instance(), &Bus::floatingSettingsChanged, through, [through] {
        through->setCheckedSilently(FloatingSettings::load().clickThrough);
    });
    const QStringList corners = {"top-right", "top-left", "bottom-right", "bottom-left"};
    const QStringList cornerNames = {"Top right", "Top left", "Bottom right", "Bottom left"};
    auto* corner = new Dropdown(cornerNames, cornerNames[std::max(0, int(corners.indexOf(fs.corner)))]);
    connect(corner, &Dropdown::changed, this, [corner, corners, changeFloating] {
        changeFloating([&](FloatingSettings& f) { f.corner = corners[std::max(0, corner->currentIndex())]; f.geometry = QRect(); });
    });
    floating->add(new SettingRow("Where it appears", "Choosing a corner moves it there the next time it opens.", corner));
    // Floating viewers: the piano sheet viewer and the floaters, all in one place, then the
    // piano sheet viewer's own options.
    auto* floaters = new SettingsGroup("Floating viewers");
    m_anchors.insert("floaters", floaters);
    auto& fm = FloaterManager::instance();
    auto* openFloat = new Button("Open", "window", Button::Secondary, true);
    openFloat->setObjectName("openPianoViewer");
    connect(openFloat, &QAbstractButton::clicked, [] { emit Bus::instance().openFloatingViewer(); });
    auto* pianoRow = new SettingRow("Piano sheet", "The sheet itself, in a small window that stays on screen over your game, even when "
                                    "shhh's own window is hidden. It never takes the keyboard from the game. Its options are below.", openFloat);
    floaters->add(pianoRow);
    m_anchors.insert("floating", pianoRow);
    for (const FloaterKind& k : fm.kinds()) {
        auto* open = new Button("Open", "plus", Button::Secondary, true);
        open->setObjectName("openFloater-" + k.id);
        open->setToolTip(QStringLiteral("Open a %1 floater — each press opens another").arg(k.title));
        const QString kid = k.id;
        connect(open, &QAbstractButton::clicked, this, [kid] { FloaterManager::instance().open(kid); });
        floaters->add(new SettingRow(k.title, k.description, open));
    }
    // Not streamable: every floating viewer (the piano sheet one too) hidden from recordings.
    auto* hideNew = new Toggle(fm.hideNewFromCapture());
    hideNew->setObjectName("floatersHideCapture");
    hideNew->setEnabled(CaptureExclusion::supported());
    connect(hideNew, &QAbstractButton::toggled, this, [](bool on) {
        FloaterManager::instance().setHideAllFromCapture(on);
        toast(on ? "Floating viewers are hidden from screen recordings" : "Floating viewers show in screen recordings again", "shield");
    });
    auto* captureRow = new SettingRow("Hide from screen recordings",
                                      CaptureExclusion::supported()
                                          ? QStringLiteral("Every floating viewer — open ones and new ones — stays on your screen but out of "
                                                           "screenshots, recordings and streams. Each can still be changed on its own (⋯ menu); "
                                                           "a shield shows on the ones hidden, and if Windows refuses for one, it says so.")
                                          : CaptureExclusion::unsupportedReason(), hideNew);
    floaters->add(captureRow);
    m_anchors.insert("floatersCapture", captureRow);
    // Hide every floater at once (and bring them back) — from anywhere, the game included.
    {
        auto* keys = new QKeySequenceEdit(fm.hotkey());
        keys->setObjectName("floatersHotkey");
        keys->setMaximumSequenceLength(1);
        keys->setClearButtonEnabled(true);
        keys->setFixedWidth(150);
        auto* hotkeyRow = new SettingRow("Hide or show all floaters",
                                         "This shortcut works everywhere, even while your game is in front: it hides every open "
                                         "floater, and pressing it again brings them back. Empty: no shortcut.", keys);
        connect(keys, &QKeySequenceEdit::editingFinished, this, [keys, hotkeyRow] {
            auto& m = FloaterManager::instance();
            QString err;
            if (keys->keySequence() == m.hotkey()) return;
            if (!m.setHotkey(keys->keySequence(), &err)) {
                notifyError(err);
                keys->setKeySequence(m.hotkey());
                return;
            }
            toast(keys->keySequence().isEmpty() ? QStringLiteral("No shortcut for the floaters")
                                                : QStringLiteral("%1 hides and shows the floaters").arg(keys->keySequence().toString(QKeySequence::NativeText)),
                  "keyboard");
        });
        floaters->add(hotkeyRow);
        m_anchors.insert("floatersHotkey", hotkeyRow);
        auto* both = new QWidget;
        auto* bh = new QHBoxLayout(both);
        bh->setContentsMargins(0, 0, 0, 0);
        bh->setSpacing(6);
        auto* hide = new Button("Hide all", "eye-off", Button::Secondary, true);
        hide->setObjectName("hideAllFloaters");
        connect(hide, &QAbstractButton::clicked, this, [] { FloaterManager::instance().hideAll(); });
        auto* show = new Button("Show all", "eye", Button::Secondary, true);
        show->setObjectName("showAllFloaters");
        connect(show, &QAbstractButton::clicked, this, [] { FloaterManager::instance().showAll(); });
        bh->addWidget(hide);
        bh->addWidget(show);
        floaters->add(new SettingRow("All floaters at once", "Hide all keeps them open, out of sight. Show all brings the hidden ones "
                                     "back — or, when none are open, the ones Close all closed last.", both));
    }
    auto* closeAll = new Button("Close all", "x", Button::Ghost, true);
    closeAll->setObjectName("closeAllFloaters");
    connect(closeAll, &QAbstractButton::clicked, this, [] { FloaterManager::instance().closeAll(); });
    auto* openRow = new SettingRow("Open now", {}, closeAll);
    floaters->add(openRow);
    auto syncFloaters = [openRow, closeAll] {
        const QVector<FloaterWindow*> open = FloaterManager::instance().openFloaters();
        QStringList names;
        for (FloaterWindow* w : open) names << (w->isVisible() ? w->title() : w->title() + QStringLiteral(" (hidden)"));
        openRow->descriptionLabel()->setText(open.isEmpty() ? QStringLiteral("None. They come back where they were when shhh starts again.")
                                                            : names.join(QStringLiteral(" · ")));
        closeAll->setEnabled(!open.isEmpty());
    };
    syncFloaters();
    connect(&fm, &FloaterManager::changed, floaters, syncFloaters);
    place("viewer", floaters);
    place("viewer", floating);

    auto* editing = new SettingsGroup("Editing");
    auto* autoSave = new Toggle(prefs.autoSave());
    autoSave->setObjectName("autoSave");
    connect(autoSave, &QAbstractButton::toggled, this, [](bool on) {
        Preferences::instance().setAutoSave(on);
        toast(on ? "Edits save themselves" : "Edits are saved when you press Save", "save");
    });
    editing->add(new SettingRow("Auto-save sheet edits",
        "While you edit a saved sheet, changes are stored a moment after you stop typing, and the Visual Viewer saves each "
        "change as you make it. Cancel (Revert in the Visual Viewer) still takes the sheet back to how it was, and every "
        "change stays in its history. Off: Save keeps your changes, Save as makes a new sheet of them.", autoSave));
    m_anchors.insert("editing", editing);
    auto* exportTag = new Tag("Use .json", Tag::Info, true);
    editing->add(new SettingRow("Exporting sheets", QString::fromUtf8(Library::kTextExportNote), exportTag));
    auto* guide = new Button("Notation guide", "sheets", Button::Secondary, true);
    connect(guide, &QAbstractButton::clicked, this, [this] { NotationGuideDialog::showFor(this); });
    editing->add(new SettingRow("How sheets are written", "Notes, chords, runs, pauses and bar lines.", guide));
    place("editing", editing);

    // ------------------------------------------------------ appearance
    m_themes = new ThemesPage;
    m_anchors.insert("appearance", m_themes);
    m_anchors.insert("themes", m_themes);
    m_anchors.insert("syntax", m_themes->syntaxSection());
    m_anchors.insert("glass", m_themes->glassSection());
    place("appearance", m_themes);

    // -------------------------------------------------------------- backups
    QWidget* backupsCard = nullptr;
    auto* backups = group("Backups", &backupsCard, QMargins(0, 4, 0, 4));
    m_anchors.insert("backups", backups);
    auto* bc = static_cast<Card*>(backupsCard);
    auto* freq = new Dropdown({"Off", "Daily", "Weekly"}, "Weekly", "clock");
    freq->setObjectName("backupFrequency");
    const auto f = Backups::instance().frequency();
    freq->setCurrent(f == Backups::Frequency::Off ? "Off" : f == Backups::Frequency::Daily ? "Daily" : "Weekly", false);
    connect(freq, &Dropdown::changed, this, [freq] {
        const int i = freq->currentIndex();
        Backups::instance().setFrequency(i == 0 ? Backups::Frequency::Off : i == 1 ? Backups::Frequency::Daily : Backups::Frequency::Weekly);
        if (i > 0) Backups::instance().maybeAutoBackup();
        toast(i == 0 ? "Automatic backups off" : QStringLiteral("Backing up %1").arg(freq->current().toLower()), "archive");
    });
    auto* freqRow = new SettingRow("Automatic backups",
        QStringLiteral("Made when shhh is running and one is due. The newest %1 automatic backups are kept; yours are never removed.")
            .arg(Backups::kKeepAutomatic), freq);
    bc->body()->addWidget(freqRow);
    bc->body()->addWidget(new Divider(false, 20));
    auto* where = new QWidget;
    auto* wh = new QHBoxLayout(where);
    wh->setContentsMargins(0, 0, 0, 0);
    wh->setSpacing(6);
    auto* change = new Button("Change…", "folder", Button::Secondary, true);
    connect(change, &QAbstractButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(window(), "Backup folder", Backups::instance().location());
        if (dir.isEmpty()) return;
        QString err;
        if (Backups::instance().setLocation(dir, &err)) toast("Backup folder changed", "folder");
        else notifyError(err);
    });
    auto* openBackups = new IconButton("arrow-up-right", "Open the backup folder", 32, 16);
    connect(openBackups, &QAbstractButton::clicked, this, [] { QDesktopServices::openUrl(QUrl::fromLocalFile(Backups::instance().location())); });
    wh->addWidget(change);
    wh->addWidget(openBackups);
    auto* locRow = new SettingRow("Backup folder", QDir::toNativeSeparators(Backups::instance().location()), where);
    bc->body()->addWidget(locRow);
    bc->body()->addWidget(new Divider(false, 20));
    auto* now = new QWidget;
    auto* nh = new QHBoxLayout(now);
    nh->setContentsMargins(0, 0, 0, 0);
    nh->setSpacing(6);
    auto* fromFile = new Button("Restore from file…", "upload", Button::Ghost, true);
    auto* backupNow = new Button("Back up now", "archive", Button::Primary, true);
    backupNow->setObjectName("backupNow");
    nh->addWidget(fromFile);
    nh->addWidget(backupNow);
    auto* nowRow = new SettingRow("Back up now",
        "Sheets with their details, collections, custom themes, playback history and settings — key bindings, profiles and "
        "your dashboard included. Sheet version history isn't included.", now);
    bc->body()->addWidget(nowRow);
    auto* listHost = new QWidget;
    m_backupList = new QVBoxLayout(listHost);
    m_backupList->setContentsMargins(20, 0, 20, 14);
    m_backupList->setSpacing(2);
    bc->body()->addWidget(listHost);
    place("application", backups);
    connect(backupNow, &QAbstractButton::clicked, this, [] {
        QString err;
        const QString path = Backups::instance().create("Manual", &err);
        if (path.isEmpty()) notifyError(err.isEmpty() ? QStringLiteral("Couldn't make the backup") : err);
        else toast("Backup made", "archive");
    });
    auto restore = [this](const QString& path) {
        const BackupInfo info = Backups::inspect(path);
        if (!info.valid) { notifyError(QStringLiteral("Can't restore this backup: %1").arg(info.problem)); return; }
        if (!Library::confirm(this, "Restore backup",
                QStringLiteral("Restore the backup from %1?").arg(info.created.toString("d MMMM yyyy, HH:mm")),
                QStringLiteral("It has %1 sheets, %2 collections, %3 custom themes and %4 sessions. Everything here now is "
                               "replaced, after a backup of it is made, so you can go back. shhh restarts to finish.")
                    .arg(info.sheets).arg(info.collections).arg(info.themes).arg(info.sessions),
                "Restore"))
            return;
        Autoplayer::instance().stop();
        QString err, safety;
        if (!Backups::instance().restore(path, &err, &safety)) { notifyError(err); return; }
        toast("Backup restored — restarting", "archive");
        QTimer::singleShot(600, [] { emit Bus::instance().requestRestart(); });
    };
    connect(fromFile, &QAbstractButton::clicked, this, [this, restore] {
        const QString path = QFileDialog::getOpenFileName(window(), "Restore a backup", Backups::instance().location(),
                                                          "shhh backups (*.shhhbackup)");
        if (!path.isEmpty()) restore(path);
    });
    connect(&Backups::instance(), &Backups::changed, this, [this, locRow] {
        locRow->descriptionLabel()->setText(QDir::toNativeSeparators(Backups::instance().location()));
        rebuildBackups();
    });
    m_restore = restore;

    // ----------------------------------------------------------- extensions
    QWidget* extCard = nullptr;
    auto* extensions = group("Extensions", &extCard);
    m_anchors.insert("extensions", extensions);
    auto* ec = static_cast<Card*>(extCard);
    auto* eh = new QHBoxLayout;
    eh->addWidget(makeLabel("Extensions add themes, command palette commands and sheets. They're descriptions only: shhh "
                            "never runs code from an extension, and each one gets only the permissions you allow when you "
                            "turn it on. Put an extension's folder in the extensions folder, then press Reload.",
                            12, QFont::Normal, "3", true), 1);
    auto* folder = new Button("Open folder", "folder", Button::Ghost, true);
    connect(folder, &QAbstractButton::clicked, this, [] { QDesktopServices::openUrl(QUrl::fromLocalFile(Extensions::instance().folder())); });
    auto* reload = new Button("Reload", "refresh", Button::Ghost, true);
    connect(reload, &QAbstractButton::clicked, this, [] {
        Extensions::instance().reload();
        toast(QStringLiteral("%1 extension%2 found").arg(Extensions::instance().all().size()).arg(Extensions::instance().all().size() == 1 ? "" : "s"), "puzzle");
    });
    eh->addWidget(folder, 0, Qt::AlignTop);
    eh->addWidget(reload, 0, Qt::AlignTop);
    ec->body()->addLayout(eh);
    ec->body()->addSpacing(10);
    auto* extHost = new QWidget;
    m_extensionList = new QVBoxLayout(extHost);
    m_extensionList->setContentsMargins(0, 0, 0, 0);
    m_extensionList->setSpacing(8);
    ec->body()->addWidget(extHost);
    place("application", extensions);
    connect(&Extensions::instance(), &Extensions::changed, this, &SettingsPage::rebuildExtensions);

    // ---------------------------------------------------------------- about
    auto* about = new SettingsGroup("About");
    about->add(new SettingRow(QStringLiteral("shhh %1").arg(SHHH_VERSION),
                              QStringLiteral("Virtual piano autoplayer for Windows · Qt %1 · C++20.").arg(qVersion()),
                              new Tag("Local only", Tag::Neutral, true)));
    place("application", about);

    // ------------------------------------------------------ settings per sheet
    auto* perSheet = new SettingsGroup("Settings per sheet");
    m_anchors.insert("persheet", perSheet);
    auto* remember = new Toggle(prefs.perSheetConfig());
    remember->setObjectName("perSheetConfig");
    connect(remember, &QAbstractButton::toggled, this, [](bool on) {
        Preferences::instance().setPerSheetConfig(on);
        const auto& a = Autoplayer::instance();
        if (on && !a.sheetId().isEmpty() && !a.hasDraft()) Configurations::instance().saveForSheet(a.sheetId());
        toast(on ? "Each sheet remembers its own settings" : "Sheets no longer remember settings as you change them", "layers");
    });
    connect(&prefs, &Preferences::changed, remember, [remember] { remember->setCheckedSilently(Preferences::instance().perSheetConfig()); });
    perSheet->add(new SettingRow("Remember settings for each sheet",
                                 "Mode, speed, pitch, the playback profile and both configurations are kept with the loaded sheet as you change "
                                 "them, and come back when you load it again. Key bindings stay the same for every sheet.", remember));
    auto* sheetActions = new QWidget;
    auto* sa = new QHBoxLayout(sheetActions);
    sa->setContentsMargins(0, 0, 0, 0);
    sa->setSpacing(6);
    m_sheetKeep = new Button("Keep with this sheet", "save", Button::Secondary, true);
    m_sheetKeep->setObjectName("sheetConfigKeep");
    m_sheetForget = new Button("Forget", "x", Button::Ghost, true);
    m_sheetForget->setObjectName("sheetConfigForget");
    connect(m_sheetKeep, &QAbstractButton::clicked, this, [] {
        const auto& a = Autoplayer::instance();
        if (Configurations::instance().saveForSheet(a.sheetId())) toast(QStringLiteral("“%1” keeps these settings").arg(a.sheetName()), "layers");
    });
    connect(m_sheetForget, &QAbstractButton::clicked, this, [] {
        const auto& a = Autoplayer::instance();
        if (Configurations::instance().forgetSheet(a.sheetId())) toast(QStringLiteral("“%1” uses whatever is set now").arg(a.sheetName()), "x");
    });
    sa->addWidget(m_sheetForget);
    sa->addWidget(m_sheetKeep);
    m_sheetConfigRow = new SettingRow("The loaded sheet", "", sheetActions);
    perSheet->add(m_sheetConfigRow);
    m_newSheetDefaults = new Dropdown({}, {}, "plus");
    m_newSheetDefaults->setObjectName("newSheetDefaults");
    connect(m_newSheetDefaults, &Dropdown::changed, this, [this] {
        Preferences::instance().setNewSheetDefaults(m_defaultsKeys.value(std::max(0, m_newSheetDefaults->currentIndex())));
    });
    perSheet->add(new SettingRow("New sheets start with",
                                 "Sheets you import, create or add from the Sheet Library get these settings as their own. A .json sheet "
                                 "that brings settings of its own keeps them.", m_newSheetDefaults));
    place("configs", perSheet);

    // ------------------------------------------------------ session and layouts
    auto* session = new SettingsGroup("Session");
    m_anchors.insert("workspace", session);
    auto* restoreSession = new Toggle(prefs.restoreSession());
    restoreSession->setObjectName("restoreSession");
    connect(restoreSession, &QAbstractButton::toggled, this, [](bool on) { Preferences::instance().setRestoreSession(on); });
    connect(&prefs, &Preferences::changed, restoreSession, [restoreSession] { restoreSession->setCheckedSilently(Preferences::instance().restoreSession()); });
    session->add(new SettingRow("Restore the previous session",
                                "shhh opens as you left it: window size and place, the sidebar, panels, the floating viewer, the sheet open in "
                                "Sheets, sheet windows and where the Visual Viewer was. With Open on set to Last opened page, the page too.",
                                restoreSession));
    auto* onTop = new Toggle(prefs.alwaysOnTop());
    onTop->setObjectName("settingsAlwaysOnTop");
    connect(onTop, &QAbstractButton::toggled, this, [](bool on) { Preferences::instance().setAlwaysOnTop(on); });
    connect(&prefs, &Preferences::changed, onTop, [onTop] { onTop->setCheckedSilently(Preferences::instance().alwaysOnTop()); });
    session->add(new SettingRow("Keep shhh on top", "The main window stays above other windows (the pin at the top does the same).", onTop));
    place("workspace", session);
    QWidget* layoutsCard = nullptr;
    auto* layouts = group("Layouts", &layoutsCard);
    m_anchors.insert("layouts", layouts);
    auto* lc = static_cast<Card*>(layoutsCard);
    auto* lIntro = new QHBoxLayout;
    lIntro->addWidget(makeLabel("A layout keeps how the window and its panels are arranged — size and place, the sidebar, the floating viewer, "
                                "dashboard sections, the Visual Viewer's panels — to switch between at once (the layout button at the top, "
                                "or the command palette).", 12, QFont::Normal, "3", true), 1);
    auto* saveLayout = new Button("Save current…", "plus", Button::Secondary, true);
    saveLayout->setObjectName("saveLayout");
    connect(saveLayout, &QAbstractButton::clicked, this, [this] { if (auto* win = qobject_cast<MainWindow*>(window())) win->saveLayoutAs(); });
    lIntro->addWidget(saveLayout, 0, Qt::AlignTop);
    lc->body()->addLayout(lIntro);
    lc->body()->addSpacing(10);
    auto* layoutHost = new QWidget;
    m_layoutList = new QVBoxLayout(layoutHost);
    m_layoutList->setContentsMargins(0, 0, 0, 0);
    m_layoutList->setSpacing(2);
    lc->body()->addWidget(layoutHost);
    place("workspace", layouts);

    // ------------------------------------------------------------- history
    auto* historyGroup = new SettingsGroup("Playback History");
    m_anchors.insert("playbackHistory", historyGroup);
    auto* record = new Toggle(prefs.historyEnabled());
    record->setObjectName("historyEnabled");
    connect(record, &QAbstractButton::toggled, this, [](bool on) {
        Preferences::instance().setHistoryEnabled(on);
        toast(on ? "New sessions are recorded again" : "New sessions won't be recorded — your history is kept", "history");
    });
    historyGroup->add(new SettingRow("Record playing sessions",
                                     "Each time you play, the session (sheet, time, notes, settings) is added to Playback History, which "
                                     "the Dashboard and Statistics use. Off: nothing new is recorded; sessions already there stay "
                                     "until you delete them.", record));
    QStringList keepNames;
    for (int d : Preferences::historyRetentionChoices())
        keepNames << (d == 0 ? QStringLiteral("For good") : d == 365 ? QStringLiteral("1 year") : QStringLiteral("%1 days").arg(d));
    auto* keepFor = new Dropdown(keepNames, keepNames.value(int(Preferences::historyRetentionChoices().indexOf(prefs.historyRetentionDays()))), "history");
    keepFor->setObjectName("historyRetention");
    connect(keepFor, &Dropdown::changed, this, [this, keepFor, keepNames] {
        const QList<int> choices = Preferences::historyRetentionChoices();
        const int days = choices.value(std::max(0, keepFor->currentIndex()));
        const int doomed = PlaybackHistory::instance().olderThan(days);
        // Deleting sessions can't be undone: say how many first.
        if (doomed > 0 && !Library::confirm(this, "Delete older sessions",
                QStringLiteral("Delete %1 session%2 older than %3?").arg(doomed).arg(doomed == 1 ? "" : "s").arg(keepNames.value(choices.indexOf(days))),
                "They're removed from Playback History and Statistics now, and can't be brought back. Newer sessions stay.", "Delete")) {
            keepFor->setCurrent(keepNames.value(int(choices.indexOf(Preferences::instance().historyRetentionDays()))), false);
            return;
        }
        Preferences::instance().setHistoryRetentionDays(days);
        if (doomed > 0) toast(QStringLiteral("%1 older session%2 deleted").arg(doomed).arg(doomed == 1 ? "" : "s"), "trash");
    });
    historyGroup->add(new SettingRow("Keep sessions for",
                                     "Sessions older than this are deleted automatically — when shhh starts, after each session and "
                                     "every hour. For good: nothing is deleted.", keepFor));
    auto* openHistory = new Button("Open history", "arrow-up-right", Button::Secondary, true);
    openHistory->setObjectName("openPlaybackHistory");
    connect(openHistory, &QAbstractButton::clicked, this, [] { navigateTo("history"); });
    auto* historyCount = new SettingRow("Recorded sessions", {}, openHistory);
    historyGroup->add(historyCount);
    auto syncHistory = [record, keepFor, keepNames, historyCount] {
        const Preferences& p = Preferences::instance();
        record->setCheckedSilently(p.historyEnabled());
        keepFor->setCurrent(keepNames.value(int(Preferences::historyRetentionChoices().indexOf(p.historyRetentionDays()))), false);
        const int n = int(PlaybackHistory::instance().all().size());
        historyCount->descriptionLabel()->setText(n == 0 ? QStringLiteral("None yet.")
                                            : QStringLiteral("%1 session%2, the oldest from %3.").arg(n).arg(n == 1 ? "" : "s")
                                                  .arg(PlaybackHistory::instance().all().last().started.toString("d MMM yyyy")));
    };
    syncHistory();
    connect(&prefs, &Preferences::changed, historyGroup, syncHistory);
    connect(&PlaybackHistory::instance(), &PlaybackHistory::changed, historyGroup, syncHistory);
    place("playhistory", historyGroup);

    connect(&Configurations::instance(), &Configurations::changed, &m_rebuildSoon, qOverload<>(&QTimer::start));
    connect(&WorkspaceStore::instance(), &WorkspaceStore::changed, &m_rebuildSoon, qOverload<>(&QTimer::start));
    connect(&Autoplayer::instance(), &Autoplayer::sheetChanged, &m_rebuildSoon, qOverload<>(&QTimer::start));
    connect(&SheetStateStore::instance(), &SheetStateStore::changed, &m_rebuildSoon, qOverload<>(&QTimer::start));
    connect(&PresetStore::instance(), &PresetStore::changed, &m_rebuildSoon, qOverload<>(&QTimer::start));
    connect(&prefs, &Preferences::changed, &m_rebuildSoon, qOverload<>(&QTimer::start));
    finish();

    // Every displayed value mirrors the saved preferences.
    auto sync = [=] {
        const auto& p = Preferences::instance();
        tray->setCheckedSilently(p.closeToTray());
        askExit->setCheckedSilently(p.confirmExit());
        consume->setCheckedSilently(p.consumeTrigger());
        loop->setCheckedSilently(p.loop());
        autoSave->setCheckedSilently(p.autoSave());
        reopen->setCheckedSilently(p.reopenLastSheet());
        startPage->setCurrent(pageNames[std::max(0, int(pageKeys.indexOf(p.startPage())))], false);
    };
    connect(&prefs, &Preferences::changed, this, sync);
    connect(&prefs, &Preferences::changed, this, [this] {
        if (!m_profileEditor->property("busy").toBool()) rebuildProfiles();
    });
    connect(&Bus::instance(), &Bus::revealSetting, this, &SettingsPage::reveal);
    rebuildProfiles();
    rebuildBackups();
    rebuildExtensions();
    rebuildPresets();
    syncRepeater();
    rebuildLayouts();
    rebuildSheetConfig();
    m_category.clear();
    showCategory(Paths::settings().value("settings/category", "playback").toString());
}

// ---------------------------------------------------------------- categories
QStringList SettingsPage::categoryKeys() {
    // In the navigator's order: the app and what it keeps · its look · playing.
    return {"application", "playhistory", "workspace", "configs", "shortcuts", "appearance", "playback", "repeater", "humanizer", "viewer", "editing"};
}

void SettingsPage::place(const QString& category, QWidget* group) {
    auto* section = static_cast<SettingsCategory*>(m_categories.value(category));
    Q_ASSERT(section);
    section->box()->addWidget(group);
}

void SettingsPage::showCategory(const QString& key) {
    const QString k = m_categories.contains(key) ? key : QStringLiteral("playback");
    const bool changed = k != m_category;
    m_category = k;
    for (auto it = m_chips.begin(); it != m_chips.end(); ++it) it.value()->setChecked(it.key() == k);
    for (auto it = m_categories.begin(); it != m_categories.end(); ++it) it.value()->setVisible(it.key() == k);
    Paths::settings().setValue("settings/category", k);
    if (!changed || !isVisible()) return;
    verticalScrollBar()->setValue(0);
    // A soft fade into the chosen category.
    if (Theme::motion()) {
        auto* fx = new QGraphicsOpacityEffect(m_categoryHost);
        fx->setOpacity(0.0);
        m_categoryHost->setGraphicsEffect(fx);
        auto* fade = new Tween(fx, [fx](double v) { fx->setOpacity(v); }, 180);
        connect(fade, &Tween::finished, m_categoryHost, [host = m_categoryHost] { host->setGraphicsEffect(nullptr); });
        fade->to(0.0, 1.0);
    }
}

QString SettingsPage::categoryOf(QWidget* w) const {
    for (QWidget* p = w; p; p = p->parentWidget())
        if (p->objectName().startsWith(QLatin1String("category-"))) return p->objectName().mid(9);
    return {};
}

// The navigator keeps to the top of the view as the page scrolls, within its column.
void SettingsPage::placeNav() {
    if (!m_nav || !m_navSlot || !widget()) return;
    m_nav->resize(m_navSlot->width(), m_nav->sizeHint().height());
    const int slotTop = m_navSlot->mapTo(widget(), QPoint(0, 0)).y();
    const int y = std::clamp(verticalScrollBar()->value() - slotTop + 16, 0, std::max(0, m_navSlot->height() - m_nav->height()));
    m_nav->move(0, y);
}

void SettingsPage::resizeEvent(QResizeEvent* e) {
    Page::resizeEvent(e);
    // In a narrow window the categories give their width to the settings beside them.
    const int width = this->width() < 780 ? SettingsNav::kCompact : SettingsNav::kWide;
    if (m_nav && m_navSlot->maximumWidth() != width) {
        static_cast<SettingsNav*>(m_nav)->setCompact(width == SettingsNav::kCompact);
        m_navSlot->setFixedWidth(width);
        m_navFrame->setSpacing(width == SettingsNav::kCompact ? 16 : 28);
    }
    placeNav();
}

bool SettingsPage::eventFilter(QObject* o, QEvent* e) {
    if (o == m_navSlot && (e->type() == QEvent::Resize || e->type() == QEvent::Move || e->type() == QEvent::Show)) placeNav();
    return Page::eventFilter(o, e);
}

// --------------------------------------------------------------- layouts
void SettingsPage::rebuildLayouts() {
    if (!m_layoutList) return;
    Library::clearLayout(m_layoutList);
    const auto& layouts = WorkspaceStore::instance().layouts();
    if (layouts.isEmpty()) {
        m_layoutList->addWidget(makeLabel("No layouts yet. Arrange the window the way you like it, then Save current.", 12, QFont::Normal, "3", true));
        return;
    }
    for (const SavedLayout& l : layouts) {
        auto* row = new QWidget;
        row->setObjectName("layout-" + l.name);
        auto* h = new QHBoxLayout(row);
        h->setContentsMargins(0, 6, 0, 6);
        h->setSpacing(8);
        h->addWidget(new IconView("layout", 15, "3"));
        auto* text = new QVBoxLayout;
        text->setSpacing(1);
        text->addWidget(makeLabel(l.name, 13, QFont::DemiBold));
        text->addWidget(makeLabel(QStringLiteral("Saved %1").arg(Library::relativeTime(l.saved)), 12, QFont::Normal, "3"));
        h->addLayout(text, 1);
        const QString name = l.name;
        auto* apply = new Button("Apply", "check", Button::Ghost, true);
        connect(apply, &QAbstractButton::clicked, this, [this, name] { if (auto* win = qobject_cast<MainWindow*>(window())) win->applySavedLayout(name); });
        auto* update = new IconButton("save", "Update it with the current layout", 28, 14);
        connect(update, &QAbstractButton::clicked, this, [this, name] {
            if (auto* win = qobject_cast<MainWindow*>(window())) {
                WorkspaceStore::instance().saveLayout(name, win->captureLayout());
                toast(QStringLiteral("Updated “%1”").arg(name), "layout");
            }
        });
        auto* ren = new IconButton("pen", "Rename", 28, 14);
        connect(ren, &QAbstractButton::clicked, this, [this, name] {
            const auto to = Library::askText(this, "Rename layout", "Name", name, "Rename");
            QString err;
            if (to && !WorkspaceStore::instance().renameLayout(name, *to, &err)) notifyError(err);
        });
        auto* del = new IconButton("trash", "Delete", 28, 14);
        connect(del, &QAbstractButton::clicked, this, [this, name] {
            if (!Library::confirm(this, "Delete layout", QStringLiteral("Delete the layout “%1”?").arg(name), "The window stays as it is.", "Delete")) return;
            WorkspaceStore::instance().removeLayout(name);
        });
        h->addWidget(apply);
        h->addWidget(update);
        h->addWidget(ren);
        h->addWidget(del);
        m_layoutList->addWidget(row);
    }
}

// ------------------------------------------------------- settings per sheet
void SettingsPage::rebuildSheetConfig() {
    if (!m_sheetConfigRow) return;
    const auto& ap = Autoplayer::instance();
    const QString id = ap.hasDraft() ? QString() : ap.sheetId();
    if (id.isEmpty()) {
        m_sheetConfigRow->descriptionLabel()->setText("No saved sheet is loaded in the Autoplayer.");
        m_sheetKeep->setEnabled(false);
        m_sheetForget->setEnabled(false);
    } else {
        const bool own = Configurations::instance().sheetHasConfig(id);
        m_sheetConfigRow->descriptionLabel()->setText(own ? QStringLiteral("“%1” has settings of its own: they're applied whenever it's loaded.").arg(ap.sheetName())
                                                          : QStringLiteral("“%1” uses whatever is set.").arg(ap.sheetName()));
        m_sheetKeep->setEnabled(true);
        m_sheetKeep->setText(own ? QStringLiteral("Update with the current settings") : QStringLiteral("Keep with this sheet"));
        m_sheetForget->setEnabled(own);
    }
    QStringList names{"Nothing — whatever is set", "The configuration at the time"};
    m_defaultsKeys = {QString(), QStringLiteral("current")};
    for (const PlaybackPreset& p : PresetStore::instance().all()) {
        names << QStringLiteral("Preset: %1").arg(p.name);
        m_defaultsKeys << p.id;
    }
    const int at = std::max(0, int(m_defaultsKeys.indexOf(Preferences::instance().newSheetDefaults())));
    m_newSheetDefaults->setOptions(names, names.value(at));
}

void SettingsPage::rebuildRepeaterKeys() {
    auto* layout = m_repeaterKeys->layout();
    Library::clearLayout(layout);
    const auto& prefs = Preferences::instance();
    const KeyRepeater r = prefs.keyRepeater();
    for (quint32 vk : prefs.keys(Preferences::Action::Trigger)) {
        auto* name = new KeyCap(Keys::name(vk), 26);
        layout->addWidget(name);
        auto* b = new Toggle(r.keys.isEmpty() || r.keys.contains(vk));
        b->setObjectName(QStringLiteral("repeaterKey-%1").arg(vk));
        b->setToolTip(QStringLiteral("Holding %1 repeats").arg(Keys::name(vk)));
        connect(b, &QAbstractButton::toggled, this, [vk](bool on) {
            KeyRepeater k = Preferences::instance().keyRepeater();
            QList<quint32> chosen = k.keys.isEmpty() ? Preferences::instance().keys(Preferences::Action::Trigger) : k.keys;
            if (on && !chosen.contains(vk)) chosen << vk;
            if (!on) chosen.removeAll(vk);
            if (chosen.isEmpty()) {
                notifyInfo("At least one trigger key repeats — turn the Key Repeater off to stop all of them");
                QTimer::singleShot(0, [] { emit Preferences::instance().changed(); });
                return;
            }
            // Every trigger key chosen is stored as "all", so keys added later repeat too.
            k.keys = chosen.size() == Preferences::instance().keys(Preferences::Action::Trigger).size() ? QList<quint32>{} : chosen;
            Preferences::instance().setKeyRepeater(k);
        });
        layout->addWidget(b);
        static_cast<QHBoxLayout*>(layout)->addSpacing(10);
    }
}

void SettingsPage::rebuildPresets() {
    if (!m_presetList) return;
    Library::clearLayout(m_presetList);
    auto& store = PresetStore::instance();
    if (store.all().isEmpty()) {
        m_presetList->addWidget(makeLabel("No presets yet. Set the mode, speed, configuration profiles and so on the way you like, then "
                                          "save them here.", 12, QFont::Normal, "3", true));
        return;
    }
    const QString inUse = store.matching();
    // Presets filed by category (folders), then those in none.
    QStringList folders = store.categories();
    folders << QString();
    for (const QString& folder : folders) {
        QVector<PlaybackPreset> in;
        for (const PlaybackPreset& p : store.all()) if (p.category == folder) in << p;
        if (in.isEmpty()) continue;
        if (folders.size() > 1) {
            auto* head = new QWidget;
            head->setObjectName("presetCategory-" + folder);
            auto* hh = new QHBoxLayout(head);
            hh->setContentsMargins(0, m_presetList->count() ? 10 : 0, 0, 2);
            hh->setSpacing(6);
            hh->addWidget(new IconView(folder.isEmpty() ? "list" : "folder", 14, "3"));
            hh->addWidget(makeLabel(folder.isEmpty() ? QStringLiteral("No category") : folder, 12, QFont::DemiBold, "2"));
            hh->addWidget(makeLabel(QString::number(in.size()), 12, QFont::Normal, "3"));
            hh->addStretch();
            if (!folder.isEmpty()) {
                auto* ren = new IconButton("pen", QStringLiteral("Rename the category “%1”").arg(folder), 26, 13);
                connect(ren, &QAbstractButton::clicked, this, [this, folder] {
                    const auto to = Library::askText(this, "Rename category", "Name", folder, "Rename");
                    if (to && !to->trimmed().isEmpty()) PresetStore::instance().renameCategory(folder, *to);
                });
                auto* ungroup = new IconButton("x", QStringLiteral("Take the presets out of “%1”").arg(folder), 26, 13);
                connect(ungroup, &QAbstractButton::clicked, this, [folder] { PresetStore::instance().renameCategory(folder, {}); });
                hh->addWidget(ren);
                hh->addWidget(ungroup);
            }
            m_presetList->addWidget(head);
        }
        for (const PlaybackPreset& p : in) {
            auto* row = new QWidget;
            row->setObjectName("preset-" + p.id);
            auto* h = new QHBoxLayout(row);
            h->setContentsMargins(folders.size() > 1 ? 20 : 0, 6, 0, 6);
            h->setSpacing(6);
            auto* text = new QVBoxLayout;
            text->setSpacing(1);
            auto* nameLine = new QHBoxLayout;
            nameLine->setSpacing(8);
            nameLine->addWidget(makeLabel(p.name, 13, QFont::DemiBold));
            if (p.id == inUse) nameLine->addWidget(new Tag("In use", Tag::Success, true));
            nameLine->addStretch();
            text->addLayout(nameLine);
            text->addWidget(makeLabel(p.summary(), 12, QFont::Normal, "3", true));
            h->addLayout(text, 1);
            auto* use = new Button("Use", "check", Button::Ghost, true);
            use->setEnabled(p.id != inUse);
            connect(use, &QAbstractButton::clicked, this, [id = p.id, name = p.name] {
                const QStringList missing = PresetStore::instance().apply(id);
                if (missing.isEmpty()) toast(QStringLiteral("Preset: %1").arg(name), "check");
                else notifyInfo(QStringLiteral("Preset %1 applied, except %2 (deleted) — the current one was kept").arg(name, missing.join(", ")));
            });
            auto* file = new IconButton("folder", "Category: file this preset in a folder", 28, 14);
            file->setObjectName("presetFolder-" + p.id);
            connect(file, &QAbstractButton::clicked, this, [this, file, id = p.id, current = p.category] {
                Menu m(this);
                m.add("No category", current.isEmpty() ? "check" : QString(), {}, [id] { PresetStore::instance().setCategory(id, {}); });
                const QStringList cats = PresetStore::instance().categories();
                if (!cats.isEmpty()) m.addSeparator();
                for (const QString& c : cats)
                    m.add(c, c == current ? "check" : "folder", {}, [id, c] { PresetStore::instance().setCategory(id, c); });
                m.addSeparator();
                m.add("New category…", "plus", {}, [this, id] {
                    const auto name = Library::askText(this, "New category", "Name", "My category", "Create");
                    if (name && !name->trimmed().isEmpty()) PresetStore::instance().setCategory(id, *name);
                });
                m.popupBelow(file, true);
            });
            auto* update = new IconButton("save", "Save the current settings into this preset", 28, 14);
            connect(update, &QAbstractButton::clicked, this, [id = p.id, name = p.name] {
                PlaybackPreset now = PresetStore::capture(name);
                now.id = id;
                PresetStore::instance().update(now);
                toast(QStringLiteral("Updated %1").arg(name), "save");
            });
            auto* ren = new IconButton("pen", "Rename", 28, 14);
            connect(ren, &QAbstractButton::clicked, this, [this, id = p.id, name = p.name] {
                const auto n = Library::askText(this, "Rename preset", "Name", name, "Rename");
                QString err;
                if (n && !PresetStore::instance().rename(id, *n, &err)) notifyError(err);
            });
            auto* del = new IconButton("trash", "Delete", 28, 14);
            connect(del, &QAbstractButton::clicked, this, [this, id = p.id, name = p.name] {
                if (!Library::confirm(this, "Delete preset", QStringLiteral("Delete “%1”?").arg(name),
                                      "The settings it refers to (profiles and so on) are kept.", "Delete"))
                    return;
                PresetStore::instance().remove(id);
            });
            h->addWidget(use);
            h->addWidget(file);
            h->addWidget(update);
            h->addWidget(ren);
            h->addWidget(del);
            m_presetList->addWidget(row);
        }
    }
}

SettingsPage::~SettingsPage() = default;

void SettingsPage::reveal(const QString& setting) {
    // A profile to edit (from the profile picker): its editor opens in Playback profiles.
    if (setting.startsWith(QLatin1String("profile:"))) {
        m_profileEditor->setProperty("editing", setting.mid(8));
        rebuildProfiles();
        reveal(QStringLiteral("profiles"));
        return;
    }
    QWidget* target = setting == "trigger" ? static_cast<QWidget*>(m_triggerRow)
                    : setting == "restart" ? static_cast<QWidget*>(m_restartRow)
                    : setting == "pause" ? static_cast<QWidget*>(m_pauseRow) : m_anchors.value(setting);
    if (!target) return;   // other pages reveal their own settings
    // Its category comes into view first.
    const QString cat = categoryOf(target);
    if (!cat.isEmpty() && m_category != cat) showCategory(cat);
    // The setting lights up at once; the scroll waits for the page's entrance motion to
    // settle so its target is final (and lights it again, in case that took a while).
    if (auto* row = qobject_cast<SettingRow*>(target)) row->flash();
    QTimer::singleShot(Theme::ms(260) + 20, this, [this, target] {
        ensureWidgetVisible(target, 0, 80);
        if (auto* row = qobject_cast<SettingRow*>(target)) row->flash();
    });
}

void SettingsPage::rebuildProfiles() {
    Library::clearLayout(m_profileList);
    Library::clearLayout(m_profileEditor->layout());
    auto& prefs = Preferences::instance();
    const QString active = prefs.activeProfileId();
    const QString editing = m_profileEditor->property("editing").toString();
    for (const PlaybackProfile& p : prefs.profiles()) {
        auto* row = new QWidget;
        row->setObjectName("profile-" + p.id);
        auto* h = new QHBoxLayout(row);
        h->setContentsMargins(0, 4, 0, 4);
        h->setSpacing(10);
        auto* use = new Button(p.id == active ? "In use" : "Use", p.id == active ? "check-circle" : "circle", Button::Secondary, true);
        use->setEnabled(p.id != active);
        const QString id = p.id;
        connect(use, &QAbstractButton::clicked, this, [id] {
            Preferences::instance().setActiveProfile(id);
            toast(QStringLiteral("Profile: %1").arg(Preferences::instance().activeProfile().name), "activity");
        });
        use->setFixedWidth(84);
        h->addWidget(use);
        auto* text = new QVBoxLayout;
        text->setSpacing(1);
        auto* nameLine = new QHBoxLayout;
        nameLine->setSpacing(8);
        nameLine->addWidget(makeLabel(p.name, 13, QFont::Medium));
        if (p.builtin) nameLine->addWidget(new Tag("Built in"), 0, Qt::AlignVCenter);
        nameLine->addStretch();
        text->addLayout(nameLine);
        text->addWidget(makeLabel(profileSummary(p), 12, QFont::Normal, "3"));
        h->addLayout(text, 1);
        if (!p.builtin) {
            auto* edit = new IconButton("pen", QStringLiteral("Edit %1").arg(p.name), 30, 15);
            connect(edit, &QAbstractButton::clicked, this, [this, id] {
                m_profileEditor->setProperty("editing", m_profileEditor->property("editing").toString() == id ? QString() : id);
                rebuildProfiles();
            });
            h->addWidget(edit);
        }
        auto* dup = new IconButton("copy", QStringLiteral("Duplicate %1").arg(p.name), 30, 15);
        connect(dup, &QAbstractButton::clicked, this, [this, p] {
            auto& pr = Preferences::instance();
            const QString nid = pr.createProfile(pr.uniqueProfileName(p.name + " copy"), p);
            m_profileEditor->setProperty("editing", nid);
            rebuildProfiles();
            toast("Profile duplicated", "copy");
        });
        h->addWidget(dup);
        if (!p.builtin) {
            auto* del = new IconButton("trash", QStringLiteral("Delete %1").arg(p.name), 30, 15);
            connect(del, &QAbstractButton::clicked, this, [this, id, name = p.name] {
                if (!Library::confirm(this, "Delete profile", QStringLiteral("Delete the profile “%1”?").arg(name),
                                      "Past sessions in your history keep its name.", "Delete"))
                    return;
                Preferences::instance().removeProfile(id);
                toast("Profile deleted", "trash");
            });
            h->addWidget(del);
        }
        m_profileList->addWidget(row);
    }

    // Editor for the chosen custom profile.
    PlaybackProfile cur;
    bool found = false;
    for (const auto& p : prefs.profiles()) if (p.id == editing && !p.builtin) { cur = p; found = true; }
    if (!found) { m_profileEditor->setProperty("editing", QString()); return; }
    auto* box = new Card(QMargins(16, 14, 16, 14), false, 8);
    box->setObjectName("profileEditor");
    auto* grid = new QGridLayout;
    grid->setHorizontalSpacing(14);
    grid->setVerticalSpacing(8);
    auto* name = new QLineEdit(cur.name);
    name->setMaxLength(40);
    auto* hold = spin(5, 500, cur.holdMs, " ms");
    auto* repeat = spin(1, 10, cur.repeat, "×");
    grid->addWidget(makeLabel("Name", 12, QFont::Medium, "2"), 0, 0);
    grid->addWidget(name, 0, 1);
    grid->addWidget(makeLabel("Key hold time", 12, QFont::Medium, "2"), 1, 0);
    grid->addWidget(hold, 1, 1, Qt::AlignLeft);
    grid->addWidget(makeLabel("Raise it if a game misses notes.", 12, QFont::Normal, "3"), 1, 2);
    grid->addWidget(makeLabel("Strike each note", 12, QFont::Medium, "2"), 2, 0);
    grid->addWidget(repeat, 2, 1, Qt::AlignLeft);
    grid->addWidget(makeLabel("Some games need repeated strikes.", 12, QFont::Normal, "3"), 2, 2);
    grid->setColumnStretch(2, 1);
    box->body()->addLayout(grid);
    auto* actions = new QHBoxLayout;
    actions->addStretch();
    auto* cancel = new Button("Close", {}, Button::Ghost, true);
    connect(cancel, &QAbstractButton::clicked, this, [this] { m_profileEditor->setProperty("editing", QString()); rebuildProfiles(); });
    auto* save = new Button("Save profile", "save", Button::Primary, true);
    connect(save, &QAbstractButton::clicked, this, [this, cur, name, hold, repeat] {
        PlaybackProfile p = cur;
        p.name = name->text();
        p.holdMs = hold->value();
        p.repeat = repeat->value();
        QString err;
        m_profileEditor->setProperty("busy", true);
        const bool ok = Preferences::instance().updateProfile(p, &err);
        m_profileEditor->setProperty("busy", false);
        if (!ok) { notifyError(err); return; }
        m_profileEditor->setProperty("editing", QString());
        rebuildProfiles();
        toast(QStringLiteral("Saved “%1”").arg(p.name.simplified()), "activity");
    });
    actions->addWidget(cancel);
    actions->addWidget(save);
    box->body()->addLayout(actions);
    m_profileEditor->layout()->addWidget(box);
}

void SettingsPage::rebuildBackups() {
    Library::clearLayout(m_backupList);
    const auto list = Backups::instance().list();
    if (list.isEmpty()) {
        m_backupList->addWidget(makeLabel("No backups in this folder yet.", 12, QFont::Normal, "3"));
        return;
    }
    m_backupList->addWidget(makeLabel(QStringLiteral("%1 BACKUP%2").arg(list.size()).arg(list.size() == 1 ? "" : "S"),
                                      11, QFont::DemiBold, "3", false, false, 0.6));
    int shown = 0;
    for (const BackupInfo& b : list) {
        if (++shown > 12) break;
        auto* row = new QHBoxLayout;
        row->setContentsMargins(0, 6, 0, 6);
        row->setSpacing(10);
        row->addWidget(new IconView(b.valid ? "archive" : "info", 15, b.valid ? "3" : "1"), 0, Qt::AlignTop);
        auto* text = new QVBoxLayout;
        text->setSpacing(1);
        const QString when = b.created.isValid() ? b.created.toString("d MMM yyyy, HH:mm") : QFileInfo(b.path).fileName();
        text->addWidget(makeLabel(QStringLiteral("%1 · %2").arg(when, b.reason.isEmpty() ? "Backup" : b.reason), 13, QFont::Medium));
        text->addWidget(makeLabel(b.valid ? QStringLiteral("%1 sheets · %2 collections · %3 themes · %4 sessions · %5")
                                                .arg(b.sheets).arg(b.collections).arg(b.themes).arg(b.sessions).arg(formatBytes(b.bytes))
                                          : QStringLiteral("Can't be restored: %1").arg(b.problem),
                                  12, QFont::Normal, b.valid ? "3" : "1", true));
        row->addLayout(text, 1);
        if (b.valid) {
            auto* restore = new Button("Restore", "undo", Button::Ghost, true);
            const QString path = b.path;
            connect(restore, &QAbstractButton::clicked, this, [this, path] { if (m_restore) m_restore(path); });
            row->addWidget(restore, 0, Qt::AlignTop);
        }
        auto* del = new IconButton("trash", "Delete this backup", 30, 15);
        const QString path = b.path;
        connect(del, &QAbstractButton::clicked, this, [this, path, when] {
            if (!Library::confirm(this, "Delete backup", QStringLiteral("Delete the backup from %1?").arg(when),
                                  "The file is removed. This can't be undone.", "Delete"))
                return;
            QString err;
            if (Backups::instance().remove(path, &err)) toast("Backup deleted", "trash");
            else notifyError(err);
        });
        row->addWidget(del, 0, Qt::AlignTop);
        m_backupList->addLayout(row);
    }
}

void SettingsPage::rebuildExtensions() {
    Library::clearLayout(m_extensionList);
    const auto& all = Extensions::instance().all();
    if (all.isEmpty()) {
        m_extensionList->addWidget(makeLabel("No extensions installed.", 12, QFont::Normal, "3"));
        return;
    }
    const auto perms = Extensions::permissionDescriptions();
    for (const ExtensionInfo& x : all) {
        auto* box = new Card(QMargins(16, 12, 16, 12), false, 4);
        box->setObjectName("extension-" + x.id);
        auto* h = new QHBoxLayout;
        h->setSpacing(10);
        h->addWidget(new IconView("puzzle", 16, "2"), 0, Qt::AlignTop);
        auto* text = new QVBoxLayout;
        text->setSpacing(2);
        text->addWidget(makeLabel(QStringLiteral("%1%2").arg(x.name, x.version.isEmpty() ? QString() : "  " + x.version), 13, QFont::Medium));
        QString meta = x.author.isEmpty() ? QString() : QStringLiteral("by %1").arg(x.author);
        if (!x.description.isEmpty()) meta += (meta.isEmpty() ? "" : " · ") + x.description;
        if (!meta.isEmpty()) text->addWidget(makeLabel(meta, 12, QFont::Normal, "3", true));
        if (!x.valid) {
            text->addWidget(makeLabel(QStringLiteral("Can't be used: %1").arg(x.problem), 12, QFont::Normal, "1", true));
        } else {
            QStringList what;
            if (!x.themes.isEmpty()) what << QStringLiteral("%1 theme%2").arg(x.themes.size()).arg(x.themes.size() == 1 ? "" : "s");
            if (!x.commands.isEmpty()) what << QStringLiteral("%1 command%2").arg(x.commands.size()).arg(x.commands.size() == 1 ? "" : "s");
            if (!x.sheets.isEmpty()) what << QStringLiteral("%1 sheet%2").arg(x.sheets.size()).arg(x.sheets.size() == 1 ? "" : "s");
            if (!what.isEmpty()) text->addWidget(makeLabel("Adds " + what.join(", ") + ".", 12, QFont::Normal, "2"));
            QStringList asked;
            for (const QString& p : x.permissions) asked << "· " + perms.value(p);
            text->addWidget(makeLabel(asked.isEmpty() ? QStringLiteral("Needs no permissions.")
                                                      : QStringLiteral("Permissions:\n") + asked.join('\n'), 12, QFont::Normal, "3", true));
            if (!x.ignored.isEmpty())
                text->addWidget(makeLabel(QStringLiteral("Not supported yet, ignored: %1").arg(x.ignored.join(", ")), 12, QFont::Normal, "3", true));
        }
        h->addLayout(text, 1);
        auto* toggle = new Toggle(x.enabled);
        toggle->setEnabled(x.valid);
        const QString id = x.id, name = x.name;
        const QStringList asked = x.permissions;
        connect(toggle, &QAbstractButton::toggled, this, [this, toggle, id, name, asked, perms](bool on) {
            if (on && !asked.isEmpty()) {
                QStringList lines;
                for (const QString& p : asked) lines << "• " + perms.value(p);
                if (!Library::confirm(this, "Turn on extension", QStringLiteral("Allow “%1” to:").arg(name), lines.join('\n'),
                                      "Allow and turn on", false)) {
                    toggle->setCheckedSilently(false);
                    return;
                }
            }
            QString err;
            if (!Extensions::instance().setEnabled(id, on, &err)) { notifyError(err); toggle->setCheckedSilently(!on); return; }
            toast(on ? QStringLiteral("“%1” is on").arg(name) : QStringLiteral("“%1” is off").arg(name), "puzzle");
        });
        h->addWidget(toggle, 0, Qt::AlignTop);
        box->body()->addLayout(h);
        if (x.valid && x.enabled && !x.sheets.isEmpty()) {
            auto* add = new Button(QStringLiteral("Add its sheets to your library…"), "plus", Button::Ghost, true);
            connect(add, &QAbstractButton::clicked, this, [this, id] {
                const ExtensionInfo* e = Extensions::instance().find(id);
                if (!e) return;
                QStringList names;
                for (const auto& s : e->sheets) names << "• " + s.name;
                if (!Library::confirm(this, "Add sheets", QStringLiteral("Add %1 sheet%2 from “%3”?").arg(e->sheets.size())
                                          .arg(e->sheets.size() == 1 ? "" : "s", e->name),
                                      names.join('\n') + "\n\nExisting sheets aren't changed; names are made unique.", "Add", false))
                    return;
                int added = 0;
                for (const auto& s : e->sheets)
                    added += !SheetStore::instance().create(SheetStore::instance().uniqueName(s.name), s.text).isEmpty();
                toast(QStringLiteral("Added %1 sheet%2").arg(added).arg(added == 1 ? "" : "s"), "plus");
            });
            box->body()->addWidget(add, 0, Qt::AlignLeft);
        }
        m_extensionList->addWidget(box);
    }
}
