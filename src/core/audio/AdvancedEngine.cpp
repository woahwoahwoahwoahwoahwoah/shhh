#include "core/Paths.h"
#include "AdvancedEngine.h"

#include <ATen/ATen.h>
#include <ShhhAudioEngine/Engine.h>

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <algorithm>
#include <cmath>
#include <new>
#include <stdexcept>

namespace Audio {

namespace {
QString inCheckout(const QString& name) {
    QDir dir(QCoreApplication::applicationDirPath());
    for (int up = 0; up < 4; ++up) {
        const QFileInfo fi(dir.filePath(QStringLiteral("ShhhAudioEngine/pretrained/") + name));
        if (fi.isFile()) return fi.absoluteFilePath();
        if (!dir.cdUp()) break;
    }
    return {};
}

ShhhAudioEngine::Path native(const QString& path) { return ShhhAudioEngine::Path(QDir::toNativeSeparators(path).toStdWString()); }

template <typename Work> bool guarded(const std::atomic_bool* cancel, QString* error, const QString& doing, Work&& work) {
    error->clear();
    try {
        work();
        return true;
    } catch (const at::Interrupted&) {
        return false;
    } catch (const std::bad_alloc&) {
        *error = QStringLiteral("There isn't enough free memory for the Shhh Audio Engine (it needs about 1 GB). Close other programs and try again, or use the Legacy Audio Engine.");
    } catch (const std::exception& e) {
        *error = QStringLiteral("%1: %2").arg(doing, QString::fromUtf8(e.what()));
    }
    if (cancel && *cancel) error->clear();
    return false;
}
}

struct AdvancedEngine::State {
    at::Session session;
    std::unique_ptr<ShhhAudioEngine::Listener> ears;
    std::vector<float> sound;
    int channels = 0;
    qint64 first = 0, frames = 0, done = 0;
    explicit State(const std::atomic_bool* cancel) : session(cancel) {}

    std::vector<float> windowUntil(qint64 to) const {
        const qint64 width = ears->window(), from = to - width, a = std::max(from, first), b = std::min(to, frames);
        std::vector<float> window(size_t(width * channels), 0.f);
        if (a < b) std::copy(sound.begin() + (a - first) * channels, sound.begin() + (b - first) * channels, window.begin() + (a - from) * channels);
        return window;
    }
    void forget(qint64 before) {
        if (before <= first) return;
        sound.erase(sound.begin(), sound.begin() + (before - first) * channels);
        first = before;
    }
};

AdvancedEngine::AdvancedEngine(const std::atomic_bool* cancel) : m_cancel(cancel) {}
AdvancedEngine::~AdvancedEngine() {
    if (d) d->ears.reset();
}

bool AdvancedEngine::locate(QString* shapePath, QString* weightsPath, QString* why) {
    const QDir beside(Paths::shipped(QStringLiteral("audio-reader/advanced")));
    const QString other = qEnvironmentVariable("SHHH_ADVANCED_ENGINE");
    auto find = [&](const QString& name) {
        if (!other.isEmpty()) return QFileInfo(QDir(other).filePath(name)).isFile() ? QDir(other).filePath(name) : QString();
        const QFileInfo fi(beside.filePath(name));
        return fi.isFile() ? fi.absoluteFilePath() : inCheckout(name);
    };
    const QString shape = find(QStringLiteral("2.0.conf")), weights = find(QStringLiteral("2.0.safetensors"));
    if (shape.isEmpty() || weights.isEmpty()) {
        if (why)
            *why = QStringLiteral("The Shhh Audio Engine's network isn't installed. It ships in the “app\\audio-reader\\advanced” folder beside shhh.exe: "
                                  "keep that folder with shhh, or reinstall shhh from its release zip.");
        return false;
    }
    if (shapePath) *shapePath = shape;
    if (weightsPath) *weightsPath = weights;
    return true;
}

bool AdvancedEngine::quick() { return at::Session::fast(); }

bool AdvancedEngine::load(QString* error) {
    constexpr float kHunch = 0.08f;
    QString shape, weights;
    if (!locate(&shape, &weights, error)) return false;
    return guarded(m_cancel, error, QStringLiteral("The Shhh Audio Engine's network couldn't be read (its file may be damaged: reinstall shhh from its release zip)"), [&] {
        d = std::make_unique<State>(m_cancel);
        ShhhAudioEngine::TranscriptionOptions options;
        options.config = native(shape);
        options.weights = native(weights);
        d->ears = std::make_unique<ShhhAudioEngine::Listener>(options, kHunch);
        if (d->ears->sampleRate() != kRate || d->ears->window() != qint64(kWindow * kRate)) throw std::runtime_error("made for another sample rate");
    });
}

bool AdvancedEngine::listen(const std::vector<float>& window, int channels, double from, QString* error) {
    if (!d || !d->ears || channels < 1 || qint64(window.size()) != channels * d->ears->window()) { *error = QStringLiteral("The Shhh Audio Engine isn't ready"); return false; }
    return guarded(m_cancel, error, QStringLiteral("The Shhh Audio Engine stopped"), [&] { d->ears->listen(window.data(), channels, from); });
}

double AdvancedEngine::until() const { return d && d->ears ? d->ears->until() : 0; }

double AdvancedEngine::heard() const { return d ? double(std::min(d->done, d->frames)) / kRate : 0; }

bool AdvancedEngine::add(const float* samples, qint64 frames, int channels, QString* error) {
    if (!d || !d->ears || channels < 1 || (d->channels && d->channels != channels)) { *error = QStringLiteral("The Shhh Audio Engine isn't ready"); return false; }
    d->channels = channels;
    d->sound.insert(d->sound.end(), samples, samples + frames * channels);
    d->frames += frames;
    for (const qint64 step = qint64(kStep * kRate); d->frames >= d->done + step;) {
        const qint64 to = d->done + step;
        if (!listen(d->windowUntil(to), channels, double(to - d->ears->window()) / kRate, error)) return false;
        d->done = to;
        d->forget(to - d->ears->window());
    }
    return true;
}

bool AdvancedEngine::finish(QString* error) {
    if (!d || !d->ears || !d->frames) { *error = QStringLiteral("The Shhh Audio Engine isn't ready"); return false; }
    for (const qint64 end = d->frames + qint64(kBeyond * kRate); d->done < end;) {
        const qint64 to = std::min(d->done + qint64(kStep * kRate), end);
        if (!listen(d->windowUntil(to), d->channels, double(to - d->ears->window()) / kRate, error)) return false;
        d->done = to;
    }
    return true;
}

void AdvancedEngine::take(QVector<Note>* notes, QVector<Pedal>* pedals) const {
    constexpr float kPedalSure = 0.4f;
    notes->clear();
    if (pedals) pedals->clear();
    if (!d || !d->ears) return;
    const double end = d->frames ? heard() : std::max(0.0, until());
    for (const auto& n : d->ears->notes()) {
        const double from = std::clamp(n.start, 0.0, end), to = std::clamp(n.end, 0.0, end);
        if (n.pitch < 0) {
            if (pedals && n.attack >= kPedalSure && to > from) *pedals << Pedal{-n.pitch, from, to};
            continue;
        }
        if (n.pitch < kLowestMidi || n.pitch > kHighestMidi || from >= end) continue;
        Note x;
        x.midi = n.pitch;
        x.start = from;
        x.end = std::max(to, from + 0.01);
        x.velocity = std::clamp(n.velocity, 1, 127);
        x.attack = std::clamp(double(n.attack), 0.0, 1.0);
        x.strength = std::clamp(double(n.presence), 0.0, 1.0);
        *notes << x;
    }
    std::stable_sort(notes->begin(), notes->end(), [](const Note& a, const Note& b) { return a.start != b.start ? a.start < b.start : a.midi < b.midi; });
    for (int i = 0; i < notes->size(); ++i) (*notes)[i].id = i + 1;
}

}
