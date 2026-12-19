#pragma once
#include <QWidget>

class QLabel;
class QVBoxLayout;

class MidiTracksPanel : public QWidget {
    Q_OBJECT
public:
    explicit MidiTracksPanel(QWidget* parent = nullptr);
    void sync();
private:
    QVBoxLayout* m_list = nullptr;
    QLabel* m_note = nullptr;
    QString m_shownFor;
};
