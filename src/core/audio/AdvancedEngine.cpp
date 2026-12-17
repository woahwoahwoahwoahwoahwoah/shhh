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
// The engine's folder of a development checkout (shhh.exe in build\).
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

// Runs one piece of the engine's work; what went wrong comes back in plain words.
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
} // namespace

struct AdvancedEngine::State {
    at::Session session;                                    // its threads and memory, while it's used
    std::unique_ptr<ShhhAudioEngine::Transcriber> ears;
    qint64 frames = 0;
    double lookahead = 0;
    bool finished = false;
    explicit State(const std::atomic_bool* cancel) : session(cancel) {}
};

AdvancedEngine::AdvancedEngine(const std::atomic_bool* cancel) : m_cancel(cancel) {}
AdvancedEngine::~AdvancedEngine() {
    if (d) d->ears.reset();   // before the memory it's in
}

bool AdvancedEngine::locate(QString* shapePath, QString* weightsPath, QString* why) {
    const QDir beside(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("audio-reader/advanced")));
    const QString other = qEnvironmentVariable("SHHH_ADVANCED_ENGINE");   // another folder, and only that one
    auto find = [&](const QString& name) {
        if (!other.isEmpty()) return QFileInfo(QDir(other).filePath(name)).isFile() ? QDir(other).filePath(name) : QString();
        const QFileInfo fi(beside.filePath(name));
        return fi.isFile() ? fi.absoluteFilePath() : inCheckout(name);
    };
    const QString shape = find(QStringLiteral("2.0.conf")), weights = find(QStringLiteral("2.0.safetensors"));
    if (shape.isEmpty() || weights.isEmpty()) {
        if (why)
            *why = QStringLiteral("The Shhh Audio Engine's network isn't installed. It ships in the “audio-reader\\advanced” folder beside shhh.exe: "
                                  "keep that folder with shhh, or reinstall shhh from its release zip.");
        return false;
    }
    if (shapePath) *shapePath = shape;
    if (weightsPath) *weightsPath = weights;
    return true;
}

bool AdvancedEngine::quick() { return at::Session::fast(); }

bool AdvancedEngine::load(QString* error) {
    QString shape, weights;
    if (!locate(&shape, &weights, error)) return false;
    return guarded(m_cancel, error, QStringLiteral("The Shhh Audio Engine's network couldn't be read (its file may be damaged: reinstall shhh from its release zip)"), [&] {
        d = std::make_unique<State>(m_cancel);
        ShhhAudioEngine::TranscriptionOptions options;
        options.config = native(shape);
        options.weights = native(weights);
        d->ears = std::make_unique<ShhhAudioEngine::Transcriber>(options);
        d->lookahead = d->ears->lookahead();
        if (d->ears->sampleRate() != kRate) throw std::runtime_error("made for another sample rate");
    });
}

bool AdvancedEngine::add(const float* samples, qint64 frames, int channels, QString* error) {
    if (!d || !d->ears || d->finished) { *error = QStringLiteral("The Shhh Audio Engine isn't ready"); return false; }
    return guarded(m_cancel, error, QStringLiteral("The Shhh Audio Engine stopped"), [&] {
        d->ears->add(samples, frames, channels);
        d->frames += frames;
    });
}

double AdvancedEngine::heard() const {
    if (!d) return 0;
    const double all = double(d->frames) / kRate;
    return d->finished ? all : std::max(0.0, all - d->lookahead);
}

bool AdvancedEngine::finish(QVector<Note>* notes, QVector<Pedal>* pedals, QString* error) {
    if (!d || !d->ears || d->finished) { *error = QStringLiteral("The Shhh Audio Engine isn't ready"); return false; }
    ShhhAudioEngine::Notes heard;
    if (!guarded(m_cancel, error, QStringLiteral("The Shhh Audio Engine stopped"), [&] { heard = d->ears->finish(); })) return false;
    d->finished = true;
    const double end = double(d->frames) / kRate;
    notes->clear();
    if (pedals) pedals->clear();
    for (const auto& n : heard) {
        const double from = std::clamp(n.start, 0.0, end), to = std::clamp(n.end, 0.0, end);
        if (n.pitch < 0) {
            if (pedals && to > from) *pedals << Pedal{-n.pitch, from, to};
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
    return true;
}

} // namespace Audio
