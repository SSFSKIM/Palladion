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
        case 1: return Weights{0.2126, 0.0722};
        case 5: case 6: return Weights{0.299, 0.114};
        case 9: return Weights{0.2627, 0.0593};
        default: return std::nullopt;
    }
}

double linear(double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); }
double encoded(double v) { return v <= 0.0031308 ? v * 12.92 : 1.055 * std::pow(v, 1 / 2.4) - 0.055; }

}  // namespace

std::string validate(const ClipColour& c) {
    const auto n = [](uint8_t v) { return std::to_string(int(v)); };
    if (!primariesOf(c.primaries)) return "colour primaries " + n(c.primaries) + " are not read";
    // BT.709, unstated, BT.601, sRGB, and BT.2020 at 10 and 12 bits: one family, shown alike.
    static constexpr uint8_t kSdr[] = {1, 2, 6, 13, 14, 15};
    if (std::find(std::begin(kSdr), std::end(kSdr), c.transfer) == std::end(kSdr))
        return "the transfer characteristics " + n(c.transfer) + " are not read (only those of SDR video are)";
    if (!weightsOf(c.matrix)) return "matrix coefficients " + n(c.matrix) + " are not read";
    if (c.chromaLocation > 2) return "chroma location " + n(c.chromaLocation) + " is not read";
    return {};
}

std::vector<float> toRgb(const ClipPlanes& p, const ClipColour& c, const ColourMatch& match) {
    const Weights w = weightsOf(c.matrix).value_or(Weights{0.2126, 0.0722});
    const double scale = p.bits == 10 ? 4 : 1, most = p.bits == 10 ? 1023 : 255;
    const double black = c.fullRange ? 0 : 16 * scale, lumaSpan = c.fullRange ? most : 219 * scale,
                 chromaSpan = c.fullRange ? most : 224 * scale, middle = 128 * scale;
    const auto at = [&](const uint8_t* plane, size_t pitch, uint32_t x, uint32_t y) {
        const uint8_t* row = plane + size_t(y) * pitch;
        return p.bits == 10 ? double((row[2 * x] | row[2 * x + 1] << 8) >> 6) : double(row[x]);
    };
    const uint32_t cw = (p.width + 1) / 2, ch = (p.height + 1) / 2;
    // Where luma sample (x, y) falls among the chroma samples, in their own index.
    const double ox = c.chromaLocation == 1 ? 0.5 : 0, oy = c.chromaLocation == 2 ? 0 : 0.5;
    const auto place = [](double v, uint32_t n, uint32_t* a, uint32_t* b) {
        v = std::clamp(v, 0.0, double(n - 1));
        *a = uint32_t(v), *b = std::min(*a + 1, n - 1);
        return v - *a;
    };
    const bool convert = c.primaries != 1 && c.primaries != 2;
    const Mat gamut = convert ? inverse(toXyz(*primariesOf(1))) * toXyz(primariesOf(c.primaries).value_or(*primariesOf(1))) : Mat{};

    std::vector<float> out(size_t(p.width) * p.height * 3);
    for (uint32_t y = 0; y < p.height; ++y) {
        uint32_t y0, y1;
        const double fy = place((y - oy) / 2, ch, &y0, &y1);
        for (uint32_t x = 0; x < p.width; ++x) {
            uint32_t x0, x1;
            const double fx = place((x - ox) / 2, cw, &x0, &x1);
            const auto chroma = [&](uint32_t k) {
                const auto s = [&](uint32_t cx, uint32_t cy) { return at(p.chroma, p.chromaPitch, 2 * cx + k, cy); };
                return (((s(x0, y0) * (1 - fx) + s(x1, y0) * fx) * (1 - fy) + (s(x0, y1) * (1 - fx) + s(x1, y1) * fx) * fy) -
                        middle) / chromaSpan;
            };
            const double luma = (at(p.luma, p.lumaPitch, x, y) - black) / lumaSpan, cb = chroma(0), cr = chroma(1);
            Vec v;
            v[0] = luma + 2 * (1 - w.kr) * cr;
            v[2] = luma + 2 * (1 - w.kb) * cb;
            v[1] = (luma - w.kr * v[0] - w.kb * v[2]) / (1 - w.kr - w.kb);
            for (double& e : v) e = std::clamp(e, 0.0, 1.0);
            if (convert) {
                for (double& e : v) e = linear(e);
                v = gamut * v;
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

// A plane's row as floats from its samples: `step` of them apart from the `from`th.
void widen(const uint8_t* row, int bits, size_t from, size_t step, size_t n, float* out) {
    if (bits == 10)
        for (size_t i = 0; i < n; ++i) {
            const uint8_t* s = row + 2 * (from + step * i);
            out[i] = float((s[0] | s[1] << 8) >> 6);
        }
    else
        for (size_t i = 0; i < n; ++i) out[i] = float(row[from + step * i]);
}

}  // namespace

void toRgba(const ClipPlanes& p, const ClipColour& c, const ColourMatch& match, uint8_t* out) {
    const size_t w = p.width, cw = (p.width + 1) / 2, ch = (p.height + 1) / 2;
    if (c.primaries != 1 && c.primaries != 2) {  // through linear light: the definition itself
        const std::vector<float> rgb = toRgb(p, c, match);
        for (size_t i = 0; i < w * p.height; ++i) {
            for (size_t k = 0; k < 3; ++k) out[4 * i + k] = uint8_t(rgb[3 * i + k] * 255.0f + 0.5f);
            out[4 * i + 3] = 255;
        }
        return;
    }
    const Weights kw = weightsOf(c.matrix).value_or(Weights{0.2126, 0.0722});
    const float scale = p.bits == 10 ? 4 : 1, most = p.bits == 10 ? 1023 : 255;
    const float black = c.fullRange ? 0 : 16 * scale, luma = 1 / (c.fullRange ? most : 219 * scale),
                chroma = 1 / (c.fullRange ? most : 224 * scale), middle = 128 * scale;
    const float r = float(2 * (1 - kw.kr)), b = float(2 * (1 - kw.kb)), kg = float(1 - kw.kr - kw.kb),
                gr = float(kw.kr) * r / kg, gb = float(kw.kb) * b / kg;
    // Each chroma row spread to the luma samples once, and mixed for the rows between two.
    std::vector<float> narrow(cw), y(w), cb(w), cr(w);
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
            widen(p.chroma + at * p.chromaPitch, p.bits, k, 2, cw, narrow.data());
            float* wide = (k ? to.cr : to.cb).data();
            const auto mean = [&](size_t i, float share) {
                const size_t next = std::min(i + 1, cw - 1);
                return narrow[i] + (narrow[next] - narrow[i]) * share;
            };
            if (c.chromaLocation == 1) {
                wide[0] = narrow[0];
                for (size_t x = 1; x < w; ++x) wide[x] = mean((x - 1) / 2, x & 1 ? 0.25f : 0.75f);
            } else {
                for (size_t x = 0; x < w; ++x) wide[x] = mean(x / 2, x & 1 ? 0.5f : 0.0f);
            }
        }
        return to;
    };
    for (size_t at = 0; at < p.height; ++at) {
        const double place = std::clamp((double(at) - (c.chromaLocation == 2 ? 0 : 0.5)) / 2, 0.0, double(ch - 1));
        const size_t above = size_t(place);
        const float share = float(place - double(above));
        const Row &one = row(above), &two = share > 0 ? row(std::min(above + 1, ch - 1)) : one;
        for (size_t x = 0; x < w; ++x) cb[x] = (one.cb[x] + (two.cb[x] - one.cb[x]) * share - middle) * chroma;
        for (size_t x = 0; x < w; ++x) cr[x] = (one.cr[x] + (two.cr[x] - one.cr[x]) * share - middle) * chroma;
        widen(p.luma + at * p.lumaPitch, p.bits, 0, 1, w, y.data());
        uint8_t* to = out + at * w * 4;
        const float* m = match.data();
        const auto held = [](float v) { return std::min(std::max(v, 0.0f), 1.0f); };
        for (size_t x = 0; x < w; ++x) {
            const float l = (y[x] - black) * luma;
            const float R = held(l + r * cr[x]), G = held(l - gr * cr[x] - gb * cb[x]), B = held(l + b * cb[x]);
            to[4 * x] = uint8_t(int32_t(held(m[0] * R + m[1] * G + m[2] * B + m[3]) * 255.0f + 0.5f));
            to[4 * x + 1] = uint8_t(int32_t(held(m[4] * R + m[5] * G + m[6] * B + m[7]) * 255.0f + 0.5f));
            to[4 * x + 2] = uint8_t(int32_t(held(m[8] * R + m[9] * G + m[10] * B + m[11]) * 255.0f + 0.5f));
            to[4 * x + 3] = 255;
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
