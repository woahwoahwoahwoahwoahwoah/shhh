#pragma once
#include "ShhhVideoEngine.h"

#include <QColor>
#include <QHash>
#include <QJsonObject>
#include <QPointF>
#include <QRectF>
#include <QSize>
#include <QString>
#include <QVector>

// Where a video's piano keyboard is in its picture, which keys it has, and the colors they light up
// in: everything the video engine (ShhhVideoEngine) needs to read it, in pixels of the video. Found by
// itself (AutoAdjust.h) or set by hand. Positions are kept the way you'd say them (where the keyboard
// starts and ends, which keys those are, how high it's looked at); engine() turns them into the
// engine's own settings.
namespace Video {

// One color keys light up in. A hand usually has two: one on white keys, one on black keys.
struct Light {
    QRgb color = 0;
    bool black = false;              // seen on black keys (a darker shade, usually)
    int hand = 0;                    // 0… from the lowest-playing up; notes keep it
    bool on = true;                  // off: keys lit in it aren't notes
};

bool isBlack(int midi);
int whitesBetween(int from, int to);     // white keys from `from` up to (not with) `to`
int whiteAt(int midi, int steps);        // the white key that many white keys up (or down)

struct Keyboard {
    QSize picture;                   // the video's size these pixels are of
    int first = 21, last = 108;      // the lowest and highest key in the picture (both white): MIDI notes
    double left = 0, right = 0;      // where the lowest key starts and the highest ends
    double top = 0, blackBottom = 0, bottom = 0;   // where the keys start, the black ones end, all end
    double whiteY = 0, blackY = 0;   // the heights at which white and black keys are looked at
    double blackRatio = 0.4;         // where black keys sit between the white ones (the engine's blackRatio)
    double angle = 0;                // degrees, around the lowest key
    QHash<int, QPointF> moved;       // keys whose point you moved: by how much
    QVector<Light> lights;           // empty: learned from the video as it's watched
    bool lightsByYou = false;        // set by you: not learned again
    double from = 0, to = 0;         // only this part of the video (to = 0: to its end)

    bool isValid() const;
    QString problem() const;         // why it can't be used (empty: it can)
    double whiteWidth() const;
    int whites() const { return whitesBetween(first, last) + 1; }
    int keys() const { return last - first + 1; }
    bool contains(int midi) const { return midi >= first && midi <= last; }
    QPointF point(int midi) const;   // where a key is looked at
    QRectF key(int midi) const;      // a key's outline (not turned by `angle`)
    int hands() const;               // how many the lights belong to
    QString rangeText() const;       // "88 keys, A0–C8"
    // The same keyboard in another size of the same picture.
    Keyboard scaledTo(const QSize& size) const;
    // The engine's settings for it: key i is MIDI note base + i; keys before `first` are out of the
    // picture, so the engine never sees them lit. Colors are put in when it's watched (Watch.h).
    shhh::Settings engine() const;

    QJsonObject toJson() const;
    static Keyboard fromJson(const QJsonObject& o);
    // A whole piano along the bottom of the picture: where adjusting by hand starts when none was found.
    static Keyboard guess(const QSize& picture);
};

// "Left hand", "Right hand", "Part 3"…; of one, "All notes".
QString handName(int hand, int hands);

} // namespace Video
