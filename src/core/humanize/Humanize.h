#pragma once
#include "Pianist.h"
#include "core/Timing.h"

#include <QDateTime>
#include <QJsonObject>

struct AutoProfile;

namespace Humanize {

enum class Stage { Preparing, Analyzing, Pedal, Velocity, Randomizing, Validating, Applying };
QString stageName(Stage s);
QVector<Stage> stagesFor(const Settings& s);

struct Score {
    QString text;
    QJsonObject timing;
    QVector<Note> notes;
    QVector<qint64> pedal;
    QVector<QVector<int>> steps;
    QJsonObject pace;
    bool timed = false;
    bool empty() const { return notes.isEmpty(); }
    qint64 length() const;
    static bool read(const QString& text, const QJsonObject& timing, int plainVelocity, Score* out, QString* error = nullptr, const QJsonObject& pace = {});
};
QJsonObject paceOf(const AutoProfile& profile);

struct Origin {
    bool humanized = false;
    QJsonObject before, pace;
    QStringList parts;
    QDateTime at;
    Settings settings;
    static Origin of(const QJsonObject& timing, const QString& text, bool whole = true);
};
QJsonObject plainTiming(const QJsonObject& timing);
QString packed(const QJsonObject& timing);
QJsonObject unpacked(const QString& packed);

struct Result {
    bool ok = false, cancelled = false;
    QString error;
    QJsonObject timing;
};
Result humanize(Pianist& pianist, const Score& score, const Settings& settings, const std::atomic_bool* cancel = nullptr,
                const std::function<void(Stage, double)>& tell = {});

bool performed(const Score& score);
void settle(QVector<Note>* notes, const Score& score);
bool sound(const Score& score, const QVector<Note>& notes, const QVector<qint64>& pedal, QString* why);
QJsonObject written(const Score& score, const QVector<Note>& notes, const QVector<qint64>& pedal);

struct Changes {
    int notes = 0, moved = 0, longer = 0, shorter = 0, louder = 0, softer = 0;
    int presses = 0, pressesBefore = 0;
    double averageMoveMs = 0, largestMoveMs = 0;
    int softest = 0, loudest = 0;
    bool any() const { return moved || longer || shorter || louder || softer || presses != pressesBefore; }
    static Changes between(const Score& before, const Score& after);
};

}
