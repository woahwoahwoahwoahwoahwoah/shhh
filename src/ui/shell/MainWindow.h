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
class FloaterWindow;
class CompactView;
class CompactWindow;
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
    static QString pageForDigit(int index);
    static int digitForPage(const QString& key);
    Page* page(const QString& key) const { return m_pages.value(key); }
    CommandPalette* palette() const { return m_palette; }
    QVector<Command> commands();
    TopBar* topBar() const { return m_topbar; }
    Sidebar* sidebar() const { return m_sidebar; }
    Tray* tray() const { return m_tray; }

    SheetWindow* openSheetWindow(const QString& id);
    QList<SheetWindow*> sheetWindows() const;

    FloaterWindow* floatingViewer() const;
    void setFloatingViewer(bool open);

    void setFocusMode(bool on);
    bool focusMode() const { return m_focus; }
    void setCompact(bool on, bool animate = true);
    bool compact() const { return m_compactOn; }
    CompactView* compactView() const;
    CompactWindow* compactWindow() const { return m_compactWin; }
    void setVisible(bool visible) override;

    QJsonObject captureLayout() const;
    void applyLayout(const QJsonObject& layout);
    QJsonObject captureSession() const;
    void restoreSession(const QJsonObject& session);
    void saveSession();
    bool applySavedLayout(const QString& name);
    void saveLayoutAs();
    void applyAlwaysOnTop();

    void offerRecovery();
    std::function<int(const RecoveryDraft&)> askRecover;

    void showFromTray();
    bool exitApplication(bool askFirst = true);
    bool hasUnsavedEdits() const;
    std::function<void()> quit;
    std::function<bool()> confirmExit;
    std::function<bool()> confirmRestart;
    std::function<void(const QStringList&)> launch;

protected:
    void showEvent(QShowEvent* e) override;
    void closeEvent(QCloseEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;
    bool eventFilter(QObject* o, QEvent* e) override;

private:
    void restart(bool ask);
    bool busyNow() const;
    QString whatIsLost() const;
    void addPage(Page* page);
    void placeSidebar();
    void closeFloatingSidebar();
    void styleTitleBar();
    void runExtensionCommand(const QString& action, const QString& argument);
    QString startPage() const;

    QWidget* m_root;
    TopBar* m_topbar;
    Sidebar* m_sidebar;
    QWidget* m_sidebarSlot = nullptr;
    QWidget* m_scrim = nullptr;
    bool m_placing = false;
    Workspace* m_sheet;
    ToastHost* m_toasts = nullptr;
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
    CompactWindow* m_compactWin = nullptr;
    bool m_compactOn = false;
    bool m_started = false;
    void handleClose();
    Tween* m_focusTween;
    double m_focusT = 0;
    int m_sidebarWidth = 0;
    QTimer m_backupTimer;
    QTimer m_sessionTimer;
    bool m_onTop = false;
    bool m_restoring = false;
    bool m_recoveryOffered = false;
};
