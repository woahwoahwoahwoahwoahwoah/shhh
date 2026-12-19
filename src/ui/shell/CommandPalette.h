#pragma once
#include <QVector>
#include <QWidget>
#include <functional>

class QLineEdit;
class Tween;
class QGraphicsOpacityEffect;

struct Command {
    QString id;
    QString category;
    QString icon;
    QString title;
    QString subtitle;
    QString keywords;
    QString shortcut;
    std::function<void()> run;
};

class CommandPalette : public QWidget {
    Q_OBJECT
public:
    explicit CommandPalette(QWidget* parent);
    std::function<QVector<Command>()> provider;

    void open(const QString& query = {});
    void close();
    bool isOpen() const { return isVisible(); }
    void setQuery(const QString& q);
    QString query() const;
    QStringList visibleTitles() const;
    QString selectedId() const;
    bool runSelected();
    bool runId(const QString& id);
    void moveSelection(int delta);
    static QStringList recentIds();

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
    bool m_closing = false;
    Tween* m_tween;
    QGraphicsOpacityEffect* m_fx;
};
