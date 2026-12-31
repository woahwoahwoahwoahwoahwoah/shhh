#pragma once
#include "Http.h"

#include <QDateTime>
#include <QObject>
#include <QString>
#include <functional>

namespace Updates {

constexpr const char* kRepository = "woahwoahwoahwoahwoahwoah/shhh";
QString releasesPage();
QString projectPage();
QString assetName(const QString& version);

struct Asset {
    QString name;
    QString url;
    qint64 size = 0;
    QByteArray sha256;
    bool valid() const { return !url.isEmpty() && size > 0 && sha256.size() == 32; }
};

struct Release {
    QString tag;
    QString version;
    QString name;
    QString url;
    QString notes;
    QDateTime published;
    Asset asset;
};

struct Result {
    enum Kind { Newer, Current, NoRelease, Failed } kind = Failed;
    Release release;
    QString error;
};

int compareVersions(const QString& a, const QString& b);
Result interpret(int status, const QByteArray& body, const QString& current);

enum class Ask { Now, AtLaunch, WhenDue };
constexpr int kFreshHours = 6;
void check(QObject* context, const std::function<void(const Result&)>& done, Ask how = Ask::Now);
QDateTime lastAnswer();
extern std::function<Http::Response(const Http::Request&)> fetch;

}
