#pragma once
#include <QString>
#include <memory>
#include <vector>

namespace Audio {

class SoundSource {
public:
    static constexpr int kRate = 44100;
    struct Trouble {
        int gaps = 0;
        int breaks = 0;
        int reopened = 0;
        double filled = 0;
        double lag = 0;
    };
    virtual ~SoundSource() = default;
    virtual bool open(QString* error) = 0;
    virtual bool read(std::vector<float>* stereo, int waitMs, QString* error) = 0;
    virtual void close() = 0;
    virtual Trouble trouble() const { return {}; }
};

std::unique_ptr<SoundSource> systemSound();

}
