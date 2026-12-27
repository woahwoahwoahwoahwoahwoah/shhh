#pragma once
#include "core/transcribe/Score.h"

#include <QWidget>

class QScrollBar;

class ScoreRoll : public QWidget {
    Q_OBJECT
public:
    explicit ScoreRoll(QWidget* parent = nullptr);
    void setScore(const Transcribe::Score* score);
    void refresh();
    void setSelected(int noteId, bool show = true);
    int selected() const { return m_selected; }
    void setPlayhead(double writtenQuarters);
    void setAddMode(bool on);
    bool addMode() const { return m_addMode; }
    void setGrid(const Transcribe::Frac& quarters) { m_grid = quarters; }
    void setPlain(bool on) { m_plain = on; }
    Transcribe::Frac grid() const { return m_grid; }
    bool locate(const QPointF& p, int* measure, Transcribe::Frac* offset, int* midi) const;
    QRectF noteRect(int noteId) const;
    static QColor handColor(Transcribe::Hand hand);

signals:
    void noteClicked(int noteId);
    void addRequested(int measure, const Transcribe::Frac& offset, int midi);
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
    QVector<double> m_starts;
    double m_total = 0;
    int m_low = 48, m_high = 84;
    double m_scale = 26;
    int m_selected = 0;
    int m_hover = 0;
    double m_playhead = -1;
    bool m_addMode = false;
    bool m_plain = false;
    QPointF m_mouse{-1, -1};
    Transcribe::Frac m_grid{1, 4};
    QScrollBar* m_bar;
    static constexpr int kGutter = 40, kHeader = 18, kBar = 12;
};
