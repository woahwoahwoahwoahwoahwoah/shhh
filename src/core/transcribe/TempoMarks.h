#pragma once
#include "Ocr.h"
#include "Score.h"

#include <QHash>
#include <QImage>
#include <QJsonObject>
#include <QRectF>
#include <QVector>

namespace Transcribe {

struct TempoMark {
    QRectF box;
    double number = 0;
    Frac beat;
    QString text;
    QJsonObject toJson() const;
    static TempoMark fromJson(const QJsonObject& o);
};

QVector<TempoMark> findTempoMarks(const QVector<TextLine>& lines, const QImage& page);
QVector<TempoMark> readTempoMarks(const QImage& page, const QImage& other, QString* error = nullptr);
Frac metronomeBeat(const QImage& page, const QRectF& equals, const QRectF& number);
double quarterBpm(const TempoMark& mark, int beats, int beatType);
int applyTempoMarks(Score* score, const QHash<int, QVector<TempoMark>>& marksByPage);

}
