#pragma once
#include "AutoAdjust.h"

#include <QImage>
#include <QMutex>
#include <QObject>
#include <QSize>
#include <QWaitCondition>
#include <atomic>

class QThread;

// A video's pictures for looking at, decoded on a thread of their own so the window never waits for
// them: ask for a moment and its picture comes when it's ready. Asked for faster than they can be
// decoded (scrubbing, playing), it skips to the latest. The same thread finds the keyboard
// (Auto Adjustment) when asked to.
namespace Video {

class Viewer : public QObject {
    Q_OBJECT
public:
    explicit Viewer(QObject* parent = nullptr);
    ~Viewer() override;
    void open(const QString& path);                  // `opened` follows
    void close();
    QString path() const { return m_path; }
    bool isOpen() const { return m_isOpen; }
    QSize picture() const { return m_picture; }      // the video's own size
    double fps() const { return m_fps; }
    double seconds() const { return m_seconds; }
    // The largest size pictures are wanted in (they keep their shape; smaller videos aren't enlarged).
    void setSize(const QSize& pixels);
    void show(double seconds);
    double shown() const { return m_shown; }         // the time of the last picture that came
    void adjust(double from, double to);             // finds the keyboard: `adjusted` follows
    void cancelAdjust();
    bool adjusting() const { return m_adjusting; }

signals:
    void opened(bool ok, const QString& error);
    void pictureReady(const QImage& image, double seconds);
    void adjustProgress(double part);                // 0–1
    void adjusted(const Video::Adjustment& a, const QString& error);

private:
    void run();
    QThread* m_thread = nullptr;
    QMutex m_lock;
    QWaitCondition m_wake;
    // Asked for (guarded by m_lock).
    QString m_wantPath;
    bool m_wantOpen = false, m_wantAdjust = false;
    double m_want = -1, m_from = 0, m_to = 0;
    QSize m_size{960, 720};
    std::atomic_bool m_quit{false}, m_stopAdjust{false};
    std::atomic_int m_turn{0};                       // what's asked for another video isn't shown
    // Known on shhh's thread.
    QString m_path;
    bool m_isOpen = false, m_adjusting = false;
    QSize m_picture;
    double m_fps = 0, m_seconds = 0, m_shown = -1;
};

} // namespace Video
