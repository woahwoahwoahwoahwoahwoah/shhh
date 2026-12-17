#pragma once
#include <QPointer>
#include <QTimer>
#include <QVector>
#include <QWidget>
#include <functional>

class QPropertyAnimation;

// shhh's own desktop notifications: small windows of their own in the corner of the screen, above
// other windows, in shhh's look — for when shhh's window isn't in front (minimized, in the tray, or
// behind your game), so what happens during playback is still seen. They never take the keyboard
// or the mouse focus from the game: they show without activating and can't be focused; a click on
// one only closes it, and pointing at it holds it open.
//
// Settings › Application › Notifications: on or off, and whether they show in screen capture and
// streams. Hiding them uses Windows' capture exclusion (Windows 10 version 2004 or later): tools
// that capture through Windows (OBS, Discord, Teams, the Snipping Tool, Xbox Game Bar…) see what's
// behind them; a capture card, a camera pointed at the screen or a remote session still show them.
class DesktopNotice : public QWidget {
    Q_OBJECT
public:
    DesktopNotice(int kind, const QString& message, const QString& icon, const QString& title);
    int kind() const { return m_kind; }
    QString message() const { return m_message; }
    QString title() const { return m_title; }
    void moveTo(const QPoint& at, bool animate);
    void dismiss();                      // fades out, then goes
    bool dismissing() const { return m_dismissing; }
    bool hiddenFromCapture() const;      // what Windows reports for it now
    // Room around the card for its shadow: none when drawn opaque (hidden from capture).
    int margin() const { return testAttribute(Qt::WA_TranslucentBackground) ? kShadow : 0; }
    void refit();                        // its size, for how it's drawn now
    static constexpr int kShadow = 12;
    static constexpr int kWidth = 360;   // the card, without its shadow
signals:
    void gone(DesktopNotice* self);
protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;
    void enterEvent(QEnterEvent* e) override;
    void leaveEvent(QEvent* e) override;
    void showEvent(QShowEvent* e) override;
private:
    QRectF card() const;
    int m_kind;
    int m_cardHeight = 64;
    QString m_message, m_icon, m_title;
    QTimer m_life;
    qint64 m_remaining = 0;
    bool m_hover = false, m_dismissing = false;
    QPropertyAnimation* m_move = nullptr;
};

class DesktopNotices : public QObject {
    Q_OBJECT
public:
    static DesktopNotices& instance();
    // On (the default) or off entirely.
    bool enabled() const;
    void setEnabled(bool on);
    // Shown in screen capture and streams (the default), or hidden from them where Windows can.
    bool streamable() const;
    void setStreamable(bool on);
    static bool captureHidingSupported();
    static QString captureNote();        // what hiding does and doesn't cover, said plainly
    // Shows a notification now (whether or not shhh is in front); false when they're off.
    bool show(int kind, const QString& message, const QString& icon = {}, const QString& title = {});
    // A notice from shhh: to the desktop when notifications are on and shhh's window isn't in
    // front (windowInFront says), else false (the window shows it itself).
    bool route(int kind, const QString& message, const QString& icon = {});
    std::function<bool()> windowInFront;
    QVector<DesktopNotice*> shown() const;
    void closeAll();
    static constexpr int kMaxShown = 3;
signals:
    void changed();                      // a setting changed
private:
    DesktopNotices() = default;
    void relayout(bool animate);
    QVector<QPointer<DesktopNotice>> m_shown;   // oldest first
};
