#pragma once
#include "Score.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

namespace Transcribe {

struct ReadOptions {
    bool grandStaff = true;
    bool handsBySplit = false;
    int splitMidi = 60;
    bool topNoteOnly = false;
    bool accidentalsLastMeasure = true;
    bool useScoreTempo = true;
    double defaultBpm = 100;
    bool useTimeSignatures = true;
    bool keepGrace = false;
    bool asPlayed = false;
    QList<int> parts;
};

struct ScorePart {
    QString name, instrument;
    int staves = 1, notes = 0, program = -1;
    bool drums = false, keyboard = false, chosen = false;
};

struct ScoreFacts {
    QString composer, format;
    QVector<ScorePart> parts;
};

bool readMusicXml(const QByteArray& xml, const ReadOptions& options, Score* out, QString* error, ScoreFacts* facts = nullptr);
bool readMusicXmlFile(const QString& path, const ReadOptions& options, Score* out, QString* error);
bool readMusicXmlFiles(const QStringList& paths, const ReadOptions& options, Score* out, QString* error);

int keyAlter(QChar step, int fifths);
void resolveAccidentals(Score* score, int measure, int staff, bool lastMeasure);
double tempoFromWords(const QString& words);

}
