#pragma once
#include <QElapsedTimer>
#include <QObject>
#include <QTimer>

class QAudioOutput;
class QMediaPlayer;

namespace Audio {

class Playback : public QObject {
    Q_OBJECT
public:
    explicit Playback(QObject* parent = nullptr);
    ~Playback() override;

    void open(const QString& path);
    void close();
    bool isReady() const { return m_ready; }
    QString source() const { return m_path; }
    double duration() const;

    void play();
    void pause();
    void toggle() { playing() ? pause() : play(); }
    bool playing() const { return m_playing; }
    void seek(double seconds);
    double position() const;
    void setSection(double a, double b, bool loop);
    double sectionStart() const { return m_a; }
    double sectionEnd() const { return m_b; }
    bool looping() const { return m_loop; }
    void setVolume(double v);
    double volume() const { return m_volume; }

signals:
    void ready();
    void failed(const QString& why);
    void positionChanged(double seconds);
    void playingChanged(bool playing);
    void looped(double from);

private:
    void tick();
    void setPlaying(bool on);
    QMediaPlayer* m_player = nullptr;
    QAudioOutput* m_output = nullptr;
    QString m_path;
    bool m_ready = false, m_playing = false, m_loop = false;
    double m_a = 0, m_b = -1;
    double m_volume = 0.9;
    double m_anchor = 0;
    QElapsedTimer m_since;
    QTimer m_timer;
};

}
