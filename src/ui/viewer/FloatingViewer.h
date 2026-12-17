#pragma once
#include <QPointer>
#include <QSet>
#include <QVector>
#include <functional>
#include <QTimer>
#include <QWidget>

class QSizeGrip;
class QVBoxLayout;
class QLabel;

// Preferences for the floating viewers (settings.ini, floating/…). Several can be open: each keeps
// its own place, size, layout and keyboard (the first one under floating/…, the others under
// floating/viewers/<id>/…); everything else is shared by all of them.
struct FloatingSettings {
    enum Layout { Bar, Mini, Expanded };
    Layout layout = Mini;
    double opacity = 1.0;
    bool showPrevious = true, showUpcoming = true, showControls = true;
    bool showTimeline = true;     // the mini timeline: the whole sheet, click to move through it
    bool onTop = true, locked = false, clickThrough = false;
    bool hideFromCapture = false;    // hidden from screen capture and recording (where Windows can)
    int density = 1;                 // 0 roomy, 1 normal, 2 dense
    QString corner = QStringLiteral("top-right");   // where it first appears
    QRect geometry;                  // last position and size (empty: not placed yet) — per viewer
    bool keyboard = false;           // the piano beside the notes (Expanded) — per viewer
    static FloatingSettings load(const QString& viewer = QStringLiteral("main"));
    void save(const QString& viewer = QStringLiteral("main")) const;
    static QStringList layoutNames();
};

// The Visual Viewer as a small window of its own — picture-in-picture for the sheet.
//
// It is a separate top-level window, not part of the main window: it stays on screen
// when shhh's window is minimized or hidden in the tray, above other windows when
// "always on top" is on. It never takes keyboard focus, so clicking it never pulls the
// game out of the foreground (notes are only sent while the game is focused). Drag it by
// its title strip (unless locked); it snaps to screen edges and remembers where it was.
// It reads the same Autoplayer position as every other view.
class PianoKeyboard;
class FloatingViewer : public QWidget {
    Q_OBJECT
public:
    // "main" is the first viewer (the one Float opens); others are made by FloatingViewers.
    explicit FloatingViewer(const QString& instanceId = QStringLiteral("main"), int number = 1, QWidget* parent = nullptr);
    QString instanceId() const { return m_id; }
    int number() const { return m_number; }
    QString title() const;           // "Visual Viewer", "Visual Viewer 2", …
    void setKeyboard(bool on);       // this viewer's piano, along the side of its notes (Expanded)
    bool keyboardShown() const { return m_settings.keyboard; }
    void applySettings();            // re-read FloatingSettings (window flags, layout, opacity)
    FloatingSettings settings() const { return m_settings; }
    void setLayoutMode(FloatingSettings::Layout l);
    void showViewer();               // show without activating
    QRect snapped(const QRect& r) const;   // edge snapping, used when a drag ends

signals:
    void expandRequested();
    void closed();
    void anotherRequested();         // "Another Visual Viewer" from its menu

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;
    void moveEvent(QMoveEvent* e) override;
    void contextMenuEvent(QContextMenuEvent* e) override;
    void closeEvent(QCloseEvent* e) override;
    void showEvent(QShowEvent* e) override;

private:
    void applyCapture();
    QString m_captureWhy;   // the last reason hiding from capture failed (said once)
    void rebuildBody();
    void refresh();
    void placeInitially();
    void showMenu(const QPoint& globalPos);
    bool inGrip(const QPoint& p) const;

    QString m_id;
    int m_number = 1;
    FloatingSettings m_settings;
    QVBoxLayout* m_body = nullptr;
    QWidget* m_grip = nullptr;
    QLabel* m_title = nullptr;
    QLabel* m_status = nullptr;
    QSizeGrip* m_sizeGrip = nullptr;
    QWidget* m_strip = nullptr;
    QWidget* m_controls = nullptr;
    QPoint m_dragOffset;
    bool m_dragging = false;
    int m_shownState = -1;
    QTimer m_saveGeometry;
};

// Every Visual Viewer floating window. Each opened one is a window of its own (none replaces
// another), keeping its own place, size and visibility; all of them read the same Autoplayer
// and live sheet, so playback data is never copied and each window only listens for what it
// shows. The floaters' Hide all / Show all and the shortcut include them.
class FloatingViewers : public QObject {
    Q_OBJECT
public:
    static FloatingViewers& instance();
    FloatingViewer* show();          // the first one there is (made if none), brought into view
    FloatingViewer* openNew();       // always another one (the first if none is open)
    FloatingViewer* first() const;   // the main one, or else the first open (nullptr if none)
    QVector<FloatingViewer*> viewers() const;
    int count() const { return int(viewers().size()); }
    void close(FloatingViewer* v);
    void closeAll();                 // closed by you: they don't come back next time
    void shutdown();                 // shhh exits: gone, but the open ones come back next time
    void restore();                  // the ones open when shhh closed
    void applySettings();            // the shared settings changed
    void hide(FloatingViewer* v);    // out of sight, still open
    void hideAll();
    void showAll();
    bool anyShown() const;
    int hiddenCount() const;
    std::function<void()> onExpand;  // a viewer asked for the full Visual Viewer
signals:
    void changed();
private:
    FloatingViewers() = default;
    FloatingViewer* make(const QString& id);
    void remember() const;
    QVector<QPointer<FloatingViewer>> m_viewers;
    QSet<QString> m_hidden;
    bool m_shuttingDown = false;
};
