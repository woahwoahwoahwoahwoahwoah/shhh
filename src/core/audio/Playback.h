#pragma once
#include <QElapsedTimer>
#include <QObject>
#include <QTimer>

class QAudioOutput;
class QMediaPlayer;

// Playing the recording itself in Audio Reader: from any point, a section once or over and
// over, at a volume of its own. Its position moves smoothly (between the player's own reports,
// by the clock), so a playhead drawn from it glides.
namespace Audio {

class Playback : public QObject {
    Q_OBJECT
public:
    explicit Playback(QObject* parent = nullptr);
    ~Playback() override;

    void open(const QString& path);          // loads in the background: ready() or failed()
    void close();
    bool isReady() const { return m_ready; }
    QString source() const { return m_path; }
    double duration() const;                 // seconds (0 until ready)

    void play();
    void pause();
    void toggle() { playing() ? pause() : play(); }
    bool playing() const { return m_playing; }
    void seek(double seconds);
    double position() const;                 // seconds
    // A section: played to its end and stopped there, or from its start again when looping.
    // b <= a: none (to the end of the recording).
    void setSection(double a, double b, bool loop);
    double sectionStart() const { return m_a; }
    double sectionEnd() const { return m_b; }
    bool looping() const { return m_loop; }
    void setVolume(double v);                // 0–1
    double volume() const { return m_volume; }

signals:
    void ready();
    void failed(const QString& why);
    void positionChanged(double seconds);    // about 60 times a second while playing
    void playingChanged(bool playing);
    void looped(double from);                // came back to the start of the section

private:
    void tick();
    void setPlaying(bool on);
    QMediaPlayer* m_player = nullptr;
    QAudioOutput* m_output = nullptr;
    QString m_path;
    bool m_ready = false, m_playing = false, m_loop = false;
    double m_a = 0, m_b = -1;
    double m_volume = 0.9;
    double m_anchor = 0;                     // the player's last reported position (s)
    QElapsedTimer m_since;                   // since then
    QTimer m_timer;
};

} // namespace Audio
