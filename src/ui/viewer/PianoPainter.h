#pragma once
#include "PianoLook.h"
#include "ui/SyntaxColors.h"

#include <QColor>
#include <QHash>
#include <QPainterPath>
#include <QPixmap>
#include <QRectF>
#include <QVector>

class QPainter;

struct PianoLayout {
    int lo = 0, hi = 60;
    double left = 0, width = 0;
    double whiteW = 0, blackW = 0;
    static PianoLayout make(int lo, int hi, double left, double width);
    bool contains(int pitch) const { return pitch >= lo && pitch <= hi; }
    double x(int pitch) const;
    double w(int pitch) const;
    double center(int pitch) const { return x(pitch) + w(pitch) / 2; }
    QVector<double> m_x;
};

namespace PianoKeys {
struct Faces { QColor white, black, line, bed; };
Faces faces(int keyColors, const QColor& ownWhite = {}, const QColor& ownBlack = {});
QColor visibleOn(const QColor& light, const QColor& key);
QColor inkOn(const QColor& bg);
QString keyName(int pitch);
}

class PianoPainter {
public:
    struct Note {
        int pitch = 0;
        double top = 0, bottom = 0;
        double held = 0;
        double alpha = 1;
        QColor color;
        QChar key;
        int octave = 0;
    };
    struct Key {
        double level = 0, beam = 0, age = 0;
        bool down = false;
        QColor color;
    };
    struct Burst {
        int pitch = 0;
        double age = 0;
        quint32 seed = 0;
        QColor color;
    };
    struct Scene {
        PianoLayout layout;
        QRectF lane, keys, strip;
        QVector<Note> notes;
        QHash<int, Key> lit;
        QVector<Burst> bursts;
        double fadePx = 0;
        double shown = 1;
    };

    void paint(QPainter& p, const PianoLook& look, const Scene& scene, const QRectF& dirty);
    void invalidate();

    static QColor laneColor(const PianoLook& look);
    static QColor laneInk(const PianoLook& look);
    static QColor noteColor(const PianoLook& look, int pitch, SyntaxRole role);
    static QColor keyLight(const PianoLook& look, int pitch, const QColor& note);
    static QRectF noteColumn(const PianoLook& look, const PianoLayout& layout, int pitch, double top, double bottom);
    static double keyHeight(const PianoLook& look, const PianoLayout& layout, double room);
    static double beamTailMs(const PianoLook& look);
    static double reach(const PianoLook& look, const PianoLayout& layout, double lane);
    static Scene sample(const PianoLook& look, const QSizeF& size);
    static constexpr double kSparkMs = 980;
    static constexpr int kStripPx = 18;
    static constexpr double kHeldPx = 26;

private:
    struct Halo { QPixmap map; double spread = 0; };
    struct Letter { QPainterPath path; double width = 0; };
    void paintNotes(QPainter& p, const PianoLook& look, const Scene& s, const QRectF& drawn);
    void paintLetter(QPainter& p, const PianoLook& look, const Note& n, const QRectF& column, double hit, const QColor& ink);
    void paintKeys(QPainter& p, const PianoLook& look, const Scene& s);
    void paintSparks(QPainter& p, const PianoLook& look, const Scene& s);
    void paintStrip(QPainter& p, const PianoLook& look, const Scene& s);
    void halo(QPainter& p, const QRectF& body, double radius, const QColor& color, double spread, double strength, double wide, double faint);
    const Halo& haloFor(double width, double radius, const QColor& color, double spread, double strength, double wide, double faint);
    const QPixmap& dotFor(const QColor& color);
    const QPixmap& beamFor(double width, double up, const QColor& color, double strength);
    const Letter& letter(const QString& text, int px, int weight, bool mono);

    QHash<QByteArray, Halo> m_halos;
    QHash<QByteArray, QPixmap> m_beams;
    QHash<QRgb, QPixmap> m_dots;
    QHash<QString, Letter> m_letters;
    QPixmap m_white, m_black;
    PianoLook m_keysLook;
    QSize m_keysSize;
    int m_keysLo = 0, m_keysHi = 0;
    double m_dpr = 1;
};
