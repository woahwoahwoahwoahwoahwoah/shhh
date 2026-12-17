#pragma once
#include <QtGlobal>
#include <functional>

// The playback thread: a thread of its own for everything that has to happen on time — pressing
// and letting go of the notes, when each next note is due, and hearing the keyboard. The rest of
// shhh (windows, painting, themes, reading files) runs on the main thread and can never hold a
// note up: however busy that is, this thread wakes when something is due and does it.
//
// It sleeps until exactly the next moment it's needed, on Windows' high-resolution timer (about
// half a millisecond; never polling), at the highest normal thread priority. What it owns is only
// ever touched from it: other threads hand it work with run() and post(), in order. It never
// waits for another thread.
class PlaybackThread {
public:
    static PlaybackThread& instance();

    // The clock everything is timed on, in microseconds. Any thread.
    static qint64 nowUs();

    bool onThread() const;                            // this is the playback thread
    void run(const std::function<void()>& work);      // does it there, and waits until it's done
    void post(std::function<void()> work);            // does it there as soon as possible

    // On the playback thread only: `work` at `dueUs` (on nowUs()). Works due at the same moment run
    // in the order they were asked for. cancel() drops every one asked for with this tag.
    enum Tag { Release = 0, Stroke = 1, Program = 2 };
    void at(qint64 dueUs, Tag tag, std::function<void()> work);
    void cancel(Tag tag);

    // While playing: Windows keeps the timer precise even with shhh's windows hidden behind the
    // game (it would otherwise save power there).
    void setPlaying(bool on);
    // False when Windows has no high-resolution timer (before Windows 10 1803): the ordinary one,
    // at 1 ms while playing.
    bool highResolution() const;

private:
    PlaybackThread();
    struct Private;
    Private* d;
};
