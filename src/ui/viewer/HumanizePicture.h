#pragma once
#include "core/humanize/Humanize.h"

#include <QPixmap>
#include <QWidget>

class QScrollBar;
class Tween;

class HumanizePicture : public QWidget {
    Q_OBJECT
public:
    enum class Shows { Original, Humanized, Compare };
    struct Fact { QString name, value, change; };

    explicit HumanizePicture(QWidget* parent = nullptr);
    void setMusic(const Humanize::Score& before, const Humanize::Score& after, bool humanized, bool sameSheet);
    bool humanized() const { return m_humanized; }
    void setShows(Shows shows, bool animate = true);
    Shows shows() const { return m_shows; }
    double zoom() const { return m_pxPerSec; }
    void setZoom(double pxPerSec, double anchorX = -1);
    void zoomBy(double factor) { setZoom(m_pxPerSec * factor); }
    void showAll();
    bool allShown() const;
    double fromMs() const { return m_scrollMs; }
    void showTime(double ms);
    int noteAt(const QPointF& at) const;
    QRectF noteRect(int note) const;
    int picked() const { return m_picked; }
    void pick(int note, bool scroll = true);
    QString heading(int note) const;
    QVector<Fact> facts(int note) const;
    double playheadX() const;
    QSize sizeHint() const override { return {620, 170}; }

signals:
    void viewChanged();

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void leaveEvent(QEvent* e) override;

private:
    struct Layer {
        QVector<Humanize::Note> notes;
        QVector<qint64> pedal;
        QVector<int> order;
        QVector<qint64> reach;
        void take(const Humanize::Score& s);
        template <class Do> void each(double fromUs, double toUs, Do what) const;
    };
    const Layer& shown() const { return m_blend > 0 ? m_after : m_before; }
    Humanize::Note now(int note) const;
    template <class Do> void eachNow(Do what) const;
    QRectF plotRect() const;
    QRectF velocityRect() const;
    QRectF pedalRect() const;
    double rowHeight() const;
    double xFor(double us) const;
    double leastZoom() const;
    double visibleMs() const;
    QRectF rectFor(const Humanize::Note& n) const;
    QColor colorOf(int note, int pitch) const;
    double timeStep() const;
    void touch();
    void updateScrollBar();
    void render();
    void paintGround(QPainter& p) const;
    void paintNotes(QPainter& p) const;
    void paintVelocity(QPainter& p) const;
    void paintPedal(QPainter& p) const;
    void paintFacts(QPainter& p, int note) const;
    void follow();

    Layer m_before, m_after;
    QVector<quint8> m_kinds;
    QVector<int> m_first;
    bool m_humanized = false;
    Shows m_shows = Shows::Compare;
    int m_low = 48, m_high = 84;
    double m_slackUs = 0;
    qint64 m_lengthUs = 0;
    double m_pxPerSec = 110, m_scrollMs = 0;
    double m_blend = 0, m_ghost = 0;
    Tween* m_blending;
    Tween* m_ghosting;
    QScrollBar* m_bar;
    QPixmap m_still;
    bool m_stale = true;
    int m_hover = -1, m_picked = -1;
    bool m_pressed = false, m_dragging = false;
    QPointF m_from;
    double m_fromMs = 0;
};
