#pragma once
#include <cstdint>

namespace ShhhAudioEngine {
using Update = void (*)(const float* scores, float value, int end, int first, float* best, int* next);
Update selectUpdate();
void updateScalar(const float*, float, int, int, float*, int*);
#ifdef SHHH_AVX2
void updateAvx2(const float*, float, int, int, float*, int*);
#endif
} // namespace ShhhAudioEngine
