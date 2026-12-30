#pragma once
#include <QString>

namespace YouTube {

struct Link {
    enum class Problem { None, Empty, NotALink, OtherSite, NotAVideo, Incomplete };
    QString id;
    Problem problem = Problem::Empty;
    QString why;

    bool valid() const { return problem == Problem::None; }
    QString address() const;
    static Link read(const QString& text);
};

}
