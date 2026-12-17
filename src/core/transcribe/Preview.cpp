#include "Preview.h"

#include <algorithm>

#ifdef Q_OS_WIN
#include <windows.h>
#include <mmsystem.h>
#endif

namespace Transcribe {

Preview::Preview(QObject* parent) : QObject(parent) {
    m_timer.setTimerType(Qt::PreciseTimer);
    m_timer.setInterval(4);
    connect(&m_timer, &QTimer::timeout, this, &Preview::tick);
}

Preview::~Preview() { stop(); }

void Preview::send(quint32 message) {
#ifdef Q_OS_WIN
    if (m_out) midiOutShortMsg(static_cast<HMIDIOUT>(m_out), message);
#else
    Q_UNUSED(message);
#endif
}

bool Preview::play(const Performance& p, double fromSeconds, QString* error) {
    stop();
#ifdef Q_OS_WIN
    HMIDIOUT out = nullptr;
    if (midiOutOpen(&out, MIDI_MAPPER, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR || !out) {
        if (error) *error = QStringLiteral("No MIDI output is available to play the preview on");
        return false;
    }
    m_out = out;
#else
    if (error) *error = QStringLiteral("The preview plays on Windows");
    return false;
#endif
    // Piano on the two channels the hands use; notes as on/off messages at their times.
    m_events.clear();
    for (int ch = 0; ch < 2; ++ch) send(quint32(0xC0 | ch));
    for (const PerformedNote& n : p.notes) {
        const double on = p.seconds(n.start), off = p.seconds(n.start + n.duration);
        if (off <= fromSeconds) continue;
        const int ch = n.hand == Hand::Left || (n.hand == Hand::Unknown && n.staff > 1) ? 1 : 0;
        const quint32 pitch = quint32(std::clamp(n.midi, 0, 127));
        if (on >= fromSeconds) m_events << Event{on, quint32(0x90 | ch) | (pitch << 8) | (quint32(std::clamp(n.velocity, 1, 127)) << 16)};
        m_events << Event{std::max(off - 0.005, on + 0.01), quint32(0x80 | ch) | (pitch << 8)};
    }
    for (const auto& pd : p.pedals) {
        const double at = p.seconds(pd.at);
        if (at >= fromSeconds) m_events << Event{at, quint32(0xB1) | (64u << 8) | (quint32(pd.down ? 127 : 0) << 16)};
    }
    std::stable_sort(m_events.begin(), m_events.end(), [](const Event& a, const Event& b) {
        // Note-offs first at one moment, so a repeated note sounds again.
        return a.at != b.at ? a.at < b.at : (a.message & 0xF0) < (b.message & 0xF0);
    });
    m_next = 0;
    m_from = fromSeconds;
    m_length = p.totalSeconds();
    m_clock.start();
    m_timer.start();
    emit positionChanged(m_from);
    return true;
}

void Preview::audition(int midi, int velocity) {
#ifdef Q_OS_WIN
    if (!m_out) {
        HMIDIOUT out = nullptr;
        if (midiOutOpen(&out, MIDI_MAPPER, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR || !out) return;
        m_out = out;
        for (int ch = 0; ch < 2; ++ch) send(quint32(0xC0 | ch));
    }
    const quint32 pitch = quint32(std::clamp(midi, 0, 127));
    send(quint32(0x90) | (pitch << 8) | (quint32(std::clamp(velocity, 1, 127)) << 16));
    ++m_auditions;
    QTimer::singleShot(450, this, [this, pitch] {
        send(quint32(0x80) | (pitch << 8));
        if (--m_auditions <= 0) {
            m_auditions = 0;
            // Closed again when nothing else plays.
            if (!playing() && m_out) {
                midiOutReset(static_cast<HMIDIOUT>(m_out));
                midiOutClose(static_cast<HMIDIOUT>(m_out));
                m_out = nullptr;
            }
        }
    });
#else
    Q_UNUSED(midi);
    Q_UNUSED(velocity);
#endif
}

bool Preview::openOutput(QString* error) {
#ifdef Q_OS_WIN
    if (m_out) return true;
    HMIDIOUT out = nullptr;
    if (midiOutOpen(&out, MIDI_MAPPER, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR || !out) {
        if (error) *error = QStringLiteral("No MIDI output is available to play on");
        return false;
    }
    m_out = out;
    for (int ch = 0; ch < 2; ++ch) send(quint32(0xC0 | ch));
    return true;
#else
    if (error) *error = QStringLiteral("Sound plays on Windows");
    return false;
#endif
}

void Preview::noteOn(int midi, int velocity) {
    send(quint32(0x90) | (quint32(std::clamp(midi, 0, 127)) << 8) | (quint32(std::clamp(velocity, 1, 127)) << 16));
}

void Preview::noteOff(int midi) { send(quint32(0x80) | (quint32(std::clamp(midi, 0, 127)) << 8)); }

void Preview::closeOutput() {
    if (playing()) return;
#ifdef Q_OS_WIN
    if (m_out) {
        send(quint32(0xB0) | (123u << 8));   // every note off
        midiOutReset(static_cast<HMIDIOUT>(m_out));
        midiOutClose(static_cast<HMIDIOUT>(m_out));
        m_out = nullptr;
    }
#endif
}

double Preview::position() const { return playing() ? m_from + m_clock.elapsed() / 1000.0 : m_from; }

void Preview::tick() {
    const double now = m_from + m_clock.elapsed() / 1000.0;
    while (m_next < m_events.size() && m_events[m_next].at <= now) send(m_events[m_next++].message);
    emit positionChanged(now);
    if (m_next >= m_events.size() && now >= m_length) stop();
}

void Preview::stop() {
    const bool was = m_timer.isActive();
    m_timer.stop();
#ifdef Q_OS_WIN
    if (m_out) {
        // Every note and the pedal off, on both channels, before closing.
        for (int ch = 0; ch < 2; ++ch) {
            send(quint32(0xB0 | ch) | (64u << 8));
            send(quint32(0xB0 | ch) | (123u << 8));
        }
        midiOutReset(static_cast<HMIDIOUT>(m_out));
        midiOutClose(static_cast<HMIDIOUT>(m_out));
        m_out = nullptr;
    }
#endif
    if (was) emit stopped();
}

} // namespace Transcribe
