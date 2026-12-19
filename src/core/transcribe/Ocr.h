#pragma once
#include <QImage>
#include <QRectF>
#include <QString>
#include <QVector>

namespace Transcribe {

struct TextWord {
    QString text;
    QRectF box;
};

struct TextLine {
    QString text;
    QRectF box;
    QVector<TextWord> words;
};

bool textRecognitionAvailable(QString* why = nullptr);
QVector<TextLine> recognizeText(const QImage& image, QString* error = nullptr);

}
