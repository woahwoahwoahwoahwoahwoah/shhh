#pragma once
#include <QtGlobal>
#include <array>
#include <deque>
#include <memory>
#include <vector>

namespace Audio {

class SoundTape {
public:
    static constexpr int kBlock = 1024;

    void add(const float* stereo, qint64 frames);
    void addSilence(qint64 frames);
    void fadeOut(qint64 frames);
    void forget(qint64 before);

    qint64 size() const { return m_size; }
    qint64 kept() const { return m_size - m_first; }
    void read(qint64 from, qint64 frames, float* stereo) const;
    float loudest(qint64 from, qint64 frames) const;

private:
    struct Block {
        float scale = 0;
        std::array<qint16, 2 * kBlock> x;
    };
    void close();
    std::deque<std::unique_ptr<Block>> m_blocks;
    std::vector<float> m_open;
    qint64 m_first = 0;
    qint64 m_size = 0;
};

void halve(const SoundTape& tape, qint64 from, int count, float* mono);

}
