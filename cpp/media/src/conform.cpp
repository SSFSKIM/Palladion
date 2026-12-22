#include "palladion/media/conform.h"

#include <algorithm>
#include <cmath>

namespace palladion::media {

int64_t sourceFrame(const ClipTiming& c, int64_t k) {
    // n / master x rate to the nearest, ties to the earlier: a slot of hours at any rate of 32-bit terms fits 128 bits.
    const auto shown = [&](int64_t n) {
        using Wide = __int128;
        const Wide a = Wide(n) * c.master.den * c.rate.num, d = Wide(c.master.num) * c.rate.den;
        return int64_t((2 * a + d - 1) / (2 * d));
    };
    const int64_t last = c.frames - 1;
    if (c.pinned && c.slot > 1 && (shown(c.slot - 1) != last || shown(c.slot) != c.frames))
        return (2 * k * last + (c.slot - 1)) / (2 * (c.slot - 1));
    return std::min(shown(k), last);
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
