#pragma once
#include "AutoAdjust.h"

#include <QImage>
#include <QMutex>
#include <QObject>
#include <QSize>
#include <QWaitCondition>
#include <atomic>

class QThread;

namespace Video {

class Viewer : public QObject {
    Q_OBJECT
public:
    explicit Viewer(QObject* parent = nullptr);
    ~Viewer() override;
    void open(const QString& path);
    void close();
    QString path() const { return m_path; }
    bool isOpen() const { return m_isOpen; }
    QSize picture() const { return m_picture; }
    double fps() const { return m_fps; }
    double seconds() const { return m_seconds; }
    void setSize(const QSize& pixels);
    void show(double seconds);
    double shown() const { return m_shown; }
    void adjust(double from, double to);
    void cancelAdjust();
    bool adjusting() const { return m_adjusting; }

signals:
    void opened(bool ok, const QString& error);
    void pictureReady(const QImage& image, double seconds);
    void adjustProgress(double part);
    void adjusted(const Video::Adjustment& a, const QString& error);

private:
    void run();
    QThread* m_thread = nullptr;
    QMutex m_lock;
    QWaitCondition m_wake;
    QString m_wantPath;
    bool m_wantOpen = false, m_wantAdjust = false;
    double m_want = -1, m_from = 0, m_to = 0;
    QSize m_size{960, 720};
    std::atomic_bool m_quit{false}, m_stopAdjust{false};
    std::atomic_int m_turn{0};
    QString m_path;
    bool m_isOpen = false, m_adjusting = false;
    QSize m_picture;
    double m_fps = 0, m_seconds = 0, m_shown = -1;
};

}
