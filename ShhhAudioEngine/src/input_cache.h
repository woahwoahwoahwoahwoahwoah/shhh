#pragma once
#include "ShhhAudioEngine/Engine.h"
#include <ATen/ATen.h>
#include <algorithm>

namespace ShhhAudioEngine {
// Reuse one padded segment on the compute device. Keep the long recording
// on the host, using Q15 only when every sample round-trips exactly.
class InputCache {
    Audio audio;
    at::Tensor source, segment;
    bool packed = false;

    bool pack() {
        const int64_t count = source.numel();
        constexpr int64_t chunk = 65536;
        at::Tensor codes;
        auto samples = source.view({-1});
        for (int64_t first = 0; first < count; first += chunk) {
            auto part = samples.narrow(0, first, std::min(chunk, count - first));
            auto scaled = part * 32768.f;
            // Check range before conversion, including NaN and infinite values.
            if (!(scaled.ge(-32768).logical_and_(scaled.le(32767))).all().item<bool>())
                return false;
            auto quantized = scaled.to(at::kShort);
            if (!quantized.to(at::kFloat).equal(scaled))
                return false;
            if (!codes.defined())
                codes = at::empty({count}, at::kShort);
            codes.narrow(0, first, part.numel()).copy_(quantized);
        }
        source = codes.view_as(source);
        std::vector<float>().swap(audio.samples);
        return true;
    }

  public:
    InputCache(Audio&& input, int64_t width, at::Device device) : audio(std::move(input)) {
        source = at::from_blob(audio.samples.data(), {audio.frames(), audio.channels}, at::kFloat);
        packed = pack();
        segment = at::empty({audio.channels, width}, at::TensorOptions().dtype(at::kFloat).device(device));
    }
    bool quantized() const { return packed; }
    at::Tensor get(int64_t start) {
        auto first = std::max<int64_t>(0, start);
        auto end = std::min<int64_t>(source.size(0), start + segment.size(1));
        if (end - first != segment.size(1))
            segment.zero_();
        if (first < end) {
            auto target = segment.narrow(1, first - start, end - first);
            target.copy_(source.narrow(0, first, end - first).t());
            if (packed)
                target.mul_(1.f / 32768);
        }
        return segment;
    }
};
} // namespace ShhhAudioEngine
