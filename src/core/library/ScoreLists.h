#pragma once
#include <QByteArray>
#include <QString>
#include <QVector>

struct ScoreListing {
    enum class Players : quint8 { Piano, Song, Ensemble };
    QString id, title, work, composer, key, words, url, page;
    int notes = 0;
    int source = -1;
    Players players = Players::Piano;
    QByteArray haystack;
};

namespace ScoreLists {

struct Source {
    QString id, name, holds, licence, home, list;
    QVector<ScoreListing> (*read)(const QByteArray& data);
};

const QVector<Source>& sources();
QVector<ScoreListing> read(int source, const QByteArray& data);
QString keyName(const QString& key);
QString ordinal(int n);

}
