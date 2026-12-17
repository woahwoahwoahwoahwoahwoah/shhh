#pragma once
#include <QVector>
#include <QWidget>
#include <functional>

class QLineEdit;
class Tween;
class QGraphicsOpacityEffect;

// Something the palette can do. Ids are stable ("page:sheets", "action:start", "sheet:<id>")
// so recently used commands can be remembered.
struct Command {
    QString id;
    QString category;     // Actions, Pages, Sheets, Collections, Settings, Themes, Extensions
    QString icon;
    QString title;
    QString subtitle;
    QString keywords;     // extra words that find it
    QString shortcut;
    std::function<void()> run;
};

// Ctrl+K: a centered overlay that searches every page, sheet, collection, setting and
// action. Type to filter (matched letters are emphasised), arrows to move, Enter to run,
// Esc to close. With nothing typed it shows the commands used most recently first.
class CommandPalette : public QWidget {
    Q_OBJECT
public:
    explicit CommandPalette(QWidget* parent);
    std::function<QVector<Command>()> provider;   // the window supplies fresh commands on open

    void open(const QString& query = {});
    void close();
    bool isOpen() const { return isVisible(); }
    void setQuery(const QString& q);
    QString query() const;
    // Results as shown: titles in order, and which is selected (tests and accessibility).
    QStringList visibleTitles() const;
    QString selectedId() const;
    bool runSelected();
    bool runId(const QString& id);
    void moveSelection(int delta);
    static QStringList recentIds();

    // Fuzzy match: 0 = no match; matched character positions go to `hits`.
    static int score(const QString& text, const QString& query, QVector<int>* hits = nullptr);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;
    bool eventFilter(QObject* o, QEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;

private:
    struct Row { int item = -1; QString header; QRectF rect; };
    struct Item { Command cmd; QVector<int> hits; int score = 0; };
    void refilter();
    void relayout();
    void placeEdit();
    void ensureVisible();
    QRectF panelRect() const;
    QRectF listRect() const;
    int rowAt(const QPointF& p) const;
    void remember(const QString& id);

    QLineEdit* m_edit;
    QVector<Command> m_all;
    QVector<Item> m_items;
    QVector<Row> m_rows;
    int m_selected = -1;
    double m_scroll = 0;
    double m_contentH = 0;
    double m_shown = 0;
    bool m_closing = false;   // fading out: focus belongs to whatever the command opened
    Tween* m_tween;
    QGraphicsOpacityEffect* m_fx;
};
