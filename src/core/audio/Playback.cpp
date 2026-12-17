#include "Playback.h"

#include <QAudioOutput>
#include <QFileInfo>
#include <QMediaPlayer>
#include <QUrl>
#include <algorithm>

namespace Audio {

Playback::Playback(QObject* parent) : QObject(parent) {
    m_timer.setInterval(16);
    m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, &Playback::tick);
}

Playback::~Playback() { close(); }

void Playback::open(const QString& path) {
    close();
    m_path = path;
    if (!QFileInfo(path).isFile()) {
        QMetaObject::invokeMethod(this, [this, path] { emit failed(QStringLiteral("%1 isn't there anymore").arg(QFileInfo(path).fileName())); }, Qt::QueuedConnection);
        return;
    }
    m_player = new QMediaPlayer(this);
    m_output = new QAudioOutput(this);
    m_output->setVolume(float(m_volume));
    m_player->setAudioOutput(m_output);
    connect(m_player, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus s) {
        if ((s == QMediaPlayer::LoadedMedia || s == QMediaPlayer::BufferedMedia) && !m_ready) {
            m_ready = true;
            emit ready();
        } else if (s == QMediaPlayer::EndOfMedia) {
            m_anchor = duration();
            m_since.start();
            setPlaying(false);
            emit positionChanged(m_anchor);
        } else if (s == QMediaPlayer::InvalidMedia) {
            emit failed(QStringLiteral("The recording can't be played"));
        }
    });
    connect(m_player, &QMediaPlayer::errorOccurred, this, [this](QMediaPlayer::Error, const QString& text) {
        setPlaying(false);
        emit failed(text.isEmpty() ? QStringLiteral("The recording can't be played") : text);
    });
    connect(m_player, &QMediaPlayer::positionChanged, this, [this](qint64 ms) {
        m_anchor = ms / 1000.0;
        m_since.start();
    });
    connect(m_player, &QMediaPlayer::playbackStateChanged, this, [this](QMediaPlayer::PlaybackState st) {
        setPlaying(st == QMediaPlayer::PlayingState);
    });
    m_player->setSource(QUrl::fromLocalFile(QFileInfo(path).absoluteFilePath()));
}

void Playback::close() {
    m_timer.stop();
    if (m_player) {
        m_player->stop();
        m_player->deleteLater();
        m_output->deleteLater();
    }
    m_player = nullptr;
    m_output = nullptr;
    m_ready = false;
    m_anchor = 0;
    m_a = 0;
    m_b = -1;
    m_loop = false;
    if (m_playing) {
        m_playing = false;
        emit playingChanged(false);
    }
}

double Playback::duration() const { return m_player ? std::max<qint64>(0, m_player->duration()) / 1000.0 : 0.0; }

double Playback::position() const {
    if (!m_player) return 0;
    double p = m_anchor;
    if (m_playing && m_since.isValid()) p += std::min<qint64>(m_since.elapsed(), 250) / 1000.0;   // between reports
    const double d = duration();
    return d > 0 ? std::clamp(p, 0.0, d) : std::max(0.0, p);
}

void Playback::play() {
    if (!m_player || !m_ready) return;
    // From the section's start when outside it (or at its end).
    if (m_b > m_a && (position() < m_a - 0.001 || position() >= m_b - 0.01)) seek(m_a);
    else if (duration() > 0 && position() >= duration() - 0.01) seek(m_b > m_a ? m_a : 0);
    m_player->play();
    m_since.start();
    setPlaying(true);
}

void Playback::pause() {
    if (!m_player) return;
    m_anchor = position();
    m_player->pause();
    setPlaying(false);
}

void Playback::seek(double seconds) {
    if (!m_player) return;
    const double d = duration();
    seconds = d > 0 ? std::clamp(seconds, 0.0, d) : std::max(0.0, seconds);
    m_player->setPosition(qint64(seconds * 1000));
    m_anchor = seconds;
    m_since.start();
    emit positionChanged(seconds);
}

void Playback::setSection(double a, double b, bool loop) {
    m_a = std::max(0.0, a);
    m_b = b > a ? b : -1;
    m_loop = loop && m_b > m_a;
}

void Playback::setVolume(double v) {
    m_volume = std::clamp(v, 0.0, 1.0);
    if (m_output) m_output->setVolume(float(m_volume));
}

void Playback::setPlaying(bool on) {
    if (on) m_timer.start(); else m_timer.stop();
    if (m_playing == on) return;
    m_playing = on;
    emit playingChanged(on);
}

void Playback::tick() {
    const double p = position();
    if (m_b > m_a && p >= m_b) {
        if (m_loop) {
            seek(m_a);
            emit looped(m_a);
            return;
        }
        pause();
        m_anchor = m_b;
        emit positionChanged(m_b);
        return;
    }
    emit positionChanged(p);
}

} // namespace Audio
