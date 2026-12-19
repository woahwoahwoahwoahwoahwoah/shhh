#pragma once
#include <cstdint>

namespace at::kernels {

constexpr int kRows = 6;
constexpr int64_t kDepth = 256;

struct Turns { const float *cosines, *sines, *backCosines, *backSines; };

struct Kernels {
    int columns;
    void (*multiply)(int64_t depth, const float* a, const float* b, float* c, int64_t ldc, int m, int n, bool add);
    void (*gelu)(const float* x, float* y, int64_t n);
    void (*softmax)(float* row, int64_t n, float scale);
    void (*norm)(const float* x, float* y, int64_t n);
    int lanes;
    void (*spectrum)(const float* x, int64_t n, float* out, float scale, const Turns& turns, float* room);
};
extern const Kernels plain;
extern const Kernels avx2;
bool hasAvx2();
const Kernels& current();
void useAvx2(bool on);

}
