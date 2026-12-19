#pragma once
#include <QDateTime>
#include <QObject>
#include <QString>
#include <functional>

namespace Updates {

constexpr const char* kRepository = "woahwoahwoahwoahwoahwoah/shhh";
QString releasesPage();
QString projectPage();

struct Release {
    QString tag;
    QString version;
    QString name;
    QString url;
    QString notes;
    QDateTime published;
};

struct Result {
    enum Kind { Newer, Current, NoRelease, Failed } kind = Failed;
    Release release;
    QString error;
};

int compareVersions(const QString& a, const QString& b);
Result interpret(int status, const QByteArray& body, const QString& current);

void check(QObject* context, const std::function<void(const Result&)>& done);
extern std::function<int(const QString& host, const QString& path, QByteArray* body)> fetch;

}
