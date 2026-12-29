#pragma once
#include "Transcription.h"

#include <QString>
#include <QVector>
#include <atomic>
#include <memory>
#include <vector>

namespace Audio {

class AdvancedEngine {
public:
    static constexpr int kRate = 44100;
    static constexpr double kWindow = 16.0, kStep = 14.0, kBeyond = 1.0;

    static bool locate(QString* shape, QString* weights, QString* why = nullptr);
    static bool available(QString* why = nullptr) { return locate(nullptr, nullptr, why); }
    static QString engineName() { return QStringLiteral("Shhh Audio Engine"); }
    static bool quick();

    explicit AdvancedEngine(const std::atomic_bool* cancel);
    ~AdvancedEngine();
    bool load(QString* error);
    void take(QVector<Note>* notes, QVector<Pedal>* pedals) const;

    bool listen(const std::vector<float>& window, int channels, double from, QString* error);
    double until() const;

    bool add(const float* samples, qint64 frames, int channels, QString* error);
    bool finish(QString* error);
    double heard() const;

private:
    struct State;
    std::unique_ptr<State> d;
    const std::atomic_bool* m_cancel;
};

}
