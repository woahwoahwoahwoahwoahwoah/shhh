#pragma once
#include <QWidget>

class QLabel;
class QVBoxLayout;

class MidiTracksPanel : public QWidget {
    Q_OBJECT
public:
    explicit MidiTracksPanel(QWidget* parent = nullptr);
    void sync();
    int tracks() const { return m_tracks; }
    int playing() const { return m_playing; }
private:
    QVBoxLayout* m_list = nullptr;
    QLabel* m_note = nullptr;
    QString m_shownFor;
    int m_tracks = 0, m_playing = 0;
};
