#pragma once
#include "Trouble.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace YouTube {

enum class Want { Sound, Video };

struct Part {
    QString id, ext, codec;
    qint64 bytes = 0;
    bool exists() const { return !id.isEmpty(); }
};

struct Choice {
    Part picture, sound;
    bool together = false;
    int width = 0, height = 0;
    double fps = 0, seconds = 0;
    QString title;

    qint64 bytes() const { return picture.bytes + sound.bytes; }
    QStringList ids() const;
    QString text() const;
};

Trouble choose(const QJsonObject& info, Want want, Choice* out);
QString codecName(const QString& codec);
bool isH264(const QString& codec);

}
