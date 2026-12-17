#pragma once
#include "Ocr.h"
#include "Score.h"

#include <QHash>
#include <QImage>
#include <QJsonObject>
#include <QRectF>
#include <QVector>

// Printed tempo marks, read by shhh itself: the music recognizer often misses metronome marks
// ("♩ = 72"), so the text on each page is read (Ocr) and every "= number" found is taken with the
// note printed before it — a quarter, a half, an eighth, dotted or not, measured from the page
// image (text recognition can't tell those symbols apart). Tempo words (Allegro, Andante…) are
// taken too. Each mark then goes to the measure printed right below it.
namespace Transcribe {

struct TempoMark {
    QRectF box;                      // page fractions: from the note symbol to the number (or the word)
    double number = 0;               // as printed ("= 72"); 0: a tempo word only
    Frac beat;                       // the note counted, in quarters (3/2: a dotted quarter); 0: not seen
    QString text;                    // the line as read
    QJsonObject toJson() const;
    static TempoMark fromJson(const QJsonObject& o);
};

// The tempo marks in the text read on a page; `page` is the image it was read from.
QVector<TempoMark> findTempoMarks(const QVector<TextLine>& lines, const QImage& page);
// The tempo marks on `page`: its text read as it is and again on `other` — the same page at
// another size, best drawn afresh (at 200 dpi: small marks near the music are often found at one
// size and missed at the other) — the note before each "=" measured on `page`. `other` may be
// null. Empty (and `error`) when text can't be read here.
QVector<TempoMark> readTempoMarks(const QImage& page, const QImage& other, QString* error = nullptr);
// The note symbol printed just left of "=" (`equals`), with the number's box `number`: its value
// in quarters (1 a quarter, 2 a half, 1/2 an eighth, ×3/2 dotted), or 0 when no note is there.
Frac metronomeBeat(const QImage& page, const QRectF& equals, const QRectF& number);
// The tempo of a mark in quarter notes a minute, in a measure of beats/beatType: the number by
// the note counted, or — when the note wasn't seen — by the meter (6/8: dotted quarters, 2/2: halves).
double quarterBpm(const TempoMark& mark, int beats, int beatType);
// Places the marks (PDF page → its marks) on the measures printed right below them, which must
// be placed on the page (applyGeometry). A mark replaces the tempo shhh assumed there ("setting"),
// a tempo word, or a number the engine read without its note ("text"); also the engine's reading
// of a whole mark ("score") when the note it counts was measured here. Your own tempo ("you")
// always stays. Returns the marks used.
int applyTempoMarks(Score* score, const QHash<int, QVector<TempoMark>>& marksByPage);

} // namespace Transcribe
