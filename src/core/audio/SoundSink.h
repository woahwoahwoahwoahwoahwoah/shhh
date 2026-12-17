#pragma once
#include <QByteArray>
#include <QFile>
#include <QString>
#include <cstdint>

// Where SoundListener puts what it hears: mixed to one channel, into a 16-bit WAV file, from a moment
// before the first sound to a moment after the last one.
namespace Audio {

struct SoundFormat {
    int rate = 0, channels = 0, bytes = 0;   // bytes per sample: 2, 3 or 4
    bool real = false;                       // 32-bit float (Windows' own mix format)
    bool valid() const { return rate >= 8000 && rate <= 768000 && channels >= 1 && channels <= 32 && (real ? bytes == 4 : bytes >= 2 && bytes <= 4); }
};

class SoundSink {
public:
    SoundSink(const QString& path, const SoundFormat& format, double threshold);
    bool open();
    // A piece of sound (nullptr: silence). True when there was something to hear in it.
    bool add(const void* data, qint64 frames);
    void startOver();                        // the file empty again, waiting for sound
    bool close();                            // the quiet after the last sound cut off, the header completed
    bool started() const { return m_started; }
    double seconds() const { return double(m_frames) / m_format.rate; }
    double heard() const { return double(m_lastLoud) / m_format.rate; }   // up to the last sound
    double takePeak() { const double p = m_peak; m_peak = 0; return p; }
    QString error() const { return m_error; }
    static constexpr double kBefore = 0.25, kAfter = 0.75;   // seconds kept around the sound
private:
    bool header();
    QFile m_file;
    SoundFormat m_format;
    double m_threshold, m_peak = 0;
    QByteArray m_before;                     // the last moment, while waiting
    bool m_started = false;
    qint64 m_frames = 0, m_lastLoud = 0;     // written; and up to the last sound
    QString m_error;
};

} // namespace Audio
