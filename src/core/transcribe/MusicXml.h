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
};

bool readMusicXml(const QByteArray& xml, const ReadOptions& options, Score* out, QString* error);
bool readMusicXmlFile(const QString& path, const ReadOptions& options, Score* out, QString* error);
bool readMusicXmlFiles(const QStringList& paths, const ReadOptions& options, Score* out, QString* error);

int keyAlter(QChar step, int fifths);
void resolveAccidentals(Score* score, int measure, int staff, bool lastMeasure);
double tempoFromWords(const QString& words);

}
