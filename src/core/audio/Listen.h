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
    explicit Ears(const std::atomic_bool* cancel) : m_cancel(cancel) {}
    bool load(Engine engine, QString* error);
    QString name() const { return m_name; }
    bool listen(const QString& path, Hearing* out, QString* error, const std::function<void(double heard, double total)>& progress = {});

private:
    const std::atomic_bool* m_cancel;
    std::unique_ptr<NoteModel> m_model;
    std::unique_ptr<AdvancedEngine> m_advanced;
    QString m_name;
};

QString clockText(double seconds);
QString timeLeft(double elapsedSeconds, double part);

}
