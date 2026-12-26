// manim_points() ports the segment conversion of Manim Community 0.20.1's
// VMobjectFromSVGPath.handle_commands, and shape_key() the normalisation of
// TransformMatchingShapes.get_mobject_key (MIT licence, MANIM_LICENSE beside this file).
#include "palladion/curve/shape_key.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#if defined(__x86_64__)
#include <cpuid.h>
#include <immintrin.h>
#elif defined(__ARM_FEATURE_SHA2)
#include <arm_neon.h>
#endif

namespace palladion::curve {

std::vector<double> manim_points(const PathD& path, std::vector<std::uint32_t>* pieces, std::vector<double>* widths) {
  std::vector<double> out;
  std::vector<std::uint32_t> cut;  // the pieces of the curves in `out`
  std::size_t next = 0;            // the next of the path's
  std::uint32_t left = 0;          // what the current one still has to come
  if (path.points.size() % 2) throw std::invalid_argument("path: an odd count of coordinates");
  double mx = 0, my = 0, tx = 0, ty = 0;  // last_move (the pen), last_true_move
  std::size_t k = 0;
  if (widths && path.carries != bit(Number::Width)) throw std::invalid_argument("path: it carries no width at each point");
  double mw = 0, tw = 0;  // the widths there
  const auto width_at = [&](std::size_t i) { return widths ? path.numbers.at(i) : 0; };
  const auto wide = [&](double a, double b, double e) {  // of the curve that `cubic` writes
    if (widths) widths->insert(widths->end(), {mw, a, b, e});
    mw = e;
  };
  const auto line = [&](double e) { wide((mw + mw + e) / 3, (mw + e + e) / 3, e); };
  auto cubic = [&](double sx, double sy, double ax, double ay, double bx, double by, double ex, double ey) {
    out.insert(out.end(), {sx, sy, ax, ay, bx, by, ex, ey});
    mx = ex;
    my = ey;
    if (!pieces) return;
    if (left == 0) cut.push_back(left = pieces->at(next++));
    --left;
  };
  auto at = [&](std::size_t i) { return path.points.at(2 * i); };
  auto at_y = [&](std::size_t i) { return path.points.at(2 * i + 1); };
  for (std::uint8_t v : path.verbs) {
    switch (Verb(v)) {
      case Verb::Move:
        mx = tx = at(k);
        my = ty = at_y(k);
        mw = tw = width_at(k);
        k += 1;
        break;
      case Verb::Line: {
        const double ex = at(k), ey = at_y(k);
        cubic(mx, my, (mx + mx + ex) / 3, (my + my + ey) / 3, (mx + ex + ex) / 3, (my + ey + ey) / 3, ex, ey);
        line(width_at(k));
        k += 1;
        break;
      }
      case Verb::Quad: {
        const double cx = at(k), cy = at_y(k), ex = at(k + 1), ey = at_y(k + 1);
        cubic(mx, my, (mx + cx + cx) / 3, (my + cy + cy) / 3, (cx + cx + ex) / 3, (cy + cy + ey) / 3, ex, ey);
        wide((mw + 2 * width_at(k)) / 3, (2 * width_at(k) + width_at(k + 1)) / 3, width_at(k + 1));
        k += 2;
        break;
      }
      case Verb::Cubic:
        cubic(mx, my, at(k), at_y(k), at(k + 1), at_y(k + 1), at(k + 2), at_y(k + 2));
        wide(width_at(k), width_at(k + 1), width_at(k + 2));
        k += 3;
        break;
      case Verb::Close: {
        const double dx = mx - tx, dy = my - ty;
        if (std::sqrt(dx * dx + dy * dy) > 0.0001) {
          if (pieces) cut.push_back(left = 1);
          cubic(mx, my, (mx + mx + tx) / 3, (my + my + ty) / 3, (mx + tx + tx) / 3, (my + ty + ty) / 3, tx, ty);
          line(tw);
        }
        break;
      }
      default: throw std::invalid_argument("path: an unknown verb");
    }
  }
  if (2 * k != path.points.size()) throw std::invalid_argument("path: its points do not match its verbs");
  if (pieces) *pieces = std::move(cut);
  return out;
}

namespace {

std::array<double, 2> anchor_centre(std::span<const double> p) {
  double x0 = std::numeric_limits<double>::infinity(), y0 = x0, x1 = -x0, y1 = -x0;
  const std::size_t n = p.size() / 2;
  for (std::size_t i = 0; i < n; ++i) {
    if (i % 4 != 0 && i % 4 != 3) continue;
    x0 = std::min(x0, p[2 * i]);
    x1 = std::max(x1, p[2 * i]);
    y0 = std::min(y0, p[2 * i + 1]);
    y1 = std::max(y1, p[2 * i + 1]);
  }
  return {(x0 + x1) / 2, (y0 + y1) / 2};
}

}  // namespace

ShapeKey shape_key(std::span<const double> manim_xy) {
  if (manim_xy.size() % 8) throw std::invalid_argument("shape key: points are not four per curve");
  for (double v : manim_xy)
    if (!std::isfinite(v)) throw std::invalid_argument("shape key: a point is not finite");
  std::vector<double> p(manim_xy.begin(), manim_xy.end());
  const std::size_t n = p.size() / 2;
  if (n > 0) {
    const auto c = anchor_centre(p);
    const double sx = -c[0], sy = -c[1];
    for (std::size_t i = 0; i < n; ++i) {
      p[2 * i] = p[2 * i] + sx;
      p[2 * i + 1] = p[2 * i + 1] + sy;
      if (!std::isfinite(p[2 * i]) || !std::isfinite(p[2 * i + 1]))
        throw std::invalid_argument("shape key: the centred points leave float64's range");
    }
    double y0 = std::numeric_limits<double>::infinity(), y1 = -y0;
    for (std::size_t i = 0; i < n; ++i) {
      y0 = std::min(y0, p[2 * i + 1]);
      y1 = std::max(y1, p[2 * i + 1]);
    }
    const double h = y1 - y0;
    const double k = 1.0 / h;
    if (h != 0 && std::isfinite(k)) {
      const auto c2 = anchor_centre(p);
      for (std::size_t i = 0; i < n; ++i) {
        p[2 * i] = (k * (p[2 * i] - c2[0])) + c2[0];
        p[2 * i + 1] = (k * (p[2 * i + 1] - c2[1])) + c2[1];
      }
    }
  }
  std::vector<std::uint8_t> bytes;
  bytes.reserve(8 * p.size());
  for (double v : p) {
    const double q = std::nearbyint(1000 * v) + 0.0;  // + 0.0: -0 is 0, as Manim's key adds
    std::uint64_t u;
    std::memcpy(&u, &q, sizeof u);
    for (int b = 0; b < 8; ++b) bytes.push_back(std::uint8_t(u >> (8 * b)));
  }
  return sha256(bytes);
}

ShapeKey shape_key(const PathD& outline, const AffineD& transform) {
  std::vector<double> p = manim_points(outline);
  for (std::size_t i = 0; i + 1 < p.size(); i += 2) {
    const auto q = transform.apply(p[i], p[i + 1]);
    p[i] = q[0];
    p[i + 1] = q[1];
  }
  return shape_key(p);
}

std::string to_hex(const ShapeKey& key) {
  static constexpr char kDigits[] = "0123456789abcdef";
  std::string s;
  for (std::uint8_t b : key) {
    s.push_back(kDigits[b >> 4]);
    s.push_back(kDigits[b & 15]);
  }
  return s;
}

namespace {

constexpr std::uint32_t kK[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

std::uint32_t rotr(std::uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

void block(std::uint32_t h[8], const std::uint8_t* b) {
  std::uint32_t w[64];
  for (int i = 0; i < 16; ++i)
    w[i] = std::uint32_t(b[4 * i]) << 24 | std::uint32_t(b[4 * i + 1]) << 16 | std::uint32_t(b[4 * i + 2]) << 8 |
           std::uint32_t(b[4 * i + 3]);
  for (int i = 16; i < 64; ++i) {
    const std::uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
    const std::uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
    w[i] = w[i - 16] + s0 + w[i - 7] + s1;
  }
  std::uint32_t a = h[0], bb = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
  for (int i = 0; i < 64; ++i) {
    const std::uint32_t t1 = hh + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) + ((e & f) ^ (~e & g)) + kK[i] + w[i];
    const std::uint32_t t2 = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) + ((a & bb) ^ (a & c) ^ (bb & c));
    hh = g;
    g = f;
    f = e;
    e = d + t1;
    d = c;
    c = bb;
    bb = a;
    a = t1 + t2;
  }
  h[0] += a, h[1] += bb, h[2] += c, h[3] += d, h[4] += e, h[5] += f, h[6] += g, h[7] += hh;
}

// The same for `n` blocks in a row by the processor's own instructions, where it has them; false where it has not.
#if defined(__x86_64__)
__attribute__((target("sha,sse4.1,ssse3"))) void blocks_by_sha(std::uint32_t h[8], const std::uint8_t* b, std::size_t n) {
  const __m128i swap = _mm_set_epi64x(0x0c0d0e0f08090a0bLL, 0x0405060700010203LL);
  const auto at = [](const void* p) { return static_cast<const __m128i*>(p); };
  __m128i t = _mm_shuffle_epi32(_mm_loadu_si128(at(h)), 0xb1), s1 = _mm_shuffle_epi32(_mm_loadu_si128(at(h + 4)), 0x1b);
  __m128i s0 = _mm_alignr_epi8(t, s1, 8);
  s1 = _mm_blend_epi16(s1, t, 0xf0);
  for (; n; --n, b += 64) {
    const __m128i a0 = s0, a1 = s1;
    __m128i w[4];
    for (int i = 0; i < 16; ++i) {
      __m128i& m = w[i & 3];
      if (i < 4) {
        m = _mm_shuffle_epi8(_mm_loadu_si128(at(b + 16 * i)), swap);
      } else {
        const __m128i last = w[(i + 3) & 3];
        m = _mm_sha256msg2_epu32(_mm_add_epi32(_mm_sha256msg1_epu32(m, w[(i + 1) & 3]), _mm_alignr_epi8(last, w[(i + 2) & 3], 4)), last);
      }
      const __m128i k = _mm_add_epi32(m, _mm_loadu_si128(at(kK + 4 * i)));
      s1 = _mm_sha256rnds2_epu32(s1, s0, k);
      s0 = _mm_sha256rnds2_epu32(s0, s1, _mm_shuffle_epi32(k, 0x0e));
    }
    s0 = _mm_add_epi32(s0, a0), s1 = _mm_add_epi32(s1, a1);
  }
  t = _mm_shuffle_epi32(s0, 0x1b), s1 = _mm_shuffle_epi32(s1, 0xb1);
  _mm_storeu_si128(reinterpret_cast<__m128i*>(h), _mm_blend_epi16(t, s1, 0xf0));
  _mm_storeu_si128(reinterpret_cast<__m128i*>(h + 4), _mm_alignr_epi8(s1, t, 8));
}
bool blocks(std::uint32_t h[8], const std::uint8_t* b, std::size_t n) {
  static const bool has = [] {
    unsigned a = 0, bx = 0, c = 0, d = 0;
    const bool sse = __get_cpuid(1, &a, &bx, &c, &d) && (c >> 9 & 1) && (c >> 19 & 1);
    return sse && __get_cpuid_count(7, 0, &a, &bx, &c, &d) && (bx >> 29 & 1);
  }();
  if (has) blocks_by_sha(h, b, n);
  return has;
}
#elif defined(__ARM_FEATURE_SHA2)
bool blocks(std::uint32_t h[8], const std::uint8_t* b, std::size_t n) {
  uint32x4_t s0 = vld1q_u32(h), s1 = vld1q_u32(h + 4);
  for (; n; --n, b += 64) {
    const uint32x4_t a0 = s0, a1 = s1;
    uint32x4_t w[4];
    for (int i = 0; i < 16; ++i) {
      uint32x4_t& m = w[i & 3];
      m = i < 4 ? vreinterpretq_u32_u8(vrev32q_u8(vld1q_u8(b + 16 * i))) : vsha256su1q_u32(vsha256su0q_u32(m, w[(i + 1) & 3]), w[(i + 2) & 3], w[(i + 3) & 3]);
      const uint32x4_t k = vaddq_u32(m, vld1q_u32(kK + 4 * i)), was = s0;
      s0 = vsha256hq_u32(s0, s1, k), s1 = vsha256h2q_u32(s1, was, k);
    }
    s0 = vaddq_u32(s0, a0), s1 = vaddq_u32(s1, a1);
  }
  vst1q_u32(h, s0), vst1q_u32(h + 4, s1);
  return true;
}
#else
bool blocks(std::uint32_t*, const std::uint8_t*, std::size_t) { return false; }
#endif

}  // namespace

std::array<std::uint8_t, 32> sha256(std::span<const std::uint8_t> bytes) {
  std::uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  const std::size_t n = bytes.size();
  std::size_t i = 0;
  if (n >= 64 && blocks(h, bytes.data(), n / 64)) i = n / 64 * 64;
  for (; i + 64 <= n; i += 64) block(h, bytes.data() + i);
  std::uint8_t tail[128] = {};
  const std::size_t rest = n - i;
  if (rest) std::memcpy(tail, bytes.data() + i, rest);
  tail[rest] = 0x80;
  const std::size_t len = rest + 9 <= 64 ? 64 : 128;
  const std::uint64_t bits = std::uint64_t(n) * 8;
  for (int k = 0; k < 8; ++k) tail[len - 1 - k] = std::uint8_t(bits >> (8 * k));
  block(h, tail);
  if (len == 128) block(h, tail + 64);
  std::array<std::uint8_t, 32> out{};
  for (int k = 0; k < 8; ++k)
    for (int b = 0; b < 4; ++b) out[4 * k + b] = std::uint8_t(h[k] >> (24 - 8 * b));
  return out;
}

}  // namespace palladion::curve
