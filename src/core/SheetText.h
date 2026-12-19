#pragma once
#include <QJsonObject>
#include <QString>

namespace SheetText {

struct Recognized {
    enum Kind { None, ShhhSheet, Notation };
    Kind kind = None;
    QString name;
    QString text;
    QJsonObject sheet;
    int notes = 0;
    int errors = 0;
    int linesLeftOut = 0;
    QString reason;
    bool ok() const { return kind != None; }
};

Recognized recognize(const QString& dropped);

bool isNotationLine(const QString& line);

}
