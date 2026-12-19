#pragma once
#include <QColor>
#include <QIcon>
#include <QPixmap>
#include <QString>

class QPainter;

namespace Icons {
QPixmap pixmap(const QString& name, const QColor& color, int size = 18, double stroke = 1.6);
QIcon icon(const QString& name, const QColor& color, int size = 16);
QIcon blank(int size = 16);
void draw(QPainter& p, const QString& name, const QColor& color, double x, double y, int size = 18, double stroke = 1.6);
}

namespace Logo {
void paint(QPainter& p, const QRectF& rect, const QColor& ink);
void draw(QPainter& p, const QRectF& rect, const QColor& ink);
QPixmap pixmap(int size, const QColor& ink, qreal dpr = 2.0);
QPixmap appIcon(int size);

struct SerpentPose {
    double reveal = 1.0;
    double head = 1.0;
    double wavePhase = 0.0;
    double waveAmp = 0.0;
    double tongue = 1.0;
};
void paintAnimated(QPainter& p, const QRectF& rect, const QColor& ink, const QColor& eye, const SerpentPose& pose);
}
