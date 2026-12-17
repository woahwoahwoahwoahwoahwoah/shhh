#pragma once
#include "Score.h"

#include <QHash>
#include <QRectF>
#include <QSize>
#include <QString>
#include <QVector>

// What an Audiveris book (.omr) knows beyond its MusicXML: where every note head is on the
// page and how sure the engine was of it. Read only for that — the music itself comes from the
// MusicXML — and optional: a book that can't be read leaves the transcription without boxes
// and engine grades, nothing else.
namespace Transcribe {

struct OmrMeasure {
    QRectF box;                                   // on the page image, in pixels
    // Note heads by when they start (quarters into the measure) and staff (1 = the system's top one).
    QHash<QString, QVector<int>> heads;           // key "offset|staff" → head ids
    bool abnormal = false;                        // the engine found its rhythm didn't add up
    int unplacedHeads = 0;                        // heads the engine saw here but couldn't fit into the rhythm
    QVector<int> loose;                           // …their ids
};

// A time signature's number (or a whole one, like C) as the engine read it, where it's printed.
struct OmrTimeSymbol {
    QRectF box;                                   // pixels
    QString shape;                                // "TIME_SEVEN", "TIME_EIGHT", "COMMON_TIME"…
    int value = 0;                                // the number (0 for a whole symbol)
    bool top = true;                              // numerator (or a whole symbol)
    double grade = -1;                            // how well the shape matched, 0–1
    int staff = 0;
};

struct OmrHead {
    double pitch = 0;                             // staff position: 0 = middle line, negative = higher
    QRectF box;                                   // pixels
    double grade = -1;                            // the engine's contextual grade, 0–1
    bool small = false;                           // a cue or grace note's small head
    int kind = 0;                                 // 0 filled, 1 hollow (a half), 2 a whole note
    int staff = 0;                                // in its system: 1 = the top one (0: not told)
    int accidental = kNoAccidental;               // the sign before it, as the engine read it
};

struct OmrPage {
    int sheet = 0;                                // the book's sheet number (1-based)
    QSize picture;                                // the page image the boxes refer to
    QVector<OmrMeasure> measures;                 // in reading order
    QHash<int, OmrHead> heads;
    QVector<OmrTimeSymbol> times;                 // every time signature part read on the page
    QVector<QRectF> metronomes;                   // metronome marks the engine read (pixels)
};

struct OmrBook {
    QString version;                              // the engine version that wrote it
    QVector<OmrPage> pages;                       // in sheet order
};

bool readOmrBook(const QString& path, OmrBook* out, QString* error);
// Gives each note its page, box (page fractions) and engine grade, matching the book's measures
// to the score's page by page, and heads to notes by staff, moment and pitch order.
// `pdfPageOfSheet`: the PDF page each sheet came from (empty: sheet n is page n-1).
// Returns how many notes were matched.
int applyGeometry(Score* score, const OmrBook& book, const QVector<int>& pdfPageOfSheet = {});

} // namespace Transcribe
