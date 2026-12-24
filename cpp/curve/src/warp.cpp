// Ports of Manim Community 0.20.1 (MIT licence, MANIM_LICENSE beside this file): the handle
// rule of VMobject.apply_function (scale_handle_to_anchor_distances before and after the map),
// VMobject.change_anchor_mode("smooth"), and manim.utils.bezier's
// get_smooth_cubic_bezier_handle_points with its closed and open solvers and its is_closed.
#include "palladion/curve/warp.h"

#include <cmath>
#include <stdexcept>

namespace palladion::curve {

namespace {

// VMobject.pre_function_handle_to_anchor_scale_factor.
constexpr double kHandleScale = 0.01;

BatchMap batch_of(const PointMap& map) {
  return [&map](std::span<double> xy) {
    for (std::size_t i = 0; i + 2 <= xy.size(); i += 2) {
      const auto q = map(xy[i], xy[i + 1]);
      xy[i] = q[0];
      xy[i + 1] = q[1];
    }
  };
}

// scale_handle_to_anchor_distances(factor) on one curve at p: h1 = a1 + factor * (h1 - a1),
// h2 = a2 + factor * (h2 - a2).
void scale_handles(double* p, double factor) {
  for (int d = 0; d < 2; ++d) {
    p[2 + d] = p[d] + factor * (p[2 + d] - p[d]);
    p[4 + d] = p[6 + d] + factor * (p[4 + d] - p[6 + d]);
  }
}

// manim.utils.bezier.is_closed on anchors: the tolerance is relative to the first point's
// coordinate with its sign, so it is negative for a start below about -1e-3.
bool smooth_as_closed(const double* first, const double* last) {
  for (int d = 0; d < 2; ++d)
    if (std::fabs(last[d] - first[d]) > 1e-8 + 1e-5 * first[d]) return false;
  return true;
}

// get_smooth_cubic_bezier_handle_points: `anchors` holds N + 1 points for N curves; h1 and h2
// receive N handles each.
void smooth_handle_points(std::span<const double> anchors, std::vector<double>& h1, std::vector<double>& h2) {
  const std::size_t n = anchors.size() / 2 - 1;
  h1.assign(2 * n, 0);
  h2.assign(2 * n, 0);
  auto a = [&](std::size_t i, int d) { return anchors[2 * i + std::size_t(d)]; };
  if (n == 0) return;
  if (n == 1) {
    // interpolate(a0, a1, 1/3) and (.., 2/3): a straight line.
    for (int d = 0; d < 2; ++d) {
      h1[std::size_t(d)] = (1 - 1.0 / 3) * a(0, d) + (1.0 / 3) * a(1, d);
      h2[std::size_t(d)] = (1 - 2.0 / 3) * a(0, d) + (2.0 / 3) * a(1, d);
    }
    return;
  }
  std::vector<double> cp(n - 1), dp(n);
  if (smooth_as_closed(&anchors[0], &anchors[2 * n])) {
    // get_smooth_closed_cubic_bezier_handle_points: the cyclic tridiagonal system by the
    // Sherman-Morrison formula.
    std::vector<double> up(n - 1), q(n);
    cp[0] = 1.0 / 3;
    up[0] = 1.0 / 3;
    for (std::size_t i = 1; i < n - 1; ++i) {
      cp[i] = 1 / (4 - cp[i - 1]);
      up[i] = -cp[i] * up[i - 1];
    }
    const double cp_last_division = 1 / (3 - cp[n - 2]);
    const double up_last = cp_last_division * (1 - up[n - 2]);
    q[n - 1] = up_last;
    for (std::size_t i = n - 1; i-- > 0;) q[i] = up[i] - cp[i] * q[i + 1];
    for (int d = 0; d < 2; ++d) {
      auto aux = [&](std::size_t i) { return 4 * a(i, d) + 2 * a(i + 1, d); };
      dp[0] = aux(0) / 3;
      for (std::size_t i = 1; i < n - 1; ++i) dp[i] = cp[i] * (aux(i) - dp[i - 1]);
      dp[n - 1] = cp_last_division * (aux(n - 1) - dp[n - 2]);
      for (std::size_t i = n - 1; i-- > 0;) dp[i] = dp[i] - cp[i] * dp[i + 1];  // Y
      const double scale = 1 / (1 + q[0] + q[n - 1]), ends = dp[0] + dp[n - 1];
      for (std::size_t i = 0; i < n; ++i) h1[2 * i + std::size_t(d)] = dp[i] - scale * q[i] * ends;
      for (std::size_t i = 0; i + 1 < n; ++i)
        h2[2 * i + std::size_t(d)] = 2 * a(i + 1, d) - h1[2 * (i + 1) + std::size_t(d)];
      h2[2 * (n - 1) + std::size_t(d)] = 2 * a(n, d) - h1[std::size_t(d)];
    }
    return;
  }
  // get_smooth_open_cubic_bezier_handle_points: the tridiagonal system by Thomas' algorithm.
  cp[0] = 0.5;
  for (std::size_t i = 1; i < n - 1; ++i) cp[i] = 1 / (4 - cp[i - 1]);
  for (int d = 0; d < 2; ++d) {
    dp[0] = 0.5 * a(0, d) + a(1, d);
    for (std::size_t i = 1; i < n - 1; ++i) dp[i] = cp[i] * ((4 * a(i, d) + 2 * a(i + 1, d)) - dp[i - 1]);
    dp[n - 1] = (1 / (7 - 2 * cp[n - 2])) * (8 * a(n - 1, d) + a(n, d) - 2 * dp[n - 2]);
    for (std::size_t i = n - 1; i-- > 0;) dp[i] = dp[i] - cp[i] * dp[i + 1];  // H1
    for (std::size_t i = 0; i < n; ++i) h1[2 * i + std::size_t(d)] = dp[i];
    for (std::size_t i = 0; i + 1 < n; ++i) h2[2 * i + std::size_t(d)] = 2 * a(i + 1, d) - dp[i + 1];
    h2[2 * (n - 1) + std::size_t(d)] = 0.5 * (a(n, d) + dp[n - 1]);
  }
}

// The curves [first, first + count) of `p` (Manim's layout) as one subpath, made smooth.
void smooth_subpath(std::vector<double>& p, std::size_t first, std::size_t count, std::vector<double>& anchors,
                    std::vector<double>& h1, std::vector<double>& h2) {
  if (count == 0) return;
  anchors.clear();
  for (std::size_t k = 0; k < count; ++k) anchors.insert(anchors.end(), {p[8 * (first + k)], p[8 * (first + k) + 1]});
  anchors.insert(anchors.end(), {p[8 * (first + count) - 2], p[8 * (first + count) - 1]});
  smooth_handle_points(anchors, h1, h2);
  for (std::size_t k = 0; k < count; ++k) {
    double* c = &p[8 * (first + k)];
    c[2] = h1[2 * k], c[3] = h1[2 * k + 1];
    c[4] = h2[2 * k], c[5] = h2[2 * k + 1];
  }
}

// numpy.isclose(a, b) with Manim's tolerance_for_point_equality, as get_subpaths compares.
bool close(double a, double b) { return std::fabs(a - b) <= 1e-6 + 1e-5 * std::fabs(b); }

// VMobject.apply_function on whole curves at p.
void carry(std::span<double> p, const BatchMap& map) {
  for (std::size_t k = 0; k + 8 <= p.size(); k += 8) scale_handles(&p[k], kHandleScale);
  map(p);
  for (std::size_t k = 0; k + 8 <= p.size(); k += 8) scale_handles(&p[k], 1.0 / kHandleScale);
}

std::vector<double> warp_points_batch(std::span<const double> manim_xy, const BatchMap& map, bool smooth_handles) {
  if (manim_xy.size() % 8) throw std::invalid_argument("warp: points are not four per curve");
  std::vector<double> out(manim_xy.begin(), manim_xy.end());
  carry(out, map);
  if (smooth_handles) make_smooth(out);
  return out;
}

}  // namespace

void make_smooth(std::vector<double>& p) {
  if (p.size() % 8) throw std::invalid_argument("warp: points are not four per curve");
  std::vector<double> anchors, h1, h2;
  const std::size_t curves = p.size() / 8;
  std::size_t first = 0;
  for (std::size_t k = 1; k <= curves; ++k) {
    // get_subpaths: a new subpath where a curve does not start at the last one's end.
    if (k < curves && close(p[8 * k - 2], p[8 * k]) && close(p[8 * k - 1], p[8 * k + 1])) continue;
    smooth_subpath(p, first, k - first, anchors, h1, h2);
    first = k;
  }
}

std::vector<double> warp_points(std::span<const double> manim_xy, const PointMap& map, bool smooth_handles) {
  return warp_points_batch(manim_xy, batch_of(map), smooth_handles);
}

PathD warp(const PathD& path, const PointMap& map, bool smooth_handles) {
  return warp_batch(path, batch_of(map), smooth_handles);
}

PathD warp_batch(const PathD& path, const BatchMap& map, bool smooth_handles) {
  (void)Spline::of(path);  // the path's own checks
  PathD out;
  // The path as Manim holds it: whole cubics, in `curves`; `ops` is what to emit.
  struct Op {
    Verb verb;
    std::size_t at;  // Move: a point of `lone`, or the first point of curve `at`; Cubic: curve `at`
    bool lone;
  };
  std::vector<Op> ops;
  std::vector<double> curves, lone;
  // What each of its points carries, for a curve's four and a lone one, by the same raising.
  const auto each = std::size_t(path.each());
  std::vector<double> carried, alone;
  const double *from = nullptr, *home = nullptr;  // of where it is, and of the subpath's start
  auto carry_curve = [&](int degree, const double* to) {  // `to`: of the points after the first
    for (int c = 0; c < 4; ++c)
      for (std::size_t d = 0; d < each; ++d) {
        const double a = from[d], b = to[d], e = to[std::size_t(degree - 1) * each + d];
        carried.push_back(c == 0 ? a : c == 3 ? e
                          : degree == 1 ? (c == 1 ? (a + a + e) / 3 : (a + e + e) / 3)
                          : degree == 2 ? (c == 1 ? (a + b + b) / 3 : (b + b + e) / 3)
                                        : to[std::size_t(c - 1) * each + d]);
      }
    from = to + std::size_t(degree - 1) * each;
  };
  std::vector<double> closing;
  double sx = 0, sy = 0, cx = 0, cy = 0;
  bool open = false;   // a subpath is open: a close ends it
  bool moved = false;  // its move is still owed (nothing drawn since)
  std::size_t k = 0;
  auto draw = [&](double ax, double ay, double bx, double by, double ex, double ey) {
    if (!open) sx = cx, sy = cy, open = true, moved = true;  // drawing after a close starts anew there
    if (moved) ops.push_back({Verb::Move, curves.size() / 8, false}), moved = false;
    ops.push_back({Verb::Cubic, curves.size() / 8, false});
    curves.insert(curves.end(), {cx, cy, ax, ay, bx, by, ex, ey});
    cx = ex, cy = ey;
  };
  auto owed_move = [&] {
    if (!moved) return;
    ops.push_back({Verb::Move, lone.size() / 2, true});
    lone.insert(lone.end(), {sx, sy});
    if (each) alone.insert(alone.end(), home, home + each);
    moved = false;
  };
  for (std::uint8_t v : path.verbs) {
    const double* p = path.points.data() + k;
    const double* q = path.numbers.data() + k / 2 * each;
    if (each && Verb(v) != Verb::Move && Verb(v) != Verb::Close) carry_curve(verb_points(Verb(v)), q);
    switch (Verb(v)) {
      case Verb::Move:
        owed_move();
        from = home = q;
        sx = cx = p[0], sy = cy = p[1];
        open = moved = true;
        k += 2;
        break;
      case Verb::Line:  // raised as manim_points raises it
        draw((cx + cx + p[0]) / 3, (cy + cy + p[1]) / 3, (cx + p[0] + p[0]) / 3, (cy + p[1] + p[1]) / 3, p[0], p[1]);
        k += 2;
        break;
      case Verb::Quad:
        draw((cx + p[0] + p[0]) / 3, (cy + p[1] + p[1]) / 3, (p[0] + p[0] + p[2]) / 3, (p[1] + p[1] + p[3]) / 3, p[2],
             p[3]);
        k += 4;
        break;
      case Verb::Cubic:
        draw(p[0], p[1], p[2], p[3], p[4], p[5]);
        k += 6;
        break;
      case Verb::Close:
        if (!open) break;
        owed_move();
        // The line a close draws is a curve of the path (Spline::of), so it is one here.
        if (!close(sx, cx) || !close(sy, cy)) {
          if (each) {
            closing.assign(home, home + each);
            if (path.carries & bit(Number::Along)) {
              const auto at = std::size_t(path.place(Number::Along));
              closing[at] = from[at] + std::sqrt((sx - cx) * (sx - cx) + (sy - cy) * (sy - cy));
            }
            carry_curve(1, closing.data());
          }
          draw((cx + cx + sx) / 3, (cy + cy + sy) / 3, (cx + sx + sx) / 3, (cy + sy + sy) / 3, sx, sy);
        }
        from = home;
        ops.push_back({Verb::Close, 0, false});
        cx = sx, cy = sy;
        open = false;
        break;
    }
  }
  owed_move();
  carry(curves, map);
  map(lone);
  if (smooth_handles) {
    std::vector<double> anchors, h1, h2;
    std::size_t first = 0, count = 0;
    for (const Op& op : ops) {
      if (op.verb == Verb::Cubic) {
        ++count;
      } else if (op.verb == Verb::Move) {
        smooth_subpath(curves, first, count, anchors, h1, h2);
        first += count, count = 0;
      }
    }
    smooth_subpath(curves, first, count, anchors, h1, h2);
  }
  out.carries = path.carries;
  for (const Op& op : ops) {
    if (each && op.verb == Verb::Move) {
      const double* q = op.lone ? &alone[each * op.at] : &carried[4 * each * op.at];
      out.numbers.insert(out.numbers.end(), q, q + each);
    } else if (each && op.verb == Verb::Cubic) {
      const double* q = &carried[4 * each * op.at];
      out.numbers.insert(out.numbers.end(), q + each, q + 4 * each);
    }
    out.verbs.push_back(std::uint8_t(op.verb));
    if (op.verb == Verb::Move) {
      const double* q = op.lone ? &lone[2 * op.at] : &curves[8 * op.at];
      out.points.insert(out.points.end(), {q[0], q[1]});
    } else if (op.verb == Verb::Cubic) {
      out.points.insert(out.points.end(), curves.begin() + std::ptrdiff_t(8 * op.at + 2),
                        curves.begin() + std::ptrdiff_t(8 * op.at + 8));
    }
  }
  return out;
}

}  // namespace palladion::curve
