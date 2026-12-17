#pragma once
#include <QWidget>

class QAbstractButton;
class QLabel;
class QVBoxLayout;
class Toggle;
class IconButton;

// The song queue, compact: what's playing now (its name, how far it is, Previous and Next),
// then the sheets up next — numbered, each with a grip to drag it to another place and a button
// to take it out — and Add, Clear and whether the queue moves on by itself. Everything goes
// through the Autoplayer's own queue (Autoplayer::queue), so the palette, the Sheet Library's
// "Add to queue" and this panel always agree.
class QueuePanel : public QWidget {
    Q_OBJECT
public:
    explicit QueuePanel(QWidget* parent = nullptr);
    // Drag and drop of the rows: the sheet at `from` moves to just before `before` (count: the end).
    bool dropRow(int from, int before);
    static constexpr const char* kRowMime = "application/x-shhh-queue-row";

private:
    void rebuild();          // the rows (when the queue changes)
    void refreshNow();       // the playing sheet and its progress (often: no rows rebuilt)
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
