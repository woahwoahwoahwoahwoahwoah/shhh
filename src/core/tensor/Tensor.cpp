#include "Internal.h"

#include <cmath>
#include <cstring>
#include <ostream>
#include <type_traits>

namespace at {

size_t sizeOf(ScalarType t) {
    switch (t) {
    case kFloat: case kInt: return 4;
    case kDouble: case kLong: case kComplexFloat: return 8;
    case kShort: return 2;
    case kBool: return 1;
    }
    return 0;
}

Shape broadcastShape(const Shape& a, const Shape& b) {
    const size_t n = std::max(a.size(), b.size());
    std::vector<int64_t> out(n);
    for (size_t i = 0; i < n; ++i) {
        const int64_t x = i + a.size() >= n ? a[i + a.size() - n] : 1, y = i + b.size() >= n ? b[i + b.size() - n] : 1;
        if (x != y && x != 1 && y != 1) failed("These shapes don't go together");
        out[i] = x == 1 ? y : x;
    }
    return out;
}

namespace {
Shape contiguousStrides(const Shape& sizes) {
    std::vector<int64_t> s(sizes.size());
    int64_t n = 1;
    for (size_t i = sizes.size(); i-- > 0;) { s[i] = n; n *= sizes[i]; }
    return s;
}
Shape resolved(const Shape& sizes, int64_t numel) {
    Shape out = sizes;
    int64_t known = 1, open = -1;
    for (size_t i = 0; i < out.size(); ++i)
        if (out[i] == -1 && open < 0) open = int64_t(i);
        else known *= out[i];
    if (open >= 0) out[size_t(open)] = known ? numel / known : 0;
    int64_t n = 1;
    for (int64_t s : out) n *= s;
    if (n != numel) failed("The sizes don't hold as many numbers");
    return out;
}

template <class F> void unary(const Tensor& x, const Tensor& out, const F& f) {
    needFloat(x);
    const float* a = x.data_ptr<float>();
    float* o = out.data_ptr<float>();
    Walk<2>(x.sizes(), {&x.strides(), &out.strides()}).run([&](const auto& off, int64_t n, const auto& s) {
        const float* p = a + off[0];
        float* q = o + off[1];
        if (s[0] == 1 && s[1] == 1) for (int64_t i = 0; i < n; ++i) q[i] = f(p[i]);
        else for (int64_t i = 0; i < n; ++i) q[i * s[1]] = f(p[i * s[0]]);
    });
}
template <class F> Tensor unary(const Tensor& x, const F& f) {
    const Tensor out = empty(x.sizes());
    unary(x, out, f);
    return out;
}
template <class F> void binary(const Tensor& a0, const Tensor& b0, const Tensor& out, const F& f) {
    const Tensor a = a0.expand(out.sizes()), b = b0.expand(out.sizes());
    needFloat(a);
    needFloat(b);
    const float *x = a.data_ptr<float>(), *y = b.data_ptr<float>();
    float* o = out.data_ptr<float>();
    Walk<3>(out.sizes(), {&a.strides(), &b.strides(), &out.strides()}).run([&](const auto& off, int64_t n, const auto& s) {
        const float *p = x + off[0], *q = y + off[1];
        float* r = o + off[2];
        if (s[0] == 1 && s[1] == 1 && s[2] == 1) for (int64_t i = 0; i < n; ++i) r[i] = f(p[i], q[i]);
        else if (s[0] == 1 && s[1] == 0 && s[2] == 1) { const float v = *q; for (int64_t i = 0; i < n; ++i) r[i] = f(p[i], v); }
        else if (s[0] == 0 && s[1] == 1 && s[2] == 1) { const float v = *p; for (int64_t i = 0; i < n; ++i) r[i] = f(v, q[i]); }
        else for (int64_t i = 0; i < n; ++i) r[i * s[2]] = f(p[i * s[0]], q[i * s[1]]);
    });
}
template <class F> Tensor binary(const Tensor& a, const Tensor& b, const F& f) {
    const Tensor out = empty(broadcastShape(a.sizes(), b.sizes()));
    binary(a, b, out, f);
    return out;
}
template <class F> Tensor compare(const Tensor& x, const F& f) {
    needFloat(x);
    const Tensor out = empty(x.sizes(), kBool);
    const float* a = x.data_ptr<float>();
    bool* o = out.data_ptr<bool>();
    Walk<2>(x.sizes(), {&x.strides(), &out.strides()}).run([&](const auto& off, int64_t n, const auto& s) {
        for (int64_t i = 0; i < n; ++i) o[off[1] + i * s[1]] = f(a[off[0] + i * s[0]]);
    });
    return out;
}

Shape withoutLast(const Shape& s, int64_t count) { return std::vector<int64_t>(s.begin(), s.end() - count); }

template <class A, class B> void convert(const Tensor& from, const Tensor& to) {
    const A* a = static_cast<const A*>(from.data_ptr());
    B* b = static_cast<B*>(to.data_ptr());
    // Turned on its side (the last two dimensions swapped): in small squares, kind to the cache.
    const int64_t d = from.dim();
    if (d >= 2 && to.strides()[size_t(d - 1)] == 1 && from.strides()[size_t(d - 2)] == 1 && from.strides()[size_t(d - 1)] != 1
        && from.size(-1) > 8 && from.size(-2) > 8) {
        const int64_t rows = from.size(-2), columns = from.size(-1), across = from.strides()[size_t(d - 1)], down = to.strides()[size_t(d - 2)];
        const Shape lead = withoutLast(from.sizes(), 2), fs = withoutLast(from.strides(), 2), ts = withoutLast(to.strides(), 2);
        std::vector<std::pair<int64_t, int64_t>> blocks;
        const Walk<2> walk(lead, {&fs, &ts});
        walk.range(0, walk.outer, [&](const auto& off, int64_t n, const auto& s) {
            for (int64_t i = 0; i < n; ++i) blocks.emplace_back(off[0] + i * s[0], off[1] + i * s[1]);
        });
        constexpr int64_t kSquare = 32;
        const int64_t strips = (rows + kSquare - 1) / kSquare;
        parallel(int64_t(blocks.size()) * strips, [&](int64_t task) {
            const int64_t x = blocks[size_t(task / strips)].first, y = blocks[size_t(task / strips)].second;
            const int64_t r0 = task % strips * kSquare, r1 = std::min(rows, r0 + kSquare);
            for (int64_t c0 = 0; c0 < columns; c0 += kSquare) {
                const int64_t c1 = std::min(columns, c0 + kSquare);
                for (int64_t r = r0; r < r1; ++r)
                    for (int64_t c = c0; c < c1; ++c) b[y + r * down + c] = B(a[x + r + c * across]);
            }
        });
        return;
    }
    Walk<2>(from.sizes(), {&from.strides(), &to.strides()}).run([&](const auto& off, int64_t n, const auto& s) {
        const A* p = a + off[0];
        B* q = b + off[1];
        if (s[0] == 1 && s[1] == 1) {
            if constexpr (std::is_same_v<A, B>) std::memcpy(q, p, size_t(n) * sizeof(A));
            else for (int64_t i = 0; i < n; ++i) q[i] = B(p[i]);
        } else for (int64_t i = 0; i < n; ++i) q[i * s[1]] = B(p[i * s[0]]);
    });
}
template <class A> void convertFrom(const Tensor& from, const Tensor& to) {
    switch (to.scalar_type()) {
    case kFloat: return convert<A, float>(from, to);
    case kDouble: return convert<A, double>(from, to);
    case kLong: return convert<A, int64_t>(from, to);
    case kInt: return convert<A, int32_t>(from, to);
    case kShort: return convert<A, int16_t>(from, to);
    case kBool: return convert<A, bool>(from, to);
    case kComplexFloat: failed("Not a plain number");
    }
}
void copyNumbers(const Tensor& from, const Tensor& to) {
    switch (from.scalar_type()) {
    case kFloat: return convertFrom<float>(from, to);
    case kDouble: return convertFrom<double>(from, to);
    case kLong: return convertFrom<int64_t>(from, to);
    case kInt: return convertFrom<int32_t>(from, to);
    case kShort: return convertFrom<int16_t>(from, to);
    case kBool: return convertFrom<bool>(from, to);
    case kComplexFloat: failed("Not a plain number");
    }
}

// The strides that show the same numbers in another shape, when there are any.
bool restride(const Shape& sizes, const Shape& strides, const Shape& to, Shape* out) {
    out->vec().assign(to.size(), 0);
    if (sizes.size() == 0) {
        std::fill(out->vec().begin(), out->vec().end(), 1);
        return true;
    }
    int64_t view = int64_t(to.size()) - 1, base = strides[sizes.size() - 1], taken = 1, have = 1;
    for (int64_t d = int64_t(sizes.size()) - 1; d >= 0; --d) {
        have *= sizes[size_t(d)];
        if (d == 0 || (sizes[size_t(d - 1)] != 1 && strides[size_t(d - 1)] != have * base)) {
            while (view >= 0 && (taken < have || to[size_t(view)] == 1)) {
                (*out)[size_t(view)] = taken * base;
                taken *= to[size_t(view)];
                --view;
            }
            if (taken != have) return false;
            if (d > 0) { base = strides[size_t(d - 1)]; taken = have = 1; }
        }
    }
    return view == -1;
}
} // namespace

// ------------------------------------------------------------------ views
bool Tensor::is_contiguous() const {
    int64_t n = 1;
    for (size_t i = m_sizes.size(); i-- > 0;) {
        if (m_sizes[i] != 1 && m_strides[i] != n) return false;
        n *= m_sizes[i];
    }
    return true;
}
void* Tensor::data_ptr() const {
    if (!m_storage) failed("There's no tensor here");
    return static_cast<char*>(m_storage->data) + size_t(m_offset) * sizeOf(m_type);
}
double Tensor::number() const {
    if (numel() != 1) failed("Expected a single number");
    const Tensor one = empty({1}, kDouble);
    copyNumbers(reshape({1}), one);
    return *one.data_ptr<double>();
}

Tensor Tensor::select(int64_t d, int64_t i) const {
    d = wrap(d);
    const int64_t n = m_sizes[size_t(d)];
    if (i < 0) i += n;
    if (i < 0 || i >= n) failed("Outside the tensor");
    Tensor out = *this;
    out.m_offset += i * m_strides[size_t(d)];
    out.m_sizes.vec().erase(out.m_sizes.vec().begin() + d);
    out.m_strides.vec().erase(out.m_strides.vec().begin() + d);
    return out;
}
Tensor Tensor::narrow(int64_t d, int64_t start, int64_t length) const {
    d = wrap(d);
    if (start < 0 || length < 0 || start + length > m_sizes[size_t(d)]) failed("Outside the tensor");
    Tensor out = *this;
    out.m_offset += start * m_strides[size_t(d)];
    out.m_sizes[size_t(d)] = length;
    return out;
}
Tensor Tensor::slice(int64_t d, int64_t start, int64_t end, int64_t step) const {
    d = wrap(d);
    const int64_t n = m_sizes[size_t(d)];
    if (start < 0) start += n;
    if (end < 0) end += n;
    start = std::clamp<int64_t>(start, 0, n);
    end = std::clamp<int64_t>(end, start, n);
    Tensor out = narrow(d, start, end - start);
    out.m_sizes[size_t(d)] = (end - start + step - 1) / step;
    out.m_strides[size_t(d)] *= step;
    return out;
}
Tensor Tensor::permute(const Shape& order) const {
    if (int64_t(order.size()) != dim()) failed("Expected every dimension once");
    Tensor out = *this;
    for (size_t i = 0; i < order.size(); ++i) {
        const size_t d = size_t(wrap(order[i]));
        out.m_sizes[i] = m_sizes[d];
        out.m_strides[i] = m_strides[d];
    }
    return out;
}
Tensor Tensor::transpose(int64_t a, int64_t b) const {
    Tensor out = *this;
    const size_t x = size_t(wrap(a)), y = size_t(wrap(b));
    std::swap(out.m_sizes[x], out.m_sizes[y]);
    std::swap(out.m_strides[x], out.m_strides[y]);
    return out;
}
Tensor Tensor::unsqueeze(int64_t d) const {
    if (d < 0) d += dim() + 1;
    if (d < 0 || d > dim()) failed("There's no such dimension");
    Tensor out = *this;
    const int64_t stride = d < dim() ? m_sizes[size_t(d)] * m_strides[size_t(d)] : 1;
    out.m_sizes.vec().insert(out.m_sizes.vec().begin() + d, 1);
    out.m_strides.vec().insert(out.m_strides.vec().begin() + d, stride);
    return out;
}
Tensor Tensor::squeeze(int64_t d) const { return size(d) == 1 ? select(d, 0) : *this; }
Tensor Tensor::expand(const Shape& sizes) const {
    if (sizes == m_sizes) return *this;
    const size_t n = sizes.size(), have = m_sizes.size();
    if (n < have) failed("These shapes don't go together");
    Tensor out = *this;
    out.m_sizes = sizes;
    out.m_strides = std::vector<int64_t>(n, 0);
    for (size_t i = 0; i < have; ++i) {
        const size_t to = i + n - have;
        if (sizes[to] == -1 || sizes[to] == m_sizes[i]) { out.m_sizes[to] = m_sizes[i]; out.m_strides[to] = m_strides[i]; }
        else if (m_sizes[i] != 1) failed("These shapes don't go together");
    }
    return out;
}
Tensor Tensor::unfold(int64_t d, int64_t size, int64_t step) const {
    d = wrap(d);
    if (size > m_sizes[size_t(d)] || step <= 0) failed("Outside the tensor");
    Tensor out = *this;
    out.m_sizes[size_t(d)] = (m_sizes[size_t(d)] - size) / step + 1;
    out.m_strides[size_t(d)] = m_strides[size_t(d)] * step;
    out.m_sizes.vec().push_back(size);
    out.m_strides.vec().push_back(m_strides[size_t(d)]);
    return out;
}
Tensor Tensor::diagonal(int64_t offset, int64_t a, int64_t b) const {
    a = wrap(a);
    b = wrap(b);
    if (offset != 0 || a == b) failed("Only a main diagonal");
    Tensor out = *this;
    const int64_t n = std::min(m_sizes[size_t(a)], m_sizes[size_t(b)]), stride = m_strides[size_t(a)] + m_strides[size_t(b)];
    for (const int64_t d : {std::max(a, b), std::min(a, b)}) {
        out.m_sizes.vec().erase(out.m_sizes.vec().begin() + d);
        out.m_strides.vec().erase(out.m_strides.vec().begin() + d);
    }
    out.m_sizes.vec().push_back(n);
    out.m_strides.vec().push_back(stride);
    return out;
}
Tensor Tensor::view(const Shape& sizes) const {
    const Shape to = resolved(sizes, numel());
    Tensor out = *this;
    if (!restride(m_sizes, m_strides, to, &out.m_strides)) failed("The numbers don't lie right for this shape");
    out.m_sizes = to;
    return out;
}
Tensor Tensor::reshape(const Shape& sizes) const {
    const Shape to = resolved(sizes, numel());
    Shape strides;
    return restride(m_sizes, m_strides, to, &strides) ? view(to) : clone().view(to);
}
Tensor Tensor::flatten(int64_t from, int64_t to) const {
    if (dim() == 0) return reshape({1});
    from = wrap(from);
    to = wrap(to);
    std::vector<int64_t> s;
    for (int64_t d = 0; d < dim(); ++d)
        if (d > from && d <= to) s.back() *= m_sizes[size_t(d)];
        else s.push_back(m_sizes[size_t(d)]);
    return reshape(s);
}
Tensor Tensor::unflatten(int64_t d, const Shape& sizes) const {
    d = wrap(d);
    const Shape parts = resolved(sizes, m_sizes[size_t(d)]);
    std::vector<int64_t> s = m_sizes.vec();
    s.erase(s.begin() + d);
    s.insert(s.begin() + d, parts.begin(), parts.end());
    return view(s);
}
std::vector<Tensor> Tensor::split_with_sizes(const Shape& sizes, int64_t d) const {
    std::vector<Tensor> out;
    int64_t at = 0;
    for (int64_t n : sizes) { out.push_back(narrow(d, at, n)); at += n; }
    return out;
}

// ------------------------------------------------------------------ copies
Tensor Tensor::clone() const {
    const Tensor out = empty(m_sizes, m_type);
    copyNumbers(*this, out);
    return out;
}
Tensor Tensor::to(ScalarType t) const {
    if (t == m_type) return *this;
    const Tensor out = empty(m_sizes, t);
    copyNumbers(*this, out);
    return out;
}
const Tensor& Tensor::copy_(const Tensor& from) const { copyNumbers(from.expand(m_sizes), *this); return *this; }
const Tensor& Tensor::fill_(double v) const {
    const Tensor one = empty({1}, kDouble);
    *one.data_ptr<double>() = v;
    return copy_(one);
}
Tensor Tensor::index_select(int64_t d, const Tensor& index) const {
    d = wrap(d);
    if (index.scalar_type() != kLong || index.dim() != 1) failed("Expected a list of places");
    const Tensor at = index.contiguous();
    const int64_t* i = at.data_ptr<int64_t>();
    Shape sizes = m_sizes;
    sizes[size_t(d)] = index.numel();
    const Tensor out = empty(sizes, m_type);
    for (int64_t n = 0; n < index.numel(); ++n) copyNumbers(select(d, i[n]), out.select(d, n));
    return out;
}

// ------------------------------------------------------------------ number by number
Tensor Tensor::cos() const { return unary(*this, [](float x) { return std::cos(x); }); }
Tensor Tensor::exp() const { return unary(*this, [](float x) { return std::exp(x); }); }
Tensor Tensor::log() const { return unary(*this, [](float x) { return std::log(x); }); }
Tensor Tensor::sigmoid() const { return unary(*this, [](float x) { return 1.f / (1.f + std::exp(-x)); }); }
Tensor Tensor::square() const { return unary(*this, [](float x) { return x * x; }); }
Tensor Tensor::round() const { return unary(*this, [](float x) { return std::nearbyint(x); }); }
Tensor Tensor::pow(double e) const { return unary(*this, [e](float x) { return float(std::pow(double(x), e)); }); }
Tensor Tensor::clamp_min(double v) const { const float low = float(v); return unary(*this, [low](float x) { return x < low ? low : x; }); }
Tensor Tensor::abs() const {
    if (m_type != kComplexFloat) return unary(*this, [](float x) { return std::fabs(x); });
    const Tensor out = empty(m_sizes);
    const float* a = static_cast<const float*>(data_ptr());
    float* o = out.data_ptr<float>();
    Walk<2>(m_sizes, {&m_strides, &out.m_strides}).run([&](const auto& off, int64_t n, const auto& s) {
        for (int64_t i = 0; i < n; ++i) {
            const float* z = a + 2 * (off[0] + i * s[0]);
            o[off[1] + i * s[1]] = std::sqrt(z[0] * z[0] + z[1] * z[1]);
        }
    });
    return out;
}
const Tensor& Tensor::square_() const { unary(*this, *this, [](float x) { return x * x; }); return *this; }
const Tensor& Tensor::exp_() const { unary(*this, *this, [](float x) { return std::exp(x); }); return *this; }
const Tensor& Tensor::add_(const Tensor& o) const { binary(*this, o, *this, [](float a, float b) { return a + b; }); return *this; }
const Tensor& Tensor::sub_(const Tensor& o) const { binary(*this, o, *this, [](float a, float b) { return a - b; }); return *this; }
const Tensor& Tensor::mul_(const Tensor& o) const { binary(*this, o, *this, [](float a, float b) { return a * b; }); return *this; }
const Tensor& Tensor::mul_(double v) const { const float k = float(v); unary(*this, *this, [k](float a) { return a * k; }); return *this; }
Tensor Tensor::sub(const Tensor& o) const { return *this - o; }
Tensor Tensor::ge(double v) const { const float k = float(v); return compare(*this, [k](float x) { return x >= k; }); }
Tensor Tensor::le(double v) const { const float k = float(v); return compare(*this, [k](float x) { return x <= k; }); }
const Tensor& Tensor::logical_and_(const Tensor& o) const {
    const Tensor b = o.expand(m_sizes);
    if (m_type != kBool || b.m_type != kBool) failed("Expected yes or no");
    bool* x = data_ptr<bool>();
    const bool* y = b.data_ptr<bool>();
    Walk<2>(m_sizes, {&m_strides, &b.m_strides}).run([&](const auto& off, int64_t n, const auto& s) {
        for (int64_t i = 0; i < n; ++i) x[off[0] + i * s[0]] = x[off[0] + i * s[0]] && y[off[1] + i * s[1]];
    });
    return *this;
}
bool Tensor::equal(const Tensor& o) const {
    if (m_sizes != o.m_sizes || m_type != o.m_type) return false;
    const Tensor a = contiguous(), b = o.contiguous();
    if (m_type != kFloat) return std::memcmp(a.data_ptr(), b.data_ptr(), size_t(numel()) * sizeOf(m_type)) == 0;
    const float *x = a.data_ptr<float>(), *y = b.data_ptr<float>();
    for (int64_t i = 0, n = numel(); i < n; ++i) if (!(x[i] == y[i])) return false;
    return true;
}

Tensor operator+(const Tensor& a, const Tensor& b) { return binary(a, b, [](float x, float y) { return x + y; }); }
Tensor operator-(const Tensor& a, const Tensor& b) { return binary(a, b, [](float x, float y) { return x - y; }); }
Tensor operator*(const Tensor& a, const Tensor& b) { return binary(a, b, [](float x, float y) { return x * y; }); }
Tensor operator/(const Tensor& a, const Tensor& b) { return binary(a, b, [](float x, float y) { return x / y; }); }
Tensor operator+(const Tensor& a, double b) { const float k = float(b); return unary(a, [k](float x) { return x + k; }); }
Tensor operator-(const Tensor& a, double b) { return a + -b; }
Tensor operator*(const Tensor& a, double b) { const float k = float(b); return unary(a, [k](float x) { return x * k; }); }
Tensor operator/(const Tensor& a, double b) { const float k = float(b); return unary(a, [k](float x) { return x / k; }); }
Tensor operator-(double a, const Tensor& b) { const float k = float(a); return unary(b, [k](float x) { return k - x; }); }
Tensor operator<(const Tensor& a, double b) { const float k = float(b); return compare(a, [k](float x) { return x < k; }); }
Tensor operator>(const Tensor& a, double b) { const float k = float(b); return compare(a, [k](float x) { return x > k; }); }
std::ostream& operator<<(std::ostream& out, const Tensor& t) {
    out << "tensor [";
    for (int64_t d = 0; d < t.dim(); ++d) out << (d ? ", " : "") << t.size(d);
    return out << "]";
}

// ------------------------------------------------------------------ over dimensions
namespace {
// Sums (of the numbers, or of their squares from `center`) over `dims`, worked in double.
Tensor reduced(const Tensor& x, const Shape& dims, bool keep, const Tensor* center) {
    needFloat(x);
    std::vector<bool> gone(size_t(x.dim()), dims.size() == 0);
    for (int64_t d : dims) gone[size_t(x.wrap(d))] = true;
    std::vector<int64_t> kept = x.sizes().vec();
    for (size_t d = 0; d < kept.size(); ++d) if (gone[d]) kept[d] = 1;
    const Tensor sums = zeros(kept, kDouble);
    Shape strides = sums.strides();
    for (size_t d = 0; d < kept.size(); ++d) if (gone[d]) strides[d] = 0;
    const float* a = x.data_ptr<float>();
    const float* c = center ? center->data_ptr<float>() : nullptr;      // of `sums`' shape, one after the other
    double* o = sums.data_ptr<double>();
    const Walk<2> walk(x.sizes(), {&x.strides(), &strides});
    const auto one = [&](const auto& off, int64_t n, const auto& s) {
        const float* p = a + off[0];
        double* q = o + off[1];
        const float* m = c ? c + off[1] : nullptr;
        if (s[1] == 0) {
            double sum = 0;
            if (m) {
                const double mid = *m;
                for (int64_t i = 0; i < n; ++i) { const double v = p[i * s[0]] - mid; sum += v * v; }
            } else if (s[0] == 1) {
                double part[4] = {};
                int64_t i = 0;
                for (; i + 4 <= n; i += 4) for (int j = 0; j < 4; ++j) part[j] += p[i + j];
                for (; i < n; ++i) sum += p[i];
                sum += part[0] + part[1] + part[2] + part[3];
            } else for (int64_t i = 0; i < n; ++i) sum += p[i * s[0]];
            *q += sum;
        } else if (m) for (int64_t i = 0; i < n; ++i) { const double v = p[i * s[0]] - m[i * s[1]]; q[i * s[1]] += v * v; }
        else for (int64_t i = 0; i < n; ++i) q[i * s[1]] += p[i * s[0]];
    };
    // Over the cores only where no two pieces add to the same sum: the last dimension alone gone.
    bool apart = !gone.empty() && gone.back();
    for (size_t d = 0; d + 1 < gone.size(); ++d) apart &= !gone[d] || x.sizes()[d] == 1;
    if (apart && walk.outer > 1) walk.run(one);
    else { checkStop(); walk.range(0, walk.outer, one); }
    if (keep) return sums;
    std::vector<int64_t> left;
    for (size_t d = 0; d < kept.size(); ++d) if (!gone[d]) left.push_back(kept[d]);
    return sums.view(left);
}
Tensor scaled(const Tensor& sums, double by, bool root = false) {
    const Tensor out = empty(sums.sizes());
    const double* a = sums.data_ptr<double>();
    float* o = out.data_ptr<float>();
    for (int64_t i = 0, n = sums.numel(); i < n; ++i) o[i] = float(root ? std::sqrt(a[i] * by) : a[i] * by);
    return out;
}
int64_t counted(const Tensor& x, const Shape& dims) {
    int64_t n = 1;
    for (int64_t d : dims) n *= x.size(d);
    return n;
}
} // namespace

Tensor Tensor::sum() const { return scaled(reduced(*this, Shape(), false, nullptr), 1); }
Tensor Tensor::sum(const Shape& dims, bool keep) const { return scaled(reduced(*this, dims, keep, nullptr), 1); }
Tensor Tensor::mean(const Shape& dims, bool keep) const { return scaled(reduced(*this, dims, keep, nullptr), 1.0 / double(counted(*this, dims))); }
Tensor Tensor::std(const Shape& dims, bool unbiased, bool keep) const {
    const Tensor middle = mean(dims, true);
    return scaled(reduced(*this, dims, keep, &middle), 1.0 / double(counted(*this, dims) - (unbiased ? 1 : 0)), true);
}
Tensor Tensor::all() const {
    const Tensor x = contiguous(), out = empty({1}, kBool);
    const bool* a = x.data_ptr<bool>();
    *out.data_ptr<bool>() = std::all_of(a, a + x.numel(), [](bool b) { return b; });
    return out;
}
std::tuple<Tensor, Tensor> Tensor::max(int64_t d) const {
    d = wrap(d);
    const Tensor x = to(kFloat).transpose(d, -1).contiguous();
    Shape sizes = x.m_sizes;
    const int64_t n = sizes[sizes.size() - 1], rows = n ? x.numel() / n : 0;
    sizes.vec().back() = 1;
    const Tensor best = empty(sizes), where = empty(sizes, kLong);
    const float* a = x.data_ptr<float>();
    float* b = best.data_ptr<float>();
    int64_t* w = where.data_ptr<int64_t>();
    for (int64_t r = 0; r < rows; ++r) {
        const float* row = a + r * n;
        const int64_t i = std::max_element(row, row + n) - row;
        b[r] = row[i];
        w[r] = i;
    }
    return {best.transpose(d, -1).select(d, 0).contiguous(), where.transpose(d, -1).select(d, 0).contiguous()};
}
Tensor Tensor::argmax(int64_t d) const { return std::get<1>(max(d)); }
Tensor Tensor::softmax(int64_t d) const {
    if (wrap(d) != dim() - 1) return transpose(d, -1).softmax(-1).transpose(d, -1).contiguous();
    needFloat(*this);
    const Tensor out = clone();
    const int64_t n = size(-1);
    float* o = out.data_ptr<float>();
    const auto& k = kernels::current();
    parallel(n ? numel() / n : 0, [&](int64_t r) { k.softmax(o + r * n, n, 1.f); });
    return out;
}
Tensor Tensor::cumsum(int64_t d) const {
    needFloat(*this);
    const Tensor out = transpose(d, -1).clone();
    const int64_t n = out.size(-1), rows = n ? numel() / n : 0;
    float* o = out.data_ptr<float>();
    for (int64_t r = 0; r < rows; ++r) {
        double sum = 0;
        for (int64_t i = 0; i < n; ++i) { sum += o[r * n + i]; o[r * n + i] = float(sum); }
    }
    return out.transpose(d, -1).contiguous();
}

// ------------------------------------------------------------------ making tensors
Tensor empty(const Shape& sizes, TensorOptions o) {
    size_t n = sizeOf(o.type);
    for (int64_t s : sizes) {
        if (s < 0) failed("Sizes can't be negative");
        n *= size_t(s);
    }
    return Tensor(std::make_shared<Storage>(n), sizes, contiguousStrides(sizes), 0, o.type);
}
Tensor zeros(const Shape& sizes, TensorOptions o) {
    const Tensor out = empty(sizes, o);
    std::memset(out.data_ptr(), 0, size_t(out.numel()) * sizeOf(o.type));
    return out;
}
Tensor arange(double start, double end, TensorOptions o) {
    const int64_t n = std::max<int64_t>(0, int64_t(std::ceil(end - start)));
    const Tensor out = empty({n}, kDouble);
    for (int64_t i = 0; i < n; ++i) out.data_ptr<double>()[i] = start + double(i);
    return out.to(o.type);
}
Tensor arange(double end, TensorOptions o) { return arange(0, end, o); }
Tensor from_blob(void* data, const Shape& sizes, TensorOptions o) {
    return Tensor(std::make_shared<Storage>(data), sizes, contiguousStrides(sizes), 0, o.type);
}
Tensor tensor(const std::vector<float>& v) {
    const Tensor out = empty({int64_t(v.size())});
    std::copy(v.begin(), v.end(), out.data_ptr<float>());
    return out;
}
Tensor tensor(const std::vector<int64_t>& v, TensorOptions o) {
    const Tensor out = empty({int64_t(v.size())}, kLong);
    std::copy(v.begin(), v.end(), out.data_ptr<int64_t>());
    return out.to(o.type);
}
Tensor cat(const TensorList& parts, int64_t d) {
    if (parts.empty()) failed("Nothing to join");
    d = parts[0].wrap(d);
    Shape sizes = parts[0].sizes();
    sizes[size_t(d)] = 0;
    for (const Tensor& t : parts) sizes[size_t(d)] += t.size(d);
    const Tensor out = empty(sizes, parts[0].options());
    int64_t at = 0;
    for (const Tensor& t : parts) {
        out.narrow(d, at, t.size(d)).copy_(t);
        at += t.size(d);
    }
    return out;
}
Tensor stack(const TensorList& parts, int64_t d) {
    TensorList up;
    for (const Tensor& t : parts) up.push_back(t.unsqueeze(d));
    return cat(up, d);
}
std::vector<Tensor> meshgrid(const TensorList& axes, const std::string& indexing) {
    if (indexing != "ij") failed("Only rows first");
    std::vector<int64_t> sizes;
    for (const Tensor& t : axes) sizes.push_back(t.numel());
    std::vector<Tensor> out;
    for (size_t i = 0; i < axes.size(); ++i) {
        std::vector<int64_t> one(axes.size(), 1);
        one[i] = sizes[i];
        out.push_back(axes[i].reshape(one).expand(sizes));
    }
    return out;
}
Tensor constant_pad_nd(const Tensor& x, const Shape& pad) {
    Shape sizes = x.sizes();
    const size_t n = sizes.size();
    for (size_t i = 0; i < pad.size() / 2; ++i) sizes[n - 1 - i] += pad[2 * i] + pad[2 * i + 1];
    if (sizes == x.sizes()) return x;
    const Tensor out = zeros(sizes, x.options());
    Tensor middle = out;
    for (size_t i = 0; i < pad.size() / 2; ++i) {
        const int64_t d = int64_t(n - 1 - i);
        middle = middle.narrow(d, pad[2 * i], x.size(d));
    }
    middle.copy_(x);
    return out;
}
Tensor diag_embed(const Tensor& x) {
    std::vector<int64_t> s = x.sizes().vec();
    s.push_back(x.size(-1));
    const Tensor out = zeros(s, x.options());
    out.diagonal(0, -2, -1).copy_(x);
    return out;
}

} // namespace at
