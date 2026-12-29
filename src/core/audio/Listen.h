#pragma once
#include "AdvancedEngine.h"
#include "NoteModel.h"
#include "Transcription.h"

#include <atomic>
#include <functional>
#include <memory>

namespace Audio {

struct Hearing {
    Activations activations;
    Waveform waveform;
    Heard advanced;
    double seconds = 0;
};

class Ears {
public:
    struct Watcher {
        std::function<bool()> wants;
        std::function<void(const Heard& advanced, const Activations& activations)> show;
    };
    explicit Ears(const std::atomic_bool* cancel) : m_cancel(cancel) {}
    void setWatcher(const Watcher& w) { m_watcher = w; }
    bool load(Engine engine, QString* error);
    QString name() const { return m_name; }
    bool listen(const QString& path, Hearing* out, QString* error, const std::function<void(double heard, double total)>& progress = {});

private:
    const std::atomic_bool* m_cancel;
    std::unique_ptr<NoteModel> m_model;
    std::unique_ptr<AdvancedEngine> m_advanced;
    QString m_name;
    Watcher m_watcher;
};

QString clockText(double seconds);
QString timeLeft(double elapsedSeconds, double part);
QString leftText(double seconds);

}
