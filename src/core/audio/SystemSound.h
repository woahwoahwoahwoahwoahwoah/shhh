#pragma once
#include <QString>
#include <memory>
#include <vector>

namespace Audio {

class SoundSource {
public:
    static constexpr int kRate = 44100;
    virtual ~SoundSource() = default;
    virtual bool open(QString* error) = 0;
    virtual bool read(std::vector<float>* stereo, int waitMs, QString* error) = 0;
    virtual void close() = 0;
};

std::unique_ptr<SoundSource> systemSound();

}
