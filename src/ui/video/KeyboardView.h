#pragma once
#include "core/video/Watch.h"

#include <QImage>
#include <QWidget>

class KeyboardView : public QWidget {
    Q_OBJECT
public:
    explicit KeyboardView(bool editable, QWidget* parent = nullptr);

    void setPicture(const QImage& image, double seconds);
    void setMessage(const QString& text);
    const QImage& picture() const { return m_image; }
    void setKeyboard(const Video::Keyboard& k);
    const Video::Keyboard& keyboard() const { return m_keyboard; }
    void setRest(const QImage& rest);
    void setShowKeys(bool on);
    bool showsKeys() const { return m_showKeys; }
    void setNotes(const QHash<int, int>& sounding);
    QVector<Video::Lit> litNow() const { return m_lit; }

    int selected() const { return m_selected; }
    void select(int midi);
    void setPicking(bool on);
    bool picking() const { return m_picking; }
    void showAll();
    void showKeyboard();
    void zoomBy(double factor, const QPointF& around);
    double zoom() const;
    QSize sizeHint() const override { return {720, 420}; }
    QSize minimumSizeHint() const override { return {260, 160}; }
    QPointF toWidget(const QPointF& video) const;
    QPointF toVideo(const QPointF& widget) const;

signals:
    void editing();
    void edited();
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
    QRectF target() const;
    void clampView();
    void look();
    void drag(const QPointF& widget);
    QLineF line(double y) const;
    QString say(int midi) const;

    const bool m_editable;
    QImage m_image, m_rest;
    double m_seconds = 0;
    QString m_message;
    Video::Keyboard m_keyboard, m_before;
    QRectF m_part;
    bool m_fitKeyboard = false;
    QHash<int, int> m_notes;
    QVector<Video::Lit> m_lit;
    bool m_showKeys = true, m_picking = false;
    int m_selected = -1;
    Hit m_hover, m_grip;
    QPointF m_from;
    QRectF m_partBefore;
    bool m_moved = false;
};

QColor handColor(int hand);
