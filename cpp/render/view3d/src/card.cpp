// K6.g and K6.h: compensated card maps. Keep the operation order of the Tier 1 arithmetic.
#include "card.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <limits>

namespace palladion::render::view3d::detail {
namespace {

using std::size_t;
using std::uint32_t;

// Every piece times an integer pixel offset must be exact in 24 bits.
int card_piece_bits(uint32_t width, uint32_t height) {
  return std::min(11, 24 - int(std::bit_width(std::max(width, height))));
}

// x truncated (toward zero) to `bits` significant bits, in double; 0 stays 0.
double trunc_bits(double x, int bits) {
  if (x == 0) return 0;
  int e = 0;
  const double m = std::frexp(x, &e);
  return std::ldexp(std::trunc(std::ldexp(m, bits)), e - bits);
}
// Double-double (hi + lo, about 106 bits): the plane is made from the float matrix to well past
// float's precision, so a card nearly edge-on, whose normal's z is the difference of near-equal
// products, keeps its slopes and depth (in double alone, they lost about an ulp of the depth).
struct DD {
  double hi = 0, lo = 0;
};
DD two_sum(double a, double b) {
  const double s = a + b, bv = s - a;
  return {s, (a - (s - bv)) + (b - bv)};
}
DD dd(double a) { return {a, 0}; }
DD operator+(DD a, DD b) {
  DD s = two_sum(a.hi, b.hi);
  s.lo += a.lo + b.lo;
  return two_sum(s.hi, s.lo);
}
DD operator-(DD a) { return {-a.hi, -a.lo}; }
DD operator-(DD a, DD b) { return a + -b; }
DD operator*(DD a, DD b) {
  const double p = a.hi * b.hi, e = std::fma(a.hi, b.hi, -p) + (a.hi * b.lo + a.lo * b.hi);
  return two_sum(p, e);
}
DD operator/(DD a, DD b) {
  const double q1 = a.hi / b.hi;
  const DD r = a - b * dd(q1);
  const double q2 = r.hi / b.hi;
  const DD r2 = r - b * dd(q2);
  return two_sum(q1, q2) + dd(r2.hi / b.hi);
}

CardPlane plane_pieces(DD a, DD b, DD z0, std::uint32_t x0, std::uint32_t y0, int k) {
  const double tiny = std::ldexp(1.0, -100);  // card_depth_plane says why
  CardPlane q{};
  for (int axis = 0; axis < 2; ++axis) {
    DD r = axis == 0 ? a : b;
    for (int j = 0; j < 4; ++j) {
      double piece = trunc_bits(r.hi, k);
      if (std::abs(piece) < tiny) piece = 0;
      q[size_t(axis * 4 + j)] = float(piece);  // exact: k bits, in float's range
      r = r - dd(piece);
    }
  }
  const float hi = float(z0.hi);
  q[8] = hi;
  q[9] = float((z0 - dd(hi)).hi);
  q[10] = std::bit_cast<float>(x0 | (y0 << 16));
  return q;
}
}  // namespace

std::array<std::uint32_t, 2> card_anchor(const float mvp[16], std::uint32_t width, std::uint32_t height) {
  // The card's origin (column 3) projected, clamped to the frame; the frame's centre when the origin is
  // not in front of the camera.
  const double W = width, H = height, cx = mvp[12], cy = mvp[13], cw = mvp[15];
  if (!(cw > 0)) return {width / 2, height / 2};
  const double X = (cx / cw * 0.5 + 0.5) * W, Y = (0.5 - cy / cw * 0.5) * H;
  return {uint32_t(std::clamp(std::floor(X), 0.0, W - 1)), uint32_t(std::clamp(std::floor(Y), 0.0, H - 1))};
}

CardPlane card_depth_plane(const float mvp[16], std::uint32_t width, std::uint32_t height) {
  // A point of the card is clip = c0 x + c1 y + c3; the clip-space normal n of the span of c0, c1, c3
  // (n . v = det[c0 c1 c3 v]) holds n . (ndc, 1) = 0 for every point, so z_ndc is affine in x_ndc,
  // y_ndc: z = -(n0 xn + n1 yn + n3) / n2, xn = 2 X / W - 1, yn = 1 - 2 Y / H at framebuffer X, Y.
  // Each minor's products of three floats are exact in double-double (two of them exact in double).
  double c[3][4];
  for (int i = 0; i < 4; ++i) {
    c[0][i] = mvp[i];
    c[1][i] = mvp[4 + i];
    c[2][i] = mvp[12 + i];
  }
  DD n[4];
  for (int i = 0; i < 4; ++i) {
    int r[3], k = 0;
    for (int j = 0; j < 4; ++j)
      if (j != i) r[k++] = j;
    auto p3 = [](double a, double b, double d) { return dd(a * b) * dd(d); };
    const DD det = (p3(c[0][r[0]], c[1][r[1]], c[2][r[2]]) - p3(c[0][r[0]], c[1][r[2]], c[2][r[1]])) -
                   (p3(c[1][r[0]], c[0][r[1]], c[2][r[2]]) - p3(c[1][r[0]], c[0][r[2]], c[2][r[1]])) +
                   (p3(c[2][r[0]], c[0][r[1]], c[1][r[2]]) - p3(c[2][r[0]], c[0][r[2]], c[1][r[1]]));
    n[i] = i % 2 == 0 ? -det : det;  // (-1)^(i + 3) times the minor without row i
  }
  const double W = width, H = height;
  const auto [x0, y0] = card_anchor(mvp, width, height);
  const int k = card_piece_bits(width, height);
  // Two bounds that keep every product and sum of the shader's arithmetic finite and normal, not
  // tuning: a slope above 2^64 per pixel puts depths in [0, 1] only within 2^-64 of a pixel of the
  // card's line on screen, so at any sample the card covers the depth saturates to 0 or 1 with the
  // bound as without it; a piece below 2^-100 changes a depth by under 2^-86 across the largest
  // frame, below half an ulp of any depth above 2^-62, and a product of it could be subnormal, which
  // devices may flush differently.
  const double big = std::ldexp(1.0, 64), tiny = std::ldexp(1.0, -100);
  auto clamp_dd = [&](DD v) { return std::abs(v.hi) > big ? dd(std::copysign(big, v.hi)) : v; };
  DD a, b, z0;
  if (n[2].hi != 0) {
    a = clamp_dd(-(dd(2) * n[0]) / (dd(W) * n[2]));
    b = clamp_dd((dd(2) * n[1]) / (dd(H) * n[2]));
    // Over the common denominator W H, so that terms cancelling at the anchor cancel before any
    // division rounds: xn = (2 X0 + 1 - W) / W, yn = (H - 2 Y0 - 1) / H, integers over integers.
    const double xi = 2.0 * x0 + 1 - W, yi = H - 2.0 * y0 - 1;
    z0 = -(n[0] * dd(xi * H) + n[1] * dd(yi * W) + n[3] * dd(W * H)) / (n[2] * dd(W * H));
  } else if (c[2][3] != 0) {
    z0 = dd(c[2][2]) / dd(c[2][3]);  // edge-on: the origin's depth, the same at every pixel
  }
  z0 = clamp_dd(z0);
  CardPlane q = plane_pieces(a, b, z0, x0, y0, k);
  for (int axis = 0; axis < 2; ++axis) {
    const double sample = trunc_bits((axis == 0 ? a : b).hi, 22);  // contiguous 22 bits: by an odd eighth, an exact product
    q[size_t(12 + axis)] = std::abs(sample) < tiny ? 0.0f : float(sample);
  }
  return q;
}

CardGlyphMap card_glyph_map(const double mvp[16], const float xf[6], std::uint32_t width, std::uint32_t height,
                            std::array<std::uint32_t, 2> anchor) {
  // A point (x, y) of the plane is clip = c0 x + c1 y + c3, and pixel (X, Y) = S (clip x, clip y,
  // clip w) / clip w with S = [[W/2, 0, W/2], [0, -H/2, H/2], [0, 0, 1]]: (X, Y, 1) ~ F (x, y, 1),
  // F = S N, N's rows clip x, y and w over the columns 0, 1 and 3; the plane's point of path point P is
  // G (P, 1), G = [[a, c, e], [b, d, f], [0, 0, 1]]. The map is (F G)'s adjugate, times the sign of its
  // determinant (its inverse up to a positive factor: w is 1 / clip w times |det F G|), taken to offsets
  // from the anchor's centre, (X, Y) = (X0 + 1/2 + dX, Y0 + 1/2 + dY), and scaled by a power of two so
  // that its largest entry is about 1: all in double (see card.h).
  const double W = width, Hh = height;
  double N[3][3];
  for (int r = 0; r < 3; ++r) {
    const int row = r < 2 ? r : 3;
    N[r][0] = mvp[row];
    N[r][1] = mvp[4 + row];
    N[r][2] = mvp[12 + row];
  }
  const double G[3][3] = {{xf[0], xf[2], xf[4]}, {xf[1], xf[3], xf[5]}, {0, 0, 1}};
  double F[3][3], FG[3][3];
  for (int j = 0; j < 3; ++j) {
    F[0][j] = 0.5 * W * N[0][j] + 0.5 * W * N[2][j];
    F[1][j] = -0.5 * Hh * N[1][j] + 0.5 * Hh * N[2][j];
    F[2][j] = N[2][j];
  }
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c) FG[r][c] = F[r][0] * G[0][c] + F[r][1] * G[1][c] + F[r][2] * G[2][c];
  double A[3][3];
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c) {
      // adj(FG)[r][c] is the cofactor of FG at (c, r)
      const int r0 = (c + 1) % 3, r1 = (c + 2) % 3, c0 = (r + 1) % 3, c1 = (r + 2) % 3;
      A[r][c] = FG[r0][c0] * FG[r1][c1] - FG[r0][c1] * FG[r1][c0];
    }
  const double det = FG[0][0] * A[0][0] + FG[0][1] * A[1][0] + FG[0][2] * A[2][0];
  CardGlyphMap m{};
  if (det == 0 || !std::isfinite(det)) return m;
  const auto [x0, y0] = anchor;
  for (auto& row : A) row[2] += row[0] * (x0 + 0.5) + row[1] * (y0 + 0.5);
  double most = 0;
  for (const auto& row : A)
    for (double v : row) most = std::max(most, std::abs(v));
  if (!(most > 0) || !std::isfinite(most)) return m;
  int e = 0;
  std::frexp(most, &e);
  const double k = std::ldexp(det > 0 ? 1.0 : -1.0, -e);  // exact
  const int bits = card_piece_bits(width, height);
  for (int r = 0; r < 3; ++r) m[size_t(r)] = plane_pieces(dd(A[r][0] * k), dd(A[r][1] * k), dd(A[r][2] * k), x0, y0, bits);
  return m;
}

PlaneSupport::PlaneSupport(const double clip[16], uint32_t width, uint32_t height)
    : half_size{.5 * width, .5 * height} {
  // N maps a plane point to (centred pixel x, centred pixel y, 1) times
  // clip W. Only the slopes of N^-1 and its last constant are needed.
  const double x = half_size[0], y = half_size[1];
  const double a = x * clip[0], b = x * clip[4], c = x * clip[12];
  const double d = -y * clip[1], e = -y * clip[5], f = -y * clip[13];
  for (int j = 0; j < 4; ++j) {
    projection[j][0] = clip[j];
    projection[j][1] = clip[4 + j];
    projection[j][2] = clip[12 + j];
  }
  const auto& w = projection[3];
  const double det = a * (e * w[2] - f * w[1]) + b * (f * w[0] - d * w[2]) + c * (d * w[1] - e * w[0]);
  if (!det || !std::isfinite(det)) return;
  inverse[0][0] = (e * w[2] - f * w[1]) / det;
  inverse[0][1] = (c * w[1] - b * w[2]) / det;
  inverse[1][0] = (f * w[0] - d * w[2]) / det;
  inverse[1][1] = (a * w[2] - c * w[0]) / det;
  inverse[2][0] = (d * w[1] - e * w[0]) / det;
  inverse[2][1] = (b * w[0] - a * w[1]) / det;

  // F is the inverse projection with denominator h and gradient g.
  // The shader tests F(p) + DF(p)t, |t|_inf <= .5. This is exactly
  // F(p + t*h(p)/(h(p)-g.t)). Bound its screen reach over the viewport,
  // then add 3/8 for the furthest lane and 1/8 for rasterization slack.
  const double gx = std::abs(inverse[2][0]), gy = std::abs(inverse[2][1]);
  const double least = (a * e - b * d) / det - x * gx - y * gy;
  const double change = .5 * (gx + gy);
  if (least > change) radius = .5 * least / (least - change) + .5;
}

void PlaneSupport::expand(CardGlyph& glyph, std::span<const float> curves) const {
  if (!(radius > 0)) return;
  // A path-space bounding box can inflate without bound under shear.
  // Transform the quadratic controls first (two float4s per curve).
  double lo[2]{INFINITY, INFINITY}, hi[2]{-INFINITY, -INFINITY};
  double path_lo[2]{INFINITY, INFINITY}, path_hi[2]{-INFINITY, -INFINITY};
  for (size_t i = 0; i < curves.size(); i += 8) {
    for (size_t j = i; j < i + 6; j += 2) {
      const double x = curves[j], y = curves[j + 1];
      for (int k = 0; k < 2; ++k) {
        path_lo[k] = std::min(path_lo[k], double(curves[j + k]));
        path_hi[k] = std::max(path_hi[k], double(curves[j + k]));
        const double u = glyph.xf[k] * x + glyph.xf[k + 2] * y + glyph.xfe[k];
        lo[k] = std::min(lo[k], u);
        hi[k] = std::max(hi[k], u);
      }
    }
  }
  if (!(lo[0] < hi[0] && lo[1] < hi[1])) return;
  const auto& w = projection[3];
  double max_w = w[2], min_w = w[2];
  for (int k = 0; k < 2; ++k) {
    max_w += std::max(w[k] * lo[k], w[k] * hi[k]);
    min_w += std::min(w[k] * lo[k], w[k] * hi[k]);
  }
  // For u = F(q), F(q+v) = (u + W*A*v)/(1 + W*g.v), with A
  // the first two inverse rows' slopes. Subtract each box edge R
  // before bounding: u-R is already on the inside. A horizon in
  // either the shape or the expanded support invalidates the bound.
  const auto& g = inverse[2];
  const double den = 1 - max_w * radius * (std::abs(g[0]) + std::abs(g[1]));
  if (!(min_w > 0 && den > 0)) return;
  const double scale = max_w * radius / den;
  float box[4];
  for (int i = 0; i < 4; ++i) {
    const int k = i % 2;
    const double edge = i < 2 ? lo[k] : hi[k];
    const double pad = scale * (std::abs(inverse[k][0] - edge * g[0]) + std::abs(inverse[k][1] - edge * g[1]));
    const double bound = i < 2 ? edge - pad : edge + pad;
    if (!(std::abs(bound) <= std::numeric_limits<float>::max())) return;
    float value = float(bound);
    if (i < 2 ? value > bound : value < bound)
      value = std::nextafter(value, i < 2 ? -INFINITY : INFINITY);
    box[i] = value;
  }

  // A long diagonal line can fill the viewport with empty launches
  // in a plane-axis box. Keep a smaller stock quad if it already has
  // the required margin. Apply the same displacement bound in path
  // axes: the inverse numerator slopes become G^-1 (A - translation*g).
  const double a = glyph.xf[0], b = glyph.xf[1], c = glyph.xf[2], d = glyph.xf[3];
  const double det = a * d - b * c;
  const double stock_area = std::abs(det) * (double(glyph.box[2]) - glyph.box[0]) *
                            (double(glyph.box[3]) - glyph.box[1]);
  const double plane_area = (double(box[2]) - box[0]) * (double(box[3]) - box[1]);
  if (stock_area > 0 && stock_area < plane_area) {
    auto enough = [&](int k, double r, double s) {
      auto slope = [&](int axis) {
        return (r * (inverse[0][axis] - glyph.xfe[0] * g[axis]) +
                s * (inverse[1][axis] - glyph.xfe[1] * g[axis])) / det;
      };
      const double dx = slope(0), dy = slope(1);
      auto pad = [&](double edge) { return scale * (std::abs(dx - edge * g[0]) + std::abs(dy - edge * g[1])); };
      return glyph.box[k] <= path_lo[k] - pad(path_lo[k]) && glyph.box[k + 2] >= path_hi[k] + pad(path_hi[k]);
    };
    if (enough(0, d, -c) && enough(1, -b, a) && safe_vertices(glyph)) return;
  }

  auto plane = glyph;
  std::copy_n(box, 4, plane.box);
  plane.xf[0] = plane.xf[3] = 1;
  plane.xf[1] = plane.xf[2] = plane.xfe[0] = plane.xfe[1] = 0;
  if (safe_vertices(plane)) glyph = plane;
}

// Both candidate quads must survive cardVertex's float path-to-plane
// transform and its float copy of the double projection. Use magnitudes
// before cancellation at each stage. Eight epsilons cover narrowing, two
// products and two adds; reserve a floor for subnormals flushed to zero.
// Keep half the 1/8-pixel slack for rasterization and require strict
// depth containment. Lateral viewport clipping alone is fine.
bool PlaneSupport::safe_vertices(const CardGlyph& glyph) const {
  constexpr double eps = std::numeric_limits<float>::epsilon();
  constexpr double tiny = std::numeric_limits<float>::min();
  constexpr double limit = .5 * std::numeric_limits<float>::max();
  for (double x : {glyph.box[0], glyph.box[2]}) for (double y : {glyph.box[1], glyph.box[3]}) {
    double p[2], delta[2];
    for (int k = 0; k < 2; ++k) {
      const double a = glyph.xf[k], b = glyph.xf[k + 2], c = glyph.xfe[k];
      const double size = std::abs(a * x) + std::abs(b * y) + std::abs(c);
      if (!(size < limit)) return false;
      p[k] = a * x + b * y + c;
      delta[k] = 8 * (eps * size + tiny * (1 + std::abs(x) + std::abs(y) + std::abs(a) + std::abs(b)));
    }
    double q[4], error[4];
    for (int j = 0; j < 4; ++j) {
      const auto& row = projection[j];
      const double u = row[0] * p[0], v = row[1] * p[1];
      const double carried = std::abs(row[0]) * delta[0] + std::abs(row[1]) * delta[1];
      const double size = std::abs(u) + std::abs(v) + std::abs(row[2]) + carried;
      if (!(size < limit && std::abs(row[0]) < limit && std::abs(row[1]) < limit)) return false;
      q[j] = u + v + row[2];
      error[j] = carried + 8 * (eps * size + tiny * (1 + std::abs(p[0]) + std::abs(p[1]) + delta[0] + delta[1]));
    }
    const double least_w = q[3] - error[3];
    if (!(q[2] > error[2] && q[2] + error[2] < least_w)) return false;
    for (int j = 0; j < 2; ++j) {
      const double shift = error[j] + std::abs(q[j] / q[3]) * error[3];
      if (!(half_size[j] * shift < least_w / 16)) return false;
    }
  }
  return true;
}

}  // namespace palladion::render::view3d::detail
