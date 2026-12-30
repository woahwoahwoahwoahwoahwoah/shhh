#pragma once
#include <QByteArray>
#include <QString>
#include <QStringList>
#include <atomic>
#include <functional>

namespace YouTube {

struct Program {
    QString path;
    QStringList arguments;
    QString folder;
    int silenceMs = 120000;
    std::function<void(const QString& line)> heard;
};

struct Ended {
    enum Kind { Done, NotStarted, Crashed, Silent, Cancelled } kind = Done;
    int code = 0;
    QString problem;
    QByteArray output;
    QStringList said;
    bool ok() const { return kind == Done && code == 0; }
};

Ended run(const Program& program, const std::atomic_bool& stop);

}
