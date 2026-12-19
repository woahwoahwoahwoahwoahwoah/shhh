#pragma once
#include "Score.h"

#include <QHash>
#include <QRectF>
#include <QSize>
#include <QString>
#include <QVector>

namespace Transcribe {

struct OmrMeasure {
    QRectF box;
    QHash<QString, QVector<int>> heads;
    bool abnormal = false;
    int unplacedHeads = 0;
    QVector<int> loose;
};

struct OmrTimeSymbol {
    QRectF box;
    QString shape;
    int value = 0;
    bool top = true;
    double grade = -1;
    int staff = 0;
};

struct OmrHead {
    double pitch = 0;
    QRectF box;
    double grade = -1;
    bool small = false;
    int kind = 0;
    int staff = 0;
    int accidental = kNoAccidental;
};

struct OmrPage {
    int sheet = 0;
    QSize picture;
    QVector<OmrMeasure> measures;
    QHash<int, OmrHead> heads;
    QVector<OmrTimeSymbol> times;
    QVector<QRectF> metronomes;
};

struct OmrBook {
    QString version;
    QVector<OmrPage> pages;
};

bool readOmrBook(const QString& path, OmrBook* out, QString* error);
int applyGeometry(Score* score, const OmrBook& book, const QVector<int>& pdfPageOfSheet = {});

}
