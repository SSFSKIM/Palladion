#include "palladion/eval/rig.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <limits>
#include <numbers>

namespace palladion::eval {
namespace {

constexpr double kEps = 1e-300;
constexpr double kHalf = 1.19e-7;  // a float's step, where the plain form follows a rig that is worked out in floats

// ---- three, nine and twelve numbers --------------------------------------------------------------------------------
struct V3 {
  double x, y, z;
};
struct M3 {  // column after column
  std::array<double, 9> m;
  double operator()(int r, int c) const { return m[std::size_t(3 * c + r)]; }
  double& operator()(int r, int c) { return m[std::size_t(3 * c + r)]; }
};
V3 v3(const double* p) { return {p[0], p[1], p[2]}; }
M3 m3(const double* p) {
  M3 out;
  std::copy_n(p, 9, out.m.begin());
  return out;
}
void put(double* to, const V3& v) { to[0] = v.x, to[1] = v.y, to[2] = v.z; }
void put(double* to, const M3& m) { std::ranges::copy(m.m, to); }
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator*(V3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double length(V3 a) { return std::sqrt(dot(a, a)); }
V3 unit(V3 a) { return a * (1 / std::max(length(a), kEps)); }
V3 column(const M3& m, int c) { return {m(0, c), m(1, c), m(2, c)}; }
void column(M3& m, int c, V3 v) { m(0, c) = v.x, m(1, c) = v.y, m(2, c) = v.z; }
V3 operator*(const M3& m, V3 v) { return column(m, 0) * v.x + column(m, 1) * v.y + column(m, 2) * v.z; }
M3 operator*(const M3& a, const M3& b) {
  M3 out;
  for (int c = 0; c < 3; ++c) column(out, c, a * column(b, c));
  return out;
}
double volume(const M3& m) { return dot(column(m, 0), cross(column(m, 1), column(m, 2))); }

M3 about(int axis, double a) {
  M3 m{};
  const double c = std::cos(a), s = std::sin(a);
  const int i = (axis + 1) % 3, j = (axis + 2) % 3;
  m(axis, axis) = 1, m(i, i) = m(j, j) = c, m(j, i) = s, m(i, j) = -s;
  return m;
}

constexpr int kOrders[6][3] = {{0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}};
double& at(V3& v, int i) { return i == 0 ? v.x : i == 1 ? v.y : v.z; }

M3 from_euler(V3 e, int order) {
  const auto [i, j, k] = kOrders[order];
  return about(k, at(e, k)) * about(j, at(e, j)) * about(i, at(e, i));
}

M3 straight(const M3& m) {
  M3 out;
  for (int c = 0; c < 3; ++c) column(out, c, unit(column(m, c)));
  return out;
}

// The two sets of angles in half a turn that give a rotation.
void two_eulers(const M3& r, int order, V3& a, V3& b) {
  const auto [i, j, k] = kOrders[order];
  const bool odd = (j - i + 3) % 3 != 1;
  const double cy = std::hypot(r(i, i), r(j, i));
  if (cy > 16 * kHalf) {
    at(a, i) = std::atan2(r(k, j), r(k, k)), at(a, j) = std::atan2(-r(k, i), cy), at(a, k) = std::atan2(r(j, i), r(i, i));
    const auto other = [](double v) { return v > 0 ? v - std::numbers::pi : v + std::numbers::pi; };  // of the opposite direction
    at(b, i) = other(at(a, i)), at(b, j) = (r(k, i) > 0 ? -1 : 1) * std::numbers::pi - at(a, j), at(b, k) = other(at(a, k));
  } else {
    at(a, i) = std::atan2(-r(j, k), r(j, j)), at(a, j) = std::atan2(-r(k, i), cy), at(a, k) = 0;
    b = a;
  }
  if (odd) a = a * -1, b = b * -1;
}
double sum_abs(V3 v) { return std::abs(v.x) + std::abs(v.y) + std::abs(v.z); }
V3 to_euler(const M3& m, int order) {
  V3 a{}, b{};
  two_eulers(straight(m), order, a, b);
  return sum_abs(a) > sum_abs(b) ? b : a;
}
V3 near(V3 e, V3 old) {
  constexpr double turn = 2 * std::numbers::pi;
  for (int i = 0; i < 3; ++i) {
    const double d = at(e, i) - at(old, i);
    if (d > 5.1) at(e, i) -= std::floor(d / turn + .5) * turn;
    else if (d < -5.1) at(e, i) += std::floor(-d / turn + .5) * turn;
  }
  V3 d = e - old;
  for (int i = 0; i < 3; ++i) {
    const bool small = std::abs(at(d, (i + 1) % 3)) < 1.6 && std::abs(at(d, (i + 2) % 3)) < 1.6;
    if (at(d, i) > 3.2 && small) at(e, i) -= turn;
    else if (at(d, i) < -3.2 && small) at(e, i) += turn;
  }
  return e;
}
V3 to_near_euler(const M3& m, V3 old, int order) {
  V3 a{}, b{};
  two_eulers(straight(m), order, a, b);
  a = near(a, old), b = near(b, old);
  return sum_abs(a - old) > sum_abs(b - old) ? b : a;
}

using Quat = std::array<double, 4>;  // w, x, y, z
Quat unit(Quat q) {
  const double n = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
  if (!(n > 0)) return {1, 0, 0, 0};
  for (double& v : q) v /= n;
  return q;
}
M3 from_quat(Quat q) {
  const auto [w, x, y, z] = unit(q);
  return {{1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y), 2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x), 2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y)}};
}
Quat to_quat(const M3& m) {
  M3 r = straight(m);
  if (volume(r) < 0)
    for (double& v : r.m) v = -v;
  const double t[4] = {r(0, 0) + r(1, 1) + r(2, 2), r(0, 0) - r(1, 1) - r(2, 2), r(1, 1) - r(0, 0) - r(2, 2), r(2, 2) - r(0, 0) - r(1, 1)};
  Quat q;
  switch (std::max_element(t, t + 4) - t) {
    case 0: q = {1 + t[0], r(2, 1) - r(1, 2), r(0, 2) - r(2, 0), r(1, 0) - r(0, 1)}; break;
    case 1: q = {r(2, 1) - r(1, 2), 1 + t[1], r(0, 1) + r(1, 0), r(0, 2) + r(2, 0)}; break;
    case 2: q = {r(0, 2) - r(2, 0), r(0, 1) + r(1, 0), 1 + t[2], r(1, 2) + r(2, 1)}; break;
    default: q = {r(1, 0) - r(0, 1), r(0, 2) + r(2, 0), r(1, 2) + r(2, 1), 1 + t[3]};
  }
  q = unit(q);
  if (q[0] < 0)
    for (double& v : q) v = -v;
  return q;
}
M3 from_axis(V3 a, double by) {
  const double c = std::cos(by), s = std::sin(by), k = 1 - c;
  return {{c + k * a.x * a.x, s * a.z + k * a.y * a.x, -s * a.y + k * a.z * a.x, -s * a.z + k * a.x * a.y, c + k * a.y * a.y, s * a.x + k * a.z * a.y, s * a.y + k * a.x * a.z, -s * a.x + k * a.y * a.z, c + k * a.z * a.z}};
}
V3 size(const M3& m) { return {length(column(m, 0)), length(column(m, 1)), length(column(m, 2))}; }
M3 columns(M3 m, V3 s) {
  for (int c = 0; c < 3; ++c) column(m, c, column(m, c) * at(s, c));
  return m;
}

M3 right_angles(const M3& m, int axis, bool normal) {
  V3 a = column(m, axis), b = column(m, (axis + 1) % 3), c = column(m, (axis + 2) % 3);
  const double l1 = std::max(dot(a, a), kEps);
  b = b - a * (dot(b, a) / l1), c = c - a * (dot(c, a) / l1);
  if (normal) a = a * (1 / std::sqrt(l1));
  const double lb = length(b), lc = length(c);
  const V3 nb = unit(b), nc = unit(c);
  const double cos = std::clamp(dot(nb, nc), -1.0, 1.0);
  if (std::abs(cos) > 1e-4 && std::abs(cos) < 1 - kHalf) {
    const double angle = std::acos(cos), to = angle + (std::numbers::pi / 2 - angle) / 2;
    const V3 p = unit(nb - nc * cos) * std::sin(to) + nc * std::cos(to), q = unit(cross(cross(p, nc), p));
    const double f = std::sqrt(std::max(std::sin(angle), 0.0));
    b = normal ? p : p * (lb * f), c = normal ? q : q * (lc * f);
  } else if (normal) {
    b = nb, c = nc;
  }
  M3 out;
  column(out, axis, a), column(out, (axis + 1) % 3, b), column(out, (axis + 2) % 3, c);
  return out;
}

// A turn and what is stretched before it. The columns are turned until they stand at right angles to each other (Jacobi, one-sided), which
// keeps the small ones of a flat matrix exact.
void polar(const M3& m, M3& r, M3& p) {
  M3 a = m, v{{1, 0, 0, 0, 1, 0, 0, 0, 1}};
  for (int sweep = 0; sweep < 12; ++sweep) {
    double off = 0;
    for (const auto [i, j] : {std::pair{0, 1}, {0, 2}, {1, 2}}) {
      const V3 x = column(a, i), y = column(a, j);
      const double xx = dot(x, x), yy = dot(y, y), xy = dot(x, y);
      if (std::abs(xy) <= 4e-16 * std::sqrt(xx * yy)) continue;  // most bones' are at right angles already
      off = std::max(off, std::abs(xy) / std::max(std::sqrt(xx * yy), kEps));
      const double z = (yy - xx) / (2 * xy), t = (z >= 0 ? 1 : -1) / (std::abs(z) + std::sqrt(1 + z * z)), c = 1 / std::sqrt(1 + t * t), s = c * t;
      const V3 p0 = column(v, i), q0 = column(v, j);
      column(a, i, x * c - y * s), column(a, j, x * s + y * c);
      column(v, i, p0 * c - q0 * s), column(v, j, p0 * s + q0 * c);
    }
    if (off < 1e-15) break;
  }
  V3 s = size(a), u[3];
  const double most = std::max({s.x, s.y, s.z});
  int flat = 0, which = 0;
  for (int c = 0; c < 3; ++c) {
    u[c] = unit(column(a, c));
    if (at(s, c) <= 1e-14 * most) ++flat, which = c;
  }
  if (flat == 1) {  // what has no thickness gets a side by the two others
    u[which] = cross(u[(which + 1) % 3], u[(which + 2) % 3]);
    if (volume(v) < 0) u[which] = u[which] * -1;
  }
  M3 left;
  for (int c = 0; c < 3; ++c) column(left, c, u[c]);
  const M3 back{{v(0, 0), v(0, 1), v(0, 2), v(1, 0), v(1, 1), v(1, 2), v(2, 0), v(2, 1), v(2, 2)}};
  r = left * back, p = columns(v, s) * back;
  if (volume(r) < 0)
    for (std::size_t i = 0; i < 9; ++i) r.m[i] = -r.m[i], p.m[i] = -p.m[i];
}

Quat slerp(const Quat& a, Quat b, double t) {
  double d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
  if (d < 0)
    for (double& v : b) v = -v;
  const double o = std::acos(std::clamp(std::abs(d), -1.0, 1.0)), s = std::sin(o);
  const double x = s > 1e-8 ? std::sin((1 - t) * o) / s : 1 - t, y = s > 1e-8 ? std::sin(t * o) / s : t;
  Quat out;
  for (std::size_t i = 0; i < 4; ++i) out[i] = x * a[i] + y * b[i];
  return out;
}
void between(const double* a, const double* b, double t, double* to) {
  if (t == 0 || t == 1) {
    std::copy_n(t == 0 ? a : b, 12, to);
    return;
  }
  M3 ra, pa, rb, pb;
  polar(m3(a), ra, pa), polar(m3(b), rb, pb);
  M3 p;
  for (std::size_t i = 0; i < 9; ++i) p.m[i] = pa.m[i] + (pb.m[i] - pa.m[i]) * t;
  put(to, from_quat(slerp(to_quat(ra), to_quat(rb), t)) * p);
  for (int i = 9; i < 12; ++i) to[i] = a[i] + (b[i] - a[i]) * t;
}

M3 along_y(V3 v, double roll) {
  const auto [x, y, z] = v;
  double th = 1 + y;
  const double alt = x * x + z * z;
  const bool far = th > 6.1e-3 || alt > 2.5e-4 * 2.5e-4;
  if (th <= 6.1e-3) th = alt * .5 + alt * alt * .125;
  const M3 m = far ? M3{{1 - x * x / th, -x, -x * z / th, x, y, z, -x * z / th, -z, 1 - z * z / th}} : M3{{-1, 0, 0, 0, -1, 0, 0, 0, 1}};
  return from_axis(v, roll) * m;
}

// The matrices at the ends of the pieces of a bent bone (bones.py _pieces).
void pieces(const double* c, V3 s1, V3 s2, double r1, double r2, V3 own, int m, double* out) {
  const V3 p[4] = {v3(c), v3(c + 3), v3(c + 6), v3(c + 9)};
  const auto place = [&](double t) { const double u = 1 - t; return p[0] * (u * u * u) + p[1] * (3 * u * u * t) + p[2] * (3 * u * t * t) + p[3] * (t * t * t); };
  const auto slope = [&](double t) { const double u = 1 - t; return ((p[1] - p[0]) * (u * u) + (p[2] - p[1]) * (2 * u * t) + (p[3] - p[2]) * (t * t)) * 3; };
  constexpr int kFine = 32;
  std::array<double, kFine + 1> gone{};
  V3 last = p[0];
  for (int i = 1; i <= kFine; ++i) {
    const V3 now = place(double(i) / kFine);
    gone[std::size_t(i)] = gone[std::size_t(i - 1)] + length(now - last), last = now;
  }
  // Each piece's length goes as the scale along the bone where it lies.
  double total = 0;
  const auto wide = [&](int i) { const double f = double(i) / m; return s1.y * (1 - f) + s2.y * f; };
  for (int i = 0; i < m; ++i) total += (wide(i) + wide(i + 1)) / 2;
  double so_far = 0;
  int k = 0;
  for (int i = 0; i <= m; ++i) {
    if (i) so_far += (wide(i - 1) + wide(i)) / 2;
    double t = i == 0 ? 0 : 1;
    if (i > 0 && i < m) {
      const double want = so_far / std::max(total, kEps) * gone[kFine];
      while (k < kFine - 1 && gone[std::size_t(k + 1)] <= want) ++k;
      const double a = gone[std::size_t(k)], b = gone[std::size_t(k + 1)];
      t = want >= gone[kFine] ? 1 : (k + (b > a ? std::clamp((want - a) / (b - a), 0.0, 1.0) : 0)) / kFine;
    }
    V3 way = slope(t);
    if (i == 0 || i == m) {
      const V3 first = (i ? p[3] - p[2] : p[1] - p[0]) * 3, second = (i ? (p[1] - p[2] * 2 + p[3]) * -1 : p[0] - p[1] * 2 + p[2]) * 6;
      const double ratio = dot(first, first) / std::max(dot(second, second), kEps);
      way = first + second * (ratio < .01 ? .1 - std::sqrt(std::min(ratio, 1.0)) : 0);
    }
    const double f = double(i) / m;
    const M3 r = along_y(length(way) > 0 ? unit(way) : V3{0, 1, 0}, r1 * (1 - f) + r2 * f);
    const V3 at_ = place(t);
    double* to = out + 12 * i;
    for (int col = 0; col < 3; ++col) {
      V3 s = s1 * (1 - f) + s2 * f;
      V3 v = column(r, col) * (at(own, col) * at(s, col));
      put(to + 3 * col, V3{v.x / own.x, v.y / own.y, v.z / own.z});
    }
    put(to + 9, V3{at_.x / own.x, at_.y / own.y, at_.z / own.z});
  }
}

void multiply(const double* a, const double* b, double* to) {
  const M3 r = m3(a);
  for (int c = 0; c < 4; ++c) put(to + 3 * c, r * v3(b + 3 * c));
  for (int i = 0; i < 3; ++i) to[9 + i] += a[9 + i];
}
void undo(const double* a, double* to) {
  const V3 x = v3(a), y = v3(a + 3), z = v3(a + 6), p = v3(a + 9);
  const V3 r[3] = {cross(y, z), cross(z, x), cross(x, y)};
  const double d = 1 / dot(x, r[0]);
  for (int i = 0; i < 3; ++i) to[i] = r[i].x * d, to[3 + i] = r[i].y * d, to[6 + i] = r[i].z * d, to[9 + i] = -dot(r[i], p) * d;
}

// ---- steps over numbers, ExprOp's ----------------------------------------------------------------------------------
double mod(double a, double b) {
  double r = std::fmod(a, b);
  if (r != 0 && (r < 0) != (b < 0)) r += b;
  return r == 0 ? std::copysign(0.0, b) : r;
}
template <class F>
void each(double* to, std::uint32_t n, const double* a, int sa, F f) {
  for (std::uint32_t i = 0; i < n; ++i) to[i] = f(a[i * std::uint32_t(sa)]);
}
template <class F>
void each(double* to, std::uint32_t n, const double* a, int sa, const double* b, int sb, F f) {
  for (std::uint32_t i = 0; i < n; ++i) to[i] = f(a[i * std::uint32_t(sa)], b[i * std::uint32_t(sb)]);
}

constexpr std::uint8_t kWidths[][6] = {{},       {12, 12}, {9, 9}, {9, 3}, {12}, {3, 3}, {3}, {3}, {1}, {3}, {9}, {9, 3}, {3, 3}, {4}, {9}, {3, 1},
                                       {9}, {9}, {9}, {9}, {9, 3}, {9}, {12, 12, 1}, {3, 1}, {1}, {12, 3, 3, 1, 1, 3}};
constexpr std::uint8_t kGives[] = {0, 12, 9, 3, 12, 3, 1, 3, 9, 9, 3, 3, 3, 9, 4, 9, 9, 3, 1, 12, 9, 9, 12, 9, 1, 0};
constexpr std::uint8_t kScalars[34] = {0, 0, 0, 2, 2, 2, 2, 1, 2, 1, 1, 1, 1, 1, 1, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 1, 2, 2, 3};

}  // namespace

std::uint32_t rig_operands(const RigStep& s) {
  if (s.op < kBlocks) return s.op < std::size(kScalars) ? kScalars[s.op] : s.op == 39 ? 2 : 0;
  if (s.op == std::uint16_t(RigOp::Pack)) return s.count;
  if (s.op - kBlocks >= int(std::size(kWidths))) return 0;
  std::uint32_t n = 0;
  while (n < 6 && kWidths[s.op - kBlocks][n]) ++n;
  return n;
}
std::uint32_t rig_width(const RigStep& s, std::uint32_t operand) {
  return s.op < kBlocks ? s.count : s.op == std::uint16_t(RigOp::Pack) ? 1 : kWidths[s.op - kBlocks][operand];
}

double RigCurve::at(double t) const {
  const std::size_t n = x.size();
  if (t <= x.front()) return y.front() + (t - x.front()) * before;
  if (t >= x.back()) return y.back() + (t - x.back()) * after;
  const std::size_t i = std::size_t(std::ranges::upper_bound(x, t) - x.begin()) - 1;
  if (i + 1 >= n || t == x[i]) return y[i];
  const double* p = cubics.data() + 8 * i;
  if (ways[i] == Way::Held || (p[1] == p[3] && p[3] == p[5] && p[5] == p[7])) return p[1];
  if (ways[i] == Way::Straight) return p[1] + (p[7] - p[1]) * (t - p[0]) / (p[6] - p[0]);
  const auto go = [&](double s, int c) { const double u = 1 - s; return u * u * u * p[c] + 3 * u * u * s * p[2 + c] + 3 * u * s * s * p[4 + c] + s * s * s * p[6 + c]; };
  // Its x rises all the way: Newton's steps, held within what is known to have it.
  double lo = 0, hi = 1, s = (t - p[0]) / (p[6] - p[0]);
  for (int k = 0; k < 60 && hi - lo > 4e-16; ++k) {
    const double f = go(s, 0) - t;
    if (f == 0) break;
    (f < 0 ? lo : hi) = s;
    const double u = 1 - s, d = 3 * (u * u * (p[2] - p[0]) + 2 * u * s * (p[4] - p[2]) + s * s * (p[6] - p[4]));
    const double next = s - f / d;
    const double was = s;
    s = d > 0 && next > lo && next < hi ? next : (lo + hi) / 2;
    if (std::abs(s - was) < 1e-16) break;
  }
  return go(s, 1);
}

std::string lay_out(RigProgram& p) {
  p.args_of.clear(), p.gives_at.clear();
  p.args_of.reserve(p.steps.size()), p.gives_at.reserve(p.steps.size());
  if (p.inputs > p.numbers.size()) return "more inputs than numbers";
  std::uint64_t at = p.numbers.size(), arg = 0;
  for (std::size_t k = 0; k < p.steps.size(); ++k) {
    const RigStep& s = p.steps[k];
    const auto wrong = [&](const char* what) { return "step " + std::to_string(k) + " " + what; };
    const std::uint32_t n = rig_operands(s);
    if (!n || !s.count) return wrong("is none that there is");
    if (s.op > kBlocks) {
      const std::uint32_t gives = s.op == std::uint16_t(RigOp::Pieces) ? 12u * (s.how + 1u) : kGives[s.op - kBlocks];
      if (s.count != gives) return wrong("gives another count of numbers than it does");
      const RigOp op = RigOp(s.op);
      const bool turns = op == RigOp::FromEuler || op == RigOp::ToEuler || op == RigOp::ToNearEuler;
      if ((op == RigOp::Curve && s.how >= p.curves.size()) || (turns && s.how > 5) || (op == RigOp::About && s.how > 2) || (op == RigOp::RightAngles && ((s.how & 3) == 3 || s.how > 6)) || (op == RigOp::Pieces && !s.how))
        return wrong("has a way that is none");
    }
    if (arg + n > p.args.size()) return wrong("has fewer operands than it reads");
    for (std::uint32_t i = 0; i < n; ++i) {
      const std::uint32_t a = p.args[arg + i];
      if (s.op > kBlocks && (a & kOne)) return wrong("takes one number for all of a block's");
      const std::uint32_t wide = a & kOne ? 1 : rig_width(s, i);
      if (std::uint64_t(a & ~kOne) + wide > at) return wrong("reads what comes after it");
    }
    p.args_of.push_back(std::uint32_t(arg)), p.gives_at.push_back(std::uint32_t(at));
    arg += n, at += s.count;
    if (at >= kOne) return wrong("lies past what can be named");
  }
  if (arg != p.args.size()) return "operands that no step reads";
  for (std::size_t k = 0; k < p.curves.size(); ++k) {
    const RigCurve& c = p.curves[k];
    if (c.x.empty() || c.y.size() != c.x.size() || c.ways.size() + 1 != c.x.size() || c.cubics.size() != 8 * c.ways.size() || !std::ranges::is_sorted(c.x)) return "curve " + std::to_string(k) + " is none";
  }
  p.size = std::uint32_t(at);
  return {};
}

RigPartOf rig_part(const RigProgram& p, std::span<const std::uint32_t> places) {
  static std::atomic<std::uint64_t> ids{0};
  RigPartOf out;
  out.id = ++ids;
  std::vector<char> taken(p.steps.size(), 0), told(p.inputs, 0);
  std::vector<std::uint32_t> todo;
  const auto want = [&](std::uint32_t place) {
    if (place >= p.numbers.size()) {
      const std::uint32_t k = std::uint32_t(std::ranges::upper_bound(p.gives_at, place) - p.gives_at.begin()) - 1;
      if (!taken[k]) taken[k] = 1, todo.push_back(k);
    } else if (place >= p.known()) {
      told[place - p.known()] = 1;
    }
  };
  for (const std::uint32_t place : places) want(place);
  while (!todo.empty()) {
    const std::uint32_t k = todo.back();
    todo.pop_back();
    const RigStep& s = p.steps[k];
    for (std::uint32_t i = 0, n = rig_operands(s); i < n; ++i) {
      const std::uint32_t a = p.args[p.args_of[k] + i], wide = a & kOne ? 1 : rig_width(s, i);
      for (std::uint32_t j = 0; j < wide; ++j) want((a & ~kOne) + j);
    }
  }
  for (std::uint32_t k = 0; k < taken.size(); ++k)
    if (taken[k]) out.steps.push_back(k);
  for (std::uint32_t k = 0; k < told.size(); ++k)
    if (told[k]) out.inputs.push_back(k);
  return out;
}

namespace {

void step(const RigProgram& p, std::uint32_t k, double* r) {
  const RigStep& s = p.steps[k];
  const std::uint32_t* a = p.args.data() + p.args_of[k];
  double* to = r + p.gives_at[k];
  const std::uint32_t n = s.count;
  if (s.op < kBlocks) {
    const auto x = [&](int i) { return r + (a[i] & ~kOne); };
    const auto by = [&](int i) { return a[i] & kOne ? 0 : 1; };
    const auto one = [&](auto f) { each(to, n, x(0), by(0), f); };
    const auto two = [&](auto f) { each(to, n, x(0), by(0), x(1), by(1), f); };
    switch (s.op) {
      case 3: return two([](double u, double v) { return u + v; });
      case 4: return two([](double u, double v) { return u - v; });
      case 5: return two([](double u, double v) { return u * v; });
      case 6: return two([](double u, double v) { return u / v; });
      case 7: return one([](double u) { return -u; });
      case 8: return two([](double u, double v) { return std::pow(u, v); });
      case 9: return one([](double u) { return std::sin(u); });
      case 10: return one([](double u) { return std::cos(u); });
      case 11: return one([](double u) { return std::tan(u); });
      case 12: return one([](double u) { return std::asin(u); });
      case 13: return one([](double u) { return std::acos(u); });
      case 14: return one([](double u) { return std::atan(u); });
      case 15: return two([](double u, double v) { return std::atan2(u, v); });
      case 16: return one([](double u) { return std::sinh(u); });
      case 17: return one([](double u) { return std::cosh(u); });
      case 18: return one([](double u) { return std::tanh(u); });
      case 19: return one([](double u) { return std::exp(u); });
      case 20: return one([](double u) { return std::log(u); });
      case 21: return one([](double u) { return std::sqrt(u); });
      case 22: return one([](double u) { return std::abs(u); });
      case 23: return one([](double u) { return std::floor(u); });
      case 24: return one([](double u) { return std::ceil(u); });
      case 25: return two([](double u, double v) { return std::isnan(u) || std::isnan(v) ? std::numeric_limits<double>::quiet_NaN() : std::min(u, v); });
      case 26: return two([](double u, double v) { return std::isnan(u) || std::isnan(v) ? std::numeric_limits<double>::quiet_NaN() : std::max(u, v); });
      case 27: return two([](double u, double v) { return u < v ? 1.0 : 0.0; });
      case 28: return two([](double u, double v) { return u <= v ? 1.0 : 0.0; });
      case 29: return two([](double u, double v) { return u == v ? 1.0 : 0.0; });
      case 30: return one([](double u) { return u == 0 ? 1.0 : 0.0; });
      case 31: return two([](double u, double v) { return u != 0 && v != 0 ? 1.0 : 0.0; });
      case 32: return two([](double u, double v) { return u != 0 || v != 0 ? 1.0 : 0.0; });
      case 33: {
        const double *c = x(0), *u = x(1), *v = x(2);
        const int sc = by(0), su = by(1), sv = by(2);
        for (std::uint32_t i = 0; i < n; ++i) to[i] = c[i * std::uint32_t(sc)] != 0 ? u[i * std::uint32_t(su)] : v[i * std::uint32_t(sv)];
        return;
      }
      case 39: return two(mod);
      default: return;
    }
  }
  const auto x = [&](int i) { return r + a[i]; };
  switch (RigOp(s.op)) {
    case RigOp::Pack:
      for (std::uint32_t i = 0; i < n; ++i) to[i] = r[a[i] & ~kOne];
      return;
    case RigOp::Mul12: return multiply(x(0), x(1), to);
    case RigOp::Mul9: return put(to, m3(x(0)) * m3(x(1)));
    case RigOp::Turn: return put(to, m3(x(0)) * v3(x(1)));
    case RigOp::Back12: return undo(x(0), to);
    case RigOp::Cross: return put(to, cross(v3(x(0)), v3(x(1))));
    case RigOp::Length: *to = length(v3(x(0))); return;
    case RigOp::Unit: return put(to, unit(v3(x(0))));
    case RigOp::About: return put(to, about(s.how, *x(0)));
    case RigOp::FromEuler: return put(to, from_euler(v3(x(0)), s.how));
    case RigOp::ToEuler: return put(to, to_euler(m3(x(0)), s.how));
    case RigOp::ToNearEuler: return put(to, to_near_euler(m3(x(0)), v3(x(1)), s.how));
    case RigOp::Near: return put(to, near(v3(x(0)), v3(x(1))));
    case RigOp::FromQuat: return put(to, from_quat({x(0)[0], x(0)[1], x(0)[2], x(0)[3]}));
    case RigOp::ToQuat: std::ranges::copy(to_quat(m3(x(0))), to); return;
    case RigOp::FromAxis: return put(to, from_axis(v3(x(0)), *x(1)));
    case RigOp::Straight: return put(to, straight(m3(x(0))));
    case RigOp::Size: return put(to, size(m3(x(0))));
    case RigOp::Volume: *to = volume(m3(x(0))); return;
    case RigOp::Split: {
      const M3 m = m3(x(0));
      M3 t = straight(m);
      V3 of = size(m);
      if (volume(t) < 0) {
        for (double& v : t.m) v = -v;
        of = of * -1;
      }
      put(to, t), put(to + 9, of);
      return;
    }
    case RigOp::Columns: return put(to, columns(m3(x(0)), v3(x(1))));
    case RigOp::RightAngles: return put(to, right_angles(m3(x(0)), s.how & 3, s.how & 4));
    case RigOp::Between: return between(x(0), x(1), *x(2), to);
    case RigOp::AlongY: return put(to, along_y(v3(x(0)), *x(1)));
    case RigOp::Curve: *to = p.curves[s.how].at(*x(0)); return;
    case RigOp::Pieces: return pieces(x(0), v3(x(1)), v3(x(2)), *x(3), *x(4), v3(x(5)), s.how, to);
  }
}

}  // namespace

void run_rig(const RigProgram& p, std::span<double> row, std::span<const std::uint32_t> which) {
  double* r = row.data();
  if (which.empty())
    for (std::uint32_t k = 0; k < p.steps.size(); ++k) step(p, k, r);
  else
    for (const std::uint32_t k : which) step(p, k, r);
}

void turn_and_stretch(const double* joint, double* quat, double* stretch) {
  const M3 m = m3(joint);
  const Quat q = to_quat(right_angles(m, 1, true));
  const M3 r = from_quat(q), back{{r(0, 0), r(0, 1), r(0, 2), r(1, 0), r(1, 1), r(1, 2), r(2, 0), r(2, 1), r(2, 2)}};
  std::ranges::copy(q, quat), put(stretch, back * m);
}

}  // namespace palladion::eval
