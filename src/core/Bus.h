#pragma once
#include <QObject>
#include <QString>

// Application-wide signal bus. Pages and shell widgets communicate through it
// instead of holding references to each other.
class Bus : public QObject {
    Q_OBJECT
public:
    enum Notice { Success, Info, Warning, Error };
    static Bus& instance() { static Bus b; return b; }

signals:
    void navigate(const QString& page);
    void notify(int kind, const QString& message, const QString& icon);
    void requestSidebarCollapsed(bool collapsed);
    void sidebarCollapsed(bool collapsed);
    void badge(const QString& page, int count);
    void openPalette();
    void openSheet(const QString& id);            // show it in the Sheets page
    void openSheetWindow(const QString& id);      // in a window of its own
    void openCollection(const QString& id);
    void revealSetting(const QString& setting);   // the page holding it scrolls to it and highlights it
    void createSheet();
    void importSheets();
    void editTheme(const QString& id);            // theme creator; empty = a new theme
    void setFocusMode(bool on);
    void openFloatingViewer();
    void closeFloatingViewer();
    void floatingViewerChanged(bool open);
    void floatingSettingsChanged();
    void viewerStyleChanged();                 // Settings -> Visual Viewer
    void showNotes(const QList<int>& notes);   // select these notes in the Visual Viewer
    void editNote(int index);                  // open the playing sheet for editing (Sheets page), this note selected
    void openNaturalSettings();                // Note Configuration, its Natural tab
    void showMainWindow();
    void importMidi(const QString& path);       // empty: ask for a file
    void focusModeChanged(bool on);
    void motionChanged(bool enabled);
    void requestExit();     // quit shhh entirely (window, tray icon, autoplayer)
    void requestRestart();  // after restoring a backup

private:
    Bus() = default;
};

inline void notifyUser(Bus::Notice kind, const QString& message, const QString& icon = {}) {
    emit Bus::instance().notify(kind, message, icon);
}
// Confirmation of something the user did ("Sheet saved").
inline void toast(const QString& message, const QString& icon = QStringLiteral("check")) {
    notifyUser(Bus::Success, message, icon);
}
inline void notifyInfo(const QString& message, const QString& icon = QStringLiteral("info")) {
    notifyUser(Bus::Info, message, icon);
}
inline void notifyWarning(const QString& message) { notifyUser(Bus::Warning, message, QStringLiteral("info")); }
// Something didn't work; stays a little longer.
inline void notifyError(const QString& message) { notifyUser(Bus::Error, message, QStringLiteral("x")); }
inline void navigateTo(const QString& page) { emit Bus::instance().navigate(page); }
