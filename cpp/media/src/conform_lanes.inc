// The kernels of conform_lanes.h, included once for each set of instructions, with kLanes of it.

typedef float F __attribute__((ext_vector_type(kLanes)));
typedef float Fu __attribute__((ext_vector_type(kLanes), aligned(4)));
typedef int32_t I __attribute__((ext_vector_type(kLanes)));

static inline F load(const float* at) { return *reinterpret_cast<const Fu*>(at); }
static inline void store(float* at, F v) { *reinterpret_cast<Fu*>(at) = v; }
static inline F least(F a, F b) { return a < b ? a : b; }
static inline F most(F a, F b) { return a > b ? a : b; }
static inline F held(F v) { return least(most(v, F(0.0f)), F(1.0f)); }

static void widen(const uint8_t* row, bool wide, size_t n, float* out) {
    if (wide) {
        const auto* at = reinterpret_cast<const Two*>(row);
        for (size_t i = 0; i < n; ++i) out[i] = float(at[i]);
    } else {
        for (size_t i = 0; i < n; ++i) out[i] = float(row[i]);
    }
}

static void spread(const float* narrow, size_t of, bool centred, size_t n, float* out) {
    // Two samples of the picture for each of the colour's, `a` and `b` of the way to the next.
    const float a = centred ? 0.25f : 0.0f, b = centred ? 0.75f : 0.5f;
    float* to = out;
    if (centred) *to++ = narrow[0], --n;
    const size_t whole = n / 2 < of ? n / 2 : of - 1;
    for (size_t i = 0; i < whole; ++i) {
        const float d = narrow[i + 1] - narrow[i];
        to[2 * i] = narrow[i] + d * a;
        to[2 * i + 1] = narrow[i] + d * b;
    }
    for (size_t x = 2 * whole; x < n; ++x) {
        const size_t i = x / 2, next = i + 1 < of ? i + 1 : of - 1;
        to[x] = narrow[i] + (narrow[next] - narrow[i]) * (x & 1 ? b : a);
    }
}

static void colours(const Matrix& m, const float* y, const float* const cb[2], const float* const cr[2], float share, size_t n, float* r, float* g, float* b) {
    for (size_t x = 0; x < n; x += kLanes) {
        const F u0 = load(cb[0] + x), v0 = load(cr[0] + x);
        const F u = (u0 + (load(cb[1] + x) - u0) * share - m.middle) * m.chroma, v = (v0 + (load(cr[1] + x) - v0) * share - m.middle) * m.chroma;
        const F l = (load(y + x) - m.black) * m.luma;
        store(r + x, held(l + m.r * v));
        store(g + x, held(l - m.gr * v - m.gb * u));
        store(b + x, held(l + m.b * u));
    }
}

// c[0] + c[1] x + c[2] x^2 ...
template <size_t N>
static inline F series(const float (&c)[N], F x) {
    F v = c[N - 1];
    for (size_t i = N - 1; i-- > 0;) v = v * x + c[i];
    return v;
}
static inline F root(F v) { return __builtin_elementwise_sqrt(v); }

// The curves of conform.cpp, each fitted where it bends, so that a byte is off by 0.05 at most (conform_lanes.cpp has the numbers).
static inline F linear(F v) { return v <= 0.04045f ? v * (1 / 12.92f) : series(ir::kSrgbLinear, v); }
static inline F encoded(F v) { return v <= 0.0031308f ? v * 12.92f : least(series(ir::kSrgbEncoded, root(root(v))), F(1.0f)); }
static inline F hlg(F v) { return v <= 0.5f ? v * v * (1 / 3.0f) : series(kHlg, v); }
static inline F pq(F v) {
    const F fourth = series(kPq, v), half = fourth * fourth;
    return half * half;
}

static void light(const Light& l, size_t n, float* r, float* g, float* b) {
    for (size_t x = 0; x < n; x += kLanes) {
        F R = load(r + x), G = load(g + x), B = load(b + x);
        if (l.curve == Light::Curve::Sdr) {
            R = linear(R), G = linear(G), B = linear(B);
        } else {  // 1 is the screen's peak
            F gain = 1.0f;
            if (l.curve == Light::Curve::Hlg) {
                R = hlg(R), G = hlg(G), B = hlg(B);
                gain = series(kScreensOwn, root(root(root(most(0.2627f * R + 0.6780f * G + 0.0593f * B, F(kScreensOwnFrom))))));
            } else {
                R = pq(R), G = pq(G), B = pq(B);
            }
            const F brightest = most(most(R, G), B) * gain;
            gain *= l.screen / (series(kRolled, root(least(most(brightest, F(kRolledFrom)), F(1.0f)))) * most(brightest, F(1.0f)));
            R *= gain, G *= gain, B *= gain;
        }
        const float* m = l.gamut;
        store(r + x, encoded(held(m[0] * R + m[1] * G + m[2] * B)));
        store(g + x, encoded(held(m[3] * R + m[4] * G + m[5] * B)));
        store(b + x, encoded(held(m[6] * R + m[7] * G + m[8] * B)));
    }
}

static void bytes(const float* r, const float* g, const float* b, const float* alpha, const float* m, const float up[8], size_t n, uint8_t* out) {
    F add;
    for (size_t k = 0; k < kLanes; ++k) add[k] = up[k & 7];  // kLanes is 4, 8 or 16: of 4 every other one begins in the middle
    F after = add;
    if (kLanes == 4)
        for (size_t k = 0; k < kLanes; ++k) after[k] = up[k + 4];
    alignas(64) uint8_t last[4 * kLanes];
    for (size_t x = 0; x < n; x += kLanes) {
        F R = load(r + x), G = load(g + x), B = load(b + x);
        if (m) {
            const F red = held(m[0] * R + m[1] * G + m[2] * B + m[3]), green = held(m[4] * R + m[5] * G + m[6] * B + m[7]);
            B = held(m[8] * R + m[9] * G + m[10] * B + m[11]), R = red, G = green;
        }
        const F more = x / kLanes & 1 ? after : add;
        const I v = __builtin_convertvector(R * 255.0f + more, I) | __builtin_convertvector(G * 255.0f + more, I) << 8 |
                    __builtin_convertvector(B * 255.0f + more, I) << 16 | __builtin_convertvector(load(alpha + x) * 255.0f + 0.5f, I) << 24;
        const bool whole = x + kLanes <= n;
        std::memcpy(whole ? out + 4 * x : last, &v, sizeof v);
        if (!whole) std::memcpy(out + 4 * x, last, 4 * (n - x));
    }
}

static constexpr Kernels kKernels{widen, spread, colours, light, bytes};
