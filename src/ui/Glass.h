#pragma once
#include <QColor>
#include <QElapsedTimer>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QPixmap>
#include <QPointer>
#include <QString>
#include <QVector>
#include <QWidget>
#include <memory>

class QMovie;
class QPainter;
class QTimer;
struct Palette;

// Glass: shhh's surfaces see-through over a backdrop — a picture of your own (PNG, JPEG, WebP,
// or an animated GIF) or, without one, a soft wash of the theme's own colors. Off by default.
//
// What it really is, since Qt's widgets can't blur what lies behind a window: the backdrop is
// painted inside shhh's own windows and softened by blurring the picture itself; their frame, page,
// cards and controls are then drawn translucent over it. What floats — the Control Panel, menus,
// notifications, floaters — carries its own piece of the same backdrop, in line with the main
// window's, so nothing behind it (a page, another app) ever shows through its text. Tooltips and the
// note editors stay solid. Themes (Midnight, Onyx, White, yours) are never changed: glass is laid
// over whichever is in use.
//
// Kept quick: the picture is blurred small and once per blur setting; each window size is put
// together once; dimming, frost, transparency and the theme's colors are laid on while painting, so
// changing them works nothing out again.
struct GlassSettings {
    enum class Fit { Fill, Fit, Center };
    bool enabled = false;
    int overall = 70;        // 0–100: the whole effect — the rest scale with it
    int intensity = 40;      // how frosted (milky) the glass is
    int transparency = 60;   // how much shows through the surfaces
    int blur = 45;           // how soft the picture is
    int borders = 50;        // the surfaces' edge lines
    int highlights = 50;     // the light along their top edges
    int dim = 40;            // the picture darkened (in a light theme, lightened) under the glass
    QString picture;         // its file name in data\backgrounds; empty: the theme's own wash
    Fit fit = Fit::Fill;
    int scale = 100;         // 50–200 %
    int focusX = 50, focusY = 50;   // which part stays in view where it's cropped (0–100)
    bool animate = true;     // an animated GIF moves (only while shhh is in front)
    static GlassSettings load();
    static GlassSettings defaults() { return {}; }
    void save() const;
    bool operator==(const GlassSettings& o) const = default;
    // Ready-made looks: how the glass itself is (never the picture or whether it's on).
    struct Look { const char* name; const char* description; int overall, intensity, transparency, blur, borders, highlights, dim; };
    static const QVector<Look>& looks();        // "Subtle", "Balanced" (the defaults), "Frosted", "Clear"
    void use(const Look& look);
    int lookIndex() const;                      // which one this is (-1: your own)
};

class Glass : public QObject {
    Q_OBJECT
public:
    // What a surface is: the window's frame, the page on it, a card on the page, a dialog, what
    // floats over them (the Control Panel, menus, notifications, floaters), a field or button.
    enum class Layer { Chrome, Workspace, Card, Dialog, Floating, Control };
    static Glass& instance();
    const GlassSettings& settings() const { return m_s; }
    bool active() const { return m_s.enabled; }
    // Applies at once, everywhere (that's the live preview), and is kept. `live`: a slider being
    // dragged — repainted now; saved and restyled on commit() (or soon after the last change).
    void setSettings(const GlassSettings& s, bool live = false);
    void commit();
    // Everything back to the defaults: glass off, no picture (its file is let go).
    void reset();

    // The picture: copied into data\backgrounds, so the original can move or go. A still larger
    // than 3840 px is kept at that size; an animated GIF too large to move smoothly shows its
    // first frame, and says so. false: it couldn't be read (the reason in `error`).
    bool setPicture(const QString& path, QString* error = nullptr);
    void clearPicture();
    bool hasPicture() const;
    QString pictureInfo() const;          // "2560 × 1440 · JPEG", "Animated GIF · 24 frames", …
    QString pictureNote() const;          // why it doesn't show or move, when it doesn't
    bool animatedPicture() const;
    bool moving() const;                  // it's moving now
    static QString fileFilter();          // for the file dialog
    // PNG, JPEG, GIF through Qt; WebP through Windows' own image codec (when Windows has it).
    static QImage readPicture(const QString& path, QString* error = nullptr);
    // Where a picture of `image` pixels goes in `out` (pixels): never stretched. Center shows it at
    // its own size, or smaller when the window is smaller, so a window never cuts it off.
    static QRectF placement(const QSize& image, const QSizeF& out, const GlassSettings& s, double dpr);

    // Painting. Whether `w` sits on a backdrop (glass on; the main window or a dialog).
    bool covers(const QWidget* w) const;
    // A surface's color as glass: frosted and see-through, by layer — or `c` as it is.
    QColor surface(const QColor& c, Layer layer, const QWidget* w) const;
    QColor tint(const QColor& c, Layer layer) const;   // the same, wherever it's drawn
    QColor tint(const QColor& c, Layer layer, const Palette& t) const;   // in another theme (previews)
    double alpha(Layer layer) const;
    // A whole surface — its glass (or plain `base` while glass is off), the light on it and its edge.
    // The one way cards, panels, menus and the rest are drawn.
    void paint(QPainter& p, const QWidget* w, const QRectF& r, double radius, const QColor& base, const QColor& line, Layer layer);
    // Buttons: a thin pane of glass, far more see-through than the surface it's on — neutral, or (a
    // button of a solid color) as see-through as still lets its label, in `ink`, read clearly.
    QColor pane(const QColor& c, double hover, const QColor& ink = QColor()) const;
    // Its body: that pane, the light along its top and its edge, brighter as the pointer is over it.
    void paintPane(QPainter& p, const QRectF& r, double radius, const QColor& fill, const QColor& line, double hover) const;
    // A window's own backdrop with `base` over it, filling `target` (window coordinates).
    void paintWindow(QPainter& p, const QWidget* window, const QRect& target, const QColor& base, Layer layer);
    // The same in small, in any theme, glass on or off: `target`'s piece of a backdrop covering `whole`.
    void paintSample(QPainter& p, const QRectF& target, double radius, const QRectF& whole, const Palette& t, const QColor& base, Layer layer);
    // The theme's edges and highlights, as glass shows them (everywhere: menus, tooltips, …).
    Palette adjust(const Palette& p) const;
    // The veil laid over the picture: never less than keeps text readable on every layer above it.
    double veil() const;
    double veil(const Palette& t) const;

protected:
    bool eventFilter(QObject* o, QEvent* e) override;   // dialogs: their backdrop

signals:
    void changed(bool restyle);   // settings or picture: repaint (restyle: the stylesheet too)
    void frameChanged();     // an animated picture moved on

private:
    Glass();
    ~Glass() override;
    void load() const;
    void loadPicture();
    void stopMovie();
    void updateMotion();
    void measurePicture();
    QImage source() const;             // the picture now (an animation's current frame)
    QImage scaledPicture(int side);    // it, `side` px along its longer side (or as it is)
    const QImage& shownAt(const QSizeF& size);
    QVector<QImage> m_halves;
    qint64 m_halvesOf = 0;
    const QImage& soft();              // blurred as the settings say, worked small
    const QImage& ambient();           // blurred far more: what surrounds a picture that doesn't cover the window
    QPixmap composed(const QSize& px, double dpr, const Palette& t);
    QColor over(const QColor& base, Layer layer, const Palette& t) const;   // the veil and a layer's tint as one color
    void sheen(QPainter& p, const QRectF& r, double radius, const Palette& t) const;
    QWidget* home() const;             // the main window, for the backdrop of what floats
    QString folder() const;

    GlassSettings m_s;
    mutable bool m_loaded = false;
    bool m_restylePending = false;
    QTimer* m_saveTimer = nullptr;
    QImage m_still;                    // the picture (a GIF: its first frame)
    bool m_seeThrough = false;         // it has transparent parts: the theme's colors show in them
    QString m_format;
    int m_frames = 0;
    QString m_note;
    std::unique_ptr<QMovie> m_movie;
    QImage m_frame;                    // an animation's current frame
    int m_frameNo = 0;
    QElapsedTimer m_lastFrame;
    QColor m_bright;                   // the picture's brightest fifth, on average (for the veil, dark themes)
    QColor m_dark;                     // its darkest fifth (light themes)
    mutable quint64 m_veilKey = 0;
    mutable double m_veil = 0;
    QHash<int, QImage> m_scaled;       // a still at the sizes it's been worked at
    QImage m_soft, m_ambient;
    quint64 m_softKey = 0, m_ambientKey = 0;
    struct Cached { QSize size; quint64 key = 0; QPixmap pixmap; };
    QVector<Cached> m_cache;           // the last few window sizes, the latest last
    quint64 m_pictureNo = 1;           // bumps with another picture only
    quint64 m_generation = 1;          // bumps when anything that shapes the picture changes
    mutable QPointer<QWidget> m_home;
};

// The main window's root: while Glass is on, its backdrop and the see-through chrome (the top bar
// and sidebar stand on it); otherwise the theme's own background, as before.
class GlassRoot : public QWidget {
public:
    using QWidget::QWidget;
protected:
    void paintEvent(QPaintEvent* e) override;
};
