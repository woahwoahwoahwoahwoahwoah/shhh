#pragma once
#include "ui/components/Containers.h"

#include <QPointer>
#include <QVector>

class Button;
class ListeningPanel;

class ListenBox : public Card {
    Q_OBJECT
public:
    explicit ListenBox(QWidget* parent = nullptr);
    ~ListenBox() override;

private:
    void follow();
    void refresh();
    void say();
    QPointer<ListeningPanel> m_panel;
    IconTile* m_icon;
    ElidedLabel* m_title;
    QLabel* m_text;
    QVector<Button*> m_buttons;
    Button* m_floater;
};
