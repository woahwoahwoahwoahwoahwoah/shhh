#pragma once
#include <QMutex>
#include <QObject>
#include <QString>
#include <atomic>

class QThread;

// Hears what this PC plays (Windows' WASAPI loopback on the default output) into a WAV file, so a
// video playing in the browser can be read into notes. It waits for sound to start, leaves the quiet
// before and after it out, and stops by itself once it has been quiet for a while. Everything the PC
// plays is heard, whichever app it comes from. On a thread of its own, doing nothing between pieces
// of sound: playback isn't held up.
namespace Audio {

class SoundListener : public QObject {
    Q_OBJECT
public:
    enum class State { Idle, Waiting, Hearing, Done, Failed };
    explicit SoundListener(QObject* parent = nullptr);
    ~SoundListener() override;

    // Starts into `path` (a .wav). False when it's listening already.
    bool start(const QString& path, QString* error = nullptr);
    void startOver();                        // what was heard so far is dropped (an ad before the video)
    void finish();                           // enough: closes the file → finished(true)
    void cancel();                           // stops and removes the file → nothing more
    State state() const { return State(m_state.load()); }
    bool running() const { const State s = state(); return s == State::Waiting || s == State::Hearing; }
    double seconds() const { return m_seconds; }   // heard so far
    double level() const { return m_level; }       // how loud now, 0–1
    double quietFor() const { return m_quiet; }    // seconds since the last sound
    QString path() const { return m_path; }
    QString error() const { QMutexLocker l(&m_lock); return m_error; }

    static constexpr double kThreshold = 0.0025;   // −52 dB: quieter than this is silence
    static constexpr double kEndQuiet = 8.0;       // seconds of silence that end it…
    static constexpr double kLeast = 1.0;          // …and the least that's worth reading
    static constexpr double kLongest = 2 * 3600;

signals:
    void changed();                          // the state
    void finished(bool ok);                  // ok: the file is ready; else error()

private:
    void work();
    void end(bool ok, const QString& error);
    QString m_path;
    QThread* m_thread = nullptr;
    std::atomic_int m_state{int(State::Idle)};
    std::atomic_int m_run{0};                // which start this is: an end of an earlier one counts for nothing
    std::atomic<double> m_seconds{0}, m_level{0}, m_quiet{0};
    std::atomic_bool m_stop{false}, m_keep{false}, m_again{false};
    mutable QMutex m_lock;
    QString m_error;
};

} // namespace Audio
