// The network's layers: everything here comes down to multiplying matrices in small packed panels.
#include "Internal.h"

#include <cmath>
#include <cstring>

namespace at {

using kernels::kDepth;
using kernels::kRows;

namespace {
constexpr int64_t kBlock = 96;      // rows of A multiplied together

// Panels of B as the kernels read them: `columns` wide, kDepth of the shared dimension at a time.
struct Packed {
    int64_t depth = 0, n = 0, wide = 0;      // `wide`: n rounded up to whole panels
    const float* data = nullptr;
    const float* block(int64_t from) const { return data + from * wide; }
};
int64_t wideOf(int64_t n) { const int nr = kernels::current().columns; return (n + nr - 1) / nr * nr; }
size_t packedSize(int64_t depth, int64_t n) { return size_t(depth * wideOf(n)); }
void packPanels(float* to, int64_t depth, int64_t n, const float* b, int64_t rs, int64_t cs, int64_t firstPanel, int64_t lastPanel) {
    const int nr = kernels::current().columns;
    const int64_t wide = wideOf(n);
    for (int64_t from = 0; from < depth; from += kDepth) {
        const int64_t k = std::min(kDepth, depth - from);
        for (int64_t p = firstPanel; p < lastPanel; ++p) {
            float* q = to + from * wide + p * nr * k;
            const float* src = b + from * rs + p * nr * cs;
            const int64_t have = std::min<int64_t>(nr, n - p * nr);
            for (int64_t i = 0; i < k; ++i, q += nr, src += rs) {
                if (cs == 1 && have == nr) std::memcpy(q, src, size_t(nr) * sizeof(float));
                else {
                    for (int64_t j = 0; j < have; ++j) q[j] = src[j * cs];
                    for (int64_t j = have; j < nr; ++j) q[j] = 0;
                }
            }
        }
    }
}
Packed pack(float* to, int64_t depth, int64_t n, const float* b, int64_t rs, int64_t cs) {
    packPanels(to, depth, n, b, rs, cs, 0, wideOf(n) / kernels::current().columns);
    return {depth, n, wideOf(n), to};
}
void packRows(float* to, int64_t m, int64_t k, const float* a, int64_t rs, int64_t cs) {      // panels of kRows rows
    for (int64_t i = 0; i < m; i += kRows) {
        const int64_t have = std::min<int64_t>(kRows, m - i);
        const float* src = a + i * rs;
        for (int64_t d = 0; d < k; ++d, to += kRows, src += cs) {
            for (int64_t r = 0; r < have; ++r) to[r] = src[r * rs];
            for (int64_t r = have; r < kRows; ++r) to[r] = 0;
        }
    }
}

// C (m × B's columns, rows `ldc` apart) = A × B, for up to kBlock rows.
void multiplyRows(const Packed& b, int64_t m, const float* a, int64_t rs, int64_t cs, float* c, int64_t ldc) {
    const auto& k = kernels::current();
    float* room = scratch(0, size_t(kBlock * kDepth));
    for (int64_t from = 0; from < b.depth; from += kDepth) {
        const int64_t depth = std::min(kDepth, b.depth - from);
        packRows(room, m, depth, a + from * cs, rs, cs);
        const float* panels = b.block(from);
        for (int64_t j = 0; j < b.n; j += k.columns)
            for (int64_t i = 0; i < m; i += kRows)
                k.multiply(depth, room + i * depth, panels + j * depth, c + i * ldc + j, ldc, int(std::min<int64_t>(kRows, m - i)),
                           int(std::min<int64_t>(k.columns, b.n - j)), from > 0);
    }
}

Shape withoutLast(const Shape& s, int64_t count) { return std::vector<int64_t>(s.begin(), s.end() - std::min<int64_t>(count, int64_t(s.size()))); }

// x (…, rows, in) × B (in × out, packed), `bias` added: over the cores, without copying x first.
Tensor rowsTimes(const Tensor& x, const Packed& b, const float* bias) {
    Shape sizes = x.sizes();
    sizes.vec().back() = b.n;
    const Tensor out = empty(sizes);
    float* o = out.data_ptr<float>();
    const float* a = x.data_ptr<float>();
    // The leading dimensions as a list of places, the last two as rows; all of it as rows where it lies so.
    const int64_t d = x.dim();
    int64_t rows = d >= 2 ? x.size(-2) : 1;
    const int64_t rs = d >= 2 ? x.strides()[size_t(d - 2)] : 0, cs = x.strides()[size_t(d - 1)];
    const Shape lead = withoutLast(x.sizes(), 2), leadStrides = withoutLast(x.strides(), 2);
    const Walk<1> walk(lead, {&leadStrides});
    std::vector<int64_t> places;
    if (walk.outer == 1 && (walk.inner == 1 || walk.innerStride[0] == rows * rs)) { places = {0}; rows *= walk.inner; }
    else walk.range(0, walk.outer, [&](const auto& off, int64_t n, const auto& s) { for (int64_t i = 0; i < n; ++i) places.push_back(off[0] + i * s[0]); });
    const int64_t blocks = (rows + kBlock - 1) / kBlock;
    parallel(int64_t(places.size()) * blocks, [&](int64_t task) {
        const int64_t part = task / blocks, from = task % blocks * kBlock, m = std::min(kBlock, rows - from);
        float* to = o + (part * rows + from) * b.n;
        multiplyRows(b, m, a + places[size_t(part)] + from * rs, rs, cs, to, b.n);
        if (!bias) return;
        for (int64_t i = 0; i < m; ++i) {
            float* row = to + i * b.n;
            for (int64_t j = 0; j < b.n; ++j) row[j] += bias[j];
        }
    });
    return out;
}
} // namespace

Tensor linear(const Tensor& x, const Tensor& weight, const Tensor& bias) {
    needFloat(x);
    const int64_t in = weight.size(1), out = weight.size(0);
    if (x.size(-1) != in) failed("The layer expects another size");
    const Storage room(packedSize(in, out) * sizeof(float));
    const Packed b = pack(static_cast<float*>(room.data), in, out, weight.data_ptr<float>(), weight.strides()[1], weight.strides()[0]);
    const Tensor add = bias.contiguous();
    return rowsTimes(x, b, add.data_ptr<float>());
}

Tensor matmul(const Tensor& a, const Tensor& b) {
    needFloat(a);
    needFloat(b);
    if (b.dim() == 1) return matmul(a, b.unsqueeze(1)).squeeze(-1);
    if (a.size(-1) != b.size(-2)) failed("These shapes don't go together");
    const int64_t depth = b.size(-2), n = b.size(-1);
    const int64_t brs = b.strides()[size_t(b.dim() - 2)], bcs = b.strides()[size_t(b.dim() - 1)];
    const Storage room(packedSize(depth, n) * sizeof(float));
    float* packed = static_cast<float*>(room.data);
    if (b.dim() == 2) return rowsTimes(a, pack(packed, depth, n, b.data_ptr<float>(), brs, bcs), nullptr);
    // One matrix at a time.
    const Shape lead = broadcastShape(withoutLast(a.sizes(), 2), withoutLast(b.sizes(), 2));
    const auto shaped = [&](int64_t rows, int64_t columns) {
        std::vector<int64_t> s = lead.vec();
        s.push_back(rows);
        s.push_back(columns);
        return Shape(s);
    };
    const Tensor x = a.expand(shaped(a.size(-2), depth)), y = b.expand(shaped(depth, n)), out = empty(shaped(a.size(-2), n));
    const Shape xs = withoutLast(x.strides(), 2), ys = withoutLast(y.strides(), 2), os = withoutLast(out.strides(), 2);
    const int64_t rows = x.size(-2), rs = x.strides()[size_t(x.dim() - 2)], cs = x.strides()[size_t(x.dim() - 1)];
    const Walk<3> walk(lead, {&xs, &ys, &os});
    walk.range(0, walk.outer, [&](const auto& off, int64_t count, const auto& s) {
        for (int64_t i = 0; i < count; ++i) {
            const Packed p = pack(packed, depth, n, y.data_ptr<float>() + off[1] + i * s[1], brs, bcs);
            const float* from = x.data_ptr<float>() + off[0] + i * s[0];
            float* to = out.data_ptr<float>() + off[2] + i * s[2];
            parallel((rows + kBlock - 1) / kBlock, [&](int64_t t) {
                multiplyRows(p, std::min(kBlock, rows - t * kBlock), from + t * kBlock * rs, rs, cs, to + t * kBlock * n, n);
            });
        }
    });
    return out;
}

Tensor& bmm_out(Tensor& out, const Tensor& a, const Tensor& b) {
    if (a.dim() != 3 || b.dim() != 3 || out.dim() != 3 || a.size(0) != b.size(0) || a.size(2) != b.size(1) || out.size(0) != a.size(0)
        || out.size(1) != a.size(1) || out.size(2) != b.size(2) || !out.is_contiguous())
        failed("These shapes don't go together");
    const int64_t count = a.size(0), rows = a.size(1), depth = b.size(1), n = b.size(2);
    const size_t each = packedSize(depth, n);
    const Storage room(each * size_t(count) * sizeof(float));
    float* packed = static_cast<float*>(room.data);
    const int64_t panels = wideOf(n) / kernels::current().columns, strips = (panels + 7) / 8;
    parallel(count * strips, [&](int64_t t) {
        const int64_t i = t / strips, p = t % strips * 8;
        packPanels(packed + each * size_t(i), depth, n, b.data_ptr<float>() + i * b.strides()[0], b.strides()[1], b.strides()[2], p, std::min(panels, p + 8));
    });
    const int64_t blocks = (rows + kBlock - 1) / kBlock;
    parallel(count * blocks, [&](int64_t t) {
        const int64_t i = t / blocks, from = t % blocks * kBlock;
        multiplyRows({depth, n, wideOf(n), packed + each * size_t(i)}, std::min(kBlock, rows - from), a.data_ptr<float>() + i * a.strides()[0] + from * a.strides()[1],
                     a.strides()[1], a.strides()[2], out.data_ptr<float>() + (i * rows + from) * n, n);
    });
    return out;
}

Tensor conv2d(const Tensor& input, const Tensor& weight, const Tensor& bias, const Shape& stride, const Shape& padding) {
    needFloat(input);
    const Tensor x = input.contiguous(), w = weight.contiguous(), add = bias.contiguous();
    const int64_t count = x.size(0), in = x.size(1), h = x.size(2), wide = x.size(3), out = w.size(0), kh = w.size(2), kw = w.size(3);
    if (w.size(1) != in) failed("The layer expects another size");
    const int64_t sy = stride[0], sx = stride[1], py = padding[0], px = padding[1];
    const int64_t oh = (h + 2 * py - kh) / sy + 1, ow = (wide + 2 * px - kw) / sx + 1;
    const Tensor result = empty({count, out, oh, ow});
    const auto& k = kernels::current();
    const int nr = k.columns;
    const int64_t depth = in * kh * kw, rowsUp = (out + kRows - 1) / kRows * kRows;
    // The weights as rows of A, once for the whole picture.
    const Storage room(size_t(rowsUp * depth) * sizeof(float));
    float* weights = static_cast<float*>(room.data);
    for (int64_t from = 0; from < depth; from += kDepth)
        packRows(weights + from * rowsUp, out, std::min(kDepth, depth - from), w.data_ptr<float>() + from, depth, 1);
    const float *src = x.data_ptr<float>(), *bi = add.data_ptr<float>();
    float* o = result.data_ptr<float>();
    // A stretch of output pixels at a time (one row or several short ones), so the weights are read from
    // far memory once for all of them.
    constexpr int64_t kPanels = 8;
    const int64_t panelsRow = (ow + nr - 1) / nr, rowsTask = std::max<int64_t>(1, kPanels / panelsRow), tasksPicture = (oh + rowsTask - 1) / rowsTask;
    parallel(count * tasksPicture, [&](int64_t task) {
        const int64_t n = task / tasksPicture, firstRow = task % tasksPicture * rowsTask, lastRow = std::min(oh, firstRow + rowsTask);
        const float* picture = src + n * in * h * wide;
        float* to = o + n * out * oh * ow;
        float* panels = scratch(1, size_t(kDepth * nr * kPanels));
        struct Place { int64_t oy, ox, have; };
        Place places[kPanels];
        int count_ = 0;
        const auto work = [&] {
            for (int64_t from = 0; from < depth; from += kDepth) {
                const int64_t rows = std::min(kDepth, depth - from);
                // What each output pixel sees, one weight a row.
                for (int p = 0; p < count_; ++p) {
                    const auto [oy, ox, have] = places[p];
                    float* q = panels + p * rows * nr;
                    for (int64_t d = from; d < from + rows; ++d, q += nr) {
                        const int64_t c = d / (kh * kw), iy = oy * sy + d / kw % kh - py, ix = ox * sx + d % kw - px;
                        if (iy < 0 || iy >= h) { std::memset(q, 0, size_t(nr) * sizeof(float)); continue; }
                        const float* row = picture + (c * h + iy) * wide;
                        if (ix >= 0 && ix + (nr - 1) * sx < wide && have == nr) {
                            if (sx == 1) std::memcpy(q, row + ix, size_t(nr) * sizeof(float));
                            else if (sx == 2) for (int j = 0; j < nr; ++j) q[j] = row[ix + 2 * j];
                            else for (int j = 0; j < nr; ++j) q[j] = row[ix + j * sx];
                        } else
                            for (int64_t j = 0; j < nr; ++j) { const int64_t at = ix + j * sx; q[j] = j < have && at >= 0 && at < wide ? row[at] : 0.f; }
                    }
                }
                for (int64_t r = 0; r < out; r += kRows)
                    for (int p = 0; p < count_; ++p)
                        k.multiply(rows, weights + from * rowsUp + r * rows, panels + p * rows * nr, to + (r * oh + places[p].oy) * ow + places[p].ox, oh * ow,
                                   int(std::min<int64_t>(kRows, out - r)), int(places[p].have), from > 0);
            }
            count_ = 0;
        };
        for (int64_t oy = firstRow; oy < lastRow; ++oy)
            for (int64_t ox = 0; ox < ow; ox += nr) {
                places[count_++] = {oy, ox, std::min<int64_t>(nr, ow - ox)};
                if (count_ == kPanels) work();
            }
        if (count_) work();
        for (int64_t c = 0; c < out; ++c)
            for (int64_t oy = firstRow; oy < lastRow; ++oy) {
                float* row = to + (c * oh + oy) * ow;
                for (int64_t j = 0; j < ow; ++j) row[j] += bi[c];
            }
    });
    return result;
}

Tensor conv_transpose1d(const Tensor& input, const Tensor& weight, const Tensor& bias, int64_t stride) {
    needFloat(input);
    const Tensor w = weight.contiguous(), add = bias.contiguous(), x = input.contiguous();
    const int64_t count = x.size(0), in = x.size(1), length = x.size(2), out = w.size(1), kernel = w.size(2);
    if (w.size(0) != in) failed("The layer expects another size");
    const int64_t longer = (length - 1) * stride + kernel;
    const Tensor result = zeros({count, out, longer});
    const Storage room(packedSize(in, out * kernel) * sizeof(float));
    const Packed b = pack(static_cast<float*>(room.data), in, out * kernel, w.data_ptr<float>(), out * kernel, 1);
    const float *src = x.data_ptr<float>(), *bi = add.data_ptr<float>();
    float* o = result.data_ptr<float>();
    parallel(count, [&](int64_t n) {
        float* spread = scratch(2, size_t(kBlock * out * kernel));
        float* to = o + n * out * longer;
        for (int64_t from = 0; from < length; from += kBlock) {
            const int64_t m = std::min(kBlock, length - from);
            multiplyRows(b, m, src + n * in * length + from, 1, length, spread, out * kernel);
            for (int64_t c = 0; c < out; ++c)
                for (int64_t i = 0; i < m; ++i) {
                    float* at = to + c * longer + (from + i) * stride;
                    const float* p = spread + i * out * kernel + c * kernel;
                    for (int64_t j = 0; j < kernel; ++j) at[j] += p[j];
                }
        }
        for (int64_t c = 0; c < out; ++c) for (int64_t i = 0; i < longer; ++i) to[c * longer + i] += bi[c];
    });
    return result;
}

Tensor group_norm(const Tensor& input, int64_t groups, const Tensor& weight, const Tensor& bias) {
    needFloat(input);
    const Tensor x = input.contiguous(), w = weight.contiguous(), add = bias.contiguous();
    const int64_t count = x.size(0), channels = x.size(1), each = x.numel() / (count * channels), group = channels / groups;
    const Tensor out = empty(x.sizes());
    const float* src = x.data_ptr<float>();
    float* o = out.data_ptr<float>();
    parallel(count * groups, [&](int64_t t) {
        const float* p = src + t * group * each;
        const int64_t n = group * each;
        // Summed in single for a stretch, the stretches in double: quick, and nothing is lost.
        const auto total = [&](const auto& f) {
            double sum = 0;
            for (int64_t i = 0; i < n; i += 4096) {
                float s[8] = {};
                const int64_t end = std::min(n, i + 4096);
                int64_t j = i;
                for (; j + 8 <= end; j += 8) for (int l = 0; l < 8; ++l) s[l] += f(p[j + l]);
                for (; j < end; ++j) s[0] += f(p[j]);
                for (float v : s) sum += v;
            }
            return sum;
        };
        const float mid = float(total([](float v) { return v; }) / double(n));
        const double spread = total([mid](float v) { return (v - mid) * (v - mid); }) / double(n);
        const float by = float(1.0 / std::sqrt(spread + 1e-5));
        for (int64_t c = 0; c < group; ++c) {
            const int64_t channel = t % groups * group + c;
            const float scale = w.data_ptr<float>()[channel] * by, shift = add.data_ptr<float>()[channel];
            const float* from = p + c * each;
            float* to = o + (t * group + c) * each;
            for (int64_t i = 0; i < each; ++i) to[i] = (from[i] - mid) * scale + shift;
        }
    });
    return out;
}

namespace {
void throughGelu(const Tensor& x, const Tensor& out) {
    const float* a = x.data_ptr<float>();
    float* o = out.data_ptr<float>();
    const auto& k = kernels::current();
    const int64_t n = x.numel(), part = 16384;
    parallel((n + part - 1) / part, [&](int64_t i) { k.gelu(a + i * part, o + i * part, std::min(part, n - i * part)); });
}
} // namespace
Tensor gelu(const Tensor& input) {
    needFloat(input);
    const Tensor x = input.contiguous(), out = empty(x.sizes());
    throughGelu(x, out);
    return out;
}
const Tensor& gelu_(const Tensor& x) {
    needFloat(x);
    if (x.is_contiguous()) throughGelu(x, x);
    else x.copy_(gelu(x));
    return x;
}
Tensor rsqrt(const Tensor& input) {
    needFloat(input);
    const Tensor x = input.contiguous(), out = empty(x.sizes());
    kernels::current().norm(x.data_ptr<float>(), out.data_ptr<float>(), x.numel());
    return out;
}

Tensor scaled_dot_product_attention(const Tensor& q, const Tensor& k, const Tensor& v) {
    // [batch, heads, places, size] each, however their numbers lie.
    if (q.dim() != 4 || k.dim() != 4 || v.dim() != 4 || q.size(3) != k.size(3) || k.size(2) != v.size(2)) failed("These shapes don't go together");
    const int64_t batch = q.size(0), heads = q.size(1), to = q.size(2), from = k.size(2), size = q.size(3), values = v.size(3);
    const Tensor out = empty({batch, heads, to, values});
    const float *qp = q.data_ptr<float>(), *kp = k.data_ptr<float>(), *vp = v.data_ptr<float>();
    float* o = out.data_ptr<float>();
    const auto& kr = kernels::current();
    const float scale = float(1.0 / std::sqrt(double(size)));
    const auto &qs = q.strides(), &ks = k.strides(), &vs = v.strides();
    parallel(batch * heads, [&](int64_t t) {
        const int64_t b = t / heads, h = t % heads;
        const Packed pk = pack(scratch(1, packedSize(size, from)), size, from, kp + b * ks[0] + h * ks[1], ks[3], ks[2]);
        float* room = scratch(2, packedSize(from, values) + size_t(kBlock * from));
        float* scores = room + packedSize(from, values);
        const Packed pv = pack(room, from, values, vp + b * vs[0] + h * vs[1], vs[2], vs[3]);
        for (int64_t i = 0; i < to; i += kBlock) {
            const int64_t m = std::min(kBlock, to - i);
            multiplyRows(pk, m, qp + b * qs[0] + h * qs[1] + i * qs[2], qs[2], qs[3], scores, from);
            for (int64_t r = 0; r < m; ++r) kr.softmax(scores + r * from, from, scale);
            multiplyRows(pv, m, scores, from, 1, o + (t * to + i) * values, values);
        }
    });
    return out;
}

// ------------------------------------------------------------------ the spectrum
namespace {
struct Turned {
    std::vector<float> cosines, sines, backCosines, backSines;
    explicit Turned(int64_t n) {
        const double turn = 2 * 3.14159265358979323846;
        for (int64_t i = 0; i <= n / 4; ++i) { cosines.push_back(float(std::cos(turn * double(i) / double(n / 2)))); sines.push_back(float(-std::sin(turn * double(i) / double(n / 2)))); }
        for (int64_t i = 0; i <= n / 2; ++i) { backCosines.push_back(float(std::cos(turn * double(i) / double(n)))); backSines.push_back(float(-std::sin(turn * double(i) / double(n)))); }
    }
};
} // namespace

Tensor fft_rfft(const Tensor& input, std::optional<int64_t> length, int64_t d, const char* norm) {
    needFloat(input);
    const int64_t n = input.size(-1);
    if (input.wrap(d) != input.dim() - 1 || (length && *length != n) || n < 4 || (n & (n - 1))) failed("Only whole windows of a power of two");
    const Tensor x = input.contiguous();
    Shape sizes = x.sizes();
    const int64_t bins = n / 2 + 1, rows = x.numel() / n, part = 64;
    sizes.vec().back() = bins;
    const Tensor out = empty(sizes, kComplexFloat);
    const Turned turned(n);
    const kernels::Turns turns{turned.cosines.data(), turned.sines.data(), turned.backCosines.data(), turned.backSines.data()};
    const float scale = std::strcmp(norm, "ortho") == 0 ? float(1.0 / std::sqrt(double(n))) : 1.f;
    const float* src = x.data_ptr<float>();
    float* o = static_cast<float*>(out.data_ptr());
    const auto& k = kernels::current();
    parallel((rows + part - 1) / part, [&](int64_t t) {
        float* room = scratch(0, size_t(2 * n * k.lanes));
        for (int64_t r = t * part; r < std::min(rows, (t + 1) * part); r += k.lanes) {
            if (r + k.lanes <= rows) { k.spectrum(src + r * n, n, o + 2 * r * bins, scale, turns, room); continue; }
            // The last few, among empty rows.
            float* few = scratch(1, size_t(k.lanes * (2 * n + 2)));
            std::memset(few, 0, size_t(k.lanes * n) * sizeof(float));
            std::memcpy(few, src + r * n, size_t((rows - r) * n) * sizeof(float));
            k.spectrum(few, n, few + k.lanes * n, scale, turns, room);
            std::memcpy(o + 2 * r * bins, few + k.lanes * n, size_t((rows - r) * 2 * bins) * sizeof(float));
        }
    });
    return out;
}

} // namespace at
