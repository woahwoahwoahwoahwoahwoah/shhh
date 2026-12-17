#include "ShhhAudioEngine/Engine.h"
#define MA_NO_DEVICE_IO
#define MA_NO_ENGINE
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_IMPLEMENTATION
#include "miniaudio.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <stdexcept>

namespace ShhhAudioEngine {
Audio readAudio(const Path& path, int rate, double start, double duration) {
    if (rate <= 0 || !std::isfinite(start) || !std::isfinite(duration) || duration < 0)
        throw std::invalid_argument("Invalid audio rate or slice");
    ma_decoder decoder{};
    auto config = ma_decoder_config_init(ma_format_f32, 0, rate);
#ifdef _WIN32
    auto result = ma_decoder_init_file_w(path.c_str(), &config, &decoder);
#else
    auto result = ma_decoder_init_file(path.c_str(), &config, &decoder);
#endif
    if (result != MA_SUCCESS)
        throw std::runtime_error("Cannot decode " + path.string());
    std::unique_ptr<ma_decoder, decltype(&ma_decoder_uninit)> cleanup(&decoder, ma_decoder_uninit);
    Audio audio{rate, int(decoder.outputChannels), {}};
    const auto first = std::llround(start * rate);
    const int64_t length = duration > 0 ? std::llround(duration * rate) : INT64_MAX;
    if (first > 0 && ma_decoder_seek_to_pcm_frame(&decoder, first) != MA_SUCCESS)
        throw std::runtime_error("Cannot seek in " + path.string());
    int64_t pos = std::min<int64_t>(length, std::max<int64_t>(0, -first));
    audio.samples.resize(pos * audio.channels);
    while (pos < length) {
        auto count = std::min<int64_t>(length - pos, 16384);
        audio.samples.resize((pos + count) * audio.channels);
        ma_uint64 got = 0;
        result =
            ma_decoder_read_pcm_frames(&decoder, audio.samples.data() + pos * audio.channels, count, &got);
        if (result != MA_SUCCESS && result != MA_AT_END)
            throw std::runtime_error("Audio read failed for " + path.string());
        pos += got;
        if (got == 0 || result == MA_AT_END)
            break;
    }
    audio.samples.resize((duration > 0 ? length : pos) * audio.channels, 0);
    if (audio.samples.empty())
        throw std::runtime_error("Empty audio input " + path.string());
    return audio;
}
} // namespace ShhhAudioEngine
