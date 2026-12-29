#pragma once
#include <QObject>
#include <QString>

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
    void openSheet(const QString& id);
    void openSheetWindow(const QString& id);
    void openLibraryCard(const QString& id);
    void openCollection(const QString& id);
    void revealSetting(const QString& setting);
    void createSheet();
    void importSheets();
    void editTheme(const QString& id);
    void setFocusMode(bool on);
    void setCompactWindow(bool on);
    void compactWindowChanged(bool on);
    void openFloatingViewer();
    void closeFloatingViewer();
    void floatingSettingsChanged();
    void viewerStyleChanged();
    void openPianoLook();
    void showNotes(const QList<int>& notes);
    void editNote(int index);
    void openNaturalSettings();
    void showMainWindow();
    void showAutoplayer();
    void importMidi(const QString& path);
    void searchScores(const QString& query);
    void focusModeChanged(bool on);
    void motionChanged(bool enabled);
    void requestExit();
    void requestRestart(bool ask = false);

private:
    Bus() = default;
};

inline void notifyUser(Bus::Notice kind, const QString& message, const QString& icon = {}) {
    emit Bus::instance().notify(kind, message, icon);
}
inline void toast(const QString& message, const QString& icon = QStringLiteral("check")) {
    notifyUser(Bus::Success, message, icon);
}
inline void notifyInfo(const QString& message, const QString& icon = QStringLiteral("info")) {
    notifyUser(Bus::Info, message, icon);
}
inline void notifyWarning(const QString& message) { notifyUser(Bus::Warning, message, QStringLiteral("info")); }
inline void notifyError(const QString& message) { notifyUser(Bus::Error, message, QStringLiteral("x")); }
inline void navigateTo(const QString& page) { emit Bus::instance().navigate(page); }
