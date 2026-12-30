#pragma once
#include "Trouble.h"

#include <QString>
#include <functional>

namespace YouTube {

struct Tools {
    QString ytDlp, ffmpeg, node;
    QString version;
    bool own = true;
    Trouble trouble;

    bool complete() const { return !trouble; }
    static Tools find();
    static QString shippedVersion();
    static Trouble inspect();
    static QString folder();
};

extern std::function<Tools()> substitute;
QString programIn(const QString& folder);
QString shortPath(const QString& path);

}
