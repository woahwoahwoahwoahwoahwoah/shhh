#pragma once
#include <QWidget>

class IconButton;
class Avatar;
class UpdateButton;

class TopBar : public QWidget {
    Q_OBJECT
public:
    explicit TopBar(QWidget* parent = nullptr);
    QWidget* paletteButton() const { return m_search; }
    IconButton* pinButton() const { return m_pin; }
    void recentMenu();
    void layoutMenu();
    class ControlPanel* openControlPanel();
protected:
    void resizeEvent(QResizeEvent* e) override;
    void showEvent(QShowEvent* e) override;
private:
    void positionSearch();
    void helpMenu();
    QWidget* m_left;
    QWidget* m_right;
    QWidget* m_search;
    UpdateButton* m_update;
    IconButton* m_recent;
    IconButton* m_layouts;
    IconButton* m_pin;
    IconButton* m_compact;
    IconButton* m_help;
    IconButton* m_settings;
    Avatar* m_avatar;
};

QString shortcutsText();
