#pragma once
#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>

// The startup window. The serpent draws itself on, "Sh" → "Shh" → "Shhh" types
// in beside it, and a status line follows the real startup steps. When the main
// window is built, the two cross-fade so the splash hands over without a flicker.
class SplashWindow : public QWidget {
    Q_OBJECT
public:
    SplashWindow();
    void setStatus(const QString& status);
    // Keeps animating (and processing events) for `ms` — used between startup steps.
    void wait(int ms);
    // Lets the intro finish, then fades the splash out while `window` fades in.
    void finishInto(QWidget* window);
    qint64 elapsed() const { return m_clock.elapsed(); }
    QString status() const { return m_status; }

protected:
    void paintEvent(QPaintEvent*) override;

private:
    void paintSerpent(QPainter& p, const QRectF& card, double t);
    void paintWordmark(QPainter& p, const QRectF& card, double t);
    void paintStatus(QPainter& p, const QRectF& card, double t);

    QElapsedTimer m_clock;
    QTimer m_frame;
    QString m_status, m_previous;
    qint64 m_statusAt = 0;
    qint64 m_doneAt = -1;     // when loading completed (progress line fills)
    bool m_motion = true;
};
