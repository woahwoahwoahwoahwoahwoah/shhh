#pragma once
#include <QString>
#include <QStringList>

namespace YouTube {

struct Trouble {
    enum Kind {
        None, Cancelled, Offline, Slow, Unavailable, Private, Region, Age, SignIn, Members, Paid, Protected, Live, Upcoming, TooLong, Busy,
        Refused, NoFormats, NoSound, NoPicture, Full, Missing, Damaged, Changed, Stopped, Unprepared, Partial, Folder
    } kind = None;
    QString text;
    bool newerMayHelp = false;
    bool againMayHelp = false;

    explicit operator bool() const { return kind != None; }
    static Trouble of(Kind kind, const QString& more = {});
};

Trouble understand(const QStringList& said);
QString withoutPrivate(const QString& line);

}
