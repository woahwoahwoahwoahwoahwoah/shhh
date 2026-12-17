#pragma once
#include <ATen/core/Tensor.h>
#include <utility>
#include <vector>

namespace ShhhAudioEngine {
using Interval = std::pair<int64_t, int64_t>;
using Paths = std::vector<std::vector<Interval>>;
class SemiCRF {
  public:
    // Scores indexed by [end, begin, track], skip scores by [begin, track].
    SemiCRF(at::Tensor scores, at::Tensor skips);
    Paths decode(const std::vector<int64_t>& forced = {}, bool forward = false) const;
    at::Tensor logPartition() const;
    at::Tensor pathScore(const Paths&) const;
    at::Tensor logProbability(const Paths& paths) const { return pathScore(paths).sub(logPartition()); }

  private:
    at::Tensor scores_, skips_;
};
void crfExample();
} // namespace ShhhAudioEngine
