#pragma once
#include <QPointer>
#include <QTimer>
#include <QVector>
#include <QKeySequence>
#include <QWidget>
#include <functional>

class QLabel;
class QSizeGrip;
class QVBoxLayout;
class IconView;

// Hiding a window from screen capture and recording (Windows 10 version 2004 and later:
// SetWindowDisplayAffinity with WDA_EXCLUDEFROMCAPTURE). The window still shows on your
// own screen; screenshots, recordings and streams see what's behind it instead.
namespace CaptureExclusion {
bool supported();                                     // this version of Windows can do it
// Applies (or removes) it; returns whether the window is now excluded as asked. `why` says
// what happened in the user's words when it couldn't be done.
bool apply(QWidget* window, bool exclude, QString* why = nullptr);
bool isExcluded(QWidget* window);                     // what Windows reports for the window now
// Windows can't hide translucent (per-pixel alpha) windows: one hidden from capture is drawn
// opaque. setOpaque() switches a window's native window between the two; apply() does it itself.
void setOpaque(QWidget* window, bool opaque);
bool isOpaque(const QWidget* window);                  // drawn without the transparent shadow margin
QString unsupportedReason();
}

// One kind of floater: what it shows and how it starts. Kinds are registered once
// (FloaterManager::kinds()); new ones only need a factory that fills the floater's body.
struct FloaterKind {
    QString id;               // "next-note", "collections", "sheets", "pitch"
    QString title;
    QString icon;
    QString description;      // what it's for, in a line
    QSize size;               // where it starts
    bool takesFocus = false;  // has a search field: it can take the keyboard (others never do)
    std::function<void(class FloaterWindow*, QVBoxLayout* body)> build;
    bool resizable = true;    // false: always `size` (a designed layout), no size grip
};

// A small window of its own that stays over the game: a title strip to drag it by, a size
// grip, and its content. Several can be open at once, several of the same kind too; each
// keeps its own place, size and options (floaters/<id>/… in settings.ini).
class FloaterWindow : public QWidget {
    Q_OBJECT
public:
    FloaterWindow(const FloaterKind& kind, const QString& instanceId, int number);
    QString kindId() const { return m_kind.id; }
    QString instanceId() const { return m_id; }
    QString title() const;                    // "Next note", "Next note 2", …
    bool onTop() const { return m_onTop; }
    void setOnTop(bool on);
    double opacityLevel() const { return m_opacity; }
    void setOpacityLevel(double v);
    // Hidden from screen capture: asked for, and whether Windows actually does it now.
    bool hideFromCapture() const { return m_hideCapture; }
    bool capturedHidden() const { return m_captureApplied; }
    QString captureNote() const { return m_captureNote; }
    void setHideFromCapture(bool on, bool quiet = false);
    void present();                           // show without taking focus, in a free place
    // For a while, the floater takes the keyboard though its kind doesn't (an editor in it):
    // clicking it then brings it to the front, as any window. Off again: it never does.
    void setTakesKeyboard(bool on);
    bool takesKeyboard() const { return m_kind.takesFocus || m_takesKeyboard; }
    // Asked before you close it (its content has unsaved work): false keeps it open.
    std::function<bool()> canClose;
    void saveState() const;
    QVBoxLayout* body() const { return m_body; }

signals:
    void closed(const QString& instanceId);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;
    void moveEvent(QMoveEvent* e) override;
    void showEvent(QShowEvent* e) override;
    void closeEvent(QCloseEvent* e) override;
    void contextMenuEvent(QContextMenuEvent* e) override;

private:
    void applyFlags();
    void applyCapture();
    void showMenu(const QPoint& globalPos);
    QRect freePlace(const QSize& size) const;

    FloaterKind m_kind;
    QString m_id;
    int m_number = 1;
    bool m_onTop = true;
    bool m_takesKeyboard = false;
    bool m_hideCapture = false;
    bool m_captureApplied = false;
    QString m_captureNote;
    double m_opacity = 1.0;
    QWidget* m_grip = nullptr;
    QLabel* m_titleLabel = nullptr;
    IconView* m_captureMark = nullptr;
    QVBoxLayout* m_body = nullptr;
    QSizeGrip* m_sizeGrip = nullptr;
    QPoint m_dragOffset;
    bool m_dragging = false;
    QTimer m_save;
};

// Dialogs opened from a floater (a confirmation, a name to type, …): owned by the floater, so
// they never bring shhh's main window forward; centered on the floater's screen rather than on
// a small floater near its edge; and, when the floater stays on top, on top too — never behind
// it, another floater or the game. Every floater window carries the property "shhhFloater".
namespace FloaterPopups {
void install();                                  // once (FloaterManager does it)
QWidget* floaterOf(const QWidget* dialog);       // the floater that owns this dialog, if one does
void place(QWidget* dialog);                     // center it on that floater's screen, on top if it is
}

// Every floater: the kinds there are, the ones open, opening and closing them, and
// bringing back the ones that were open when shhh closed.
class FloaterManager : public QObject {
    Q_OBJECT
public:
    static FloaterManager& instance();
    const QVector<FloaterKind>& kinds() const { return m_kinds; }
    const FloaterKind* kind(const QString& id) const;
    void registerKind(const FloaterKind& kind);           // for kinds added later (extensions)
    FloaterWindow* open(const QString& kindId);           // always a new one
    QVector<FloaterWindow*> openFloaters() const;
    FloaterWindow* find(const QString& instanceId) const;
    void closeAll();                                      // closes them; Show all brings that set back
    void restore();                                       // the ones open last time
    // Hide all: every open floater (each instance) goes out of sight, still open. Show all:
    // the hidden ones come back — or, with none open, the set Close all closed last.
    void hideAll();
    void showAll();
    void toggleAll();                                     // what the shortcut does
    bool anyShown() const;
    int hiddenCount() const;
    // A shortcut that works everywhere, also while the game is in front (empty = none).
    QKeySequence hotkey() const;
    bool setHotkey(const QKeySequence& keys, QString* error = nullptr);   // false: Windows refused it
    bool hotkeyActive() const { return m_hotkeyOn; }
    // New floaters start hidden from screen capture (Settings › Visual Viewer).
    bool hideNewFromCapture() const;
    void setHideNewFromCapture(bool on);
    // Every floating viewer at once: the open floaters, new ones, and the piano sheet viewer.
    void setHideAllFromCapture(bool on);

signals:
    void changed();                                       // opened, closed or renamed

private:
    FloaterManager();
    void remember();
    bool registerHotkey(const QKeySequence& keys, QString* error);
    bool m_hotkeyOn = false;
    QObject* m_filter = nullptr;
    QVector<FloaterKind> m_kinds;
    QVector<QPointer<FloaterWindow>> m_open;
    bool m_restoring = false;
};
