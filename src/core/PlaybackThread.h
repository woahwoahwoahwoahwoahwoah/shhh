#pragma once
#include <QtGlobal>
#include <functional>

class PlaybackThread {
public:
    static PlaybackThread& instance();

    static qint64 nowUs();

    bool onThread() const;
    void run(const std::function<void()>& work);
    void post(std::function<void()> work);

    enum Tag { Release = 0, Stroke = 1, Program = 2 };
    void at(qint64 dueUs, Tag tag, std::function<void()> work);
    void cancel(Tag tag);

    void setPlaying(bool on);
    bool highResolution() const;

private:
    PlaybackThread();
    struct Private;
    Private* d;
};
