#pragma once
#include <QWidget>

class QAbstractButton;
class Dropdown;
class QLabel;
class QLineEdit;
class QHBoxLayout;

// Pages of a long list, in one centered line: [Previous] Page [2] of 5 [Next]  Per page [7 ▾].
// The page number is typed in place (Enter or leaving the field goes there; a page that doesn't
// exist is refused, and the field shows the page you're on again). How many items a page holds
// is a dropdown (kept in the settings under `settingsKey`; a size saved before that isn't one of
// its choices stays one). The list asks for its range with first() and end() after setCount();
// changed() says the page or its size changed. Extra controls (moving an item to another page)
// go at the end of the line with addAction(). Compact: arrows instead of Previous and Next, for
// a narrow column.
class Pager : public QWidget {
    Q_OBJECT
public:
    static constexpr int kDefaultSize = 7;
    static constexpr int kMaxSize = 100;
    static const QList<int>& sizeChoices();
    explicit Pager(const QString& settingsKey, bool compact = false, QWidget* parent = nullptr);

    void setCount(int count);          // the items in the list now; the page stays in range
    int count() const { return m_count; }
    int page() const { return m_page; }            // from 0
    int pageSize() const { return m_size; }
    int pageCount() const;                         // at least 1
    int first() const { return m_page * m_size; }  // the first item of the page
    int end() const;                               // one past its last item
    int pageOf(int index) const { return m_size > 0 ? index / m_size : 0; }
    void setPage(int page);            // clamped; changed() when it moves
    void setPageSize(int size);        // 1–100, saved; changed()
    void reset() { m_page = 0; sync(); }           // back to the first page, quietly (a new search, sort or filter)
    void addAction(QWidget* w);
    // The page typed in the field: goes there if it exists; otherwise false and the field goes
    // back to the page shown (what Enter and leaving the field do).
    bool submitTypedPage();

signals:
    void changed();

private:
    void sync();
    void syncSizes();
    QString m_key;
    int m_count = 0, m_page = 0, m_size = kDefaultSize;
    QAbstractButton* m_prev;
    QAbstractButton* m_next;
    bool m_compact = false;
    QLabel* m_pageWord;
    QLineEdit* m_field;
    QLabel* m_of;
    QLabel* m_none;
    Dropdown* m_sizes;
    QHBoxLayout* m_actions;
};
