#pragma once
#include <QColor>
#include <QIcon>
#include <QPixmap>
#include <QString>

class QPainter;

// Stroke icon set on a 24px grid, rendered from inline SVG at device pixel ratio.
namespace Icons {
QPixmap pixmap(const QString& name, const QColor& color, int size = 18, double stroke = 1.6);
QIcon icon(const QString& name, const QColor& color, int size = 16);
QIcon blank(int size = 16);
void draw(QPainter& p, const QString& name, const QColor& color, double x, double y, int size = 18, double stroke = 1.6);
} // namespace Icons

// The shhh mark: a single continuous, tapering serpent line that forms an S.
namespace Logo {
void paint(QPainter& p, const QRectF& rect, const QColor& ink);
// The mark in a box of a widget: the same picture as everywhere, whole, smoothly sized to the box
// at any display scaling.
void draw(QPainter& p, const QRectF& rect, const QColor& ink);
QPixmap pixmap(int size, const QColor& ink, qreal dpr = 2.0);
QPixmap appIcon(int size); // ink on a dark tile, for the window/taskbar icon

// A moment of the serpent's animation (used by the splash screen).
struct SerpentPose {
    double reveal = 1.0;     // 0..1: how much of the body is drawn, tail to head
    double head = 1.0;       // 0..1: head grown in
    double wavePhase = 0.0;  // radians: a slow slither travelling along the body
    double waveAmp = 0.0;    // displacement, in 24-unit logo space
    double tongue = 1.0;     // 0..1: tongue flick
};
// Draws the mark in `pose`. `eye` is painted (not punched out) so it works on any surface.
void paintAnimated(QPainter& p, const QRectF& rect, const QColor& ink, const QColor& eye, const SerpentPose& pose);
} // namespace Logo
