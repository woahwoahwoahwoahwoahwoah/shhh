#pragma once
#include "core/transcribe/Score.h"

#include <QWidget>

class QScrollBar;

// The transcription as notes on a timeline, the way it's written (measures one after another,
// repeats not unfolded, so it lines up with the page): pitch up, time across, measures marked
// and numbered. The right hand in the accent color, the left in another; notes the reading is
// unsure of are outlined (amber: check it, red: doubtful). The selected note is ringed.
//
// Click a note to select it; with a note selected, ↑ ↓ change its pitch, Shift+↑ ↓ its octave,
// ← → move it, Shift+← → make it shorter or longer, Delete removes it. In "add" mode a click
// on an empty spot adds a note there. Ctrl+wheel zooms; the wheel scrolls.
class ScoreRoll : public QWidget {
    Q_OBJECT
public:
    explicit ScoreRoll(QWidget* parent = nullptr);
    void setScore(const Transcribe::Score* score);   // kept; call refresh() after it changes
    void refresh();
    void setSelected(int noteId, bool show = true);
    int selected() const { return m_selected; }
    void setPlayhead(double writtenQuarters);         // < 0: none
    void setAddMode(bool on);
    bool addMode() const { return m_addMode; }
    // The grid notes move and are added on, in quarters (1/4: sixteenths).
    void setGrid(const Transcribe::Frac& quarters) { m_grid = quarters; }
    Transcribe::Frac grid() const { return m_grid; }
    // Where a point is: the measure, the offset in it (on the grid), the pitch. False outside.
    bool locate(const QPointF& p, int* measure, Transcribe::Frac* offset, int* midi) const;
    QRectF noteRect(int noteId) const;                // where a note is drawn (for tests)
    // The hands' colors, the same on the timeline and on the page (they read on white paper too).
    static QColor handColor(Transcribe::Hand hand);

signals:
    void noteClicked(int noteId);                      // 0: clicked off every note
    void addRequested(int measure, const Transcribe::Frac& offset, int midi);
    // "pitch" ±1, "octave" ±1, "move" ±1 (grid steps), "length" ±1 (grid steps), "delete".
    void editRequested(const QString& kind, int amount);

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    bool event(QEvent*) override;

private:
    double xOf(double quarters) const;
    double yOf(int midi) const;
    double rowHeight() const;
    int noteAt(const QPointF& p) const;
    void updateScrollBar();
    void ensureVisible(int noteId);

    const Transcribe::Score* m_score = nullptr;
    QVector<double> m_starts;                         // each measure's start, in quarters
    double m_total = 0;
    int m_low = 48, m_high = 84;
    double m_scale = 26;                               // pixels a quarter note
    int m_selected = 0;
    int m_hover = 0;
    double m_playhead = -1;
    bool m_addMode = false;
    QPointF m_mouse{-1, -1};
    Transcribe::Frac m_grid{1, 4};
    QScrollBar* m_bar;
    static constexpr int kGutter = 40, kHeader = 18, kBar = 12;
};
