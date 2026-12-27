#pragma once
#include <QSet>
#include <QTimer>
#include <QWidget>

namespace Notation { struct Event; }
class SheetDocument;
class QScrollBar;
class Tween;
class Pacer;

class RollView : public QWidget {
    Q_OBJECT
public:
    explicit RollView(bool compact = false, QWidget* parent = nullptr);

    void setDocument(SheetDocument* doc);
    SheetDocument* document() const { return m_doc; }
    QSet<int> selection() const { return m_selection; }
    int primary() const { return m_primary; }
    void setSelection(const QSet<int>& s, int primary = -1, bool scroll = true);
    void selectAll();
    void setClickJumps(bool on) { m_clickJumps = on; }
    void setClickNavigates(bool on) { m_clickNavigates = on; }
    void setTimelineEditing(bool on);
    bool timelineEditing() const { return m_editing; }
    enum class Tool { Select, Add, Cut, Delete };
    void setTool(Tool tool);
    Tool tool() const { return m_tool; }
    static QCursor toolCursor(Tool tool);
    void setTimeEditable(bool on) { m_timeEditable = on; }
    void setFollow(bool on);
    bool follow() const { return m_follow; }
    void setShowDelays(bool on) { m_showDelays = on; update(); }
    void setKeyboard(bool on);
    bool keyboard() const { return m_keyboard; }
    double keyboardWidth() const;
    QRectF keyboardRect() const;
    QPair<double, double> plotEdges() const { const QRectF r = plotRect(); return {r.left(), r.right()}; }
    bool gliding() const { return m_glide.isActive(); }
    bool showDelays() const { return m_showDelays; }
    double zoom() const { return m_pxPerSec; }
    void setZoom(double pxPerSec, double anchorX = -1);
    void zoomBy(double factor);
    void fit();
    void ensureVisible(int index);
    void showTime(double ms);
    double visibleFromMs() const { return m_scrollMs; }
    double visibleToMs() const;
    int noteAt(const QPointF& p) const;
    bool spotAt(const QPointF& p, int* after, int* pitch) const;
    bool spotUnderCursor(int* after, int* pitch) const;
    QSet<int> overlapping() const;
    int keyDurationMs(int index, int step, int key, int whole) const;
    QRectF noteRect(int index) const;
    double playheadX() const;
    bool playbackShown() const;

signals:
    void selectionChanged();
    void jumpRequested(int index);
    void contextMenuRequested(int index, const QPoint& globalPos);
    void zoomChanged(double pxPerSec);
    void viewChanged();
    void moveRequested(int deltaMs, int deltaSemitones);
    void resizeRequested(int index, int durationMs);
    void deleteRequested();
    void insertRequested();
    void labelClicked(int first, int last);
    void editBlocked();
    void reorderRequested(int before);
    void toolUsed(RollView::Tool tool, int note, const QPointF& at);
    void toolChanged();

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void leaveEvent(QEvent*) override;
    void contextMenuEvent(QContextMenuEvent* e) override;

private:
    void sync();
    void onPosition();
    double xForMs(double ms) const;
    double msForX(double x) const;
    double yForPitch(int pitch) const;
    QRectF plotRect() const;
    void updateScrollBar();
    int noteDurationMs(int index) const;
    void loadLabels();
    bool nearRightEdge(int index, const QPointF& p) const;
    bool nearPlayhead(const QPointF& p) const;
    void scrubTo(double x);
    int count() const;
    double waitsHeight() const;
    double timeStep(double* minor = nullptr) const;
    void pointAt(const QPointF& at);
    QColor statusColor(int index) const;
    QColor noteColor(const Notation::Event& e, const QString& keys, int pitch) const;
    void paintFloating(QPainter& p) const;
    void paintGround(QPainter& p, const QRectF& plot, double rowH) const;
    void paintGutter(QPainter& p, const QRectF& plot, double rowH) const;
    void paintRuler(QPainter& p, const QRectF& plot, double playhead) const;
    void paintLabels(QPainter& p, const QRectF& plot) const;
    void paintWaits(QPainter& p, const QRectF& plot) const;
    void paintGhost(QPainter& p, const QRectF& plot, double rowH) const;

    SheetDocument* m_doc = nullptr;
    bool m_compact;
    bool m_clickJumps = false;
    bool m_clickNavigates = false;
    bool m_follow = true;
    bool m_showDelays = true;
    bool m_keyboard = false;
    QTimer m_glide;
    Pacer* m_keysPacer = nullptr;
    qint64 m_longestMs = 2500;
    void syncGlide();
    bool keysLeft() const;
    double m_pxPerSec = 120;
    double m_scrollMs = 0;
    int m_minPitch = 24, m_maxPitch = 36;
    qint64 m_totalMs = 1;
    QSet<int> m_selection;
    int m_primary = -1;
    Tween* m_pulse = nullptr;
    double m_pulseT = 0;
    QSet<int> m_pulsed;
    int m_hover = -1;
    int m_hoverPitch = -1;
    QPointF m_pointer;
    int m_anchor = -1;
    bool m_rubber = false;
    QPointF m_rubberFrom, m_rubberTo;
    bool m_pressedOnNote = false;
    QScrollBar* m_scroll;
    double m_medianGap = 300;
    enum class Drag { None, Pending, Move, Resize, Reorder };
    bool m_reorderPending = false;
    int m_reorderBefore = -1;
    int reorderTarget(double x) const;
    bool m_editing = false;
    Tool m_tool = Tool::Select;
    bool toolActive() const { return m_tool != Tool::Select && m_editing && !m_compact; }
    void updateCursor(const QPointF& at);
    bool m_timeEditable = true;
    Drag m_drag = Drag::None;
    bool m_resizeGrip = false;
    int m_dragNote = -1;
    bool m_selectOnRelease = false;
    QPointF m_dragFrom;
    double m_dragMs = 0;
    int m_dragPitch = 0;
    bool m_scrubbing = false;
    struct Label { int first = 0, last = 0; QString text, kind; };
    QVector<Label> m_labels;
    mutable QVector<QPair<QRectF, int>> m_labelHits;
};

QColor sectionColor(const QString& kind, bool plain = false);
QColor selectionColor();
