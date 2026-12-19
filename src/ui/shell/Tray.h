#pragma once
#include <QObject>
#include <QPointer>

class QSystemTrayIcon;
class Menu;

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
    void rebuildMenu();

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
