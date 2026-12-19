#pragma once
#include "DelayProfiles.h"

#include <QJsonObject>
#include <QStringList>
#include <QVector>

namespace NoteEdit {

struct Result {
    bool ok = false;
    QString error;
    QString oldText, text;
    int shift = 0;
    QVector<int> map;
    int firstNew = -1, added = 0;
    QVector<int> parsedMap;
    QVector<int> parsedNew;
    bool reorder = false;
    bool shifted = false;
    int joinedFrom = -1, joinedTo = -1;
};

Result remove(const QString& text, int shift, const QVector<int>& indices);
Result insert(const QString& text, int shift, int after, const QString& notation);
Result transposeNotes(const QString& text, int shift, const QVector<int>& indices, int semitones);
Result shiftSheet(const QString& text, int shift, int semitones, bool keepInRange, int* folded = nullptr, int* merged = nullptr);
Result replace(const QString& text, int shift, int index, const QString& notation);

enum class Group { Chord, Run };
Result combine(const QString& text, int shift, const QVector<int>& indices, Group kind);
Result split(const QString& text, int shift, int index);
Result convert(const QString& text, int shift, int index, Group kind);
Result move(const QString& text, int shift, int first, int last, int before);
QString combined(const QString& text, int shift, const QVector<int>& indices, Group kind);

QJsonObject remapTiming(const QJsonObject& timing, const Result& r);
DelayProfile remapProfile(const DelayProfile& p, const QStringList& oldIds, const QStringList& newIds, const QVector<int>& map);
SheetState remapState(const SheetState& s, const QStringList& newIds, const QVector<int>& map);
int mapForward(const QVector<int>& map, int index, int newTotal);

QStringList idsFor(const QString& text, int shift);

}
