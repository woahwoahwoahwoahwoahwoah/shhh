#pragma once
#include <QFrame>
#include <QHash>
#include <QMainWindow>
#include <QPointer>
#include <QTimer>
#include <functional>

class QJsonObject;
class QStackedWidget;
class Sidebar;
class TopBar;
class ToastHost;
class Page;
class CommandPalette;
class SheetWindow;
class Tray;
class Tween;
class FloatingViewer;
struct Command;
struct RecoveryDraft;

class Workspace : public QFrame {
    Q_OBJECT
public:
    explicit Workspace(QWidget* parent = nullptr);
    QStackedWidget* stack() const { return m_stack; }
protected:
    void paintEvent(QPaintEvent*) override;
private:
    QStackedWidget* m_stack;
};

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow();
    ~MainWindow() override;
    void go(const QString& key, bool animate = true);
    QString current() const { return m_current; }
    static QStringList pageOrder();
    static QString pageForDigit(int index);      // Ctrl+1…Ctrl+0 (0-based: 9 is Ctrl+0); empty: none
    static int digitForPage(const QString& key); // the reverse; -1: none
    Page* page(const QString& key) const { return m_pages.value(key); }
    CommandPalette* palette() const { return m_palette; }
    QVector<Command> commands();         // everything the palette can find, as of now
    TopBar* topBar() const { return m_topbar; }
    Sidebar* sidebar() const { return m_sidebar; }
    Tray* tray() const { return m_tray; }

    // Sheets in windows of their own.
    SheetWindow* openSheetWindow(const QString& id);
    QList<SheetWindow*> sheetWindows() const;

    // The floating viewer: a window of its own that stays up when this one is hidden.
    FloatingViewer* floatingViewer() const;   // the first Visual Viewer floater (nullptr: none open)
    void setFloatingViewer(bool open);

    // Focus Mode: sidebar and top bar out of the way, the sheet as large as possible.
    void setFocusMode(bool on);
    bool focusMode() const { return m_focus; }

    // Workspace: a layout is how the window and its panels are arranged (window size and
    // place, sidebar, floating viewer, dashboard sections, panels shown); the session is the
    // layout plus what was open, restored at start when Settings → Workspace says so.
    QJsonObject captureLayout() const;
    void applyLayout(const QJsonObject& layout);
    QJsonObject captureSession() const;
    void restoreSession(const QJsonObject& session);
    void saveSession();
    bool applySavedLayout(const QString& name);
    void saveLayoutAs();                      // asks for a name
    // Always on top (Preferences::alwaysOnTop), applied to the window.
    void applyAlwaysOnTop();

    // Unsaved edits left behind when shhh last closed unexpectedly: offered back once.
    void offerRecovery();
    std::function<int(const RecoveryDraft&)> askRecover;   // 0 restore, 1 discard, 2 decide later (tests replace it)

    // Two separate ways out: the window's X hides to the tray (unless that's turned
    // off), while exitApplication() ends shhh entirely — window, tray icon, autoplayer.
    void showFromTray();
    bool exitApplication(bool askFirst = true);   // false if the user cancelled
    bool hasUnsavedEdits() const;
    // Replaceable for tests.
    std::function<void()> quit;
    std::function<bool()> confirmExit;

protected:
    void showEvent(QShowEvent* e) override;
    void closeEvent(QCloseEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;

private:
    void addPage(Page* page);
    void styleTitleBar();
    void runExtensionCommand(const QString& action, const QString& argument);
    QString startPage() const;

    QWidget* m_root;
    TopBar* m_topbar;
    Sidebar* m_sidebar;
    Workspace* m_sheet;
    ToastHost* m_toasts;
    CommandPalette* m_palette = nullptr;
    Tray* m_tray = nullptr;
    bool m_exiting = false;
    QHash<QString, Page*> m_pages;
    QStringList m_order;
    QString m_current;
    QHash<QString, QPointer<SheetWindow>> m_windows;
    bool m_autoCollapsed = false;
    bool m_syncing = false;
    int m_wasNarrow = -1;
    bool m_focus = false;
    Tween* m_focusTween;
    double m_focusT = 0;
    int m_sidebarWidth = 0;
    QTimer m_backupTimer;
    QTimer m_sessionTimer;
    bool m_onTop = false;
    bool m_restoring = false;
    bool m_recoveryOffered = false;
};
