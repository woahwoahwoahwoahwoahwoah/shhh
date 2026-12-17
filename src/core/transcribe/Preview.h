#pragma once
#include "Timeline.h"

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>
#include <QVector>

// Hearing a transcription before it becomes a sheet: the performance played through Windows'
// own General MIDI synthesizer (the default MIDI output). shhh's player sends keys to games and
// has no sound of its own, so this small player exists only for listening in Transcribe.
namespace Transcribe {

class Preview : public QObject {
    Q_OBJECT
public:
    explicit Preview(QObject* parent = nullptr);
    ~Preview() override;

    // Plays from `fromSeconds` on. False (and `error`) when there is no MIDI output.
    bool play(const Performance& performance, double fromSeconds, QString* error = nullptr);
    void stop();
    bool playing() const { return m_timer.isActive(); }
    // One key, briefly (clicking a key, changing a note's pitch): on its own or over what plays.
    void audition(int midi, int velocity = 90);
    // Keys played live, as they come (the Piano Visualizer's preview): the output opened once,
    // then each key on and off; closing lets every key go.
    bool openOutput(QString* error = nullptr);
    void noteOn(int midi, int velocity = 90);
    void noteOff(int midi);
    void closeOutput();
    bool outputOpen() const { return m_out != nullptr; }
    double position() const;          // seconds into the performance

signals:
    void positionChanged(double seconds);
    void stopped();

private:
    void tick();
    void send(quint32 message);
    struct Event { double at; quint32 message; };
    QVector<Event> m_events;
    int m_next = 0;
    double m_from = 0, m_length = 0;
    QElapsedTimer m_clock;
    QTimer m_timer;
    void* m_out = nullptr;            // HMIDIOUT
    int m_auditions = 0;              // keys still sounding from audition()
};

} // namespace Transcribe
