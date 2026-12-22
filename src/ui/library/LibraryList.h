#pragma once
#include "ui/components/Controls.h"

#include <QTimer>
#include <functional>

class Menu;
class QLabel;
class QLineEdit;
class QScrollArea;
class QVBoxLayout;
struct LibraryEntry;

class PickRow : public Interactive {
    Q_OBJECT
public:
    PickRow(const QString& icon, const QString& title, const QString& sub, bool strong = false);
protected:
    void paintEvent(QPaintEvent*) override;
private:
    QString m_icon, m_sub;
    bool m_strong;
};

QLineEdit* searchField(const QString& placeholder, const QString& objectName);
QScrollArea* listArea(QVBoxLayout** list);

class LibraryList : public QWidget {
    Q_OBJECT
public:
    struct Setup {
        QString prefix;
        QString settings;
        QAbstractButton* midiOnly = nullptr;
        bool full = false;
        std::function<void(const QString& card)> showCard;
        std::function<void(const QString& card, QWidget* anchor)> openMenu;
        std::function<void()> loaded;
        std::function<void()> unread;
    };
    explicit LibraryList(const Setup& setup, QWidget* parent = nullptr);
    void showBoard(int source);
    int board() const { return m_board; }
    int found() const { return m_total; }
    void refill(bool fromTop);
protected:
    void showEvent(QShowEvent* e) override;
private:
    static constexpr int kStep = 60;
    QString key(const char* name) const;
    QString named(const char* name) const;
    void later();
    void buildFilters(QVBoxLayout* v);
    void sortMenu();
    void empty(bool filtered, int view);
    void showCount();
    QLayout* row(const LibraryEntry& e);
    const Setup m_setup;
    QLineEdit* m_search;
    SegmentedControl* m_view;
    Dropdown* m_genre = nullptr;
    IconButton* m_sortButton = nullptr;
    IconButton* m_refresh = nullptr;
    Button* m_boardChip = nullptr;
    QScrollArea* m_scroll;
    QVBoxLayout* m_list = nullptr;
    QLabel* m_count;
    QTimer m_typing, m_later;
    int m_limit = kStep;
    int m_board = -1;
    int m_sort = 0;
    int m_total = 0;
    bool m_stale = false;
};
