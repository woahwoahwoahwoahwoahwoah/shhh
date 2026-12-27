#pragma once
#include "MusicXml.h"
#include "Roadmap.h"

#include <QHash>
#include <QVector>

namespace Transcribe {

struct RawNote {
    int part = 0, measure = 0;
    Frac offset, duration;
    bool rest = false, chord = false, grace = false, cue = false, invisible = false, measureRest = false, unpitched = false;
    QChar step = QLatin1Char('C');
    int alter = 0, octave = 4, accidental = kNoAccidental;
    bool tieStart = false, tieStop = false, tiedStart = false, tiedStop = false, hasTie = false;
    int staff = 1, voice = 1, dots = 0, velocity = 80;
    int ownVelocity = 0, velocityShare = 0;
    int group = -1;
    QString type;
};

enum class Figure { None, Trill, UpperMordent, LowerMordent, LongMordent, Turn, InvertedTurn };
enum class Grace { None, Short, Long, After };

struct RawGroup {
    int staff = 1, voice = 1, measure = 0;
    Frac offset, duration, written;
    Grace grace = Grace::None;
    int main = -1;
    Figure figure = Figure::None;
    int above = kNoAccidental, below = kNoAccidental;
    int aboveSize = 0, belowSize = 0;
    int strokes = 0, hooks = 0;
    int partner = -1;
    int roll = 0, rollStaves = 1;
    double gate = 1;
};

struct RawMeasure {
    Measure m;
    bool lengthSet = false;
};

struct RawRange {
    int staff = 1, voice = 0;
    int fromMeasure = 0, toMeasure = 0;
    Frac from, to;
    Figure figure = Figure::None;
    int above = kNoAccidental, below = kNoAccidental;
    int aboveSize = 0, belowSize = 0;
    double factor = 1;
};

struct RawLoud {
    int measure = 0, staff = 1, voice = 0, velocity = 80;
    Frac at;
    bool wholePart = true, once = false;
    QString name;
};

struct RawSwing {
    int measure = 0;
    Frac offset;
    int percent = 50;
    Frac unit = Frac(1, 2);
};

struct RawPause {
    int measure = 0;
    Frac offset;
    double seconds = 0;
};

struct RawScore {
    ReadOptions opt;
    QVector<RawMeasure> measures;
    QVector<RawNote> raw;
    QVector<RawGroup> groups;
    QVector<RawRange> trills, ramps, holds;
    QVector<RawSwing> swings;
    QVector<RawLoud> loud;
    QVector<RawPause> pauses;
    QVector<Tempo> tempos;
    QVector<Marking> markings;
    QVector<ScorePart> parts;
    QVector<int> partOfStaff;
    QHash<int, QChar> clefOf;
    QHash<int, Hand> handOfStaff;
    Roadmap road;
    int totalStaves = 0;
    int page = 0, system = 0;
    QString workTitle, movementTitle, creditTitle, wordsTitle, composer;
    double wordsTitleSize = 0;
    QString error;

    QVector<Frac> starts() const;
    QVector<int> stavesWith(int staff) const;
};

int accidentalFrom(const QString& text);
int velocityOf(const QString& dynamic);
bool isAccentOnly(const QString& dynamic);
bool isKeyboard(const ScorePart& part);
void applyLoudness(RawScore* raw);
void chooseParts(RawScore* raw);
bool assemble(RawScore& raw, Score* out);
void playFigures(Score* score, const RawScore& raw, const QHash<int, int>& groupOf);

}
