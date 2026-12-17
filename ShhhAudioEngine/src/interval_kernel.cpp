#include "interval_kernel.h"
#if defined(SHHH_AVX2) && defined(_MSC_VER)
#include <intrin.h>
#endif

namespace ShhhAudioEngine {
void updateScalar(const float* scores, float value, int end, int first, float* best, int* next) {
    for (int j = first; j < end; ++j) {
        const float scaled = scores[j] * float(end - j);
        const float candidate = scaled + value;
        if (candidate >= best[j]) {
            best[j] = candidate;
            next[j] = end;
        }
    }
}

Update selectUpdate() {
#ifdef SHHH_AVX2
#ifdef _MSC_VER
    int info[4];
    __cpuid(info, 0);
    if (info[0] < 7)
        return updateScalar;
    __cpuid(info, 1);
    constexpr int mask = (1 << 27) | (1 << 28);
    if ((info[2] & mask) != mask || (_xgetbv(0) & 6) != 6)
        return updateScalar;
    __cpuidex(info, 7, 0);
    if ((info[1] & (1 << 5)) != 0)
        return updateAvx2;
#else
    if (__builtin_cpu_supports("avx2"))
        return updateAvx2;
#endif
#endif
    return updateScalar;
}
} // namespace ShhhAudioEngine
