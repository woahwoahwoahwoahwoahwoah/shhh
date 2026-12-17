#pragma once
#include "core/video/Watch.h"

#include <QImage>
#include <QWidget>

// A video's picture with its keyboard over it. Adjusting: every key's outline and the point it's
// looked at, all of which can be dragged into place — the ends, the heights, the whole keyboard or one
// key's point — with keys seen lit right now named in their color. Checking a reading: the same, with
// the notes found lit instead and nothing to drag. Ctrl+wheel (or the buttons) looks closer, dragging
// beside the keyboard moves around.
class KeyboardView : public QWidget {
    Q_OBJECT
public:
    explicit KeyboardView(bool editable, QWidget* parent = nullptr);

    void setPicture(const QImage& image, double seconds);   // (as decoded: any size of the same shape)
    void setMessage(const QString& text);                   // in place of a picture ("Opening the video…")
    const QImage& picture() const { return m_image; }
    void setKeyboard(const Video::Keyboard& k);
    const Video::Keyboard& keyboard() const { return m_keyboard; }
    void setRest(const QImage& rest);                       // the video with no key lit: what lit keys are told by
    void setShowKeys(bool on);
    bool showsKeys() const { return m_showKeys; }
    void setNotes(const QHash<int, int>& sounding);         // midi → hand: lit in the overlay
    QVector<Video::Lit> litNow() const { return m_lit; }

    int selected() const { return m_selected; }             // a key (midi), or -1
    void select(int midi);
    void setPicking(bool on);                               // the next click takes a key's color
    bool picking() const { return m_picking; }
    // What part of the picture is shown.
    void showAll();
    void showKeyboard();                                    // the keyboard across the whole width
    void zoomBy(double factor, const QPointF& around);
    double zoom() const;                                    // 1: the whole picture
    QSize sizeHint() const override { return {720, 420}; }
    QSize minimumSizeHint() const override { return {260, 160}; }
    // From the video's pixels to the widget's, and back.
    QPointF toWidget(const QPointF& video) const;
    QPointF toVideo(const QPointF& widget) const;

signals:
    void editing();                                         // being dragged: keyboard() has changed
    void edited();                                          // and let go (one step to undo)
    void selectionChanged(int midi);
    void colorPicked(int midi, const QColor& color);
    void litChanged();

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void leaveEvent(QEvent*) override;
    void wheelEvent(QWheelEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    bool event(QEvent* e) override;

private:
    enum class Grip { None, Left, Right, Top, Bottom, White, Black, Point, Whole, Pan };
    struct Hit { Grip grip = Grip::None; int midi = -1; };
    Hit at(const QPointF& widget) const;
    int keyAt(const QPointF& video) const;
    QRectF target() const;                                  // where the shown part is drawn
    void clampView();
    void look();                                            // which keys are lit in this picture
    void drag(const QPointF& widget);
    QLineF line(double y) const;                            // a height, across the keyboard, as the widget has it (it may be turned)
    QString say(int midi) const;

    const bool m_editable;
    QImage m_image, m_rest;
    double m_seconds = 0;
    QString m_message;
    Video::Keyboard m_keyboard, m_before;
    QRectF m_part;                                          // of the picture, in the video's pixels
    bool m_fitKeyboard = false;                             // keeps showing the keyboard as it's resized
    QHash<int, int> m_notes;
    QVector<Video::Lit> m_lit;
    bool m_showKeys = true, m_picking = false;
    int m_selected = -1;
    Hit m_hover, m_grip;
    QPointF m_from;                                         // where a drag started (the video's pixels; a pan: the widget's)
    QRectF m_partBefore;
    bool m_moved = false;
};

// The color notes of a hand are drawn in over a video (and in its legend): clear on any picture.
QColor handColor(int hand);
