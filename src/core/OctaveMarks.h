#pragma once
#include "Notation.h"
#include <QJsonObject>
#include <QPair>
#include <QString>
#include <QVector>

namespace OctaveMarks {

struct Context {
    bool midiOut = false;
    bool fullKeyboard = false;
    bool smart = false;
    static Context current();
    static Context forSheet(const QString& id);
    bool operator==(const Context&) const = default;
};

int offset(int truePitch, int keyNote, const Context& c);
int offset(const Notation::Step& s, int k, const Context& c);
int offsetForPitch(const Notation::Event& e, int pitch, const Context& c);
QVector<int> perKey(const Notation::Event& e, const Context& c);
QVector<QPair<int, int>> inText(const Notation::Sheet& played, const QString& display, const Context& c);
QVector<QPair<int, int>> forStored(const QString& text, const QJsonObject& timing, const Context& c);
QString label(int offset);

}
