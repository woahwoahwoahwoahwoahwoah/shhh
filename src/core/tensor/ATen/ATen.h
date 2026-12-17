#pragma once
// The tensor operations ShhhAudioEngine is written with, for shhh itself: the engine's own source
// (ShhhAudioEngine/src) is compiled into shhh against this instead of LibTorch, which doesn't link
// with shhh's compiler and would add 250 MB. Same names, same meaning (PyTorch's documentation
// describes them), on the CPU, for reading recordings: what only training needs says it isn't here.
//
// The heavy ones (linear layers, convolutions, attention) are in Kernels.inl, once for AVX2 and once
// for any 64-bit PC; which one is used is decided while running.
#include <array>
#include <atomic>
#include <cstdint>
#include <initializer_list>
#include <iosfwd>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace at {

enum class ScalarType : int8_t { Float, Double, Long, Int, Short, Bool, ComplexFloat };
constexpr auto kFloat = ScalarType::Float;
constexpr auto kDouble = ScalarType::Double;
constexpr auto kLong = ScalarType::Long;
constexpr auto kInt = ScalarType::Int;
constexpr auto kShort = ScalarType::Short;
constexpr auto kBool = ScalarType::Bool;
constexpr auto kComplexFloat = ScalarType::ComplexFloat;
template <class T> struct TypeOf;
template <> struct TypeOf<float> { static constexpr auto value = kFloat; };
template <> struct TypeOf<double> { static constexpr auto value = kDouble; };
template <> struct TypeOf<int64_t> { static constexpr auto value = kLong; };
template <> struct TypeOf<int32_t> { static constexpr auto value = kInt; };
template <> struct TypeOf<int16_t> { static constexpr auto value = kShort; };
template <> struct TypeOf<bool> { static constexpr auto value = kBool; };

enum class DeviceType : int8_t { CPU };
constexpr auto kCPU = DeviceType::CPU;
struct Device {
    Device(DeviceType) {}
    explicit Device(const std::string& name) {
        if (name != "cpu") throw std::invalid_argument("This device isn't available: " + name);
    }
    bool is_cpu() const { return true; }
    bool operator==(const Device&) const { return true; }
};

class Shape {
public:
    Shape() = default;
    Shape(std::initializer_list<int64_t> v) : m(v) {}
    Shape(std::vector<int64_t> v) : m(std::move(v)) {}
    Shape(int64_t one) : m{one} {}
    template <size_t N> Shape(const int64_t (&v)[N]) : m(v, v + N) {}
    size_t size() const { return m.size(); }
    int64_t operator[](size_t i) const { return m[i]; }
    int64_t& operator[](size_t i) { return m[i]; }
    auto begin() const { return m.begin(); }
    auto end() const { return m.end(); }
    const std::vector<int64_t>& vec() const { return m; }
    std::vector<int64_t>& vec() { return m; }
    bool operator==(const Shape& o) const { return m == o.m; }
    bool operator!=(const Shape& o) const { return m != o.m; }
private:
    std::vector<int64_t> m;
};
using IntArrayRef = Shape;

struct TensorOptions {
    ScalarType type = kFloat;
    TensorOptions() = default;
    TensorOptions(ScalarType t) : type(t) {}
    TensorOptions dtype(ScalarType t) const { return TensorOptions(t); }
    TensorOptions device(Device) const { return *this; }
};

// Gradients are never kept here; the switch exists because the engine asks for it.
struct GradMode {
    static bool is_enabled() { return enabled(); }
    static bool& enabled() { static thread_local bool on = true; return on; }
};
struct NoGradGuard {
    NoGradGuard() : was(GradMode::enabled()) { GradMode::enabled() = false; }
    ~NoGradGuard() { GradMode::enabled() = was; }
    NoGradGuard(const NoGradGuard&) = delete;
    NoGradGuard& operator=(const NoGradGuard&) = delete;
private:
    bool was;
};

[[noreturn]] void unavailable(const char* what);     // an operation only training uses
[[noreturn]] void failed(const std::string& what);
template <class... T> [[noreturn]] void failedWith(const T&... parts) {
    std::ostringstream s;
    (s << ... << parts);
    failed(s.str());
}
#define TORCH_CHECK(condition, ...) \
    do { if (!(condition)) ::at::failedWith(__VA_ARGS__); } while (false)

// While one of these stands, the operations share the work over the PC's cores (at low priority, so
// shhh's window stays quick) and reuse each other's memory; at its end both are let go. `stop`: set
// it from any thread, and the operation under way ends by throwing Interrupted.
struct Interrupted : std::runtime_error { Interrupted() : std::runtime_error("Cancelled") {} };
class Session {
public:
    explicit Session(const std::atomic_bool* stop = nullptr, int threads = 0);   // 0: as many as the processor runs
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    static int cores();
    static bool fast();              // this PC has AVX2 and FMA
    static void useFast(bool on);    // false: the plain kernels, whatever the PC has (tests)
};

struct Storage;
template <class T, int N> class Accessor {
public:
    Accessor(T* p, const int64_t* strides) : m_p(p) { for (int i = 0; i < N; ++i) m_strides[i] = strides[i]; }
    decltype(auto) operator[](int64_t i) const {
        if constexpr (N == 1) return static_cast<const T&>(m_p[i * m_strides[0]]);
        else return Accessor<T, N - 1>(m_p + i * m_strides[0], m_strides + 1);
    }
private:
    T* m_p;
    int64_t m_strides[N];
};

class Tensor {
public:
    Tensor() = default;
    Tensor(std::shared_ptr<Storage> s, Shape sizes, Shape strides, int64_t offset, ScalarType t)
        : m_storage(std::move(s)), m_sizes(std::move(sizes)), m_strides(std::move(strides)), m_offset(offset), m_type(t) {}

    bool defined() const { return bool(m_storage); }
    int64_t dim() const { return int64_t(m_sizes.size()); }
    const Shape& sizes() const { return m_sizes; }
    const Shape& strides() const { return m_strides; }
    int64_t size(int64_t d) const { return m_sizes[size_t(wrap(d))]; }
    int64_t numel() const { int64_t n = 1; for (int64_t s : m_sizes) n *= s; return n; }
    ScalarType scalar_type() const { return m_type; }
    TensorOptions options() const { return TensorOptions(m_type); }
    Device device() const { return kCPU; }
    bool is_floating_point() const { return m_type == kFloat || m_type == kDouble; }
    bool requires_grad() const { return false; }
    bool is_contiguous() const;
    void* data_ptr() const;
    template <class T> T* data_ptr() const { expect(TypeOf<T>::value); return static_cast<T*>(data_ptr()); }
    template <class T, int N> Accessor<T, N> accessor() const {
        expect(TypeOf<T>::value);
        if (dim() != N) failed("Expected another number of dimensions");
        return {static_cast<T*>(data_ptr()), m_strides.vec().data()};
    }
    template <class T> T item() const { return static_cast<T>(number()); }

    // Other views of the same numbers.
    Tensor select(int64_t d, int64_t i) const;
    Tensor operator[](int64_t i) const { return select(0, i); }
    Tensor narrow(int64_t d, int64_t start, int64_t length) const;
    Tensor slice(int64_t d = 0, int64_t start = 0, int64_t end = INT64_MAX, int64_t step = 1) const;
    Tensor permute(const Shape& order) const;
    Tensor transpose(int64_t a, int64_t b) const;
    Tensor t() const { return dim() < 2 ? *this : transpose(0, 1); }
    Tensor unsqueeze(int64_t d) const;
    Tensor squeeze(int64_t d) const;
    Tensor expand(const Shape& sizes) const;
    Tensor unfold(int64_t d, int64_t size, int64_t step) const;
    Tensor diagonal(int64_t offset = 0, int64_t a = 0, int64_t b = 1) const;
    Tensor view(const Shape& sizes) const;       // only where the numbers lie right for it
    Tensor view_as(const Tensor& o) const { return view(o.m_sizes); }
    Tensor reshape(const Shape& sizes) const;    // a view where that works, otherwise a copy
    Tensor flatten(int64_t from = 0, int64_t to = -1) const;
    Tensor unflatten(int64_t d, const Shape& sizes) const;
    std::vector<Tensor> split_with_sizes(const Shape& sizes, int64_t d = 0) const;
    Tensor detach() const { return *this; }

    // Copies.
    Tensor contiguous() const { return is_contiguous() ? *this : clone(); }
    Tensor clone() const;
    Tensor cpu() const { return *this; }
    Tensor to(Device) const { return *this; }
    Tensor to(ScalarType t) const;
    Tensor to(Device, ScalarType t, bool = false, bool copy = false) const { return copy && t == m_type ? clone() : to(t); }
    Tensor index_select(int64_t d, const Tensor& index) const;
    const Tensor& copy_(const Tensor& from) const;
    const Tensor& fill_(double v) const;
    const Tensor& zero_() const { return fill_(0); }

    // Number by number.
    Tensor cos() const;
    Tensor exp() const;
    Tensor log() const;
    Tensor abs() const;
    Tensor sigmoid() const;
    Tensor square() const;
    Tensor round() const;
    Tensor pow(double e) const;
    Tensor clamp_min(double v) const;
    const Tensor& square_() const;
    const Tensor& exp_() const;
    const Tensor& add_(const Tensor& o) const;
    const Tensor& sub_(const Tensor& o) const;
    const Tensor& mul_(const Tensor& o) const;
    const Tensor& mul_(double v) const;
    const Tensor& operator+=(const Tensor& o) const { return add_(o); }
    Tensor sub(const Tensor& o) const;
    Tensor ge(double v) const;
    Tensor le(double v) const;
    const Tensor& logical_and_(const Tensor& o) const;
    bool equal(const Tensor& o) const;

    // Over dimensions.
    Tensor sum() const;
    Tensor sum(const Shape& dims, bool keep = false) const;
    Tensor mean(const Shape& dims, bool keep = false) const;
    Tensor std(const Shape& dims, bool unbiased, bool keep) const;
    Tensor all() const;
    std::tuple<Tensor, Tensor> max(int64_t d) const;
    Tensor argmax(int64_t d) const;
    Tensor softmax(int64_t d) const;
    Tensor cumsum(int64_t d) const;

    // Training only.
    const Tensor& uniform_(double, double) const { unavailable("uniform_"); }
    const Tensor& normal_(double = 0, double = 1) const { unavailable("normal_"); }
    const Tensor& tril_() const { unavailable("tril_"); }
    Tensor expm1() const { unavailable("expm1"); }
    Tensor remainder(double) const { unavailable("remainder"); }
    Tensor log_softmax(int64_t) const { unavailable("log_softmax"); }
    Tensor logsumexp(const Shape&) const { unavailable("logsumexp"); }
    Tensor gather(int64_t, const Tensor&) const { unavailable("gather"); }
    Tensor scatter_add(int64_t, const Tensor&, const Tensor&) const { unavailable("scatter_add"); }
    Tensor index_copy(int64_t, const Tensor&, const Tensor&) const { unavailable("index_copy"); }

    int64_t wrap(int64_t d) const {
        const int64_t n = dim();
        if (d < 0) d += n;
        if (d < 0 || d >= n) failed("There's no such dimension");
        return d;
    }
private:
    void expect(ScalarType t) const { if (t != m_type) failed("Expected another type of number"); }
    double number() const;
    std::shared_ptr<Storage> m_storage;
    Shape m_sizes, m_strides;      // strides in elements
    int64_t m_offset = 0;
    ScalarType m_type = kFloat;
};
using TensorList = std::vector<Tensor>;

Tensor operator+(const Tensor& a, const Tensor& b);
Tensor operator-(const Tensor& a, const Tensor& b);
Tensor operator*(const Tensor& a, const Tensor& b);
Tensor operator/(const Tensor& a, const Tensor& b);
Tensor operator+(const Tensor& a, double b);
Tensor operator-(const Tensor& a, double b);
Tensor operator*(const Tensor& a, double b);
Tensor operator/(const Tensor& a, double b);
inline Tensor operator+(double a, const Tensor& b) { return b + a; }
inline Tensor operator*(double a, const Tensor& b) { return b * a; }
Tensor operator-(double a, const Tensor& b);
inline Tensor operator-(const Tensor& a) { return a * -1.0; }
Tensor operator<(const Tensor& a, double b);
Tensor operator>(const Tensor& a, double b);
std::ostream& operator<<(std::ostream& out, const Tensor& t);

// Making tensors.
Tensor empty(const Shape& sizes, TensorOptions o = {});
inline Tensor empty_like(const Tensor& t) { return empty(t.sizes(), t.options()); }
Tensor zeros(const Shape& sizes, TensorOptions o = {});
Tensor arange(double end, TensorOptions o);
Tensor arange(double start, double end, TensorOptions o);
Tensor from_blob(void* data, const Shape& sizes, TensorOptions o);     // the numbers stay the caller's
Tensor tensor(const std::vector<float>& v);
Tensor tensor(const std::vector<int64_t>& v, TensorOptions o);
Tensor cat(const TensorList& parts, int64_t d = 0);
Tensor stack(const TensorList& parts, int64_t d = 0);
std::vector<Tensor> meshgrid(const TensorList& axes, const std::string& indexing);
Tensor constant_pad_nd(const Tensor& x, const Shape& pad);             // zeros; the last dimension's pair first

// The network.
Tensor linear(const Tensor& x, const Tensor& weight, const Tensor& bias);
Tensor matmul(const Tensor& a, const Tensor& b);
Tensor& bmm_out(Tensor& out, const Tensor& a, const Tensor& b);
Tensor conv2d(const Tensor& x, const Tensor& weight, const Tensor& bias, const Shape& stride, const Shape& padding);
Tensor conv_transpose1d(const Tensor& x, const Tensor& weight, const Tensor& bias, int64_t stride);
Tensor group_norm(const Tensor& x, int64_t groups, const Tensor& weight, const Tensor& bias);
Tensor gelu(const Tensor& x);
const Tensor& gelu_(const Tensor& x);
Tensor rsqrt(const Tensor& x);
Tensor scaled_dot_product_attention(const Tensor& q, const Tensor& k, const Tensor& v);
Tensor fft_rfft(const Tensor& x, std::optional<int64_t> n, int64_t d, const char* norm);
Tensor diag_embed(const Tensor& x);
inline Tensor dropout(const Tensor& x, double, bool train) { if (train) unavailable("dropout"); return x; }
inline Tensor feature_dropout(const Tensor& x, double p, bool train) { return dropout(x, p, train); }

// Training only, or the reference network without weights.
inline Tensor randn(const Shape&, TensorOptions = {}) { unavailable("randn"); }
inline Tensor softplus(const Tensor&) { unavailable("softplus"); }
inline Tensor logaddexp(const Tensor&, const Tensor&) { unavailable("logaddexp"); }
inline Tensor where(const Tensor&, const Tensor&, const Tensor&) { unavailable("where"); }
inline Tensor linspace(double, double, int64_t, TensorOptions = {}) { unavailable("linspace"); }
inline Tensor hann_window(int64_t, TensorOptions = {}) { unavailable("hann_window"); }
inline Tensor pow(double, const Tensor&) { unavailable("pow"); }
inline Tensor minimum(const Tensor&, const Tensor&) { unavailable("minimum"); }
inline Tensor logit(const Tensor&) { unavailable("logit"); }
inline Tensor tril_indices(int64_t, int64_t, int64_t, TensorOptions) { unavailable("tril_indices"); }
inline Tensor avg_pool2d(const Tensor&, const Shape&) { unavailable("avg_pool2d"); }
inline Tensor batch_norm(const Tensor&, const Tensor&, const Tensor&, const Tensor&, const Tensor&, bool, double, double, bool) { unavailable("batch_norm"); }
inline std::tuple<Tensor, Tensor> gru(const Tensor&, const Tensor&, const TensorList&, bool, int64_t, double, bool, bool, bool) { unavailable("gru"); }

} // namespace at
