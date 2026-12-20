#pragma once
#include <QHash>
#include <QSet>
#include <QWidget>
#include <functional>

#include "core/OctaveMarks.h"

class FloaterWindow;
class QVBoxLayout;

void buildRecorderFloater(FloaterWindow* w, QVBoxLayout* body);
void buildCurrentSheetFloater(FloaterWindow* w, QVBoxLayout* body);
bool sheetFloatersHaveUnsavedEdits();
extern std::function<int(const QString& sheetName)> askFloaterEdits;

class CurrentSheetView : public QWidget {
    Q_OBJECT
public:
    explicit CurrentSheetView(QWidget* parent = nullptr);
    void rebuild();
    QRectF noteRect(int index) const;
    int lineCount() const;
    int heightForWidth(int w) const override;
    bool hasHeightForWidth() const override { return true; }
    QSize sizeHint() const override;
    void setInteractive(bool on);
    bool interactive() const { return m_interactive; }
    int noteAt(const QPointF& pos) const;
    int hovered() const { return m_hover; }
    QList<int> selection() const;
    void setSelection(const QList<int>& notes);
    QString selectionText() const;
    QString text() const { return m_text; }
    QHash<int, int> octaveMarks() const { return m_marks; }
signals:
    void currentMoved(const QRect& area);
    void noteClicked(int index);
    void selectionChanged();
    void noteActivated(int index);
    void noteMenuRequested(int index, const QPoint& globalPos);
protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override;
    void contextMenuEvent(QContextMenuEvent* e) override;
    void leaveEvent(QEvent* e) override;
private:
    void setHover(int index);
    bool m_interactive = false;
    int m_hover = -1;
    QSet<int> m_selected;
    int m_anchor = -1;
    struct Row { int start = 0, length = 0; };
    void layoutFor(int width) const;
    QPointF charPos(int index) const;
    double xAt(int rowStart, int index) const;
    void rebuildMarks();
    QString m_text;
    QHash<int, int> m_marks;
    QVector<double> m_prefix;
    OctaveMarks::Context m_octave;
    QVector<int> m_syntax;
    QVector<QPair<int, int>> m_spans;
    mutable QVector<Row> m_rows;
    mutable int m_laidOutWidth = -1;
    mutable int m_cols = 1;
};
