#pragma once
#include "ATen/ATen.h"
#include "Kernels.h"

#include <algorithm>
#include <functional>

// What the operations share: their memory, the cores, and walking several tensors together.
namespace at {

struct Storage {
    void* data = nullptr;
    size_t capacity = 0;
    bool own = true;
    explicit Storage(size_t bytes);
    explicit Storage(void* theirs) : data(theirs), own(false) {}
    ~Storage();
    Storage(const Storage&) = delete;
    Storage& operator=(const Storage&) = delete;
};

// fn(0) … fn(tasks − 1), in any order, over the cores of the session on this thread.
void parallel(int64_t tasks, const std::function<void(int64_t)>& fn);
void checkStop();      // throws Interrupted once the session is to stop
// Room a thread works in, kept from one step to the next (three of them).
float* scratch(int which, size_t floats);

size_t sizeOf(ScalarType t);
inline void needFloat(const Tensor& t) { if (t.scalar_type() != kFloat) failed("Expected floating-point numbers"); }
Shape broadcastShape(const Shape& a, const Shape& b);

// Walking several tensors of one shape together: dimensions merged where they lie one after the
// other for all of them, the innermost handed to `fn` whole — fn(offsets, count, strides).
template <int N> struct Walk {
    std::vector<int64_t> sizes;
    std::vector<std::array<int64_t, N>> strides;
    int64_t outer = 1, inner = 1;
    std::array<int64_t, N> innerStride{};

    Walk(const Shape& shape, const std::array<const Shape*, N>& given) {
        for (size_t d = 0; d < shape.size(); ++d) {
            if (shape[d] == 0) outer = 0;
            if (shape[d] == 1) continue;
            std::array<int64_t, N> s;
            for (size_t i = 0; i < N; ++i) s[i] = (*given[i])[d];
            bool merges = !sizes.empty();
            for (size_t i = 0; i < N && merges; ++i) merges = strides.back()[i] == s[i] * shape[d];
            if (merges) { sizes.back() *= shape[d]; strides.back() = s; }
            else { sizes.push_back(shape[d]); strides.push_back(s); }
        }
        if (!sizes.empty()) {
            inner = sizes.back();
            innerStride = strides.back();
            sizes.pop_back();
            strides.pop_back();
        }
        for (int64_t s : sizes) outer *= s;
    }
    template <class F> void range(int64_t from, int64_t to, const F& fn) const {
        std::vector<int64_t> at(sizes.size());
        std::array<int64_t, N> off{};
        int64_t rest = from;
        for (size_t d = sizes.size(); d-- > 0;) {
            at[d] = rest % sizes[d];
            rest /= sizes[d];
            for (size_t i = 0; i < N; ++i) off[i] += at[d] * strides[d][i];
        }
        for (int64_t n = from; n < to; ++n) {
            fn(off, inner, innerStride);
            for (size_t d = sizes.size(); d-- > 0;) {
                for (size_t i = 0; i < N; ++i) off[i] += strides[d][i];
                if (++at[d] < sizes[d]) break;
                for (size_t i = 0; i < N; ++i) off[i] -= strides[d][i] * sizes[d];
                at[d] = 0;
            }
        }
    }
    template <class F> void run(const F& fn) const {
        if (outer == 0) return;
        if (outer * inner < 65536) { checkStop(); range(0, outer, fn); return; }
        if (outer == 1) {      // one long run: cut it
            const int64_t cut = std::max<int64_t>(32768, (inner + 15) / 16), parts = (inner + cut - 1) / cut;
            parallel(parts, [&](int64_t p) {
                std::array<int64_t, N> off{};
                for (size_t i = 0; i < N; ++i) off[i] = p * cut * innerStride[i];
                fn(off, std::min(cut, inner - p * cut), innerStride);
            });
            return;
        }
        const int64_t parts = std::min<int64_t>(outer, 16);
        parallel(parts, [&](int64_t p) { range(outer * p / parts, outer * (p + 1) / parts, fn); });
    }
};

} // namespace at
