#pragma once
#include "Transcription.h"

#include <QString>
#include <QVector>
#include <atomic>
#include <memory>

namespace Audio {

class AdvancedEngine {
public:
    static constexpr int kRate = 44100;

    static bool locate(QString* shape, QString* weights, QString* why = nullptr);
    static bool available(QString* why = nullptr) { return locate(nullptr, nullptr, why); }
    static QString engineName() { return QStringLiteral("Shhh Audio Engine"); }
    static bool quick();

    explicit AdvancedEngine(const std::atomic_bool* cancel);
    ~AdvancedEngine();
    bool load(QString* error);
    bool add(const float* samples, qint64 frames, int channels, QString* error);
    double heard() const;
    QVector<Note> soFar() const;
    bool finish(QVector<Note>* notes, QVector<Pedal>* pedals, QString* error);

private:
    struct State;
    std::unique_ptr<State> d;
    const std::atomic_bool* m_cancel;
};

}
