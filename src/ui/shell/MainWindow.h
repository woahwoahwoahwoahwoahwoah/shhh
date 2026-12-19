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

    FloatingViewer* floatingViewer() const;
    void setFloatingViewer(bool open);

    void setFocusMode(bool on);
    bool focusMode() const { return m_focus; }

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
