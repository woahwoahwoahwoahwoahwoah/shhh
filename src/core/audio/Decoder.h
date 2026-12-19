#pragma once
#include <QString>
#include <QStringList>
#include <atomic>
#include <functional>

namespace Audio {

struct SourceInfo {
    qint64 durationMs = -1;
    qint64 samples = 0;
    bool converted = false;
    QString decoder;
};

QStringList mediaExtensions();
bool isVideoExtension(const QString& suffix);
QString mediaFilter();

using SampleSink = std::function<bool(const float* samples, qint64 count)>;
bool decode(const QString& path, const SampleSink& sink, const std::atomic_bool* cancel, SourceInfo* info, QString* error,
            const std::function<void(qint64 positionMs, qint64 durationMs)>& progress = {});

struct WideSink {
    int rate = 44100;
    std::function<bool(const float* samples, qint64 frames, int channels)> sink;
};
bool decode(const QString& path, const SampleSink& sink, const WideSink& wide, const std::atomic_bool* cancel, SourceInfo* info, QString* error,
            const std::function<void(qint64 positionMs, qint64 durationMs)>& progress = {});

}
