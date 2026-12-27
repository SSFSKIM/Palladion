#include "palladion/media/conform.h"

#include "palladion/ir/footage.h"

#include <algorithm>
#include <cmath>

namespace palladion::media {

int64_t sourceFrame(const ClipTiming& c, int64_t k) {
    return ir::source_frame({c.frames, c.rate.num, c.rate.den, c.slot, c.master.num, c.master.den, c.pinned}, k);
}

namespace {

using Vec = std::array<double, 3>;
using Mat = std::array<Vec, 3>;

Vec operator*(const Mat& m, const Vec& v) {
    Vec r{};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) r[size_t(i)] += m[size_t(i)][size_t(j)] * v[size_t(j)];
    return r;
}
Mat operator*(const Mat& a, const Mat& b) {
    Mat r{};
    for (size_t i = 0; i < 3; ++i)
        for (size_t j = 0; j < 3; ++j)
            for (size_t k = 0; k < 3; ++k) r[i][j] += a[i][k] * b[k][j];
    return r;
}
Mat inverse(const Mat& m) {
    Mat r{};
    double det = 0;
    for (size_t i = 0; i < 3; ++i)
        for (size_t j = 0; j < 3; ++j)
            r[j][i] = m[(i + 1) % 3][(j + 1) % 3] * m[(i + 2) % 3][(j + 2) % 3] -
                      m[(i + 1) % 3][(j + 2) % 3] * m[(i + 2) % 3][(j + 1) % 3];
    for (size_t j = 0; j < 3; ++j) det += m[0][j] * r[j][0];
    for (Vec& row : r)
        for (double& x : row) x /= det;
    return r;
}

// Chromaticities of red, green and blue, all with the D65 white.
struct Primaries {
    double rx, ry, gx, gy, bx, by;
};
std::optional<Primaries> primariesOf(uint8_t code) {
    switch (code) {
        case 1: case 2: return Primaries{0.640, 0.330, 0.300, 0.600, 0.150, 0.060};  // BT.709; unstated
        case 5: return Primaries{0.640, 0.330, 0.290, 0.600, 0.150, 0.060};          // BT.601, 625 lines
        case 6: case 7: return Primaries{0.630, 0.340, 0.310, 0.595, 0.155, 0.070};  // BT.601, 525 lines
        case 9: return Primaries{0.708, 0.292, 0.170, 0.797, 0.131, 0.046};          // BT.2020
        case 12: return Primaries{0.680, 0.320, 0.265, 0.690, 0.150, 0.060};         // Display P3
        default: return std::nullopt;
    }
}
Mat toXyz(const Primaries& p) {
    const auto xyz = [](double x, double y) { return Vec{x / y, 1, (1 - x - y) / y}; };
    const Vec r = xyz(p.rx, p.ry), g = xyz(p.gx, p.gy), b = xyz(p.bx, p.by), w = xyz(0.3127, 0.3290);
    Mat m{};
    for (size_t i = 0; i < 3; ++i) m[i] = {r[i], g[i], b[i]};
    const Vec s = inverse(m) * w;
    for (Vec& row : m)
        for (size_t j = 0; j < 3; ++j) row[j] *= s[j];
    return m;
}

struct Weights {
    double kr, kb;
};
std::optional<Weights> weightsOf(uint8_t matrix) {
    switch (matrix) {
        case 0: return Weights{0, 0};  // RGB, which takes none
        case 1: return Weights{0.2126, 0.0722};
        case 5: case 6: return Weights{0.299, 0.114};
        case 9: return Weights{0.2627, 0.0593};
        default: return std::nullopt;
    }
}

// What a transfer's code values are as light, where 1 is a white sheet of paper as SDR shows it: for HDR, of a screen of
// kPeak cd/m2, on which paper is at kPaper (BT.2408). HLG's screen gives its light an exponent by its own luminance (BT.2100).
constexpr double kPeak = 1000, kPaper = 203, kScreen = kPeak / kPaper;
bool isHdr(uint8_t transfer) { return transfer == 16 || transfer == 18; }
double pqLight(double v) {  // of 10,000 cd/m2
    const double e = std::pow(v, 32 / 2523.0);
    return std::pow(std::max(e - 3424 / 4096.0, 0.0) / (2413 / 128.0 - 2392 / 128.0 * e), 16384 / 2610.0);
}
double pqCode(double light) {
    const double e = std::pow(light, 2610 / 16384.0);
    return std::pow((3424 / 4096.0 + 2413 / 128.0 * e) / (1 + 2392 / 128.0 * e), 2523 / 32.0);
}
double hlgScene(double v) { return v <= 0.5 ? v * v / 3 : (std::exp((v - 0.55991073) / 0.17883277) + 0.28466892) / 12; }

// BT.2390's curve from that screen to SDR's, by the brightest of a colour's three: what is under about half of paper white
// stays as it is, paper comes to 0.79 of it, and the screen's peak to it. The share of its light that a colour keeps.
double rolled(double brightest) {
    static const double top = pqCode(kPeak / 10000), most = pqCode(kPaper / 10000) / top, knee = 1.5 * most - 0.5;
    const double e = pqCode(std::min(brightest * kPaper, kPeak) / 10000) / top;
    if (e <= knee) return 1;
    const double t = (e - knee) / (1 - knee), t2 = t * t, t3 = t2 * t;
    const double p = (2 * t3 - 3 * t2 + 1) * knee + (t3 - 2 * t2 + t) * (1 - knee) + (3 * t2 - 2 * t3) * most;
    return pqLight(p * top) * 10000 / kPaper / brightest;
}

double linear(double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); }
double encoded(double v) { return v <= 0.0031308 ? v * 12.92 : 1.055 * std::pow(v, 1 / 2.4) - 0.055; }

// Whether its colours go through linear light: they have other primaries, or are HDR.
bool throughLight(const ClipColour& c) { return (c.primaries != 1 && c.primaries != 2) || isHdr(c.transfer); }
Mat gamutOf(const ClipColour& c) {
    return inverse(toXyz(*primariesOf(1))) * toXyz(primariesOf(c.primaries).value_or(*primariesOf(1)));
}
// The light of encoded R'G'B', in their own primaries, as an SDR screen is to show it.
Vec shown(Vec v, uint8_t transfer) {
    if (!isHdr(transfer)) {
        for (double& e : v) e = linear(e);
        return v;
    }
    for (double& e : v) e = transfer == 18 ? hlgScene(e) * kScreen : pqLight(e) * 10000 / kPaper;
    if (transfer == 18) {
        const double gain = std::pow((0.2627 * v[0] + 0.6780 * v[1] + 0.0593 * v[2]) / kScreen, 0.2);
        for (double& e : v) e *= gain;
    }
    const double brightest = std::max({v[0], v[1], v[2]}), keeps = brightest > 0 ? rolled(brightest) : 1;
    for (double& e : v) e *= keeps;
    return v;
}

}  // namespace

std::string validate(const ClipColour& c) {
    const auto n = [](uint8_t v) { return std::to_string(int(v)); };
    if (!primariesOf(c.primaries)) return "colour primaries " + n(c.primaries) + " are not read";
    // BT.709, unstated, BT.601, sRGB, and BT.2020 at 10 and 12 bits: one family, shown alike. Beside them PQ and HLG.
    static constexpr uint8_t kSdr[] = {1, 2, 6, 13, 14, 15};
    if (!isHdr(c.transfer) && std::find(std::begin(kSdr), std::end(kSdr), c.transfer) == std::end(kSdr))
        return "the transfer characteristics " + n(c.transfer) + " are not read";
    if (!weightsOf(c.matrix)) return "matrix coefficients " + n(c.matrix) + " are not read";
    if (c.chromaLocation > 2) return "chroma location " + n(c.chromaLocation) + " is not read";
    return {};
}

namespace {

double sample(const ClipPlane& plane, int bits, uint32_t x, uint32_t y) {
    const uint8_t* row = plane.at + size_t(y) * plane.pitch;
    return bits == 10 ? double(row[2 * x] | row[2 * x + 1] << 8) : double(row[x]);
}

}  // namespace

std::vector<uint8_t> brightness(const ClipPlanes& p) {
    const size_t bytes = p.bits == 10 ? 2 : 1;
    std::vector<uint8_t> out(size_t(p.width) * p.height * bytes);
    uint8_t* to = out.data();
    for (uint32_t y = 0; y < p.height; ++y)
        for (uint32_t x = 0; x < p.width; ++x, to += bytes) {
            const auto v = uint32_t(0.2126 * sample(p.cr, p.bits, x, y) + 0.7152 * sample(p.luma, p.bits, x, y) + 0.0722 * sample(p.cb, p.bits, x, y) + 0.5);
            to[0] = uint8_t(v);
            if (bytes == 2) to[1] = uint8_t(v >> 8);
        }
    return out;
}

double alphaAt(const ClipPlanes& p, uint32_t x, uint32_t y) {
    if (!p.alpha.at) return 1;
    const double scale = p.alphaBits == 10 ? 4 : 1, v = sample(p.alpha, p.alphaBits, x, y);
    return p.alphaFull ? v / (p.alphaBits == 10 ? 1023 : 255) : std::clamp((v - 16 * scale) / (219 * scale), 0.0, 1.0);
}

std::vector<float> toRgb(const ClipPlanes& p, const ClipColour& c, const ColourMatch& match) {
    const Weights w = weightsOf(c.matrix).value_or(Weights{0.2126, 0.0722});
    const double scale = p.bits == 10 ? 4 : 1, most = p.bits == 10 ? 1023 : 255;
    const double black = c.fullRange ? 0 : 16 * scale, lumaSpan = c.fullRange ? most : 219 * scale,
                 chromaSpan = c.fullRange ? most : 224 * scale, middle = 128 * scale;
    const uint32_t cw = p.halfAcross ? (p.width + 1) / 2 : p.width, ch = p.halfDown ? (p.height + 1) / 2 : p.height;
    // Where luma sample (x, y) falls among the chroma samples, in their own index.
    const double ox = c.chromaLocation == 1 ? 0.5 : 0, oy = c.chromaLocation == 2 ? 0 : 0.5;
    const auto among = [](double v, double o, bool half) { return half ? (v - o) / 2 : v; };
    const auto place = [](double v, uint32_t n, uint32_t* a, uint32_t* b) {
        v = std::clamp(v, 0.0, double(n - 1));
        *a = uint32_t(v), *b = std::min(*a + 1, n - 1);
        return v - *a;
    };
    const bool convert = throughLight(c);
    const Mat gamut = convert ? gamutOf(c) : Mat{};

    std::vector<float> out(size_t(p.width) * p.height * 3);
    for (uint32_t y = 0; y < p.height; ++y) {
        uint32_t y0, y1;
        const double fy = place(among(y, oy, p.halfDown), ch, &y0, &y1);
        for (uint32_t x = 0; x < p.width; ++x) {
            uint32_t x0, x1;
            const double fx = place(among(x, ox, p.halfAcross), cw, &x0, &x1);
            const auto chroma = [&](const ClipPlane& plane) {
                const auto s = [&](uint32_t cx, uint32_t cy) { return sample(plane, p.bits, cx, cy); };
                return (((s(x0, y0) * (1 - fx) + s(x1, y0) * fx) * (1 - fy) + (s(x0, y1) * (1 - fx) + s(x1, y1) * fx) * fy) -
                        middle) / chromaSpan;
            };
            const double luma = (sample(p.luma, p.bits, x, y) - black) / lumaSpan;
            Vec v;
            if (c.matrix == 0) {
                v = {(sample(p.cr, p.bits, x, y) - black) / lumaSpan, luma, (sample(p.cb, p.bits, x, y) - black) / lumaSpan};
            } else {
                v[0] = luma + 2 * (1 - w.kr) * chroma(p.cr);
                v[2] = luma + 2 * (1 - w.kb) * chroma(p.cb);
                v[1] = (luma - w.kr * v[0] - w.kb * v[2]) / (1 - w.kr - w.kb);
            }
            const double alpha = p.premultiplied ? alphaAt(p, x, y) : 1;
            for (double& e : v) e = alpha > 0 ? std::clamp(e / alpha, 0.0, 1.0) : 0;
            if (convert) {
                v = gamut * shown(v, c.transfer);
                for (double& e : v) e = encoded(std::clamp(e, 0.0, 1.0));
            }
            for (size_t i = 0; i < 3; ++i) {
                const float* m = match.data() + 4 * i;
                out[(size_t(y) * p.width + x) * 3 + i] =
                    float(std::clamp(m[0] * v[0] + m[1] * v[1] + m[2] * v[2] + m[3], 0.0, 1.0));
            }
        }
    }
    return out;
}

namespace {

// A plane's row as floats.
void widen(const ClipPlane& plane, size_t y, int bits, size_t n, float* out) {
    const uint8_t* row = plane.at + y * plane.pitch;
    if (bits == 10)
        for (size_t i = 0; i < n; ++i) out[i] = float(row[2 * i] | row[2 * i + 1] << 8);
    else
        for (size_t i = 0; i < n; ++i) out[i] = float(row[i]);
}

// f over 0 to 1, read between its values. `Root`: by the root of x, for a function that is steep at 0.
template <bool Root>
class Curve {
public:
    template <class F>
    explicit Curve(F f) {
        for (int i = 0; i <= kSteps; ++i) at_[i] = float(f(Root ? double(i) * i / (double(kSteps) * kSteps) : double(i) / kSteps));
        at_[kSteps + 1] = at_[kSteps];
    }
    float operator()(float x) const {
        const float place = (Root ? std::sqrt(x) : x) * float(kSteps);
        const int i = int(place);
        return at_[i] + (at_[i + 1] - at_[i]) * (place - float(i));
    }

private:
    static constexpr int kSteps = 4096;
    float at_[kSteps + 2];
};

// `shown`, the gamut and the encoding, for a picture's worth of pixels.
class ThroughLight {
public:
    explicit ThroughLight(const ClipColour& c) : hlg_(c.transfer == 18), hdr_(isHdr(c.transfer)), light_(c.transfer == 18 ? hlg() : c.transfer == 16 ? pq() : sdr()) {
        const Mat m = gamutOf(c);
        for (size_t i = 0; i < 9; ++i) gamut_[i] = float(m[i / 3][i % 3]);
    }
    void operator()(float& r, float& g, float& b) const {
        float R = light_(r), G = light_(g), B = light_(b);  // of HDR, 1 is the screen's peak
        if (hdr_) {
            float gain = hlg_ ? ootf()(0.2627f * R + 0.6780f * G + 0.0593f * B) : 1.0f;
            const float brightest = std::max({R, G, B}) * gain;
            gain *= roll()(std::min(brightest, 1.0f)) * float(kScreen) / std::max(brightest, 1.0f);
            R *= gain, G *= gain, B *= gain;
        }
        const auto out = [&](const float* m) { return encode()(std::min(std::max(m[0] * R + m[1] * G + m[2] * B, 0.0f), 1.0f)); };
        r = out(gamut_), g = out(gamut_ + 3), b = out(gamut_ + 6);
    }

private:
    static const Curve<false>& sdr() { static const Curve<false> c(linear); return c; }
    static const Curve<false>& hlg() { static const Curve<false> c(hlgScene); return c; }
    static const Curve<false>& pq() { static const Curve<false> c([](double v) { return pqLight(v) * 10000 / kPeak; }); return c; }
    static const Curve<true>& ootf() { static const Curve<true> c([](double y) { return std::pow(y, 0.2); }); return c; }
    static const Curve<true>& roll() { static const Curve<true> c([](double v) { return v > 0 ? rolled(v * kScreen) : 1; }); return c; }
    static const Curve<true>& encode() { static const Curve<true> c(encoded); return c; }
    const bool hlg_, hdr_;
    const Curve<false>& light_;
    float gamut_[9];
};

// The threshold above which a value between two bytes becomes the upper one: Bayer's of 8 by 8, so that the means of a
// deeper file's slow gradients are kept.
constexpr std::array<std::array<float, 8>, 8> kThresholds = [] {
    std::array<std::array<float, 8>, 8> out{};
    for (uint32_t y = 0; y < 8; ++y)
        for (uint32_t x = 0; x < 8; ++x) {
            uint32_t v = 0;
            for (uint32_t bit = 0; bit < 3; ++bit) v |= (((x ^ y) >> bit & 1) << (5 - 2 * bit)) | ((y >> bit & 1) << (4 - 2 * bit));
            out[y][x] = (float(v) + 0.5f) / 64;
        }
    return out;
}();

}  // namespace

void toRgba(const ClipPlanes& p, const ClipColour& c, const ColourMatch& match, uint8_t* out) {
    const size_t w = p.width, cw = p.halfAcross ? (p.width + 1) / 2 : w, ch = p.halfDown ? (p.height + 1) / 2 : p.height;
    std::optional<ThroughLight> light;
    if (throughLight(c)) light.emplace(c);
    const Weights kw = weightsOf(c.matrix).value_or(Weights{0.2126, 0.0722});
    const float scale = p.bits == 10 ? 4 : 1, most = p.bits == 10 ? 1023 : 255;
    const float black = c.fullRange ? 0 : 16 * scale, luma = 1 / (c.fullRange ? most : 219 * scale),
                chroma = 1 / (c.fullRange ? most : 224 * scale), middle = 128 * scale;
    const float r = float(2 * (1 - kw.kr)), b = float(2 * (1 - kw.kb)), kg = float(1 - kw.kr - kw.kb),
                gr = float(kw.kr) * r / kg, gb = float(kw.kb) * b / kg;
    // Each chroma row spread to the luma samples once, and mixed for the rows between two.
    std::vector<float> narrow(cw), y(w), cb(w), cr(w), red(w), green(w), blue(w), up(w), alpha(w, 1.0f);
    const bool rgb = c.matrix == 0;
    struct Row {
        size_t at = SIZE_MAX;
        std::vector<float> cb, cr;
    };
    Row rows[2]{{SIZE_MAX, std::vector<float>(w), std::vector<float>(w)}, {SIZE_MAX, std::vector<float>(w), std::vector<float>(w)}};
    const auto row = [&](size_t at) -> const Row& {
        Row& to = rows[at & 1];
        if (to.at == at) return to;
        to.at = at;
        for (size_t k = 0; k < 2; ++k) {
            widen(k ? p.cr : p.cb, at, p.bits, cw, narrow.data());
            float* wide = (k ? to.cr : to.cb).data();
            const auto mean = [&](size_t i, float share) {
                const size_t next = std::min(i + 1, cw - 1);
                return narrow[i] + (narrow[next] - narrow[i]) * share;
            };
            if (!p.halfAcross) {
                std::copy_n(narrow.data(), w, wide);
            } else if (c.chromaLocation == 1) {
                wide[0] = narrow[0];
                for (size_t x = 1; x < w; ++x) wide[x] = mean((x - 1) / 2, x & 1 ? 0.25f : 0.75f);
            } else {
                for (size_t x = 0; x < w; ++x) wide[x] = mean(x / 2, x & 1 ? 0.5f : 0.0f);
            }
        }
        return to;
    };
    for (size_t at = 0; at < p.height; ++at) {
        const auto held = [](float v) { return std::min(std::max(v, 0.0f), 1.0f); };
        if (p.alpha.at) {
            widen(p.alpha, at, p.alphaBits, w, alpha.data());
            const float s = p.alphaBits == 10 ? 4 : 1, least = p.alphaFull ? 0 : 16 * s, span = 1 / (p.alphaFull ? (p.alphaBits == 10 ? 1023.0f : 255.0f) : 219 * s);
            for (size_t x = 0; x < w; ++x) alpha[x] = held((alpha[x] - least) * span);
        }
        const double place = !p.halfDown ? double(at) : std::clamp((double(at) - (c.chromaLocation == 2 ? 0 : 0.5)) / 2, 0.0, double(ch - 1));
        const size_t above = size_t(place);
        const float share = float(place - double(above));
        if (!rgb) {
            const Row &one = row(above), &two = share > 0 ? row(std::min(above + 1, ch - 1)) : one;
            for (size_t x = 0; x < w; ++x) cb[x] = (one.cb[x] + (two.cb[x] - one.cb[x]) * share - middle) * chroma;
            for (size_t x = 0; x < w; ++x) cr[x] = (one.cr[x] + (two.cr[x] - one.cr[x]) * share - middle) * chroma;
        }
        widen(p.luma, at, p.bits, w, y.data());
        uint8_t* to = out + at * w * 4;
        const float* m = match.data();
        if (rgb) {
            widen(p.cr, at, p.bits, w, cr.data()), widen(p.cb, at, p.bits, w, cb.data());
            for (size_t x = 0; x < w; ++x) red[x] = held((cr[x] - black) * luma), green[x] = held((y[x] - black) * luma), blue[x] = held((cb[x] - black) * luma);
        } else {
            for (size_t x = 0; x < w; ++x) {
                const float l = (y[x] - black) * luma;
                const float R = held(l + r * cr[x]), G = held(l - gr * cr[x] - gb * cb[x]), B = held(l + b * cb[x]);
                red[x] = R, green[x] = G, blue[x] = B;
            }
        }
        if (p.premultiplied)
            for (size_t x = 0; x < w; ++x) {
                const float whole = alpha[x] > 0 ? 1 / alpha[x] : 0;
                red[x] = std::min(red[x] * whole, 1.0f), green[x] = std::min(green[x] * whole, 1.0f), blue[x] = std::min(blue[x] * whole, 1.0f);
            }
        if (light)
            for (size_t x = 0; x < w; ++x) (*light)(red[x], green[x], blue[x]);
        const std::array<float, 8>& row8 = kThresholds[at & 7];
        for (size_t x = 0; x < w; ++x) up[x] = p.bits > 8 ? row8[x & 7] : 0.5f;
        for (size_t x = 0; x < w; ++x) {
            const float R = red[x], G = green[x], B = blue[x];
            to[4 * x] = uint8_t(int32_t(held(m[0] * R + m[1] * G + m[2] * B + m[3]) * 255.0f + up[x]));
            to[4 * x + 1] = uint8_t(int32_t(held(m[4] * R + m[5] * G + m[6] * B + m[7]) * 255.0f + up[x]));
            to[4 * x + 2] = uint8_t(int32_t(held(m[8] * R + m[9] * G + m[10] * B + m[11]) * 255.0f + up[x]));
            to[4 * x + 3] = uint8_t(int32_t(alpha[x] * 255.0f + 0.5f));
        }
    }
}

ColourMatch fitColourMatch(std::span<const float> got, std::span<const float> wanted) {
    const size_t n = std::min(got.size(), wanted.size()) / 3;
    if (n == 0) return kNoMatch;
    // Normal equations of wanted - got = D (got, 1), with the ridge on D: the fit is of the difference to the identity.
    std::array<std::array<double, 7>, 4> a{};
    for (size_t p = 0; p < n; ++p) {
        const double x[4] = {got[3 * p], got[3 * p + 1], got[3 * p + 2], 1};
        for (size_t i = 0; i < 4; ++i) {
            for (size_t j = 0; j < 4; ++j) a[i][j] += x[i] * x[j];
            for (size_t c = 0; c < 3; ++c) a[i][4 + c] += x[i] * (wanted[3 * p + c] - got[3 * p + c]);
        }
    }
    for (size_t i = 0; i < 4; ++i) a[i][i] += 1e-2 * double(n);
    for (size_t i = 0; i < 4; ++i) {  // Gauss-Jordan; the matrix is positive definite, so no pivoting
        const double d = a[i][i];
        for (double& v : a[i]) v /= d;
        for (size_t r = 0; r < 4; ++r) {
            if (r == i) continue;
            const double f = a[r][i];
            for (size_t k = 0; k < 7; ++k) a[r][k] -= f * a[i][k];
        }
    }
    ColourMatch m = kNoMatch;
    for (size_t c = 0; c < 3; ++c)
        for (size_t i = 0; i < 4; ++i) m[4 * c + i] += float(a[i][4 + c]);
    return m;
}

}  // namespace palladion::media
