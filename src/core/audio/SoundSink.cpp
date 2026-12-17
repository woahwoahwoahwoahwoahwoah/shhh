#include "SoundSink.h"

#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace Audio {

SoundSink::SoundSink(const QString& path, const SoundFormat& format, double threshold)
    : m_file(path), m_format(format), m_threshold(threshold) {}

bool SoundSink::open() {
    if (!m_file.open(QIODevice::ReadWrite | QIODevice::Truncate)) { m_error = m_file.errorString(); return false; }
    return header();
}

bool SoundSink::header() {
    const quint32 bytes = quint32(std::min<qint64>(m_frames * 2, 0xFFFFFFFFll - 44));
    QByteArray h(44, '\0');
    char* p = h.data();
    std::memcpy(p, "RIFF", 4);
    qToLittleEndian<quint32>(bytes + 36, p + 4);
    std::memcpy(p + 8, "WAVEfmt ", 8);
    qToLittleEndian<quint32>(16, p + 16);
    qToLittleEndian<quint16>(1, p + 20);                       // PCM
    qToLittleEndian<quint16>(1, p + 22);                       // one channel
    qToLittleEndian<quint32>(quint32(m_format.rate), p + 24);
    qToLittleEndian<quint32>(quint32(m_format.rate * 2), p + 28);
    qToLittleEndian<quint16>(2, p + 32);
    qToLittleEndian<quint16>(16, p + 34);
    std::memcpy(p + 36, "data", 4);
    qToLittleEndian<quint32>(bytes, p + 40);
    if (!m_file.seek(0) || m_file.write(h) != h.size()) { m_error = m_file.errorString(); return false; }
    return m_file.seek(44 + m_frames * 2);
}

bool SoundSink::add(const void* data, qint64 frames) {
    if (frames <= 0 || !m_error.isEmpty()) return false;
    QByteArray out(qsizetype(frames * 2), '\0');
    qint64 lastLoud = -1;
    if (data) {
        auto* to = reinterpret_cast<qint16*>(out.data());
        const auto* in = static_cast<const uchar*>(data);
        const int step = m_format.bytes;
        for (qint64 f = 0; f < frames; ++f) {
            double sum = 0;
            for (int c = 0; c < m_format.channels; ++c, in += step) {
                if (m_format.real) { float v; std::memcpy(&v, in, 4); sum += std::isfinite(v) ? v : 0.0f; }
                else if (step == 2) sum += qFromLittleEndian<qint16>(in) / 32768.0;
                else if (step == 3) sum += (qint32(quint32(in[0]) << 8 | quint32(in[1]) << 16 | quint32(in[2]) << 24)) / 2147483648.0;
                else sum += qFromLittleEndian<qint32>(in) / 2147483648.0;
            }
            const double v = sum / m_format.channels, a = std::abs(v);
            if (a > m_peak) m_peak = a;
            if (a >= m_threshold) lastLoud = f;
            to[f] = qToLittleEndian(qint16(std::lround(std::clamp(v, -1.0, 1.0) * 32767.0)));
        }
    }
    if (!m_started) {
        if (lastLoud < 0) {   // still waiting: only the last moment is kept
            m_before += out;
            const qsizetype most = qsizetype(m_format.rate * kBefore) * 2;
            if (m_before.size() > most) m_before = m_before.right(most);
            return false;
        }
        m_started = true;
        if (m_file.write(m_before) != m_before.size()) { m_error = m_file.errorString(); return false; }
        m_frames += m_before.size() / 2;
        m_before.clear();
    }
    if (m_file.write(out) != out.size()) { m_error = m_file.errorString(); return false; }
    if (lastLoud >= 0) m_lastLoud = m_frames + lastLoud + 1;
    m_frames += frames;
    return lastLoud >= 0;
}

void SoundSink::startOver() {
    m_started = false;
    m_frames = m_lastLoud = 0;
    m_peak = 0;
    m_before.clear();
    if (!m_file.resize(0) || !header()) m_error = m_file.errorString();
}

bool SoundSink::close() {
    if (!m_file.isOpen()) return false;
    if (m_error.isEmpty()) {
        m_frames = std::min(m_frames, m_lastLoud + qint64(m_format.rate * kAfter));
        if (!m_file.resize(44 + m_frames * 2) || !header()) m_error = m_file.errorString();
    }
    m_file.close();
    return m_error.isEmpty();
}

} // namespace Audio
