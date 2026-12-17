// See Kernels.h. WIDTH: the floats a vector register holds; KERNELS: the table's name.
// Nothing from the standard library's templates here: a copy compiled for AVX2 must never be the one
// the rest of shhh ends up calling.
#include "Kernels.h"

namespace at::kernels {
namespace {
typedef float V __attribute__((vector_size(WIDTH * 4)));
typedef int32_t I __attribute__((vector_size(WIDTH * 4)));
typedef float VU __attribute__((vector_size(WIDTH * 4), aligned(4), may_alias));

inline V load(const float* p) { return *reinterpret_cast<const VU*>(p); }
inline void store(float* p, V v) { *reinterpret_cast<VU*>(p) = v; }
inline V all(float x) { return x - V{}; }
inline V pick(I which, V a, V b) { return V((which & I(a)) | (~which & I(b))); }

constexpr int kColumns = 2 * WIDTH;

void multiply(int64_t depth, const float* a, const float* b, float* c, int64_t ldc, int m, int n, bool add) {
    V c00{}, c01{}, c10{}, c11{}, c20{}, c21{}, c30{}, c31{}, c40{}, c41{}, c50{}, c51{};
    for (int64_t i = 0; i < depth; ++i) {
        const V b0 = load(b), b1 = load(b + WIDTH);
        V x = all(a[0]);
        c00 += x * b0; c01 += x * b1;
        x = all(a[1]);
        c10 += x * b0; c11 += x * b1;
        x = all(a[2]);
        c20 += x * b0; c21 += x * b1;
        x = all(a[3]);
        c30 += x * b0; c31 += x * b1;
        x = all(a[4]);
        c40 += x * b0; c41 += x * b1;
        x = all(a[5]);
        c50 += x * b0; c51 += x * b1;
        a += kRows;
        b += kColumns;
    }
    if (m == kRows && n == kColumns) {
        auto put = [&](int row, V x, V y) {
            float* to = c + row * ldc;
            if (add) { x += load(to); y += load(to + WIDTH); }
            store(to, x);
            store(to + WIDTH, y);
        };
        put(0, c00, c01); put(1, c10, c11); put(2, c20, c21); put(3, c30, c31); put(4, c40, c41); put(5, c50, c51);
        return;
    }
    float all6[kRows][kColumns];
    const V rows[kRows][2] = {{c00, c01}, {c10, c11}, {c20, c21}, {c30, c31}, {c40, c41}, {c50, c51}};
    for (int r = 0; r < m; ++r) {
        store(all6[r], rows[r][0]);
        store(all6[r] + WIDTH, rows[r][1]);
        float* to = c + r * ldc;
        if (add) for (int j = 0; j < n; ++j) to[j] += all6[r][j];
        else for (int j = 0; j < n; ++j) to[j] = all6[r][j];
    }
}

// eˣ: 2ⁿ × a polynomial over ±ln2/2 (about one unit in the last place).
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

// x · Φ(x), Φ through the error function's approximation 7.1.26 of Abramowitz and Stegun — the one
// LibTorch uses, so the network hears what it was trained with.
inline V gelued(V x) {
    const V z = x * 0.70710678118654752440f;
    const I sign = I(z) & int32_t(0x80000000);
    const V size = V(I(z) & 0x7FFFFFFF);
    const V t = 1.f / (size * 0.3275911f + 1.f);
    V r = all(1.061405429f);
    r = r * t - 1.453152027f;
    r = r * t + 1.421413741f;
    r = r * t - 0.284496736f;
    r = r * t + 0.254829592f;
    const V erf = V(I(1.f - r * t * exponential(-(z * z))) ^ sign);
    return x * 0.5f * (erf + 1.f);
}

void gelu(const float* x, float* y, int64_t n) {
    int64_t i = 0;
    for (; i + WIDTH <= n; i += WIDTH) store(y + i, gelued(load(x + i)));
    if (i < n) {
        float part[WIDTH] = {};
        for (int64_t j = i; j < n; ++j) part[j - i] = x[j];
        store(part, gelued(load(part)));
        for (int64_t j = i; j < n; ++j) y[j] = part[j - i];
    }
}

void softmax(float* row, int64_t n, float scale) {
    float top = row[0];
    int64_t i = 0;
    if (n >= WIDTH) {
        V m = load(row);
        for (i = WIDTH; i + WIDTH <= n; i += WIDTH) { const V v = load(row + i); m = pick(v > m, v, m); }
        for (int j = 0; j < WIDTH; ++j) if (m[j] > top) top = m[j];
    }
    for (; i < n; ++i) if (row[i] > top) top = row[i];
    V sums{};
    float sum = 0;
    for (i = 0; i + WIDTH <= n; i += WIDTH) {
        const V v = exponential((load(row + i) - top) * scale);
        sums += v;
        store(row + i, v);
    }
    if (i < n) {
        float part[WIDTH];
        for (int j = 0; j < WIDTH; ++j) part[j] = i + j < n ? (row[i + j] - top) * scale : -1000.f;
        store(part, exponential(load(part)));
        for (int64_t j = i; j < n; ++j) { row[j] = part[j - i]; sum += row[j]; }
    }
    for (int j = 0; j < WIDTH; ++j) sum += sums[j];
    const float by = 1.f / sum;
    for (i = 0; i + WIDTH <= n; i += WIDTH) store(row + i, load(row + i) * by);
    for (; i < n; ++i) row[i] *= by;
}

void norm(const float* x, float* y, int64_t n) {
    for (int64_t i = 0; i < n; ++i) y[i] = 1.f / __builtin_sqrtf(x[i]);
}

// WIDTH rows side by side, one a lane. A complex transform of half the length (Stockham's, which
// needs no reordering), then split into the real one. `room`: 2n × WIDTH floats, aligned.
void spectrum(const float* x, int64_t n, float* out, float scale, const Turns& turns, float* room) {
    const int64_t half = n / 2;
    V *ar = reinterpret_cast<V*>(room), *ai = ar + half, *br = ai + half, *bi = br + half;
    for (int64_t i = 0; i < half; ++i) {
        V re, im;
        for (int lane = 0; lane < WIDTH; ++lane) { re[lane] = x[lane * n + 2 * i]; im[lane] = x[lane * n + 2 * i + 1]; }
        ar[i] = re;
        ai[i] = im;
    }
    for (int64_t l = half / 2, m = 1; l >= 1; l /= 2, m *= 2) {
        for (int64_t j = 0; j < l; ++j) {
            const V wr = all(turns.cosines[j * m]), wi = all(turns.sines[j * m]);
            const V *pr = ar + j * m, *pi = ai + j * m, *qr = pr + l * m, *qi = pi + l * m;
            V *rr = br + 2 * j * m, *ri = bi + 2 * j * m, *sr = rr + m, *si = ri + m;
            for (int64_t k = 0; k < m; ++k) {
                const V dr = pr[k] - qr[k], di = pi[k] - qi[k];
                rr[k] = pr[k] + qr[k];
                ri[k] = pi[k] + qi[k];
                sr[k] = wr * dr - wi * di;
                si[k] = wr * di + wi * dr;
            }
        }
        V* t = ar; ar = br; br = t;
        t = ai; ai = bi; bi = t;
    }
    for (int64_t i = 0; i <= half; ++i) {
        const int64_t a = i % half, b = (half - i) % half;
        const V er = ar[a] + ar[b], ei = ai[a] - ai[b], fr = ai[a] + ai[b], fi = ar[b] - ar[a];
        const V c = all(turns.backCosines[i]), s = all(turns.backSines[i]), by = all(0.5f * scale);
        const V re = by * (er + c * fr - s * fi), im = by * (ei + c * fi + s * fr);
        for (int lane = 0; lane < WIDTH; ++lane) {
            float* to = out + lane * (n + 2) + 2 * i;
            to[0] = re[lane];
            to[1] = im[lane];
        }
    }
}
} // namespace

const Kernels KERNELS{kColumns, multiply, gelu, softmax, norm, WIDTH, spectrum};

} // namespace at::kernels
