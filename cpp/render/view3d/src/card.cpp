// K6.g and K6.h: compensated card maps. Keep the operation order of the Tier 1 arithmetic.
#include "card.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <vector>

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

namespace {

// A rectangle of the card's plane, and what the vertex stage's path-to-plane transform can lose
// there: the largest sum of magnitudes per coordinate, and of the terms a flushed subnormal scales.
struct Region {
  double lo[2]{INFINITY, INFINITY}, hi[2]{-INFINITY, -INFINITY}, size[2]{}, small = 0;

  void add(const double l[2], const double h[2]) {
    for (int k = 0; k < 2; ++k) lo[k] = std::min(lo[k], l[k]), hi[k] = std::max(hi[k], h[k]);
  }
  // A box in the plane itself, under the identity transform.
  void add_plane(const double l[2], const double h[2]) {
    add(l, h);
    double sum = 2;
    for (int k = 0; k < 2; ++k) {
      const double m = std::max(std::abs(l[k]), std::abs(h[k]));
      size[k] = std::max(size[k], m);
      sum += m;
    }
    small = std::max(small, sum);
  }
  // The glyph's own quad through its own transform.
  void add_quad(const CardGlyph& g) {
    double l[2], h[2], mx = std::max(std::abs(double(g.box[0])), std::abs(double(g.box[2])));
    const double my = std::max(std::abs(double(g.box[1])), std::abs(double(g.box[3])));
    for (int k = 0; k < 2; ++k) {
      const double a = g.xf[k], b = g.xf[k + 2], c = g.xfe[k];
      l[k] = c + std::min(a * g.box[0], a * g.box[2]) + std::min(b * g.box[1], b * g.box[3]);
      h[k] = c + std::max(a * g.box[0], a * g.box[2]) + std::max(b * g.box[1], b * g.box[3]);
      size[k] = std::max(size[k], std::abs(a) * mx + std::abs(b) * my + std::abs(c));
      small = std::max(small, 1 + mx + my + std::abs(a) + std::abs(b));
    }
    add(l, h);
  }
};

// One step's inverse map of centred screen pixels to the card's plane,
// common to its glyphs. A zero radius: no safe expansion was found.
struct StepReach {
  double inverse[3][2]{}, projection[4][3]{}, half_size[2], radius = 0;
  bool flat = false;  // no area on screen, so nothing to reach: a scale of zero, or edge-on

  StepReach(const std::array<double, 16>& clip, uint32_t width, uint32_t height);
  bool pads(const double lo[2], const double hi[2], double out[4]) const;
  bool path_pads(const CardGlyph&, const Outline&, const double lo[2], const double hi[2], double out[4]) const;
  bool safe(const Region&) const;

 private:
  bool scale(const double lo[2], const double hi[2], double& out) const;
};

StepReach::StepReach(const std::array<double, 16>& clip, uint32_t width, uint32_t height)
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
  flat = !det;
  if (flat || !std::isfinite(det)) return;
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

// For a plane point u = F(q), F(q+v) = (u + W*A*v)/(1 + W*g.v), with A
// the first two inverse rows' slopes: a pad is this scale times slopes
// less the edge's coordinate times g. A horizon in either the shape or
// its expanded support invalidates the bound.
bool StepReach::scale(const double lo[2], const double hi[2], double& out) const {
  const auto& w = projection[3];
  double max_w = w[2], min_w = w[2];
  for (int k = 0; k < 2; ++k) {
    max_w += std::max(w[k] * lo[k], w[k] * hi[k]);
    min_w += std::min(w[k] * lo[k], w[k] * hi[k]);
  }
  const double reach = max_w * radius;
  const double den = 1 - reach * (std::abs(inverse[2][0]) + std::abs(inverse[2][1]));
  out = reach / den;
  return radius > 0 && min_w > 0 && den > 0;
}

// Outward displacements of the rectangle's edges (lo x, y, hi x, y).
// Subtract each edge before bounding: ink is already on its inside.
bool StepReach::pads(const double lo[2], const double hi[2], double out[4]) const {
  double s;
  if (!scale(lo, hi, s)) return false;
  const auto& g = inverse[2];
  for (int k = 0; k < 2; ++k) {
    out[k] = s * (std::abs(inverse[k][0] - lo[k] * g[0]) + std::abs(inverse[k][1] - lo[k] * g[1]));
    out[k + 2] = s * (std::abs(inverse[k][0] - hi[k] * g[0]) + std::abs(inverse[k][1] - hi[k] * g[1]));
  }
  return true;
}

// The same displacement of the path's own bounds, in path axes: the
// numerator slopes become G^-1 (A - translation*g).
bool StepReach::path_pads(const CardGlyph& glyph, const Outline& path, const double lo[2], const double hi[2],
                          double out[4]) const {
  double s;
  if (!scale(lo, hi, s)) return false;
  const auto& g = inverse[2];
  const double a = glyph.xf[0], b = glyph.xf[1], c = glyph.xf[2], d = glyph.xf[3];
  const double det = a * d - b * c;
  for (int k = 0; k < 2; ++k) {
    const double r = (k ? -b : d) / det, t = (k ? a : -c) / det;
    auto slope = [&](int axis) {
      return r * (inverse[0][axis] - glyph.xfe[0] * g[axis]) + t * (inverse[1][axis] - glyph.xfe[1] * g[axis]);
    };
    const double dx = slope(0), dy = slope(1);
    auto pad = [&](double edge) { return s * (std::abs(dx - edge * g[0]) + std::abs(dy - edge * g[1])); };
    out[k] = pad(path.lo[k]);
    out[k + 2] = pad(path.hi[k]);
  }
  return true;
}

// Every quad inside the region must survive cardVertex's float path-to-
// plane transform and its float copy of the double projection. Use
// magnitudes before cancellation at each stage. Eight epsilons cover
// narrowing, two products and two adds; reserve a floor for subnormals
// flushed to zero. Keep half the 1/8-pixel slack for rasterization and
// require strict depth containment. Lateral viewport clipping alone is
// fine. The tests are linear over the region, or bounded by its extremes.
bool StepReach::safe(const Region& r) const {
  constexpr double eps = std::numeric_limits<float>::epsilon();
  constexpr double tiny = std::numeric_limits<float>::min();
  constexpr double limit = .5 * std::numeric_limits<float>::max();
  double far[2], delta[2];
  for (int k = 0; k < 2; ++k) {
    if (!(r.size[k] < limit)) return false;
    far[k] = std::max(std::abs(r.lo[k]), std::abs(r.hi[k]));
    delta[k] = 8 * (eps * r.size[k] + tiny * r.small);
  }
  auto least = [&](double a, double b, double c) {
    return c + std::min(a * r.lo[0], a * r.hi[0]) + std::min(b * r.lo[1], b * r.hi[1]);
  };
  double error[4];
  for (int j = 0; j < 4; ++j) {
    const auto& row = projection[j];
    const double a = std::abs(row[0]), b = std::abs(row[1]);
    const double carried = a * delta[0] + b * delta[1];
    const double size = a * far[0] + b * far[1] + std::abs(row[2]) + carried;
    if (!(size < limit && a < limit && b < limit)) return false;
    error[j] = carried + 8 * (eps * size + tiny * (1 + far[0] + far[1] + delta[0] + delta[1]));
  }
  const auto &z = projection[2], &w = projection[3];
  const double min_w = least(w[0], w[1], w[2]), least_w = min_w - error[3];
  if (!(least_w > 0 && least(z[0], z[1], z[2]) > error[2] &&
        least(w[0] - z[0], w[1] - z[1], w[2] - z[2]) > error[2] + error[3])) return false;
  for (int j = 0; j < 2; ++j) {
    const auto& row = projection[j];
    const double most = -std::min(least(row[0], row[1], row[2]), least(-row[0], -row[1], -row[2]));
    if (!(half_size[j] * (error[j] + most / min_w * error[3]) < least_w / 16)) return false;
  }
  return true;
}

// The displacement, equal in both plane axes, that the glyph's own
// padding absorbs in its path axes.
double slack(const CardGlyph& g, const Outline& path) {
  const double a = g.xf[0], b = g.xf[1], c = g.xf[2], d = g.xf[3], det = std::abs(a * d - b * c);
  const double x = std::min(path.lo[0] - g.box[0], g.box[2] - path.hi[0]);
  const double y = std::min(path.lo[1] - g.box[1], g.box[3] - path.hi[1]);
  const double s = std::min(x * det / (std::abs(d) + std::abs(c)), y * det / (std::abs(b) + std::abs(a)));
  return s > 0 ? s : 0;  // 0 for a degenerate transform's NaN
}

// The outline's bounds in the plane. The path's own box transforms to
// them exactly without rotation or shear; otherwise it can be far too
// large, so transform the controls.
void plane_bounds(const CardGlyph& g, const Outline& path, double lo[2], double hi[2]) {
  if (!g.xf[1] && !g.xf[2]) {
    for (int k = 0; k < 2; ++k) {
      const double u = g.xf[3 * k] * path.lo[k] + g.xfe[k], v = g.xf[3 * k] * path.hi[k] + g.xfe[k];
      lo[k] = std::min(u, v), hi[k] = std::max(u, v);
    }
    return;
  }
  for (int k = 0; k < 2; ++k) lo[k] = INFINITY, hi[k] = -INFINITY;
  for (size_t i = 0; i < path.curves.size(); i += 8)
    for (size_t j = i; j < i + 6; j += 2)
      for (int k = 0; k < 2; ++k) {
        const double u = double(g.xf[k]) * path.curves[j] + double(g.xf[k + 2]) * path.curves[j + 1] + g.xfe[k];
        lo[k] = std::min(lo[k], u), hi[k] = std::max(hi[k], u);
      }
}

float outward(double v, bool up) {
  const float f = float(v);
  return (up ? f < v : f > v) ? std::nextafter(f, up ? INFINITY : -INFINITY) : f;
}

}  // namespace

Outline outline_of(std::span<const float> curves) {
  Outline o{curves, {INFINITY, INFINITY}, {-INFINITY, -INFINITY}};
  for (size_t i = 0; i < curves.size(); i += 8)
    for (size_t j = i; j < i + 6; ++j) {
      o.lo[j % 2] = std::min(o.lo[j % 2], double(curves[j]));
      o.hi[j % 2] = std::max(o.hi[j % 2], double(curves[j]));
    }
  return o;
}

void cover_card(std::span<CardGlyph> glyphs, std::span<const Outline* const> outlines,
                std::span<const std::array<double, 16>> clips, uint32_t width, uint32_t height) {
  std::vector<StepReach> steps;
  steps.reserve(clips.size());
  for (const auto& clip : clips) {
    const StepReach step(clip, width, height);
    if (step.flat) continue;
    if (!(step.radius > 0)) return;
    steps.push_back(step);
  }
  if (steps.empty()) return;
  // Most cards end here, on one bound for all their glyphs per step.
  Region quads;
  double spare = INFINITY;
  for (size_t i = 0; i < glyphs.size(); ++i) {
    quads.add_quad(glyphs[i]);
    spare = std::min(spare, slack(glyphs[i], *outlines[i]));
  }
  const auto all_safe = [&](const Region& r) { return std::ranges::all_of(steps, [&](auto& s) { return s.safe(r); }); };
  const bool enough = std::ranges::all_of(steps, [&](const StepReach& s) {
    double pad[4];
    return s.pads(quads.lo, quads.hi, pad) && *std::max_element(pad, pad + 4) <= spare;
  });
  if (enough && all_safe(quads)) return;

  // One box a glyph, for the furthest displacement at any step. A pixel of a step at which the card is far smaller than
  // at another is many pixels there, without a limit as a card grows out of nothing in the shutter. Such a step goes
  // without: it shows the least of the mark, and the box would cost the others the whole frame.
  constexpr double kFar = 4;  // times the least displacement
  using Box = std::array<double, 4>;  // lo x, y, hi x, y
  std::vector<Box> each(steps.size());
  const auto bound = [&](const double lo[2], const double hi[2], auto&& pads, double most[4]) -> std::optional<Box> {
    Box least{INFINITY, INFINITY, INFINITY, INFINITY};
    for (size_t k = 0; k < steps.size(); ++k) {
      if (!pads(steps[k], each[k].data())) return std::nullopt;
      for (int e = 0; e < 4; ++e) least[e] = std::min(least[e], each[k][e]);
    }
    bool any = false;
    for (const auto& pad : each) {
      bool far = false;
      for (int e = 0; e < 4; ++e) far |= pad[e] > kFar * least[e];
      if (far) continue;
      any = true;
      for (int e = 0; e < 4; ++e) most[e] = std::max(most[e], pad[e]);
    }
    if (!any) return std::nullopt;
    const Box b{outward(lo[0] - most[0], false), outward(lo[1] - most[1], false),
                outward(hi[0] + most[2], true), outward(hi[1] + most[3], true)};
    if (!std::ranges::all_of(b, [](double v) { return std::isfinite(v); })) return std::nullopt;
    return b;
  };
  const auto area = [](const Box& b) { return (b[2] - b[0]) * (b[3] - b[1]); };
  const auto quad_safe = [&](const CardGlyph& g) {
    Region own;
    own.add_quad(g);
    return all_safe(own);
  };
  std::vector<Box> boxes(glyphs.size(), Box{});  // in the plane; empty: leave the glyph
  Region all;
  for (size_t i = 0; i < glyphs.size(); ++i) {
    auto& g = glyphs[i];
    const auto& path = *outlines[i];
    double lo[2], hi[2], most[4]{};
    plane_bounds(g, path, lo, hi);
    if (!(lo[0] < hi[0] && lo[1] < hi[1])) continue;
    const auto plane = bound(lo, hi, [&](auto& s, double* pad) { return s.pads(lo, hi, pad); }, most);
    if (!plane) continue;
    if (*std::max_element(most, most + 4) <= slack(g, path) && quad_safe(g)) continue;
    // Turned or sheared, a long mark can be thin in its path's axes and
    // fill the viewport with empty launches in the plane's. Spend the
    // tighter bound in those axes, and take the smaller box.
    if (g.xf[1] || g.xf[2]) {
      double need[4]{};
      const auto own = bound(path.lo, path.hi, [&](auto& s, double* pad) { return s.path_pads(g, path, lo, hi, pad); }, need);
      if (own) {
        const auto& b = *own;
        const bool room = g.box[0] <= b[0] && g.box[1] <= b[1] && g.box[2] >= b[2] && g.box[3] >= b[3];
        if (room && quad_safe(g)) continue;
        const double det = std::abs(double(g.xf[0]) * g.xf[3] - double(g.xf[1]) * g.xf[2]);
        auto padded = g;
        for (int e = 0; e < 4; ++e) padded.box[e] = float(b[e]);
        if (det * area(b) < area(*plane) && quad_safe(padded)) {
          g = padded;
          continue;
        }
      }
    }
    const auto& box = *plane;
    boxes[i] = box;
    all.add_plane(box.data(), box.data() + 2);
  }
  const bool together = all_safe(all);
  for (size_t i = 0; i < glyphs.size(); ++i) {
    const auto& box = boxes[i];
    if (!(box[0] < box[2])) continue;
    if (!together) {
      Region own;
      own.add_plane(box.data(), box.data() + 2);
      if (!all_safe(own)) continue;
    }
    auto& g = glyphs[i];
    for (int e = 0; e < 4; ++e) g.box[e] = float(box[e]);
    g.xf[0] = g.xf[3] = 1;
    g.xf[1] = g.xf[2] = g.xfe[0] = g.xfe[1] = 0;
  }
}

}  // namespace palladion::render::view3d::detail
