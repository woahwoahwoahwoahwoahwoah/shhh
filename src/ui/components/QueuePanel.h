#pragma once
#include <QWidget>

class QAbstractButton;
class QLabel;
class QVBoxLayout;
class Toggle;
class IconButton;

class QueuePanel : public QWidget {
    Q_OBJECT
public:
    explicit QueuePanel(QWidget* parent = nullptr);
    bool dropRow(int from, int before);
    QWidget* head() const { return m_head; }
    static constexpr const char* kRowMime = "application/x-shhh-queue-row";

private:
    void rebuild();
    void refreshNow();
    QWidget* m_head;
    QLabel* m_title;
    QLabel* m_count;
    Toggle* m_advance;
    IconButton* m_clear;
    QWidget* m_now;
    QLabel* m_nowName;
    QLabel* m_nowState;
    QWidget* m_bar;
    IconButton* m_prev;
    IconButton* m_next;
    QWidget* m_list;
    QVBoxLayout* m_rows;
    QLabel* m_empty;
};
