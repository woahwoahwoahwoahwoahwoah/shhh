#pragma once
#include <QString>
#include <QVector>

namespace Audio {

class NoteModel {
public:
    static constexpr int kWindow = 43844;
    static constexpr int kFrames = 172;
    static constexpr int kEdge = 15;
    static constexpr int kUsable = kFrames - 2 * kEdge;
    static constexpr int kStep = kUsable * 256;
    static constexpr int kLead = kEdge * 256;

    NoteModel();
    ~NoteModel();
    NoteModel(const NoteModel&) = delete;
    NoteModel& operator=(const NoteModel&) = delete;

    static bool locate(QString* runtime, QString* model, QString* why = nullptr);
    static bool available(QString* why = nullptr) { return locate(nullptr, nullptr, why); }
    static QString engineName();

    bool load(QString* error);
    bool loaded() const { return m_session != nullptr; }
    static float raise(float loudest) { return loudest > 0 && loudest < 0.1f ? 0.25f / loudest : 1.f; }
    bool run(const float* windows, int count, float* note, float* onset, QString* error);
    static bool missingVcRuntime();

private:
    struct Api;
    Api* m_api = nullptr;
    void* m_env = nullptr;
    void* m_session = nullptr;
    void* m_memory = nullptr;
    void release();
};

}
