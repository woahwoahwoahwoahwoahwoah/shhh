#pragma once
#include "core/audio/Transcription.h"

#include <QImage>
#include <QPointer>
#include <QWidget>

class QScrollBar;

class AudioRoll : public QWidget {
    Q_OBJECT
public:
    explicit AudioRoll(QWidget* parent = nullptr);
    void setData(const Audio::Transcription* t, const Audio::Waveform* w, const Audio::Activations* a);
    void refresh();

    double pixelsPerSecond() const { return m_pps; }
    void setPixelsPerSecond(double pps, double aroundSeconds = -1);
    void zoomBy(double factor);
    void fit();
    void reveal(double seconds);
    double viewStart() const { return m_left; }
    double viewSeconds() const;
    void setPlayhead(double seconds, bool follow);
    double playhead() const { return m_playhead; }

    void setSection(double a, double b);
    bool hasSection() const { return m_b > m_a; }
    double sectionStart() const { return m_a; }
    double sectionEnd() const { return m_b; }

    QList<int> selection() const { return m_selection; }
    void setSelection(const QList<int>& ids, bool show = true);
    void selectAll();
    int current() const { return m_selection.isEmpty() ? 0 : m_selection.last(); }

    enum class Tool { Select, Draw };
    void setTool(Tool t);
    Tool tool() const { return m_tool; }
    void setGrid(int division);
    int grid() const { return m_grid; }
    double snap(double seconds) const;
    double gridStep(double atSeconds) const;
    void setShowHeard(bool on);
    bool showHeard() const { return m_showHeard; }
    struct Ghost { int midi; double start, end; };
    void setGhosts(const QVector<Ghost>& g) { m_ghosts = g; update(); }
    const QVector<Ghost>& ghosts() const { return m_ghosts; }

    QRectF noteRect(int id) const;
    QPointF pointFor(double seconds, int midi) const;
    QRect waveformRect() const;
    QRect rollRect() const;

signals:
    void seekRequested(double seconds);
    void playheadMoved(double seconds);
    void sectionChanged(double a, double b);
    void selectionChanged();
    void moveRequested(const QList<int>& ids, double seconds, int semitones);
    void resizeRequested(int id, double start, double end);
    void addRequested(double start, double end, int midi);
    void editRequested(const QString& kind, int amount);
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
    double yOf(int midi) const;
    int midiAt(double y) const;
    double total() const;
    QRect rulerRect() const;
    QRect gutterRect() const;
    int noteAt(const QPointF& p, int* edge = nullptr) const;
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
    double m_pps = 60;
    double m_left = 0;
    double m_rowHeight = 8;
    int m_top = 0;
    double m_playhead = -1;
    double m_a = 0, m_b = -1;
    QVector<Ghost> m_ghosts;
    QList<int> m_selection;
    Tool m_tool = Tool::Select;
    int m_grid = 4;
    bool m_showHeard = true;
    double m_longest = 0;
    double m_waveGain = 1;
    Drag m_drag = Drag::None;
    QPointF m_press, m_mouse{-1, -1};
    bool m_moved = false;
    double m_pressTime = 0;
    int m_pressMidi = 0;
    int m_pressNote = 0;
    QList<int> m_boxBase;
    double m_dragSeconds = 0;
    int m_dragSemitones = 0;
    int m_hover = 0, m_hoverKey = -1, m_playingKey = -1;
    QImage m_heard;
    QString m_heardKey;
    QScrollBar* m_hbar;
    QScrollBar* m_vbar;
    bool m_syncing = false;
    bool m_fitPending = false;
    static constexpr int kGutter = 52, kRuler = 22, kWave = 66, kGap = 6, kBar = 10;
};
