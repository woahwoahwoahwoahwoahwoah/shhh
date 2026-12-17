#pragma once
#include <cstdint>

// The loops nearly all of the network's time is spent in. Kernels.inl is compiled twice: for AVX2
// with FMA (KernelsAvx2.cpp) and for any 64-bit PC (KernelsPlain.cpp).
namespace at::kernels {

constexpr int kRows = 6;          // rows of A a block multiplies at once
constexpr int64_t kDepth = 256;   // how much of the shared dimension at a time

// The spectrum's turns: cos and −sin of 2π·i/(n/2) up to a half turn, and of 2π·i/n.
struct Turns { const float *cosines, *sines, *backCosines, *backSines; };

struct Kernels {
    int columns;                  // columns of B a block multiplies at once
    // C (m ≤ kRows rows, n ≤ columns, `ldc` apart) = or += a packed panel of A times one of B.
    void (*multiply)(int64_t depth, const float* a, const float* b, float* c, int64_t ldc, int m, int n, bool add);
    void (*gelu)(const float* x, float* y, int64_t n);
    void (*softmax)(float* row, int64_t n, float scale);      // of scale × row, in place
    void (*norm)(const float* x, float* y, int64_t n);        // y = 1/√x
    // Real spectra of `lanes` rows of n numbers (a power of two) at once; `out`: n/2 + 1 pairs a row.
    int lanes;
    void (*spectrum)(const float* x, int64_t n, float* out, float scale, const Turns& turns, float* room);
};
extern const Kernels plain;
extern const Kernels avx2;
bool hasAvx2();
const Kernels& current();
void useAvx2(bool on);

} // namespace at::kernels
