#pragma once
#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>

class SplashWindow : public QWidget {
    Q_OBJECT
public:
    SplashWindow();
    void setStatus(const QString& status);
    void wait(int ms);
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
    qint64 m_doneAt = -1;
    bool m_motion = true;
};
