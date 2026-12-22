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
    bool waitForLibrary(int answerMs = 25000, int quietMs = 60000);
    void setProgress(const QString& stage, int done, int total);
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
    QString m_stage;
    int m_done = 0, m_total = 0;
    double m_filled = 0;
    qint64 m_statusAt = 0;
    qint64 m_doneAt = -1;
    bool m_motion = true;
};
