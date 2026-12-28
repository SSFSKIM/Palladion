// The kernels of halve_lanes.h, included once for each set of instructions, with kLanes and firsts() and seconds() of it.

typedef float F __attribute__((ext_vector_type(kLanes)));
typedef std::int32_t I __attribute__((ext_vector_type(kLanes)));
typedef std::uint8_t B __attribute__((ext_vector_type(kLanes)));
constexpr std::size_t kTexels = kLanes / 4;

template <class V, class T>
static inline V load(const T* at) {
  V v;
  std::memcpy(&v, at, sizeof v);
  return v;
}
template <class V, class T>
static inline void store(T* at, V v) { std::memcpy(at, &v, sizeof v); }
static inline F least(F a, F b) { return a < b ? a : b; }
static inline F most(F a, F b) { return a > b ? a : b; }
static inline F root(F v) { return __builtin_elementwise_sqrt(v); }
template <std::size_t N>
static inline F series(const float (&c)[N], F x) {
  F v = c[N - 1];
  for (std::size_t i = N - 1; i-- > 0;) v = v * x + c[i];
  return v;
}
/// All ones where a lane is an alpha.
static inline I alphas() {
  I m;
  for (std::size_t k = 0; k < kLanes; ++k) m[k] = k % 4 == 3 ? -1 : 0;
  return m;
}
/// Each texel's alpha in all four of its lanes.
static inline F alpha_of(F v) {
  for (std::size_t t = 0; t < kTexels; ++t) v[4 * t] = v[4 * t + 1] = v[4 * t + 2] = v[4 * t + 3];
  return v;
}

template <bool light>
static inline F texels(const std::uint8_t* at) {
  const F v = __builtin_convertvector(load<B>(at), F) * (1.0f / 255.0f);
  if constexpr (!light) return v;
  return alphas() ? v : v <= 0.04045f ? v * (1 / 12.92f) : series(ir::kSrgbLinear, v);
}
template <bool light>
static inline F texels(const float* at) { return load<F>(at); }

/// Whether every alpha is whole.
template <class T>
static inline bool opaque(const T* at, std::size_t n) {
  T low = at[3];
  for (std::size_t i = 1; i < n; ++i) low = at[4 * i + 3] < low ? at[4 * i + 3] : low;
  return low == T(sizeof(T) == 1 ? 255 : 1);
}

enum class Mean { Numbers, Light, Opaque };  // Light whose alphas are all 1

template <Mean mean, class T>
static void rows(const T* a, const T* b, std::size_t n, float* made, std::uint8_t* bytes) {
  constexpr bool light = mean != Mean::Numbers;
  // Whole vectors of made texels, the last begun early; fewer than one go through room of their own.
  if (n < kTexels) {
    T side[2][8 * kTexels] = {};
    std::memcpy(side[0], a, 8 * n * sizeof(T)), std::memcpy(side[1], b, 8 * n * sizeof(T));
    float m[kLanes];
    std::uint8_t c[kLanes];
    rows<mean>(side[0], side[1], kTexels, m, c);
    std::memcpy(made, m, 4 * n * sizeof(float)), std::memcpy(bytes, c, 4 * n);
    return;
  }
  for (std::size_t x = 0; x < n; x += kTexels) {
    if (x + kTexels > n) x = n - kTexels;
    F sum = 0.0f, plain = 0.0f;
    for (const T* row : {a, b}) {
      const F v = texels<light>(row + 8 * x), w = texels<light>(row + 8 * x + kLanes);
      for (const F t : {firsts(v, w), seconds(v, w)}) {
        if constexpr (mean == Mean::Light) sum += t * (alphas() ? F(1.0f) : alpha_of(t)) * 0.25f, plain += t * 0.25f;
        else sum += t * 0.25f;
      }
    }
    if constexpr (mean == Mean::Light) {
      const F alpha = alpha_of(sum);
      sum = alphas() ? sum : alpha > 0.0f ? sum / alpha : plain;
    }
    F code = sum;
    if constexpr (light) {
      const F v = least(most(sum, F(0.0f)), F(1.0f));
      code = alphas() ? sum : v <= 0.0031308f ? v * 12.92f : series(ir::kSrgbEncoded, root(root(v)));
    }
    store(made + 4 * x, sum);
    store(bytes + 4 * x, __builtin_convertvector(__builtin_convertvector(least(most(code, F(0.0f)), F(1.0f)) * 255.0f + 0.5f, I), B));
  }
}
template <class T>
static void any(const T* a, const T* b, std::size_t n, bool light, float* made, std::uint8_t* bytes) {
  if (!light) rows<Mean::Numbers>(a, b, n, made, bytes);
  else if (opaque(a, 2 * n) && opaque(b, 2 * n)) rows<Mean::Opaque>(a, b, n, made, bytes);
  else rows<Mean::Light>(a, b, n, made, bytes);
}
static constexpr Halve kHalve{any<std::uint8_t>, any<float>};
