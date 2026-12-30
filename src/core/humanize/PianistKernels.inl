#include "PianistKernels.h"

#include <cstdint>

namespace Humanize::pianist {
namespace {
typedef float V __attribute__((vector_size(WIDTH * 4)));
typedef int32_t I __attribute__((vector_size(WIDTH * 4)));
typedef float VU __attribute__((vector_size(WIDTH * 4), aligned(4), may_alias));

inline V load(const float* p) { return *reinterpret_cast<const VU*>(p); }
inline void store(float* p, V v) { *reinterpret_cast<VU*>(p) = v; }
inline V all(float x) { return x - V{}; }
inline V pick(I which, V a, V b) { return V((which & I(a)) | (~which & I(b))); }

inline V exponential(V x) {
    const V low = all(-87.33f), high = all(88.37f);
    x = pick(x < low, low, x);
    x = pick(x > high, high, x);
    const V magic = all(12582912.f);
    const V shifted = x * 1.44269504088896341f + magic;
    const V n = shifted - magic;
    const V r = x - n * 0.693359375f - n * -2.12194440e-4f;
    V y = all(1.9875691500e-4f);
    y = y * r + 1.3981999507e-3f;
    y = y * r + 8.3334519073e-3f;
    y = y * r + 4.1665795894e-2f;
    y = y * r + 1.6666665459e-1f;
    y = y * r + 5.0000001201e-1f;
    y = y * r * r + r + 1.f;
    const I power = (I(shifted) - I(magic) + 127) << 23;
    return y * V(power);
}

inline V sigmoid(V x) { return 1.f / (exponential(-x) + 1.f); }
inline V tangent(V x) { return 1.f - 2.f / (exponential(x + x) + 1.f); }

void project(const float* x, int rows, const float* matrix, int columns, const float* bias, float* out) {
    for (int c = 0; c < columns; c += 4 * WIDTH) {
        V a = load(bias + c), b = load(bias + c + WIDTH), d = load(bias + c + 2 * WIDTH), e = load(bias + c + 3 * WIDTH);
        const float* m = matrix + c;
        for (int r = 0; r < rows; ++r, m += columns) {
            const V by = all(x[r]);
            a += by * load(m);
            b += by * load(m + WIDTH);
            d += by * load(m + 2 * WIDTH);
            e += by * load(m + 3 * WIDTH);
        }
        store(out + c, a);
        store(out + c + WIDTH, b);
        store(out + c + 2 * WIDTH, d);
        store(out + c + 3 * WIDTH, e);
    }
}

void step(const float* in, const float* back, float* state, int units) {
    for (int u = 0; u < units; u += WIDTH) {
        const V keep = sigmoid(load(in + u) + load(back + u));
        const V use = sigmoid(load(in + units + u) + load(back + units + u));
        const V fresh = tangent(load(in + 2 * units + u) + use * load(back + 2 * units + u));
        store(state + u, keep * load(state + u) + (1.f - keep) * fresh);
    }
}
}

const Kernels KERNELS{project, step};

}
