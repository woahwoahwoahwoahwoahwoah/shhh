#pragma once
#include "core/audio/Transcription.h"

#include <QImage>
#include <QPointer>
#include <QWidget>

class QScrollBar;

// Audio Reader's timeline: one time axis for everything —
//
//   ruler      bars and beats (when a beat was found), else seconds
//   waveform   the recording; the part played is tinted; drag across it to mark a section
//   notes      a piano roll of the notes found, by how sure they are: solid (sure), amber
//              (check it), red (doubtful); a dot marks notes you checked, changed or added.
//              Behind them, optionally, what the note model heard (its raw note strength).
//
// Selecting: click a note (Ctrl toggles, Shift adds), drag an empty spot to select a box,
// Ctrl+A all. Editing: drag notes to move them in time and pitch, drag an end to change it;
// in Draw a drag on an empty spot adds a note there (in Select, a double-click does).
// Moves and new notes keep to the grid (Alt: free). Keys: ↑ ↓ pitch (Shift: octave), ← → move,
// Shift+← → length, Delete, Space plays. Wheel scrolls, Shift+wheel moves through the keys,
// Ctrl+wheel zooms. Click the keyboard to hear a key.
class AudioRoll : public QWidget {
    Q_OBJECT
public:
    explicit AudioRoll(QWidget* parent = nullptr);
    // Kept, not copied; call refresh() after they change.
    void setData(const Audio::Transcription* t, const Audio::Waveform* w, const Audio::Activations* a);
    void refresh();

    // The view.
    double pixelsPerSecond() const { return m_pps; }
    void setPixelsPerSecond(double pps, double aroundSeconds = -1);
    void zoomBy(double factor);
    void fit();                                      // the whole recording in view
    void reveal(double seconds);                     // scrolls it into view
    double viewStart() const { return m_left; }
    double viewSeconds() const;
    void setPlayhead(double seconds, bool follow);   // < 0: none
    double playhead() const { return m_playhead; }

    // A section of the recording (to play once or loop); b <= a: none.
    void setSection(double a, double b);
    bool hasSection() const { return m_b > m_a; }
    double sectionStart() const { return m_a; }
    double sectionEnd() const { return m_b; }

    // Selected notes.
    QList<int> selection() const { return m_selection; }
    void setSelection(const QList<int>& ids, bool show = true);
    void selectAll();
    int current() const { return m_selection.isEmpty() ? 0 : m_selection.last(); }

    enum class Tool { Select, Draw };
    void setTool(Tool t);
    Tool tool() const { return m_tool; }
    void setGrid(int division);                      // 1/division of a beat; 0: free (10 ms)
    int grid() const { return m_grid; }
    double snap(double seconds) const;               // on the grid
    double gridStep(double atSeconds) const;         // how far one grid step is there, in seconds
    void setShowHeard(bool on);
    bool showHeard() const { return m_showHeard; }
    // Where a suggestion's notes would go: dashed outlines among the notes.
    struct Ghost { int midi; double start, end; };
    void setGhosts(const QVector<Ghost>& g) { m_ghosts = g; update(); }
    const QVector<Ghost>& ghosts() const { return m_ghosts; }

    // For tests: where things are drawn.
    QRectF noteRect(int id) const;
    QPointF pointFor(double seconds, int midi) const;   // the middle of that key's row
    QRect waveformRect() const;
    QRect rollRect() const;

signals:
    void seekRequested(double seconds);
    void playheadMoved(double seconds);              // however it moved
    void sectionChanged(double a, double b);
    void selectionChanged();
    void moveRequested(const QList<int>& ids, double seconds, int semitones);
    void resizeRequested(int id, double start, double end);
    void addRequested(double start, double end, int midi);
    void editRequested(const QString& kind, int amount);   // "pitch", "octave", "move", "length" (±1), "delete"
    void auditionRequested(int midi);
    void playRequested();
    void contextMenuRequested(const QPoint& globalPos);

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void showEvent(QShowEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    bool event(QEvent*) override;

private:
    enum class Drag { None, Section, Seek, Box, Move, ResizeStart, ResizeEnd, Draw };
    double xOf(double seconds) const;
    double timeAt(double x) const;
    double yOf(int midi) const;                      // top of the key's row
    int midiAt(double y) const;
    double total() const;                            // seconds the timeline spans
    QRect rulerRect() const;
    QRect gutterRect() const;
    int noteAt(const QPointF& p, int* edge = nullptr) const;   // edge: -1 start, 1 end, 0 body
    void clampView();
    void syncBars();
    void fitRows();
    void paintRuler(QPainter& p);
    void paintWaveform(QPainter& p);
    void paintRoll(QPainter& p);
    void paintGutter(QPainter& p);
    void paintGrid(QPainter& p, const QRect& area, bool labels);
    void rebuildHeard();
    QString describe(int id) const;

    const Audio::Transcription* m_t = nullptr;
    const Audio::Waveform* m_w = nullptr;
    const Audio::Activations* m_act = nullptr;
    double m_pps = 60;                               // pixels a second
    double m_left = 0;                               // the time at the left edge
    double m_rowHeight = 8;
    int m_top = 0;                                   // pixels scrolled down through the keys
    double m_playhead = -1;
    double m_a = 0, m_b = -1;                        // the section
    QVector<Ghost> m_ghosts;
    QList<int> m_selection;
    Tool m_tool = Tool::Select;
    int m_grid = 4;
    bool m_showHeard = true;
    double m_longest = 0;                            // the longest note (for finding visible ones)
    double m_waveGain = 1;                           // a quiet recording drawn as large as a loud one
    // Dragging.
    Drag m_drag = Drag::None;
    QPointF m_press, m_mouse{-1, -1};
    bool m_moved = false;
    double m_pressTime = 0;
    int m_pressMidi = 0;
    int m_pressNote = 0;
    QList<int> m_boxBase;                            // selection before a Shift-box
    double m_dragSeconds = 0;                        // the move (or new end) being dragged
    int m_dragSemitones = 0;
    int m_hover = 0, m_hoverKey = -1, m_playingKey = -1;
    QImage m_heard;                                  // what the model heard, for the current view
    QString m_heardKey;
    QScrollBar* m_hbar;
    QScrollBar* m_vbar;
    bool m_syncing = false;
    bool m_fitPending = false;                       // fit the view at its first real size
    static constexpr int kGutter = 52, kRuler = 22, kWave = 66, kGap = 6, kBar = 10;
};
