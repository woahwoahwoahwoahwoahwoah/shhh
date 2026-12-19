#pragma once
#include "Timeline.h"

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>
#include <QVector>

namespace Transcribe {

class Preview : public QObject {
    Q_OBJECT
public:
    explicit Preview(QObject* parent = nullptr);
    ~Preview() override;

    bool play(const Performance& performance, double fromSeconds, QString* error = nullptr);
    void stop();
    bool playing() const { return m_timer.isActive(); }
    void audition(int midi, int velocity = 90);
    bool openOutput(QString* error = nullptr);
    void noteOn(int midi, int velocity = 90);
    void noteOff(int midi);
    void closeOutput();
    bool outputOpen() const { return m_out != nullptr; }
    double position() const;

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
    void* m_out = nullptr;
    int m_auditions = 0;
};

}
