#pragma once
#include <QVector>
#include <QWidget>

class SheetDocument;
class RollView;

// The whole sheet at a glance, drawn like a waveform: how many keys sound at each moment,
// so busy and quiet passages stand out. Sections are colored bands, the part already played
// is tinted, and a handle marks the playhead.
//
// Click or drag to move playback there (when it shows the playing sheet); with a note view
// attached, the part in view is outlined and a click on a draft scrolls the view instead.
class ActivityTimeline : public QWidget {
    Q_OBJECT
public:
    explicit ActivityTimeline(bool compact = false, QWidget* parent = nullptr);
    void setDocument(SheetDocument* doc);
    void setRoll(RollView* roll);                  // outline what it shows; scroll it for drafts
    QVector<double> levels() const { return m_levels; }   // 0..1 per column, for tests
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent*) override;

private:
    void rebuild();
    void moveTo(double x);
    double xForMs(double ms) const;
    double msForX(double x) const;
    bool showsPlayback() const;

    SheetDocument* m_doc = nullptr;
    RollView* m_roll = nullptr;
    bool m_compact;
    bool m_dragging = false;
    qint64 m_totalMs = 1;
    QVector<double> m_levels;
};
