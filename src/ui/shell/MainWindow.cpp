#include "MainWindow.h"
#include "PageList.h"
#include "AboutDialog.h"
#include "ui/recording/RecordingDialogs.h"
#include "core/Recorder.h"
#include "CommandPalette.h"
#include "SheetWindow.h"
#include "Sidebar.h"
#include "CompactPages.h"
#include "ui/Glass.h"
#include "TopBar.h"
#include "Tray.h"
#include "UpdateDialog.h"
#include "ui/AppShortcuts.h"
#include "ui/viewer/FloatingViewer.h"
#include "ui/viewer/Floaters.h"
#include "ui/viewer/ListeningFloater.h"
#include "ui/viewer/SessionFloaters.h"
#include "core/Autoplayer.h"
#include "core/Presets.h"
#include "core/SheetDocument.h"
#include "ui/viewer/NoteWorkspace.h"
#include "core/Backups.h"
#include "core/Configurations.h"
#include "core/WorkspaceStore.h"
#include "core/humanize/Studio.h"
#include "core/update/Updater.h"
#include "ui/viewer/RollView.h"
#include "ui/transcribe/TranscribePage.h"
#include "ui/components/DesktopNotice.h"
#include "ui/transcribe/LibreScorePage.h"
#include "ui/transcribe/MidiImporterPage.h"
#include "ui/audio/AudioReaderPage.h"
#include "ui/video/VideoReaderPage.h"
#include "ui/viewer/ViewerStyle.h"
#include "core/Bus.h"
#include "core/Collections.h"
#include "core/Extensions.h"
#include "core/Notation.h"
#include "core/Paths.h"
#include "core/Preferences.h"
#include "core/Recovery.h"
#include "core/SheetStore.h"
#include "ui/Icons.h"
#include "ui/SheetEditor.h"
#include "ui/Theme.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/components/FocusKeeper.h"
#include "ui/library/LibraryWidgets.h"
#include "ui/pages/Pages.h"
#include "ui/pages/HumanizationPage.h"
#include "ui/pages/ThemeEditor.h"

#include <QApplication>
#include <QPointer>
#include <QFileDialog>
#include <QGraphicsOpacityEffect>
#include <QJsonArray>
#include <QPropertyAnimation>
#include <QScreen>
#include <QJsonObject>
#include <QLabel>
#ifdef Q_OS_WIN
#include <windows.h>
#endif
#include <QStandardPaths>
#include <iterator>
#include "core/Humanizer.h"
#include "core/Input.h"
#include <QCheckBox>
#include <QCloseEvent>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QPainter>
#include <QProcess>
#include <QPushButton>
#include <QScreen>
#include <QSessionManager>
#include <QShortcut>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>

Workspace::Workspace(QWidget* parent) : QFrame(parent) {
    m_stack = new QStackedWidget;
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(1, 1, 1, 1);
    v->addWidget(m_stack);
}

void Workspace::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    roundRect(p, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 12, Glass::instance().surface(t.sheet, Glass::Layer::Workspace, this), t.border);
}

QStringList MainWindow::pageOrder() {
    QStringList keys;
    for (const PageInfo& p : pageList()) keys << p.key;
    return keys;
}

static QStringList digitOrder() {
    QStringList order = MainWindow::pageOrder();
    order.removeAll(QStringLiteral("transcribe"));
    order.removeAll(QStringLiteral("audio"));
    order.removeAll(QStringLiteral("video"));
    order.removeAll(QStringLiteral("piano"));
    order.removeAll(QStringLiteral("humanization"));
    order.removeAll(QStringLiteral("midi"));
    order.removeAll(QStringLiteral("librescore"));
    return order;
}

QString MainWindow::pageForDigit(int index) { return digitOrder().value(index); }

int MainWindow::digitForPage(const QString& key) {
    const int i = int(digitOrder().indexOf(key));
    return i >= 0 && i < 10 ? i : -1;
}

MainWindow::MainWindow() {
    setWindowTitle("shhh");
    setWindowIcon(QIcon(Logo::appIcon(256)));
    setMinimumSize(520, 400);
    Autoplayer::instance().typingHere = [] {
        const QWidget* f = QApplication::focusWidget();
        return f && !f->property("readOnly").toBool() && (f->inherits("QPlainTextEdit") || f->inherits("QTextEdit") || f->inherits("QLineEdit") || f->inherits("QAbstractSpinBox"));
    };
    Autoplayer::instance().stepAside = [] { return FocusKeeper::stepAside(); };
    Windows::watchFront();
    connect(&Recorder::instance(), &Recorder::stateChanged, this, [](Recorder::State s) {
        static Recorder::State before = Recorder::State::Idle;
        const bool started = s == Recorder::State::Recording && before == Recorder::State::Idle;
        before = s;
        if (started && Recordings::showFloaterOnStart()) Recordings::showFloater();
    });

    m_root = new GlassRoot;
    m_root->setObjectName("Root");
    setProperty("glassBackdrop", true);
    m_root->setFocusPolicy(Qt::ClickFocus);
    setCentralWidget(m_root);
    auto* v = new QVBoxLayout(m_root);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    m_topbar = new TopBar;
    v->addWidget(m_topbar);
    auto* body = new QHBoxLayout;
    body->setContentsMargins(0, 0, 10, 10);
    body->setSpacing(0);
    m_sidebarSlot = new QWidget;
    m_sidebarSlot->setObjectName("sidebarSlot");
    m_sidebarSlot->setFixedWidth(Sidebar::Expanded);
    body->addWidget(m_sidebarSlot);
    m_sheet = new Workspace;
    body->addWidget(m_sheet, 1);
    v->addLayout(body, 1);
    m_compactWin = new CompactWindow(this);
    connect(m_compactWin, &CompactWindow::expandRequested, this, [this] { setCompact(false); });
    connect(m_compactWin, &CompactWindow::closeRequested, this, [this] { handleClose(); });
    connect(&Bus::instance(), &Bus::setCompactWindow, this, [this](bool on) { setCompact(on); });
    Paths::settings().setValue(QStringLiteral("window/compact"), false);
    m_scrim = new QWidget(m_root);
    m_scrim->setObjectName("sidebarScrim");
    m_scrim->hide();
    m_sidebar = new Sidebar(m_root);
    m_sidebar->installEventFilter(this);
    m_sidebarSlot->installEventFilter(this);
    m_scrim->installEventFilter(this);

    addPage(new DashboardPage);
    addPage(new AutoplayerPage);
    addPage(new ViewerPage);
    addPage(new PianoVisualizerPage);
    addPage(new HumanizerPage);
    addPage(new HumanizationPage);
    addPage(new LibraryPage);
    addPage(new SheetsPage);
    addPage(new CollectionsPage);
    addPage(new HistoryPage);
    addPage(new StatisticsPage);
    addPage(new MidiImporterPage);
    addPage(new LibreScorePage);
    addPage(new TranscribePage);
    addPage(new AudioReaderPage);
    addPage(new VideoReaderPage);
    addPage(new SettingsPage);
    const auto play = [this] { m_compactWin->showPage(QStringLiteral("player")); };
    m_compactWin->addPage(new CompactLibrary(qobject_cast<LibraryPage*>(m_pages.value(QStringLiteral("library"))), play));
    m_compactWin->addPage(new CompactConfig);
    m_compactWin->addPage(new CompactTranscribe(qobject_cast<AudioReaderPage*>(m_pages.value(QStringLiteral("audio"))), play));
    m_compactWin->addPage(new CompactSettings);
    m_compactWin->showLastPage();

    connect(&Configurations::instance(), &Configurations::sheetConfigApplied, this, [](const QString& name) {
        toast(QStringLiteral("Using the settings saved with “%1”").arg(name), "layers");
    });

    connect(&Humanize::Studio::instance(), &Humanize::Studio::finished, this, [](Humanize::End end, const QString& message) {
        if (end == Humanize::End::Done) toast(message, "wand");
        else if (end == Humanize::End::Stopped) notifyInfo(message, "wand");
        else notifyError(message);
    });
    m_toasts = new ToastHost(m_root);
    DesktopNotices::instance().windowInFront = [w = QPointer<MainWindow>(this)] {
        return w && !w->m_compactOn && w->isVisible() && !w->isMinimized() && w->isActiveWindow();
    };
    connect(&Bus::instance(), &Bus::notify, this, [this](int kind, const QString& message, const QString& icon) {
        if (DesktopNotices::instance().route(kind, message, icon) || m_compactOn) return;
        m_toasts->showToast(kind, message, icon);
    });
    connect(&Bus::instance(), &Bus::navigate, this, [this](const QString& k) {
        if (m_focus && k != "autoplayer") setFocusMode(false);
        go(k);
    });
    connect(&Bus::instance(), &Bus::openNaturalSettings, this, [this] {
        if (m_focus) setFocusMode(false);
        go("humanizer");
        if (auto* h = qobject_cast<HumanizerPage*>(m_pages.value("humanizer"))) h->showNaturalMode();
    });
    connect(m_sidebar, &Sidebar::navigated, this, [this](const QString& k) {
        go(k);
        closeFloatingSidebar();
    });

    connect(&Bus::instance(), &Bus::showNotes, this, [this](const QList<int>& notes) {
        if (notes.isEmpty()) return;
        go("viewer");
        if (auto* v = qobject_cast<ViewerPage*>(m_pages.value("viewer"))) v->workspace()->selectNotes(QSet<int>(notes.begin(), notes.end()), notes.first());
    });
    connect(&Bus::instance(), &Bus::editNote, this, [this](int index) {
        auto& ap = Autoplayer::instance();
        if (ap.sheetId().isEmpty() || ap.hasDraft()) { notifyInfo("Save the sheet to your library to edit its notes"); return; }
        go("sheets");
        if (auto* s = qobject_cast<SheetsPage*>(m_pages.value("sheets"))) s->editNote(ap.sheetId(), index);
    });
    m_palette = new CommandPalette(m_root);
    m_palette->provider = [this] { return commands(); };
    connect(&Bus::instance(), &Bus::openPalette, this, [this] { m_palette->open(); });

    connect(&Bus::instance(), &Bus::openSheetWindow, this, [this](const QString& id) { openSheetWindow(id); });
    connect(&Bus::instance(), &Bus::openLibraryCard, this, [this](const QString& id) {
        go("library");
        if (auto* l = qobject_cast<LibraryPage*>(m_pages.value("library"))) l->preview(id);
    });
    connect(&Bus::instance(), &Bus::createSheet, this, [this] {
        go("sheets");
        if (auto* s = qobject_cast<SheetsPage*>(m_pages.value("sheets"))) s->newSheet();
    });
    connect(&Bus::instance(), &Bus::importSheets, this, [this] {
        go("sheets");
        if (auto* s = qobject_cast<SheetsPage*>(m_pages.value("sheets"))) s->importFiles();
    });
    connect(&Bus::instance(), &Bus::editTheme, this, [this] {
        if (m_focus) setFocusMode(false);
        go("settings");
        if (auto* s = qobject_cast<SettingsPage*>(m_pages.value("settings"))) s->showCategory("appearance");
    });
    connect(&Bus::instance(), &Bus::openCollection, this, [this] { go("collections"); });
    connect(&Bus::instance(), &Bus::setFocusMode, this, &MainWindow::setFocusMode);
    connect(&Bus::instance(), &Bus::openPianoLook, this, [this] {
        if (m_focus) setFocusMode(false);
        go("piano");
        if (auto* p = qobject_cast<PianoVisualizerPage*>(m_pages.value("piano"))) p->showLook();
    });
    connect(&Bus::instance(), &Bus::openFloatingViewer, this, [this] { setFloatingViewer(true); });
    connect(&Bus::instance(), &Bus::closeFloatingViewer, this, [this] { setFloatingViewer(false); });
    connect(&Bus::instance(), &Bus::showMainWindow, this, &MainWindow::showFromTray);
    connect(&Bus::instance(), &Bus::showAutoplayer, this, [this] {
        showFromTray();
        if (m_compactOn) m_compactWin->showPage(QStringLiteral("player"));
        else go("autoplayer");
    });
    connect(&Bus::instance(), &Bus::importMidi, this, [this](const QString& path) {
        go("sheets");
        if (auto* s = qobject_cast<SheetsPage*>(m_pages.value("sheets"))) {
            if (!path.isEmpty()) { s->importFiles({path}); return; }
            const QString chosen = QFileDialog::getOpenFileName(this, "Import MIDI", QStandardPaths::writableLocation(QStandardPaths::DownloadLocation),
                                                                "MIDI files (*.mid *.midi)");
            if (!chosen.isEmpty()) s->importFiles({chosen});
        }
    });
    connect(&Bus::instance(), &Bus::requestRestart, this, &MainWindow::restart);

    m_tray = new Tray(this);
    connect(m_tray, &Tray::openWindow, this, &MainWindow::showFromTray);
    connect(m_tray, &Tray::openPage, this, [this](const QString& key) { showFromTray(); go(key); });
    connect(m_tray, &Tray::exitRequested, this, [this] { exitApplication(true); });
    if (m_tray->available()) m_tray->show();
    connect(&Bus::instance(), &Bus::requestExit, this, [this] { exitApplication(true); });
    quit = [] { QApplication::quit(); };
    launch = [](const QStringList& arguments) { QProcess::startDetached(QCoreApplication::applicationFilePath(), arguments); };
    confirmRestart = [this] {
        return Library::confirm(isVisible() ? this : nullptr, "Restart shhh", QStringLiteral("Restart shhh and install %1 now?").arg(Updater::instance().release().version),
                                QStringLiteral("shhh closes and opens again.") + whatIsLost(), "Restart");
    };
    confirmExit = [this] {
        QMessageBox box(QMessageBox::Question, "Exit shhh",
                        "Exit shhh completely?", QMessageBox::NoButton, isVisible() ? this : nullptr);
        box.setInformativeText(QStringLiteral("The window, the tray icon and the autoplayer all close.") + whatIsLost());
        QPushButton* exitButton = box.addButton("Exit", QMessageBox::DestructiveRole);
        box.addButton("Cancel", QMessageBox::RejectRole);
        box.setDefaultButton(exitButton);
        auto* dontAsk = new QCheckBox("Don't ask again");
        box.setCheckBox(dontAsk);
        applyNativeTitleBar(&box);
        box.exec();
        const bool yes = box.clickedButton() == exitButton;
        if (yes && dontAsk->isChecked()) Preferences::instance().setConfirmExit(false);
        return yes;
    };
    askRecover = [this](const RecoveryDraft& d) {
        QMessageBox box(QMessageBox::Question, "Recover unsaved edits",
                        QStringLiteral("shhh closed unexpectedly while “%1” had unsaved edits.").arg(d.name.isEmpty() ? "a sheet" : d.name),
                        QMessageBox::NoButton, this);
        box.setInformativeText(QStringLiteral("They were being made in %1 at %2. Restoring opens them as unsaved edits. "
                                              "Your saved sheet isn't changed until you save.")
                                   .arg(d.source, d.savedAt.toString("HH:mm, d MMM")));
        QPushButton* restore = box.addButton("Restore", QMessageBox::AcceptRole);
        QPushButton* discard = box.addButton("Discard", QMessageBox::DestructiveRole);
        box.addButton("Decide later", QMessageBox::RejectRole);
        box.setDefaultButton(restore);
        applyNativeTitleBar(&box);
        box.exec();
        return box.clickedButton() == restore ? 0 : box.clickedButton() == discard ? 1 : 2;
    };
    connect(qApp, &QGuiApplication::commitDataRequest, this, [this](QSessionManager&) { m_exiting = true; });
    connect(&Theme::instance(), &Theme::changed, this, &MainWindow::styleTitleBar);
    connect(&Theme::instance(), &Theme::aboutToChange, this, [this] {
        if (!isVisible() || !Theme::motion() || m_root->width() <= 0) return;
        auto* shot = new QLabel(m_root);
        shot->setAttribute(Qt::WA_TransparentForMouseEvents);
        shot->setPixmap(m_root->grab());
        shot->setGeometry(m_root->rect());
        auto* fx = new QGraphicsOpacityEffect(shot);
        fx->setOpacity(1.0);
        shot->setGraphicsEffect(fx);
        shot->show();
        shot->raise();
        auto* fade = new Tween(shot, [fx](double v) { fx->setOpacity(v); }, 260);
        connect(fade, &Tween::finished, shot, &QObject::deleteLater);
        fade->to(1.0, 0.0);
    });
    connect(&Preferences::instance(), &Preferences::changed, this, [this] {
        if (Preferences::instance().alwaysOnTop() != m_onTop) applyAlwaysOnTop();
    });

    auto bind = [this](const QKeySequence& seq, std::function<void()> fn) {
        auto* s = new QShortcut(seq, this);
        connect(s, &QShortcut::activated, this, fn);
        return s;
    };
    auto& keys = AppShortcuts::instance();
    auto own = [this, &keys](const char* id, std::function<void()> fn) { keys.bind(QString::fromLatin1(id), this, Qt::WindowShortcut, std::move(fn)); };
    own("sidebar", [this] { if (!m_focus) m_sidebar->setCollapsed(!m_sidebar->collapsed()); });
    own("palette", [this] { m_palette->isOpen() ? m_palette->close() : m_palette->open(); });
    own("settings", [this] { go("settings"); });
    own("newSheet", [] { emit Bus::instance().createSheet(); });
    own("import", [] { emit Bus::instance().importSheets(); });
    own("save", [this] {
        auto* s = qobject_cast<SheetsPage*>(m_pages.value("sheets"));
        if (m_current == "sheets" && s && s->editing() && s->saveEdit()) toast("Sheet saved", "save");
        auto* v = qobject_cast<ViewerPage*>(m_pages.value("viewer"));
        if (m_current == "viewer" && v && v->workspace()->editing()) v->workspace()->save();
    });
    own("focus", [this] { setFocusMode(!m_focus); });
    own("focusAlt", [this] { setFocusMode(!m_focus); });
    own("compact", [this] { setCompact(!m_compactOn); });
    keys.bind(QStringLiteral("compact"), m_compactWin, Qt::WindowShortcut, [this] { setCompact(false); });
    auto* esc = bind(QKeySequence("Esc"), [this] {
        if (m_palette->isOpen()) m_palette->close();
        else if (m_focus) setFocusMode(false);
    });
    esc->setEnabled(false);
    connect(&Bus::instance(), &Bus::focusModeChanged, esc, &QShortcut::setEnabled);
    keys.bindDigits("pages", this, Qt::WindowShortcut, [this](int i) {
        const QString key = pageForDigit(i);
        if (key.isEmpty()) return;
        if (m_focus) setFocusMode(false);
        go(key);
    });

    m_focusTween = new Tween(this, [this](double t) {
        m_focusT = t;
        m_sidebar->setFixedWidth(qRound(m_sidebarWidth * (1 - t)));
        m_topbar->setFixedHeight(qRound(52 * (1 - t)));
    }, 240);
    connect(m_focusTween, &Tween::finished, this, [this] {
        m_sidebar->setVisible(!m_focus);
        m_topbar->setVisible(!m_focus);
        if (!m_focus) {
            m_sidebar->setFixedWidth(m_sidebarWidth);
            m_topbar->setFixedHeight(52);
        }
    });

    if (Paths::settings().value("ui/sidebarCollapsed", false).toBool()) {
        m_syncing = true;
        m_sidebar->setCollapsed(true, false);
        m_syncing = false;
    }
    connect(&Bus::instance(), &Bus::sidebarCollapsed, this, [this](bool c) {
        if (m_syncing) return;
        m_autoCollapsed = false;
        Paths::settings().setValue("ui/sidebarCollapsed", c);
    });

    const QRect screen = this->screen()->availableGeometry();
    resize(std::max(minimumWidth(), std::min(1400, int(screen.width() * 0.9))),
           std::max(minimumHeight(), std::min(900, int(screen.height() * 0.9))));
    move(screen.center() - QPoint(width() / 2, height() / 2));
    const QJsonObject session = WorkspaceStore::instance().session();
    if (Preferences::instance().restoreSession() && !session.isEmpty()) restoreSession(session);
    else go(startPage(), false);
    applyAlwaysOnTop();
    m_sessionTimer.setInterval(90 * 1000);
    connect(&m_sessionTimer, &QTimer::timeout, this, [this] { if (isVisible() || m_compactOn) saveSession(); });
    m_sessionTimer.start();

    const QStringList cleaned = SheetStore::instance().takeCleanedOnLoad();
    if (!cleaned.isEmpty())
        QTimer::singleShot(700, this, [cleaned] {
            notifyInfo(cleaned.size() == 1 ? QStringLiteral("Removed unsupported characters from “%1”").arg(cleaned.first())
                                           : QStringLiteral("Removed unsupported characters from %1 sheets").arg(cleaned.size()),
                       "sparkle");
        });

    m_backupTimer.setInterval(60 * 60 * 1000);
    connect(&m_backupTimer, &QTimer::timeout, this, [] { Backups::instance().maybeAutoBackup(); });
    m_backupTimer.start();
    QTimer::singleShot(8000, this, [] { Backups::instance().maybeAutoBackup(); });
    FloaterManager::instance();
    if (Preferences::instance().restoreSession())
        QTimer::singleShot(950, this, [this] { if (!m_exiting) FloaterManager::instance().restore(); });
}

void MainWindow::setFloatingViewer(bool open) {
    if (open) VisualViewers::show();
    else VisualViewers::closeAll();
}

FloaterWindow* MainWindow::floatingViewer() const { return VisualViewers::first(); }

MainWindow::~MainWindow() {
    delete m_compactWin;
    Theme::instance().endPreview();
    for (const auto& w : m_windows) if (w) w->deleteLater();
}

QString MainWindow::startPage() const {
    const QString p = Preferences::instance().startPage();
    const QString page = p == "last" ? Preferences::instance().lastPage() : p;
    return m_pages.contains(page) ? page : QStringLiteral("dashboard");
}

void MainWindow::addPage(Page* page) {
    m_pages.insert(page->key(), page);
    m_order << page->key();
    m_sheet->stack()->addWidget(page);
}

void MainWindow::go(const QString& key, bool animate) {
    Page* page = m_pages.value(key);
    if (page && animate && m_compactOn && !m_restoring) setCompact(false);
    if (!page || key == m_current) return;
    if (Page* old = m_pages.value(m_current); old && QApplication::focusWidget() && old->isAncestorOf(QApplication::focusWidget()))
        m_root->setFocus(Qt::OtherFocusReason);
    m_current = key;
    m_sheet->stack()->setCurrentWidget(page);
    m_sidebar->setActive(key);
    Preferences::instance().setLastPage(key);
    page->activated();
    if (animate) page->animateIn();
}

void MainWindow::setFocusMode(bool on) {
    if (on == m_focus) return;
    if (on && m_compactOn) setCompact(false, false);
    auto* player = qobject_cast<AutoplayerPage*>(m_pages.value("autoplayer"));
    if (on) {
        go("autoplayer");
        if (player && player->editing() && !player->cancelEditing()) return;
    }
    m_focus = on;
    if (on) {
        m_sidebarWidth = m_sidebar->width();
        m_palette->close();
    } else {
        m_sidebar->show();
        m_topbar->show();
    }
    if (player) player->setFocusMode(on);
    m_focusTween->to(m_focusT, on ? 1.0 : 0.0);
    emit Bus::instance().focusModeChanged(on);
    if (on) {
        const QString key = AppShortcuts::instance().hint("focus");
        notifyInfo(key.isEmpty() ? QStringLiteral("Focus Mode: press Esc to leave") : QStringLiteral("Focus Mode: press Esc or %1 to leave").arg(key), "focus");
    }
}

void MainWindow::setCompact(bool on, bool animate) {
    if (on == m_compactOn) return;
    animate = animate && Theme::motion();
    m_compactOn = on;
    Paths::settings().setValue(QStringLiteral("window/compact"), on);
    if (on) {
        if (m_focus) setFocusMode(false);
        closeFloatingSidebar();
        m_palette->close();
        const bool shown = isVisible();
        const QRect from = shown && !isMinimized() ? frameGeometry() : QRect();
        m_compactWin->setPinned(true);
        if (shown || m_started) m_compactWin->present(from, animate && shown);
        if (shown) QMainWindow::setVisible(false);
    } else {
        const bool shown = m_compactWin->isVisible();
        m_compactWin->dismiss(animate && shown);
        if (shown || m_started) {
            QMainWindow::setVisible(true);
            raise();
            activateWindow();
        }
        m_root->setFocus(Qt::OtherFocusReason);
    }
    emit Bus::instance().compactWindowChanged(on);
}

void MainWindow::setVisible(bool visible) {
    if (visible) m_started = true;
    if (visible && m_compactOn && m_compactWin) {
        m_compactWin->present();
        return;
    }
    QMainWindow::setVisible(visible);
}

CompactView* MainWindow::compactView() const { return m_compactWin ? m_compactWin->view() : nullptr; }

SheetWindow* MainWindow::openSheetWindow(const QString& id) {
    const SheetEntry* e = SheetStore::instance().find(id);
    if (!e) return nullptr;
    if (auto w = m_windows.value(id)) {
        w->showNormal();
        w->raise();
        w->activateWindow();
        return w;
    }
    auto* w = new SheetWindow(id);
    m_windows.insert(id, w);
    w->move(pos() + QPoint(60 + 30 * int(m_windows.size() % 6), 60 + 30 * int(m_windows.size() % 6)));
    w->show();
    SheetStore::instance().markOpened(id);
    return w;
}

QList<SheetWindow*> MainWindow::sheetWindows() const {
    QList<SheetWindow*> out;
    for (const auto& w : m_windows) if (w) out << w;
    return out;
}

void MainWindow::offerRecovery() {
    m_recoveryOffered = true;
    for (const RecoveryDraft& d : Recovery::instance().pending()) {
        const int answer = askRecover ? askRecover(d) : 2;
        if (answer == 2) continue;
        if (answer == 1) { Recovery::instance().discardPending(d.key); continue; }
        if (d.key == "autoplayer") {
            go("autoplayer");
            if (auto* p = qobject_cast<AutoplayerPage*>(m_pages.value("autoplayer"))) p->restoreDraft(d);
        } else if (d.key.startsWith("window-") && SheetStore::instance().find(d.sheetId)) {
            if (SheetWindow* w = openSheetWindow(d.sheetId); w && w->beginEdit()) {
                w->editor()->setPlainText(d.text);
            }
        } else {
            go("sheets");
            if (auto* s = qobject_cast<SheetsPage*>(m_pages.value("sheets"))) s->restoreDraft(d);
        }
        Recovery::instance().discardPending(d.key);
        toast(QStringLiteral("Restored unsaved edits to “%1”").arg(d.name), "undo");
    }
}

void MainWindow::runExtensionCommand(const QString& action, const QString& argument) {
    if (action == "navigate") {
        if (m_pages.contains(argument)) go(argument);
        else notifyError(QStringLiteral("No page called “%1”").arg(argument));
    } else if (action == "setTheme") {
        for (const Palette& t : Theme::instance().themes())
            if (t.name.compare(argument, Qt::CaseInsensitive) == 0) { Theme::instance().setTheme(t.id); return; }
        notifyError(QStringLiteral("No theme called “%1”").arg(argument));
    } else if (action == "setProfile") {
        for (const auto& p : Preferences::instance().profiles())
            if (p.name.compare(argument, Qt::CaseInsensitive) == 0) { Preferences::instance().setActiveProfile(p.id); toast("Profile: " + p.name, "activity"); return; }
        notifyError(QStringLiteral("No profile called “%1”").arg(argument));
    } else if (action == "loadSheet") {
        if (const SheetEntry* e = SheetStore::instance().findByName(argument)) Library::loadIntoAutoplayer(e->id, this);
        else notifyError(QStringLiteral("No sheet called “%1”").arg(argument));
    } else if (action == "startPlayback") {
        QString err;
        if (!Autoplayer::instance().start(&err)) notifyError(err);
    } else if (action == "pausePlayback") {
        Autoplayer::instance().pause();
    }
}

QVector<Command> MainWindow::commands() {
    QVector<Command> out;
    auto& ap = Autoplayer::instance();
    auto* player = qobject_cast<AutoplayerPage*>(m_pages.value("autoplayer"));
    auto* sheets = qobject_cast<SheetsPage*>(m_pages.value("sheets"));

    struct P { const char* key; const char* title; const char* icon; const char* keywords; };
    const P pages[] = {
        {"dashboard", "Dashboard", "dashboard", "home overview start welcome"},
        {"autoplayer", "Autoplayer", "play", "play start listen trigger full partial transpose octave timeline loop"},
        {"viewer", "Visual Viewer", "eye", "notes roll piano timeline select delay bookmarks diagnostics"},
        {"piano", "Piano Visualizer", "piano", "piano visualizer keys keyboard glow light falling notes style night letters matching colors preview tempo"},
        {"humanizer", "Note Configuration", "settings", "humanizer humanization natural timing delay manual automatic brackets profiles rules"},
        {"humanization", "Smart Humanization", "wand", "smart humanization humanize ai pianist pedal sustain velocity loudness random drift starts durations human feel realistic"},
        {"midi", "MIDI Importer", "midi", "midi importer import mid midi file tracks chords convert sheet transcribe"},
        {"librescore", "LibreScore", "clef", "librescore musescore mscz mscx musicxml mxl score sheet music notation convert import transcribe"},
        {"transcribe", "PDF Transcriber", "transcribe", "transcribe transcriber piano sheet music pdf scan omr recognize score notation convert"},
        {"audio", "Audio Reader", "waveform", "audio reader recording record mp3 wav flac m4a ogg video mp4 sound listen hear transcribe notes midi pitch youtube link"},
        {"video", "Synthesia Video Reader", "film", "synthesia video reader piano tutorial keyboard keys falling notes mp4 transcribe midi watch see youtube link"},
        {"library", "Sheet Library", "library", "catalog browse discover trello boards community musescore scores classical video game anime pop movies tv traditional packs favorites"},
        {"sheets", "Sheets", "sheets", "my sheets editor import export notation"},
        {"collections", "Collections", "layers", "groups favorites playlists"},
        {"history", "Playback History", "history", "sessions recent played"},
        {"statistics", "Statistics", "chart", "stats numbers charts time"},
        {"settings", "Settings", "gear", "preferences options keys startup backups extensions themes appearance colors"},
    };
    for (int i = 0; i < int(std::size(pages)); ++i) {
        const QString key = QString::fromLatin1(pages[i].key);
        out << Command{"page:" + key, "Pages", pages[i].icon, QString::fromUtf8(pages[i].title), {},
                       QString::fromLatin1(pages[i].keywords) + " open go", AppShortcuts::instance().digitHint(QStringLiteral("pages"), digitForPage(QString::fromLatin1(pages[i].key))),
                       [this, key] { if (m_focus) setFocusMode(false); go(key); }};
    }

    struct ModeCommand { Autoplayer::Mode mode; const char* key; const char* icon; const char* what; };
    for (const ModeCommand& m : {ModeCommand{Autoplayer::Mode::Manual, "action:mode", "keyboard", "Play with the trigger key"},
                                 ModeCommand{Autoplayer::Mode::Automatic, "action:mode-automatic", "play", "shhh plays the whole sheet"},
                                 ModeCommand{Autoplayer::Mode::Natural, "action:mode-natural", "piano", "You play the sheet and shhh follows along"}}) {
        if (ap.mode() == m.mode) continue;
        const Autoplayer::Mode mode = m.mode;
        out << Command{QString::fromLatin1(m.key), "Actions", QString::fromLatin1(m.icon),
                       QStringLiteral("Switch to %1 playback").arg(Preferences::modeName(mode)), QString::fromLatin1(m.what),
                       "mode manual automatic auto natural", {}, [mode] {
            Autoplayer::instance().setMode(mode);
            toast(QStringLiteral("%1 playback").arg(Preferences::modeName(mode)), "repeat");
        }};
    }
    {
        const auto& rec = Recorder::instance();
        out << Command{"record", "Recording", rec.busy() ? "stop" : "record", rec.busy() ? QStringLiteral("Stop recording") : QStringLiteral("Start recording"),
                       rec.busy() ? Recordings::stateText() : QStringLiteral("What shhh plays and your own piano keys"),
                       "record recording session capture start stop", {}, [this] { Recordings::toggle(this); }};
        if (rec.busy())
            out << Command{"record-pause", "Recording", rec.state() == Recorder::State::Paused ? "play" : "pause",
                           rec.state() == Recorder::State::Paused ? QStringLiteral("Resume recording") : QStringLiteral("Pause recording"), Recordings::stateText(),
                           "record recording pause resume", {}, [] { Recordings::pauseOrResume(); }};
        out << Command{"recordings", "Recording", "list", "Recordings", QStringLiteral("%1 kept: listen, open, make sheets").arg(RecordingStore::instance().all().size()),
                       "recordings recorded sessions takes manage", {}, [this] { RecordingsDialog::showFor(this); }};
        out << Command{"control-panel", "Pages", "control-panel", "Control Panel", QStringLiteral("Now playing, recording, floating viewers, quick actions"),
                       "control panel profile account hub quick actions", {}, [this] { if (m_topbar) m_topbar->openControlPanel(); }};
        out << Command{"sheets-folder", "Sheets", "folder", "Open sheets folder", QDir::toNativeSeparators(Paths::sheetsDir()),
                       "sheets folder directory explorer files location", {}, [] { Library::openSheetsFolder(); }};
        out << Command{"sheets-folder-change", "Sheets", "folder", "Change sheets folder…", QStringLiteral("Keep your sheets in another folder"),
                       "sheets folder directory move location change", {}, [this] { Library::chooseSheetsFolder(this); }};
    }
    for (const FloaterKind& k : FloaterManager::instance().kinds()) {
        const QString kid = k.id;
        out << Command{"floater:" + kid, "Floaters", k.icon, QStringLiteral("Open floater: %1").arg(k.title), k.description,
                       QStringLiteral("floater float floating window overlay new another %1").arg(k.title.toLower()), {},
                       [kid] { FloaterManager::instance().open(kid); }};
    }
    {
        const QVector<FloaterWindow*> open = FloaterManager::instance().openFloaters();
        for (FloaterWindow* w : open) {
            const QPointer<FloaterWindow> wp = w;
            out << Command{"floater-show:" + w->instanceId(), "Floaters", "window", QStringLiteral("Show floater: %1").arg(w->title()),
                           w->hideFromCapture() ? QStringLiteral("Open · hidden from capture") : QStringLiteral("Open"),
                           "floater bring front show", {}, [wp] { if (wp) wp->present(); }};
        }
        const QString keys = FloaterManager::instance().hotkey().toString(QKeySequence::NativeText);
        if (FloaterManager::instance().anyShown())
            out << Command{"floater-hide-all", "Floaters", "eye-off", "Hide all floaters", QStringLiteral("They stay open, out of sight"),
                           "floater hide all", keys, [] { FloaterManager::instance().hideAll(); }};
        if (FloaterManager::instance().hiddenCount() > 0 || (open.isEmpty() && !Paths::settings().value("floaters/lastSet").toStringList().isEmpty()))
            out << Command{"floater-show-all", "Floaters", "eye", "Show all floaters",
                           open.isEmpty() ? QStringLiteral("The ones closed last") : QStringLiteral("%1 hidden").arg(FloaterManager::instance().hiddenCount()),
                           "floater show all reopen", keys, [] { FloaterManager::instance().showAll(); }};
        if (!open.isEmpty())
            out << Command{"floater-close-all", "Floaters", "x", "Close all floaters", QStringLiteral("%1 open").arg(open.size()),
                           "floater close", {}, [] { FloaterManager::instance().closeAll(); }};
    }
    out << Command{"action:humanizer-manual", "Actions", "keyboard", "Manual Configuration", HumanizerStore::instance().manual().name,
                   "humanize brackets press delay", {}, [this] {
        go("humanizer");
        if (auto* h = qobject_cast<HumanizerPage*>(m_pages.value("humanizer"))) h->showAutomatic(false);
    }};
    out << Command{"action:humanizer-auto", "Actions", "play", "Automatic Configuration", HumanizerStore::instance().automatic().name,
                   "humanize timing tempo", {}, [this] {
        go("humanizer");
        if (auto* h = qobject_cast<HumanizerPage*>(m_pages.value("humanizer"))) h->showAutomatic(true);
    }};
    out << Command{"action:humanizer-natural", "Actions", "piano", "Natural Configuration", "Recognition, wrong notes, skipping, Note Assist",
                   "natural assist note assist play yourself recognition skip", {}, [] { emit Bus::instance().openNaturalSettings(); }};
    {
        const bool every = Humanize::SettingsStore::instance().everySheet();
        out << Command{"action:humanize-every", "Actions", "wand", "Humanize every sheet", every ? "On: as soon as you load it" : "Off: only when you press Start", "smart humanization automatic always switch", {}, [every] {
            Humanize::SettingsStore::instance().setEverySheet(!every);
            toast(every ? "Sheets are only humanized when you press Start" : "Every sheet you load is humanized", "wand");
        }};
    }
    if (auto& studio = Humanize::Studio::instance(); studio.loaded()) {
        if (studio.running())
            out << Command{"action:humanize-stop", "Actions", "stop", "Stop humanizing", "The sheet stays as it was", "smart humanization cancel", {}, [] { Humanize::Studio::instance().cancel(); }};
        else
            out << Command{"action:humanize", "Actions", "wand", "Start Humanization", QStringLiteral("Makes “%1” sound as if a person played it").arg(ap.sheetName()),
                           "smart humanization humanize ai pedal velocity random", {}, [] {
                QString why;
                if (!Humanize::Studio::instance().start(&why)) notifyError(why);
            }};
        if (studio.humanized() && !studio.running())
            out << Command{"action:humanize-undo", "Actions", "undo", "Back to the original sheet", "Undoes the humanization", "smart humanization undo restore", {}, [] {
                QString why;
                if (Humanize::Studio::instance().restore(&why)) toast(QStringLiteral("The sheet is back to its original"), "undo");
                else notifyError(why);
            }};
    }
    out << Command{"action:variation", "Actions", "refresh", "New variation", "New random timing values", "random humanize reroll", {},
                   [] { Autoplayer::instance().newVariation(); toast("New variation", "refresh"); }};
    out << Command{"action:import-midi", "Actions", "midi", "Import MIDI file", ".mid or .midi", "midi import", {},
                   [] { emit Bus::instance().importMidi({}); }};
    out << Command{"action:transcribe-midi", "Actions", "midi", "Open a MIDI file in the MIDI Importer", "A .mid file into a shhh sheet",
                   "transcribe midi importer mid file convert sheet notes chords timing", {}, [this] {
        if (m_focus) setFocusMode(false);
        go("midi");
        if (auto* page = qobject_cast<MidiImporterPage*>(m_pages.value("midi"))) page->chooseFile();
    }};
    out << Command{"action:search-scores", "Actions", "search", "Search MuseScore scores", "Sheet Library: free scores to turn into sheets",
                   "musescore score search find library composer classical openscore librescore download", {}, [this] {
        if (m_focus) setFocusMode(false);
        emit Bus::instance().searchScores({});
    }};
    out << Command{"action:open-score", "Actions", "clef", "Open a MuseScore file", "LibreScore: a .mscz or MusicXML score into a shhh sheet",
                   "librescore musescore mscz mscx musicxml mxl score convert sheet notation", {}, [this] {
        if (m_focus) setFocusMode(false);
        go("librescore");
        if (auto* page = qobject_cast<LibreScorePage*>(m_pages.value("librescore"))) page->chooseFile();
    }};
    out << Command{"action:read-recording", "Actions", "waveform", "Read a recording", "Audio Reader: an audio file or a video, into notes",
                   "audio reader recording mp3 wav flac video transcribe listen notes", {}, [this] {
        if (m_focus) setFocusMode(false);
        go("audio");
        if (auto* page = qobject_cast<AudioReaderPage*>(m_pages.value("audio"))) page->chooseFile();
    }};
    out << Command{"action:read-video", "Actions", "film", "Read a piano video", "Synthesia Video Reader: a keyboard lighting up, into notes",
                   "synthesia video reader piano tutorial mp4 mov mkv webm transcribe keys keyboard falling notes", {}, [this] {
        if (m_focus) setFocusMode(false);
        go("video");
        if (auto* page = qobject_cast<VideoReaderPage*>(m_pages.value("video"))) page->chooseFile();
    }};
    out << Command{"action:listen-link", "Actions", "link", "Read the sound of a YouTube video", "Audio Reader: paste its link",
                   "youtube link url address download audio reader sound music transcribe notes", {}, [this] {
        if (m_focus) setFocusMode(false);
        go("audio");
        if (auto* page = qobject_cast<AudioReaderPage*>(m_pages.value("audio"))) page->askForLink();
    }};
    out << Command{"action:watch-link", "Actions", "link", "Read a piano video from YouTube", "Synthesia Video Reader: paste its link",
                   "youtube link url address download synthesia video reader keys keyboard falling notes transcribe", {}, [this] {
        if (m_focus) setFocusMode(false);
        go("video");
        if (auto* page = qobject_cast<VideoReaderPage*>(m_pages.value("video"))) page->askForLink();
    }};
    {
        const int speed = Preferences::instance().speedPercent();
        out << Command{"action:faster", "Actions", "plus", "Play faster", QStringLiteral("%1% → %2%").arg(speed).arg(std::min(Preferences::kSpeedMax, speed + 10)),
                       "speed tempo quicker", {}, [] {
            auto& p = Preferences::instance();
            p.setSpeedPercent(p.speedPercent() + 10);
            toast(QStringLiteral("Speed %1%").arg(p.speedPercent()), "plus");
        }};
        out << Command{"action:slower", "Actions", "minus", "Play slower", QStringLiteral("%1% → %2%").arg(speed).arg(std::max(Preferences::kSpeedMin, speed - 10)),
                       "speed tempo slow", {}, [] {
            auto& p = Preferences::instance();
            p.setSpeedPercent(p.speedPercent() - 10);
            toast(QStringLiteral("Speed %1%").arg(p.speedPercent()), "minus");
        }};
        if (speed != 100)
            out << Command{"action:speed-normal", "Actions", "undo", "Normal speed", QStringLiteral("Back to 100% from %1%").arg(speed), "speed tempo reset", {},
                           [] { Preferences::instance().setSpeedPercent(100); toast("Speed 100%", "undo"); }};
    }
    {
        const QString inUse = PresetStore::instance().matching();
        for (const PlaybackPreset& p : PresetStore::instance().all())
            out << Command{"preset:" + p.id, "Settings", "layers", QStringLiteral("Preset: %1").arg(p.name), p.id == inUse ? QStringLiteral("In use") : p.summary(),
                           "preset playback settings switch", {}, [id = p.id, name = p.name] {
                const QStringList missing = PresetStore::instance().apply(id);
                if (missing.isEmpty()) toast(QStringLiteral("Preset: %1").arg(name), "layers");
                else notifyInfo(QStringLiteral("Preset %1 applied, except %2 (deleted)").arg(name, missing.join(", ")));
            }};
        out << Command{"action:save-preset", "Actions", "save", "Save settings as a preset", "Mode, speed, configurations, profile, pitch", "preset", {}, [this] {
            const auto name = Library::askText(this, "Save preset", "Name", PresetStore::instance().uniqueName("My preset"), "Save");
            if (name && !name->trimmed().isEmpty()) { PresetStore::instance().add(PresetStore::capture(*name)); toast("Preset saved", "save"); }
        }};
    }
    if (!ap.sheetId().isEmpty() && !ap.hasDraft())
        out << Command{"action:enqueue", "Actions", "list", "Add this sheet to the queue", ap.sheetName(), "queue playlist next", {}, [] {
            auto& a = Autoplayer::instance();
            a.enqueue(a.sheetId());
            toast(QStringLiteral("Added to the queue (%1 waiting)").arg(a.queue().size()), "list");
        }};
    if (!ap.queue().isEmpty()) {
        const SheetEntry* next = SheetStore::instance().find(ap.queue().first());
        out << Command{"action:queue-next", "Actions", "play", "Play next in queue", next ? next->name : QString(), "queue playlist skip", {}, [] {
            QString err;
            if (!Autoplayer::instance().playNextInQueue(&err)) notifyError(err);
        }};
        out << Command{"action:queue-clear", "Actions", "x", "Clear the queue", QStringLiteral("%1 waiting").arg(ap.queue().size()), "queue playlist empty", {},
                       [] { Autoplayer::instance().clearQueue(); toast("Queue cleared", "x"); }};
    }
    if (!ap.queuePlayed().isEmpty()) {
        const SheetEntry* prev = SheetStore::instance().find(ap.queuePlayed().last());
        out << Command{"action:queue-previous", "Actions", "skip-back", "Play previous in queue", prev ? prev->name : QString(), "queue playlist back", {}, [] {
            QString err;
            if (!Autoplayer::instance().playPreviousInQueue(&err)) notifyError(err);
        }};
    }
    if (!ap.queue().isEmpty() || !ap.queuePlayed().isEmpty())
        out << Command{"action:queue-advance", "Actions", "list", ap.queueAdvances() ? "Queue: wait after each sheet" : "Queue: move on by itself",
                       ap.queueAdvances() ? "Now it moves on by itself" : "Now it waits for Next", "queue playlist auto advance pause resume", {}, [] {
            auto& a = Autoplayer::instance();
            a.setQueueAdvances(!a.queueAdvances());
            toast(a.queueAdvances() ? "The queue moves on by itself" : "The queue waits for Next after each sheet", "list");
        }};
    if (ap.scheduled())
        out << Command{"action:schedule-cancel", "Actions", "x", "Cancel scheduled start", QStringLiteral("Starts in %1 s").arg(ap.scheduledIn()), "schedule timer delay", {},
                       [] { Autoplayer::instance().cancelSchedule(); notifyInfo("Scheduled start cancelled", "clock"); }};
    else if (!ap.inSession() && ap.schedulingAllowed())
        for (int sec : {10, 30, 60})
            out << Command{QStringLiteral("action:schedule-%1").arg(sec), "Actions", "clock",
                           sec < 60 ? QStringLiteral("Start in %1 seconds").arg(sec) : QStringLiteral("Start in 1 minute"), ap.sheetName(),
                           "schedule timer delay countdown later", {}, [this, sec] {
                go("autoplayer");
                if (auto* page = qobject_cast<AutoplayerPage*>(m_pages.value("autoplayer"))) page->schedule(sec);
            }};
    {
        const bool on = Preferences::instance().keyRepeater().enabled;
        out << Command{"action:repeater", "Actions", "repeat", on ? "Turn the Key Repeater off" : "Turn the Key Repeater on",
                       on ? "Held keys repeat" : "Each press plays once", "hold repeat key repeater", {}, [] {
            KeyRepeater r = Preferences::instance().keyRepeater();
            r.enabled = !r.enabled;
            Preferences::instance().setKeyRepeater(r);
            toast(r.enabled ? "Key Repeater on" : "Key Repeater off", "repeat");
        }};
    }
    for (const auto& p : HumanizerStore::instance().manualProfiles())
        out << Command{"humanizer-manual:" + p.id, "Settings", "keyboard", QStringLiteral("Manual Configuration: %1").arg(p.name),
                       p.id == HumanizerStore::instance().activeManualId() ? "In use" : QString(), "profile", {},
                       [id = p.id] { HumanizerStore::instance().setActiveManual(id); toast("Manual Configuration profile changed", "keyboard"); }};
    for (const auto& p : HumanizerStore::instance().autoProfiles())
        out << Command{"humanizer-auto:" + p.id, "Settings", "play", QStringLiteral("Automatic Configuration: %1").arg(p.name),
                       p.id == HumanizerStore::instance().activeAutoId() ? "In use" : QString(), "profile", {},
                       [id = p.id] { HumanizerStore::instance().setActiveAuto(id); toast("Automatic Configuration profile changed", "play"); }};
    if (ap.inSession())
        out << Command{"action:stop", "Actions", "stop", "Stop playback", ap.sheetName(), "end listening", {}, [] {
            Autoplayer::instance().stop();
            notifyInfo("Autoplayer stopped", "stop");
        }};
    else
        out << Command{"action:start", "Actions", "play", "Start playback", ap.sheetName(), "listen play begin", {}, [this, player] {
            go("autoplayer");
            if (player) player->toggle();
        }};
    if (ap.inSession())
        out << Command{"action:pause", "Actions", ap.paused() ? "play" : "pause", ap.paused() ? "Resume playback" : "Pause playback",
                       {}, "pause resume hold", {}, [player] { if (player) player->togglePause(); }};
    out << Command{"action:restart", "Actions", "skip-back", "Restart playback", "Back to the first note", "beginning rewind", {}, [] {
        auto& a = Autoplayer::instance();
        if (!a.total()) { notifyInfo("No sheet loaded"); return; }
        a.restart();
        notifyInfo(a.loopEnabled() ? "Back to the start of the loop" : "Back to the first note", "skip-back");
    }};
    out << Command{"action:loop", "Actions", "repeat", ap.loopEnabled() ? "Turn off section loop" : "Toggle looping",
                   ap.hasLoop() ? QStringLiteral("Notes %1 to %2").arg(ap.loopFirst() + 1).arg(ap.loopLast() + 1) : QStringLiteral("From the next note to the end"),
                   "loop repeat section", {}, [] {
        auto& a = Autoplayer::instance();
        if (!a.total()) { notifyInfo("No sheet loaded"); return; }
        a.setLoopEnabled(!a.loopEnabled());
        if (a.loopEnabled()) toast(QStringLiteral("Looping notes %1 to %2").arg(a.loopFirst() + 1).arg(a.loopLast() + 1), "repeat");
        else notifyInfo("Section loop off", "repeat");
    }};
    out << Command{"action:new-sheet", "Actions", "plus", "Create new sheet", {}, "add write paste", AppShortcuts::instance().hint("newSheet"), [] { emit Bus::instance().createSheet(); }};
    out << Command{"action:import", "Actions", "upload", "Import sheets", ".txt or .json", "open file load", AppShortcuts::instance().hint("import"), [] { emit Bus::instance().importSheets(); }};
    {
        QVector<SheetEntry> recent;
        for (const SheetEntry& e : SheetStore::instance().all()) if (e.lastOpened.isValid() && e.id != ap.sheetId()) recent << e;
        std::sort(recent.begin(), recent.end(), [](const auto& a, const auto& b) { return a.lastOpened > b.lastOpened; });
        if (!recent.isEmpty()) {
            const QString id = recent.first().id;
            out << Command{"action:recent", "Actions", "clock", "Open recent sheet", recent.first().name, "last previous reopen", {},
                           [this, id] { Library::loadIntoAutoplayer(id, this); }};
        }
    }
    {
        const QString target = m_current == "sheets" && sheets && !sheets->currentId().isEmpty() ? sheets->currentId() : ap.sheetId();
        if (const SheetEntry* e = SheetStore::instance().find(target)) {
            out << Command{"action:favorite", "Actions", e->favorite ? "star-filled" : "star",
                           e->favorite ? "Remove from Favorites" : "Toggle favorite", e->name, "star favourite", {},
                           [id = e->id] { Library::toggleFavorite(id); }};
            out << Command{"action:window", "Actions", "window", "Open sheet in new window", e->name, "separate window multi", {},
                           [this, id = e->id] { openSheetWindow(id); }};
        }
    }
    out << Command{"action:compact", "Actions", m_compactOn ? "expand" : "compact", m_compactOn ? "Full window" : "Compact window",
                   m_compactOn ? "Back to every page and setting" : "Play, Library, Config, Transcribe and Settings in a small window",
                   "mini small player window size shrink", AppShortcuts::instance().hint("compact"), [this] { setCompact(!m_compactOn); }};
    out << Command{"action:focus", "Actions", "focus", m_focus ? "Leave Focus Mode" : "Focus Mode", "Just the sheet and controls",
                   "distraction full screen zen", AppShortcuts::instance().hint("focus"), [this] { setFocusMode(!m_focus); }};
    out << Command{"action:theme", "Actions", "appearance", "Switch theme", "Next theme", "dark light color", {}, [] {
        const auto& all = Theme::instance().themes();
        int i = 0;
        for (int k = 0; k < all.size(); ++k) if (all[k].id == Theme::instance().currentId()) i = k;
        const Palette& next = all[(i + 1) % all.size()];
        Theme::instance().setTheme(next.id);
        toast(QStringLiteral("Theme: %1").arg(next.name), "appearance");
    }};
    out << Command{"action:theme-creator", "Actions", "appearance", "Open theme creator", "Make your own theme", "custom colors design", {},
                   [] { emit Bus::instance().editTheme({}); }};
    out << Command{"action:glass", "Actions", "sparkle", "Edit glass", "The theme's glass and background picture, in the Theme Editor",
                   "glass transparent blur background picture wallpaper", {}, [this] {
        emit Bus::instance().editTheme(Theme::instance().currentId());
        if (auto* editor = findChild<ThemeEditor*>("themeCreator")) editor->showSection(3);
    }};
    out << Command{"action:collection", "Actions", "layers", "Create collection", {}, "new group playlist", {}, [this] {
        go("collections");
        if (auto* c = qobject_cast<CollectionsPage*>(m_pages.value("collections"))) c->createCollection();
    }};
    out << Command{"action:backup", "Actions", "archive", "Back up now", "Sheets, collections, themes and settings", "backup save copy", {}, [] {
        QString err;
        if (Backups::instance().create("Manual", &err).isEmpty()) notifyError(err.isEmpty() ? QStringLiteral("Couldn't make the backup") : err);
        else toast("Backup made", "archive");
    }};
    out << Command{"action:sidebar", "Actions", "sidebar", "Toggle sidebar", {}, "collapse expand compact", AppShortcuts::instance().hint("sidebar"),
                   [this] { if (!m_focus) m_sidebar->setCollapsed(!m_sidebar->collapsed()); }};
    {
        const bool onTop = Preferences::instance().alwaysOnTop();
        out << Command{"action:on-top", "Actions", "pin", onTop ? "Stop keeping shhh on top" : "Keep shhh on top",
                       onTop ? "The window is above other windows" : "The window stays above other windows", "always on top pin float above", {}, [] {
            auto& p = Preferences::instance();
            p.setAlwaysOnTop(!p.alwaysOnTop());
            toast(p.alwaysOnTop() ? "shhh stays on top" : "shhh no longer stays on top", "pin");
        }};
    }
    for (const SavedLayout& l : WorkspaceStore::instance().layouts())
        out << Command{"layout:" + l.name, "Workspace", "layout", QStringLiteral("Layout: %1").arg(l.name),
                       QStringLiteral("Saved %1").arg(Library::relativeTime(l.saved)), "layout workspace arrangement panels", {},
                       [this, name = l.name] { applySavedLayout(name); }};
    out << Command{"action:save-layout", "Workspace", "layout", "Save the current layout", "Window, sidebar, floating viewer, dashboard, panels",
                   "layout workspace arrangement save", {}, [this] { saveLayoutAs(); }};
    if (!ap.sheetId().isEmpty() && !ap.hasDraft()) {
        const bool own = Configurations::instance().sheetHasConfig(ap.sheetId());
        out << Command{"action:sheet-config", "Settings", "layers", own ? "Update this sheet's own settings" : "Keep these settings with this sheet",
                       ap.sheetName(), "per sheet configuration remember settings", {}, [] {
            const auto& a = Autoplayer::instance();
            if (Configurations::instance().saveForSheet(a.sheetId())) toast(QStringLiteral("“%1” keeps these settings").arg(a.sheetName()), "layers");
        }};
        if (own)
            out << Command{"action:sheet-config-forget", "Settings", "x", "Forget this sheet's own settings", ap.sheetName(),
                           "per sheet configuration remove", {}, [] {
                const auto& a = Autoplayer::instance();
                if (Configurations::instance().forgetSheet(a.sheetId())) toast(QStringLiteral("“%1” uses whatever is set now").arg(a.sheetName()), "x");
            }};
    }
    if (!ap.text().trimmed().isEmpty())
        out << Command{"action:copy-sheet", "Actions", "copy", "Copy sheet", ap.sheetName(), "clipboard notation copy paste", {},
                       [] { Library::copyNotation(Autoplayer::instance().text(), Autoplayer::instance().sheetName()); }};
    out << Command{"action:notation-guide", "Actions", "sheets", "Notation guide", "How sheets are written", "help notation brackets chords runs syntax", {},
                   [this] { NotationGuideDialog::showFor(this); }};
    out << Command{"action:piano-look", "Actions", "faders", "Look of the pianos", "Matching Colors, Night or Letters on Notes, each with its own settings",
                   "piano visualizer floater style colors glow neon glass keys letters sparks beam", {}, [] { emit Bus::instance().openPianoLook(); }};
    out << Command{"action:keymap", "Actions", "piano", "Piano key map", "Which character plays which key", "notation octave layout", {},
                   [this] { KeyMapDialog::showFor(this); }};
    out << Command{"action:about", "Actions", "info", "About shhh", "Version, credits, the guide and what's new", "about version credits license github get started introduction welcome", {},
                   [this] { AboutDialog::showFor(this, AboutDialog::About); }};
    out << Command{"action:how-to-use", "Actions", "help", "How to Use", "The built-in guide, searchable", "help guide manual documentation how", {},
                   [this] { AboutDialog::showFor(this, AboutDialog::HowToUse); }};
    out << Command{"action:whats-new", "Actions", "sparkle", "What's New", "The changes of this version", "changelog new features release notes", {},
                   [this] { AboutDialog::showFor(this, AboutDialog::WhatsNew); }};
    {
        const bool waiting = Updater::instance().state() != Updater::State::None;
        out << Command{"action:update", "Actions", waiting ? "download" : "refresh", waiting ? QStringLiteral("Update to shhh %1").arg(Updater::instance().release().version) : QStringLiteral("Check for updates"),
                       UpdateDialog::summary(), "update upgrade version release github install newer", {}, [this, waiting] {
                           if (waiting) { UpdateDialog::showFor(this); return; }
                           Updater::instance().look(Updates::Ask::Now);
                           navigateTo("settings");
                           emit Bus::instance().revealSetting("updates");
                       }};
    }

    for (const SheetEntry& e : SheetStore::instance().all()) {
        const QString id = e.id;
        QString sub = Library::noteCount(e);
        if (id == ap.sheetId()) sub = QStringLiteral("Loaded · ") + sub;
        out << Command{"sheet:" + id, "Sheets", e.favorite ? "star-filled" : "sheets", e.name, sub,
                       e.author + ' ' + e.tags.join(' '), {}, [this, id] { go("sheets"); emit Bus::instance().openSheet(id); }};
    }
    for (const Collection& c : CollectionStore::instance().all()) {
        const QString id = c.id;
        out << Command{"collection:" + id, "Collections", c.id == CollectionStore::kFavorites ? "star" : "layers", c.name,
                       QStringLiteral("%1 sheet%2").arg(c.sheetIds.size()).arg(c.sheetIds.size() == 1 ? "" : "s"), "collection", {},
                       [this, id] { go("collections"); emit Bus::instance().openCollection(id); }};
    }
    struct S { const char* id; const char* page; const char* title; const char* icon; const char* keywords; };
    const S settings[] = {
        {"trigger", "settings", "Trigger key", "keyboard", "binding hotkey ="},
        {"restart", "settings", "Restart key", "keyboard", "binding hotkey reset"},
        {"profiles", "settings", "Playback profiles", "activity", "speed hold repeat run spacing slow fast normal"},
        {"startup", "settings", "Startup page", "dashboard", "open on launch reopen last sheet"},
        {"updates", "settings", "Updates", "download", "update version release install automatic github check"},
        {"pause", "settings", "Pause key", "keyboard", "binding hotkey pause resume"},
        {"workspace", "settings", "Workspace and layouts", "layout", "session restore layout panels window"},
        {"playbackHistory", "settings", "Playback History: recording and keeping", "history", "history record sessions delete retention keep days disable privacy"},
        {"holdNote", "settings", "Hold the note with the trigger key", "keyboard", "hold sustain release trigger held note length"},
        {"chordKeyLengths", "settings", "Keep each chord key's own length", "keyboard", "chord keys length hold release separately midi import own"},
        {"keepInRange", "settings", "Keep transposed notes in range", "sound", "transpose octave range skipped missing notes fold protection"},
        {"pauseKeyStarts", "settings", "Start Automatic playback with the pause key", "play", "backslash pause key start automatic immediately"},
        {"persheet", "settings", "Settings per sheet", "layers", "per sheet configuration defaults new sheets imported"},
        {"editing", "settings", "Sheet editing and auto-save", "save", "autosave auto save editing"},
        {"backups", "settings", "Backups", "archive", "restore automatic folder"},
        {"extensions", "settings", "Extensions", "puzzle", "plugins add-ons permissions"},
        {"syntax", "settings", "Syntax colors", "appearance", "colour highlight brackets dashes"},
        {"appearance", "settings", "Themes", "appearance", "theme colors dark light midnight onyx white creator motion"},
    };
    for (const S& s : settings) {
        const QString id = QString::fromLatin1(s.id), page = QString::fromLatin1(s.page);
        out << Command{"setting:" + id, "Settings", s.icon, QString::fromUtf8(s.title), QStringLiteral("Settings"),
                       QString::fromLatin1(s.keywords), {}, [this, id, page] {
                           if (m_focus) setFocusMode(false);
                           go(page);
                           emit Bus::instance().revealSetting(id);
                       }};
    }
    for (const Palette& t : Theme::instance().themes()) {
        const QString id = t.id;
        out << Command{"theme:" + id, "Themes", t.id == Theme::instance().currentId() ? "check" : "appearance",
                       QStringLiteral("Switch theme: %1").arg(t.name), t.blurb, "theme color", {}, [id] {
                           Theme::instance().setTheme(id);
                           toast(QStringLiteral("Theme: %1").arg(Theme::p().name), "appearance");
                       }};
    }
    for (const ExtensionCommand& c : Extensions::instance().commands()) {
        const ExtensionInfo* x = Extensions::instance().find(c.extensionId);
        out << Command{QStringLiteral("ext:%1:%2").arg(c.extensionId, c.title), "Extensions", "puzzle", c.title,
                       x ? x->name : c.extensionId, c.action, {}, [this, a = c.action, arg = c.argument] { runExtensionCommand(a, arg); }};
    }
    return out;
}

bool MainWindow::eventFilter(QObject* o, QEvent* e) {
    const auto type = e->type();
    if (o == m_sidebar && (type == QEvent::Resize || type == QEvent::Show || type == QEvent::Hide)) placeSidebar();
    else if (o == m_sidebarSlot && (type == QEvent::Move || type == QEvent::Resize)) placeSidebar();
    else if (o == m_scrim) {
        if (type == QEvent::MouseButtonPress) {
            closeFloatingSidebar();
            return true;
        }
        if (type == QEvent::Paint) {
            QPainter(m_scrim).fillRect(m_scrim->rect(), withAlpha(QColor(0, 0, 0), (Theme::p().dark ? 0.35 : 0.18) * m_sidebar->openness()));
            return true;
        }
    }
    return QMainWindow::eventFilter(o, e);
}

void MainWindow::placeSidebar() {
    if (m_placing || !m_sidebarSlot || !m_scrim) return;
    m_placing = true;
    const bool shown = !m_sidebar->isHidden();
    const int w = m_sidebar->width();
    const int slotWidth = width() < 820 ? std::min(w, int(Sidebar::Collapsed)) : w;
    m_sidebarSlot->setVisible(shown);
    if (m_sidebarSlot->minimumWidth() != slotWidth || m_sidebarSlot->maximumWidth() != slotWidth) m_sidebarSlot->setFixedWidth(slotWidth);
    const QRect slot = m_sidebarSlot->geometry();
    m_sidebar->setGeometry(slot.x(), slot.y(), w, slot.height());
    const bool floating = shown && w > slotWidth + 1;
    m_sidebar->setFloating(floating);
    if (floating) {
        m_scrim->setGeometry(slot.x() + slotWidth, slot.y(), m_root->width() - slot.x() - slotWidth, slot.height());
        m_scrim->show();
        m_scrim->update();
        m_sidebar->update();
        m_scrim->raise();
        m_sidebar->raise();
        if (m_toasts) m_toasts->raise();
        if (m_palette && m_palette->isVisible()) m_palette->raise();
    } else m_scrim->hide();
    m_placing = false;
}

void MainWindow::closeFloatingSidebar() {
    if (!m_sidebar->floating() || m_sidebar->collapsed()) return;
    m_syncing = true;
    m_sidebar->setCollapsed(true);
    m_syncing = false;
    m_autoCollapsed = true;
}

void MainWindow::resizeEvent(QResizeEvent* e) {
    QMainWindow::resizeEvent(e);
    placeSidebar();
    if (m_palette && m_palette->isVisible()) m_palette->setGeometry(m_root->rect());
    const int narrow = width() < 1080 ? 1 : 0;
    if (narrow == m_wasNarrow || m_focus) return;
    const bool first = m_wasNarrow < 0;
    m_wasNarrow = narrow;
    m_syncing = true;
    if (narrow && !m_sidebar->collapsed()) {
        m_autoCollapsed = true;
        m_sidebar->setCollapsed(true, !first);
    } else if (!narrow && m_autoCollapsed) {
        m_autoCollapsed = false;
        m_sidebar->setCollapsed(false);
    }
    m_syncing = false;
}

void MainWindow::showEvent(QShowEvent* e) {
    QMainWindow::showEvent(e);
    m_root->setFocus(Qt::OtherFocusReason);
    styleTitleBar();
    if (m_onTop) applyAlwaysOnTop();
    if (!m_recoveryOffered && !Recovery::instance().pending().isEmpty())
        QTimer::singleShot(600, this, [this] { if (!m_recoveryOffered) offerRecovery(); });
}

void MainWindow::styleTitleBar() { applyNativeTitleBar(this); }

void MainWindow::applyAlwaysOnTop() {
    m_onTop = Preferences::instance().alwaysOnTop();
#ifdef Q_OS_WIN
    if (testAttribute(Qt::WA_WState_Created))
        SetWindowPos(reinterpret_cast<HWND>(winId()), m_onTop ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
#else
    const bool shown = isVisible();
    setWindowFlag(Qt::WindowStaysOnTopHint, m_onTop);
    if (shown) show();
#endif
}

QJsonObject MainWindow::captureLayout() const {
    QJsonObject o;
    o["geometry"] = QString::fromLatin1(saveGeometry().toBase64());
    o["maximized"] = isMaximized();
    o["compact"] = m_compactOn;
    o["sidebarCollapsed"] = m_sidebar->collapsed();
    {
        const FloatingSettings fs = FloatingSettings::load();
        QJsonObject f{{"open", !VisualViewers::all().isEmpty()}, {"layout", int(fs.layout)}};
        if (FloaterWindow* w = VisualViewers::first()) {
            const QRect g = w->geometry();
            f["geometry"] = QJsonArray{g.x(), g.y(), g.width(), g.height()};
        }
        o["floating"] = f;
    }
    if (auto* dash = qobject_cast<DashboardPage*>(m_pages.value("dashboard")))
        o["dashboard"] = QJsonObject{{"order", QJsonArray::fromStringList(dash->order())}, {"hidden", QJsonArray::fromStringList(dash->hidden())},
                                     {"half", QJsonArray::fromStringList(dash->halfWidths())}};
    if (auto* player = qobject_cast<AutoplayerPage*>(m_pages.value("autoplayer"))) {
        o["autoplayerFull"] = player->fullView();
        if (!player->focusMode()) o["autoplayerFullHeight"] = player->ownHeight();
    }
    if (auto* viewer = qobject_cast<ViewerPage*>(m_pages.value("viewer"))) o["viewerTab"] = viewer->workspace()->currentTab();
    o["activityTimeline"] = ViewerStyle::current().waveform;
    if (auto* h = qobject_cast<HumanizerPage*>(m_pages.value("humanizer"))) {
        o["humanizerAutomatic"] = h->showingAutomatic();
        o["humanizerNatural"] = h->showingNaturalMode();
    }
    return o;
}

void MainWindow::applyLayout(const QJsonObject& o) {
    if (m_compactOn && o.contains("compact") && !o.value("compact").toBool()) setCompact(false, false);
    if (o.contains("geometry")) {
        restoreGeometry(QByteArray::fromBase64(o.value("geometry").toString().toLatin1()));
        const QRect avail = screen()->availableGeometry();
        if (!avail.intersects(frameGeometry())) move(avail.center() - QPoint(width() / 2, height() / 2));
        if (o.value("maximized").toBool()) setWindowState(windowState() | Qt::WindowMaximized);
        else if (isMaximized()) setWindowState(windowState() & ~Qt::WindowMaximized);
    }
    if (o.contains("sidebarCollapsed") && !m_focus) m_sidebar->setCollapsed(o.value("sidebarCollapsed").toBool(), isVisible());
    if (o.contains("floating")) {
        const QJsonObject f = o.value("floating").toObject();
        FloatingSettings fs = FloatingSettings::load();
        fs.layout = FloatingSettings::Layout(std::clamp(f.value("layout").toInt(int(fs.layout)), 0, 2));
        fs.save();
        emit Bus::instance().floatingSettingsChanged();
        setFloatingViewer(f.value("open").toBool());
        const QJsonArray g = f.value("geometry").toArray();
        if (FloaterWindow* w = VisualViewers::first(); w && g.size() == 4 && g[2].toInt() > 0 && g[3].toInt() > 0)
            w->setGeometry(QRect(g[0].toInt(), g[1].toInt(), g[2].toInt(), g[3].toInt()));
    }
    if (o.contains("dashboard")) {
        const QJsonObject d = o.value("dashboard").toObject();
        auto list = [&](const char* k) {
            QStringList l;
            for (const QJsonValue& v : d.value(QLatin1String(k)).toArray()) l << v.toString();
            return l;
        };
        if (auto* dash = qobject_cast<DashboardPage*>(m_pages.value("dashboard"))) dash->setArrangement(list("order"), list("hidden"), list("half"));
    }
    if (o.contains("autoplayerFull"))
        if (auto* player = qobject_cast<AutoplayerPage*>(m_pages.value("autoplayer"))) {
            if (const int tall = o.value("autoplayerFullHeight").toInt()) player->setFullHeight(tall);
            else if (o.contains("autoplayerFullHeight")) player->useUsualHeight();
            player->setFullView(o.value("autoplayerFull").toBool());
        }
    if (o.contains("viewerTab"))
        if (auto* viewer = qobject_cast<ViewerPage*>(m_pages.value("viewer"))) viewer->workspace()->showTab(o.value("viewerTab").toInt());
    if (o.contains("activityTimeline") && o.value("activityTimeline").toBool() != ViewerStyle::current().waveform) {
        ViewerStyle v = ViewerStyle::current();
        v.waveform = o.value("activityTimeline").toBool();
        v.save();
    }
    if (o.contains("humanizerAutomatic"))
        if (auto* h = qobject_cast<HumanizerPage*>(m_pages.value("humanizer"))) {
            if (o.value("humanizerNatural").toBool()) { if (!h->showingNaturalMode()) h->showNaturalMode(); }
            else if (h->showingAutomatic() != o.value("humanizerAutomatic").toBool() || h->showingNaturalMode())
                h->showAutomatic(o.value("humanizerAutomatic").toBool());
        }
    if (o.value("compact").toBool()) setCompact(true, false);
}

QJsonObject MainWindow::captureSession() const {
    QJsonObject s = captureLayout();
    s["page"] = m_current;
    if (auto* sheets = qobject_cast<SheetsPage*>(m_pages.value("sheets"))) s["sheet"] = sheets->currentId();
    if (auto* c = qobject_cast<CollectionsPage*>(m_pages.value("collections"))) s["collection"] = c->currentId();
    QJsonArray windows;
    for (const auto& w : m_windows) if (w && w->isVisible()) windows.append(w->sheetId());
    s["sheetWindows"] = windows;
    if (auto* viewer = qobject_cast<ViewerPage*>(m_pages.value("viewer"))) {
        const RollView* roll = viewer->workspace()->roll();
        s["viewer"] = QJsonObject{{"sheet", Autoplayer::instance().sheetId()}, {"fromMs", roll->visibleFromMs()}};
    }
    return s;
}

void MainWindow::restoreSession(const QJsonObject& s) {
    m_restoring = true;
    applyLayout(s);
    const QString page = s.value("page").toString(), last = Preferences::instance().lastPage();
    go(Preferences::instance().startPage() != QLatin1String("last") ? startPage()
       : m_pages.contains(last) ? last : m_pages.contains(page) ? page : startPage(), false);
    if (const QString id = s.value("sheet").toString(); SheetStore::instance().find(id))
        if (auto* sheets = qobject_cast<SheetsPage*>(m_pages.value("sheets"))) sheets->openSheet(id);
    if (const QString id = s.value("collection").toString(); !id.isEmpty())
        if (auto* c = qobject_cast<CollectionsPage*>(m_pages.value("collections"))) c->select(id);
    const QJsonArray windows = s.value("sheetWindows").toArray();
    if (!windows.isEmpty())
        QTimer::singleShot(600, this, [this, windows] {
            for (const QJsonValue& v : windows) if (SheetStore::instance().find(v.toString())) openSheetWindow(v.toString());
        });
    const QJsonObject viewer = s.value("viewer").toObject();
    if (viewer.value("sheet").toString() == Autoplayer::instance().sheetId() && !Autoplayer::instance().sheetId().isEmpty())
        QTimer::singleShot(0, this, [this, at = viewer.value("fromMs").toDouble()] {
            if (auto* v = qobject_cast<ViewerPage*>(m_pages.value("viewer"))) {
                v->workspace()->roll()->setFollow(false);
                v->workspace()->roll()->showTime(at);
                v->workspace()->roll()->setFollow(true);
            }
        });
    m_restoring = false;
}

void MainWindow::saveSession() {
    if (m_restoring) return;
    WorkspaceStore::instance().setSession(captureSession());
}

bool MainWindow::applySavedLayout(const QString& name) {
    const SavedLayout* l = WorkspaceStore::instance().find(name);
    if (!l) { notifyError(QStringLiteral("There's no layout called “%1”").arg(name)); return false; }
    const QString shown = l->name;
    applyLayout(l->layout);
    toast(QStringLiteral("Layout: %1").arg(shown), "layout");
    return true;
}

void MainWindow::saveLayoutAs() {
    const auto name = Library::askText(this, "Save layout", "Name", WorkspaceStore::instance().uniqueName("My layout"), "Save");
    if (!name || name->trimmed().isEmpty()) return;
    QString err;
    const QString saved = WorkspaceStore::instance().saveLayout(*name, captureLayout(), &err);
    if (saved.isEmpty()) notifyError(err);
    else toast(QStringLiteral("Layout “%1” saved").arg(saved), "layout");
}

void MainWindow::showFromTray() {
    if (m_compactOn) {
        m_started = true;
        m_compactWin->present();
        return;
    }
    if (isMinimized()) showNormal();
    else show();
    raise();
    activateWindow();
}

bool MainWindow::hasUnsavedEdits() const {
    auto* sheets = qobject_cast<SheetsPage*>(m_pages.value("sheets"));
    auto* player = qobject_cast<AutoplayerPage*>(m_pages.value("autoplayer"));
    bool windows = false;
    for (const auto& w : m_windows) windows |= w && w->isDirty();
    auto* viewer = qobject_cast<ViewerPage*>(m_pages.value("viewer"));
    auto* themes = findChild<ThemesPage*>();
    return (sheets && sheets->isDirty()) || (player && player->editorDirty()) || Autoplayer::instance().hasDraft() || windows
        || (viewer && viewer->workspace()->hasUnsavedChanges()) || (themes && themes->editorDirty()) || sheetFloatersHaveUnsavedEdits();
}

bool MainWindow::busyNow() const { return Autoplayer::instance().inSession() || hasUnsavedEdits() || listeningFloatersHaveUnsavedNotes(); }

QString MainWindow::whatIsLost() const {
    QString text;
    if (Autoplayer::instance().inSession()) text += QStringLiteral(" Listening stops now.");
    if (hasUnsavedEdits()) {
        const auto* themes = findChild<ThemesPage*>();
        text += themes && themes->editorDirty() ? QStringLiteral(" Unsaved edits (a theme you're editing included) will be lost.") : QStringLiteral(" Unsaved sheet edits will be lost.");
    }
    if (listeningFloatersHaveUnsavedNotes()) text += QStringLiteral(" The notes in the Listening floater aren't saved yet and will be lost.");
    return text;
}

void MainWindow::restart(bool ask) {
    if (auto* sheets = qobject_cast<SheetsPage*>(m_pages.value("sheets"))) sheets->flushAutoSave();
    if (ask && busyNow() && confirmRestart && !confirmRestart()) return;
    exitApplication(false);
    QStringList arguments{QStringLiteral("--after"), QString::number(QCoreApplication::applicationPid())};
    if (Updater::instance().state() != Updater::State::Ready) arguments << QStringLiteral("--no-splash");
    if (launch) launch(arguments);
}

bool MainWindow::exitApplication(bool askFirst) {
    if (m_exiting) return true;
    if (auto* sheets = qobject_cast<SheetsPage*>(m_pages.value("sheets"))) sheets->flushAutoSave();
    if (askFirst && (Preferences::instance().confirmExit() || busyNow()) && confirmExit && !confirmExit()) return false;
    m_exiting = true;
    saveSession();
    if (Updater::instance().state() == Updater::State::Ready) {
        const QString reason = QStringLiteral("Before updating to %1").arg(Updater::instance().release().version);
        const QVector<BackupInfo> kept = Backups::instance().list();
        if (std::none_of(kept.begin(), kept.end(), [&](const BackupInfo& b) { return b.reason == reason; })) Backups::instance().create(reason);
    }
    Configurations::instance().flush();
    Autoplayer::instance().stop();
    Recovery::instance().dropAll();
    for (const auto& w : m_windows) {
        if (!w) continue;
        w->askOnClose = [] { return 1; };
        w->close();
    }
    m_palette->hide();
    m_tray->hide();
    m_compactWin->hide();
    hide();
    if (quit) quit();
    return true;
}

void MainWindow::closeEvent(QCloseEvent* e) {
    if (m_exiting) { e->accept(); return; }
    e->ignore();
    handleClose();
}

void MainWindow::handleClose() {
    if (m_exiting) return;
    if (Preferences::instance().closeToTray() && m_tray->available()) {
        saveSession();
        hide();
        m_compactWin->dismiss();
        m_palette->hide();
        if (!Paths::settings().value("window/trayHintShown", false).toBool()) {
            Paths::settings().setValue("window/trayHintShown", true);
            const QString message = QStringLiteral("It's in the system tray, and the trigger key keeps working. Use Exit shhh to quit.");
            if (!DesktopNotices::instance().show(Bus::Info, message, "power", QStringLiteral("Still running")))
                m_tray->notify("shhh is still running", message);
        }
        return;
    }
    exitApplication(true);
}
