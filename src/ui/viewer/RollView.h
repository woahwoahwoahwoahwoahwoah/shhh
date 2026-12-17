#pragma once
#include <QSet>
#include <QTimer>
#include <QWidget>

class SheetDocument;
class QScrollBar;
class Tween;

// The sheet as notes on a time line: time runs left to right (the timing Automatic
// playback uses, so gaps, chords and runs are visible), pitch bottom to top. Rows are
// labelled with note names — or, with setKeyboard, a piano keyboard beside them, a key for each
// row, lit while it sounds. Nothing here plays sound.
//
// It shows a SheetDocument: the live one (the Autoplayer's sheet — the playhead, the trail
// of recently played notes and the loop are drawn, and the playhead can be dragged to move
// playback) or a draft in the Sheet Editor.
//
// Viewing: click a note to select it (and, with clickNavigates, to make it the next note
// played); Ctrl adds, Shift extends, drag an empty area to select several; double-click or
// Enter plays from a note. Editing (setTimelineEditing): drag selected notes to move them
// in time (setTimeEditable) and up or down in pitch, drag a note's right edge to change its
// length. The view only previews; the page decides what changes.
class RollView : public QWidget {
    Q_OBJECT
public:
    explicit RollView(bool compact = false, QWidget* parent = nullptr);

    void setDocument(SheetDocument* doc);
    SheetDocument* document() const { return m_doc; }
    QSet<int> selection() const { return m_selection; }
    int primary() const { return m_primary; }                // the note whose details are shown
    void setSelection(const QSet<int>& s, int primary = -1, bool scroll = true);
    void selectAll();
    void setClickJumps(bool on) { m_clickJumps = on; }       // a click only moves playback (floating viewer)
    void setClickNavigates(bool on) { m_clickNavigates = on; }   // a click selects and moves playback
    void setTimelineEditing(bool on);
    bool timelineEditing() const { return m_editing; }
    // Editing tools: a click among the notes adds a note there, or cuts or deletes the note (with
    // the rest of the selection when it's part of one). The pointer shows the tool over the notes.
    // Select is the usual clicking, dragging and selecting; tools only act while editing.
    enum class Tool { Select, Add, Cut, Delete };
    void setTool(Tool tool);
    Tool tool() const { return m_tool; }
    static QCursor toolCursor(Tool tool);
    void setTimeEditable(bool on) { m_timeEditable = on; }   // moves in time allowed (Automatic's time line)
    void setFollow(bool on);
    bool follow() const { return m_follow; }
    void setShowDelays(bool on) { m_showDelays = on; update(); }
    // A piano along one side of the rows (Settings: left or right, its width), a key for each
    // row. On the left, while playback runs with Follow on, the notes travel into the keys:
    // the view keeps the moment playing at the keys' edge.
    void setKeyboard(bool on);
    bool keyboard() const { return m_keyboard; }
    double keyboardWidth() const;                             // 0 when it isn't shown
    QRectF keyboardRect() const;                              // where the keys are (empty when off)
    bool gliding() const { return m_glide.isActive(); }       // notes moving into the keys now
    bool showDelays() const { return m_showDelays; }
    double zoom() const { return m_pxPerSec; }               // pixels per second
    void setZoom(double pxPerSec, double anchorX = -1);
    void zoomBy(double factor);
    void fit();
    void ensureVisible(int index);
    void showTime(double ms);                                 // scroll so this moment is in view
    double visibleFromMs() const { return m_scrollMs; }
    double visibleToMs() const;
    int noteAt(const QPointF& p) const;
    // A place among the notes, for inserting one there: `after` is the note before it in time
    // (-1: before the first), `pitch` the row (as played). False when `p` isn't over the notes.
    bool spotAt(const QPointF& p, int* after, int* pitch) const;
    bool spotUnderCursor(int* after, int* pitch) const;      // where the mouse pointer is now
    // Notes whose keys are still down when the same key sounds again (drawn hatched, with a
    // warning edge, so blocks on one row never hide each other).
    QSet<int> overlapping() const;
    int keyDurationMs(int index, int step, int key, int whole) const;   // how long one key's block is, in a note drawn `whole` long
    QRectF noteRect(int index) const;                         // bounding box on screen (empty if off screen)
    double playheadX() const;                                 // -1 when playback isn't shown
    bool playbackShown() const;                               // this document is what's playing

signals:
    void selectionChanged();
    void jumpRequested(int index);
    void contextMenuRequested(int index, const QPoint& globalPos);
    void zoomChanged(double pxPerSec);
    void viewChanged();                                       // scrolled or zoomed
    void moveRequested(int deltaMs, int deltaSemitones);      // move the selected notes
    void resizeRequested(int index, int durationMs);          // the note (and the rest of the selection) this long
    void deleteRequested();
    void insertRequested();
    void labelClicked(int first, int last);
    void editBlocked();                                       // tried to drag while only viewing
    // Alt-drag of the selection, or a section's label dragged: the notes move as a block to
    // just before note `before` (total = the end).
    void reorderRequested(int before);
    void toolUsed(RollView::Tool tool, int note, const QPointF& at);   // note: -1 for Add (at: where)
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
    void sync();                    // the plan changed: pitch range, content width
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

    SheetDocument* m_doc = nullptr;
    bool m_compact;
    bool m_clickJumps = false;
    bool m_clickNavigates = false;
    bool m_follow = true;
    bool m_showDelays = true;
    bool m_keyboard = false;
    QTimer m_glide;                 // frames while notes travel into the keys
    void syncGlide();
    bool keysLeft() const;
    double m_pxPerSec = 120;
    double m_scrollMs = 0;          // time at the left edge of the plot
    int m_minPitch = 24, m_maxPitch = 36;
    qint64 m_totalMs = 1;
    QSet<int> m_selection;
    int m_primary = -1;
    Tween* m_pulse = nullptr;      // a short glow on notes that were just selected
    double m_pulseT = 0;
    QSet<int> m_pulsed;
    int m_hover = -1;
    int m_anchor = -1;
    bool m_rubber = false;
    QPointF m_rubberFrom, m_rubberTo;
    bool m_pressedOnNote = false;
    QScrollBar* m_scroll;
    double m_medianGap = 300;
    // timeline editing
    enum class Drag { None, Pending, Move, Resize, Reorder };
    bool m_reorderPending = false;  // the press can become a reorder (Alt on a selected note, or a label)
    int m_reorderBefore = -1;      // where the block would land
    int reorderTarget(double x) const;
    bool m_editing = false;
    Tool m_tool = Tool::Select;
    bool toolActive() const { return m_tool != Tool::Select && m_editing && !m_compact; }
    void updateCursor(const QPointF& at);
    bool m_timeEditable = true;
    Drag m_drag = Drag::None;
    bool m_resizeGrip = false;     // the press was on a note's right edge
    int m_dragNote = -1;
    bool m_selectOnRelease = false;
    QPointF m_dragFrom;
    double m_dragMs = 0;
    int m_dragPitch = 0;
    bool m_scrubbing = false;      // dragging the playhead
    struct Label { int first = 0, last = 0; QString text, kind; };
    QVector<Label> m_labels;
    mutable QVector<QPair<QRectF, int>> m_labelHits;   // chip → label
};

// The color a section kind is drawn in (labels without a kind: the accent).
QColor sectionColor(const QString& kind);
