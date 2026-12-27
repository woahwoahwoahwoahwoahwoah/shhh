#pragma once
#include <QVector>
#include <QWidget>

class QPainter;
class SheetDocument;
class RollView;

class ActivityTimeline : public QWidget {
    Q_OBJECT
public:
    explicit ActivityTimeline(bool compact = false, QWidget* parent = nullptr);
    void setDocument(SheetDocument* doc);
    void setRoll(RollView* roll);
    QVector<double> levels() const { return m_levels; }
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent*) override;

private:
    void rebuild();
    void fitToRoll();
    void paintPlain(QPainter& p);
    void moveTo(double x);
    double xForMs(double ms) const;
    double msForX(double x) const;
    bool showsPlayback() const;

    SheetDocument* m_doc = nullptr;
    RollView* m_roll = nullptr;
    bool m_compact;
    bool m_dragging = false;
    double m_left = 2, m_right = 2;
    qint64 m_totalMs = 1;
    QVector<double> m_levels;
};
