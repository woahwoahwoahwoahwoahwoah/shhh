#include "interval_kernel.h"
#include <immintrin.h>

namespace ShhhAudioEngine {
// Each lane represents a different possible start frame at a fixed end.
// Keep multiply and add separate, matching the FP32 tensor reference.
void updateAvx2(const float* scores, float value, int end, int first, float* best, int* next) {
    auto lengths = _mm256_sub_ps(_mm256_set1_ps(float(end - first)), _mm256_setr_ps(0, 1, 2, 3, 4, 5, 6, 7));
    const auto target = _mm256_set1_epi32(end);
    int j = first;
    for (; j + 8 <= end; j += 8) {
        auto candidate = _mm256_mul_ps(_mm256_loadu_ps(scores + j), lengths);
        candidate = _mm256_add_ps(candidate, _mm256_set1_ps(value));
        auto current = _mm256_loadu_ps(best + j);
        auto replace = _mm256_cmp_ps(candidate, current, _CMP_GE_OQ);
        _mm256_storeu_ps(best + j, _mm256_blendv_ps(current, candidate, replace));
        auto previous = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(next + j));
        auto selected = _mm256_blendv_epi8(previous, target, _mm256_castps_si256(replace));
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(next + j), selected);
        lengths = _mm256_sub_ps(lengths, _mm256_set1_ps(8));
    }
    updateScalar(scores, value, end, j, best, next);
}
} // namespace ShhhAudioEngine
