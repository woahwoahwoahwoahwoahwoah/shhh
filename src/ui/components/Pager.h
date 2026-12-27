#pragma once
#include <QWidget>

class QAbstractButton;
class Dropdown;
class QLabel;
class QLineEdit;
class QHBoxLayout;

class Pager : public QWidget {
    Q_OBJECT
public:
    static constexpr int kDefaultSize = 7;
    static constexpr int kMaxSize = 100;
    static const QList<int>& sizeChoices();
    explicit Pager(const QString& settingsKey, bool compact = false, QWidget* parent = nullptr, int usual = kDefaultSize);

    void setCount(int count);
    int count() const { return m_count; }
    int page() const { return m_page; }
    int pageSize() const { return m_size; }
    int pageCount() const;
    int first() const { return m_page * m_size; }
    int end() const;
    int pageOf(int index) const { return m_size > 0 ? index / m_size : 0; }
    void setPage(int page);
    void setPageSize(int size);
    void reset() { m_page = 0; sync(); }
    void addAction(QWidget* w);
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
