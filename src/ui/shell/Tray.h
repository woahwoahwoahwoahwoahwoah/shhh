#pragma once
#include <QObject>
#include <QPointer>

class QSystemTrayIcon;
class Menu;

// shhh's system-tray presence: an icon that shows whether the autoplayer is
// listening, and a menu drawn with shhh's own Menu (themed, rounded) rather
// than the plain operating-system one.
class Tray : public QObject {
    Q_OBJECT
public:
    explicit Tray(QObject* parent = nullptr);
    ~Tray() override;
    bool available() const;
    void show();
    void hide();
    bool visible() const;
    void notify(const QString& title, const QString& message);
    Menu* menu() const { return m_menu; }
    void rebuildMenu();               // called before the menu opens, so labels are current

signals:
    void openWindow();
    void openPage(const QString& key);
    void exitRequested();

private:
    void refreshIcon();
    QSystemTrayIcon* m_icon;
    Menu* m_menu;
    QPointer<Menu> m_sheetMenu;
    bool m_listening = false;
};
