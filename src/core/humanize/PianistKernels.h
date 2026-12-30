#pragma once

namespace Humanize::pianist {

struct Kernels {
    void (*project)(const float* x, int rows, const float* matrix, int columns, const float* bias, float* out);
    void (*step)(const float* in, const float* back, float* state, int units);
};
extern const Kernels plain;
extern const Kernels avx2;

}
