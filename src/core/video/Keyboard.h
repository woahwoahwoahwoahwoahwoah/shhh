#pragma once
#include "ShhhVideoEngine.h"

#include <QColor>
#include <QHash>
#include <QJsonObject>
#include <QPointF>
#include <QRectF>
#include <QSize>
#include <QString>
#include <QVector>

namespace Video {

struct Light {
    QRgb color = 0;
    bool black = false;
    int hand = 0;
    bool on = true;
};

bool isBlack(int midi);
int whitesBetween(int from, int to);
int whiteAt(int midi, int steps);

struct Keyboard {
    QSize picture;
    int first = 21, last = 108;
    double left = 0, right = 0;
    double top = 0, blackBottom = 0, bottom = 0;
    double whiteY = 0, blackY = 0;
    double blackRatio = 0.4;
    double angle = 0;
    QHash<int, QPointF> moved;
    QVector<Light> lights;
    bool lightsByYou = false;
    double from = 0, to = 0;

    bool isValid() const;
    QString problem() const;
    double whiteWidth() const;
    int whites() const { return whitesBetween(first, last) + 1; }
    int keys() const { return last - first + 1; }
    bool contains(int midi) const { return midi >= first && midi <= last; }
    QPointF point(int midi) const;
    QRectF key(int midi) const;
    int hands() const;
    QString rangeText() const;
    Keyboard scaledTo(const QSize& size) const;
    shhh::Settings engine() const;

    QJsonObject toJson() const;
    static Keyboard fromJson(const QJsonObject& o);
    static Keyboard guess(const QSize& picture);
};

QString handName(int hand, int hands);

}
