#include "Viewer.h"
#include "VideoFile.h"

#include <QThread>
#include <algorithm>
#include <cmath>

namespace Video {

Viewer::Viewer(QObject* parent) : QObject(parent) {
    m_thread = QThread::create([this] { run(); });
    m_thread->setObjectName(QStringLiteral("Video pictures"));
    m_thread->start(QThread::LowPriority);
}

Viewer::~Viewer() {
    m_quit = true;
    m_stopAdjust = true;
    { QMutexLocker l(&m_lock); m_wake.wakeAll(); }
    m_thread->wait();
    delete m_thread;
}

void Viewer::open(const QString& path) {
    m_path = path;
    m_isOpen = false;
    m_shown = -1;
    m_stopAdjust = true;
    m_adjusting = false;
    ++m_turn;
    QMutexLocker l(&m_lock);
    m_wantPath = path;
    m_wantOpen = true;
    m_wantAdjust = false;
    m_want = -1;
    m_wake.wakeAll();
}

void Viewer::close() { open(QString()); }

void Viewer::setSize(const QSize& pixels) {
    QMutexLocker l(&m_lock);
    if (!pixels.isEmpty()) m_size = pixels;
}

void Viewer::show(double seconds) {
    QMutexLocker l(&m_lock);
    m_want = std::max(0.0, seconds);
    m_wake.wakeAll();
}

void Viewer::adjust(double from, double to) {
    m_adjusting = true;
    QMutexLocker l(&m_lock);
    m_wantAdjust = true;
    m_stopAdjust = false;
    m_from = from;
    m_to = to;
    m_wake.wakeAll();
}

void Viewer::cancelAdjust() {
    m_stopAdjust = true;
    m_adjusting = false;
    QMutexLocker l(&m_lock);
    m_wantAdjust = false;
}

void Viewer::run() {
    File video;
    Picture p;
    double last = -1;                                // of the picture read last (−1: read by seeking next)
    int turn = 0;
    while (!m_quit) {
        bool openNow = false, adjustNow = false;
        QString path;
        double at = -1, from = 0, to = 0;
        QSize size;
        {
            QMutexLocker l(&m_lock);
            while (!m_quit && !m_wantOpen && !m_wantAdjust && m_want < 0) m_wake.wait(&m_lock);
            if (m_quit) return;
            size = m_size;
            if (m_wantOpen) { openNow = true; path = m_wantPath; m_wantOpen = false; turn = m_turn; }
            else if (m_want >= 0) { at = m_want; m_want = -1; }      // (a picture to look at comes before the search)
            else { adjustNow = true; from = m_from; to = m_to; m_wantAdjust = false; }
        }
        const auto send = [this, turn](auto&& f) { QMetaObject::invokeMethod(this, [this, turn, f] { if (turn == m_turn) f(); }, Qt::QueuedConnection); };
        if (openNow) {
            video.close();
            last = -1;
            if (path.isEmpty()) continue;
            QString error;
            const bool ok = video.open(path, &error);
            const QSize picture(video.width(), video.height());
            const double fps = video.fps(), seconds = video.seconds();
            send([this, ok, error, picture, fps, seconds] {
                m_isOpen = ok;
                m_picture = ok ? picture : QSize();
                m_fps = fps;
                m_seconds = seconds;
                emit opened(ok, error);
            });
        } else if (adjustNow) {
            // (A file of its own: pictures asked for meanwhile come from this one, between two looks.)
            Adjustment a;
            QString error;
            File own;
            Samples samples;
            const QString file = [this] { QMutexLocker l(&m_lock); return m_wantPath; }();
            bool ok = own.open(file, &error);
            ok = ok && takeSamples(own, from, to, &samples, &m_stopAdjust, &error, [&](double part) {
                send([this, part] { if (m_adjusting) emit adjustProgress(part); });
                double look = -1;
                { QMutexLocker l(&m_lock); std::swap(look, m_want); size = m_size; }
                if (look >= 0 && video.isOpen() && video.at(look, &p)) {
                    last = -1;
                    QImage image = p.image();
                    if (image.width() > size.width() || image.height() > size.height()) image = image.scaled(size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                    const double time = p.time;
                    send([this, image, time] { m_shown = time; emit pictureReady(image, time); });
                }
            });
            if (ok) a = findKeyboard(samples);
            if (m_stopAdjust) continue;
            send([this, a, error] { if (!m_adjusting) return; m_adjusting = false; emit adjusted(a, error); });
        } else if (video.isOpen()) {
            // Playing on: the pictures after the last one, not a jump (which starts over from a full picture).
            const bool on = last >= 0 && at > last && at - last < 1.5;
            QString error;
            if (on ? !video.ahead(at, &p, &error) : !video.at(at, &p, &error)) { last = -1; if (on) { QMutexLocker l(&m_lock); if (m_want < 0) m_want = at; } continue; }
            last = p.time;
            QImage image = p.image();
            if (image.width() > size.width() || image.height() > size.height())
                image = image.scaled(size, Qt::KeepAspectRatio, on ? Qt::FastTransformation : Qt::SmoothTransformation);
            const double time = p.time;
            send([this, image, time] { m_shown = time; emit pictureReady(image, time); });
        }
    }
}

} // namespace Video
