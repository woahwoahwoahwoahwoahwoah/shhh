#pragma once
#include <QString>
#include <QStringList>
#include <QVector>

namespace Guide {

struct Topic {
    QString category;
    QString title;
    QString body;
};
QStringList categories();
QVector<Topic> topics();
QVector<Topic> search(const QString& query);

struct Release {
    QString version;
    QString title;
    QStringList features, improvements, design, fixes, stability;
};
QVector<Release> changelog();

}
