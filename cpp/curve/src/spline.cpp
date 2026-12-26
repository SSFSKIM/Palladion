// partial() ports manim.utils.bezier.partial_bezier_points and at_proportion() ports
// manim.utils.bezier.integer_interpolate, from Manim Community 0.20.1 (MIT licence,
// cpp/curve/src/MANIM_LICENSE): the same portion matrices and the same residue arithmetic.
#include "palladion/curve/spline.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>

namespace palladion::curve {

namespace {

// numpy.isclose(a, b) with Manim's tolerance for point equality (atol 1e-6, rtol 1e-5): relative
// to b, as Manim's is_closed compares (first point, last point).
bool near(double a, double b) { return std::fabs(a - b) <= 1e-6 + 1e-5 * std::fabs(b); }

int degree_of(Verb v) {
  switch (v) {
    case Verb::Line: return 1;
    case Verb::Quad: return 2;
    case Verb::Cubic: return 3;
    default: return 0;
  }
}

}  // namespace

bool ends_meet(const std::array<double, 2>& first, const std::array<double, 2>& last) {
  return near(first[0], last[0]) && near(first[1], last[1]);
}

Path to_path(const PathD& path) {
  std::vector<Verb> verbs;
  verbs.reserve(path.verbs.size());
  for (std::uint8_t v : path.verbs) verbs.push_back(Verb(v));
  std::vector<Point> points;
  points.reserve(path.points.size() / 2);
  for (std::size_t k = 0; k + 1 < path.points.size(); k += 2)
    points.push_back({float(path.points[k]), float(path.points[k + 1])});
  if (path.points.size() % 2) throw std::invalid_argument("path: an odd count of coordinates");
  return Path::from(verbs, points);
}

PathD to_path_d(const Path& path) {
  PathD out;
  out.verbs.reserve(path.verbs().size());
  for (Verb v : path.verbs()) out.verbs.push_back(std::uint8_t(v));
  out.points.reserve(2 * path.points().size());
  for (Point p : path.points()) {
    out.points.push_back(p.x);
    out.points.push_back(p.y);
  }
  return out;
}

Spline Spline::of(const PathD& path, std::span<const std::uint32_t> pieces) {
  Spline s;
  std::size_t cut = 0;     // the next of `pieces`
  std::uint32_t left = 0;  // what the current one still has to come
  auto whole = [&](bool at) {
    if (!pieces.empty() && left != 0 && at) throw std::invalid_argument("path pieces run over the end of a subpath");
  };
  if (path.points.size() % 2) throw std::invalid_argument("path: an odd count of coordinates");
  const std::size_t npoints = path.points.size() / 2;
  std::size_t k = 0;  // next point
  double sx = 0, sy = 0, cx = 0, cy = 0;
  bool begun = false, open = false;  // a subpath has begun; it is the last in subpaths_
  auto point = [&](std::size_t i) { return std::array<double, 2>{path.points[2 * i], path.points[2 * i + 1]}; };
  auto start_subpath = [&] {
    s.subpaths_.push_back({std::uint32_t(s.curves_.size()), 0, false});
    open = true;
  };
  if (npoints) s.first_ = point(0);
  for (std::size_t i = 0; i < path.verbs.size(); ++i) {
    const Verb v = Verb(path.verbs[i]);
    if (std::uint8_t(v) > std::uint8_t(Verb::Close))
      throw std::invalid_argument("path verb " + std::to_string(i) + " is unknown");
    if (v != Verb::Move && !begun)
      throw std::invalid_argument("path verb " + std::to_string(i) + " precedes the first move");
    const std::size_t n = std::size_t(verb_points(v));
    if (k + n > npoints) throw std::invalid_argument("path has fewer points than its verbs need");
    whole(v == Verb::Move || v == Verb::Close);
    if (v == Verb::Move) {
      const auto p = point(k);
      sx = cx = p[0];
      sy = cy = p[1];
      s.last_ = p;
      begun = true;
      start_subpath();
    } else if (v == Verb::Close) {
      if (open) {
        // Manim's closed shapes end on their start up to rounding and carry no closing curve.
        if (!ends_meet({sx, sy}, {cx, cy})) {
          Curve c;
          c.degree = 1;
          c.p = {cx, cy, sx, sy};
          c.subpath = std::uint32_t(s.subpaths_.size() - 1);
          c.closing = true;
          if (!pieces.empty()) s.uncut_.push_back(std::uint32_t(s.curves_.size()));
          s.curves_.push_back(c);
          ++s.subpaths_.back().count;
        }
        s.subpaths_.back().closed = true;
        open = false;
        cx = sx;
        cy = sy;
        s.last_ = {sx, sy};
      }
    } else {
      if (!open) start_subpath();  // drawing after a close starts a new subpath at the same point
      Curve c;
      c.degree = degree_of(v);
      c.p[0] = cx;
      c.p[1] = cy;
      for (std::size_t j = 0; j < n; ++j) {
        const auto p = point(k + j);
        c.p[2 * (j + 1)] = p[0];
        c.p[2 * (j + 1) + 1] = p[1];
      }
      c.subpath = std::uint32_t(s.subpaths_.size() - 1);
      cx = c.p[2 * c.degree];
      cy = c.p[2 * c.degree + 1];
      s.last_ = {cx, cy};
      if (!pieces.empty()) {
        if (left == 0) {
          if (cut == pieces.size() || pieces[cut] == 0) throw std::invalid_argument("path pieces do not add up to its segments");
          left = pieces[cut++];
          s.uncut_.push_back(std::uint32_t(s.curves_.size()));
        }
        --left;
      }
      s.curves_.push_back(c);
      ++s.subpaths_.back().count;
    }
    k += n;
  }
  if (k != npoints) throw std::invalid_argument("path has more points than its verbs use");
  if (left != 0 || cut != pieces.size()) throw std::invalid_argument("path pieces do not add up to its segments");
  if (path.carries || !path.numbers.empty()) s.carry(path);
  return s;
}

void Spline::carry(const PathD& path) {
  const std::size_t n = std::size_t(path.each());
  if (path.carries > (bit(Number::Along) << 1) - 1 || path.numbers.size() != n * (path.points.size() / 2))
    throw std::invalid_argument("path: its numbers do not match its points");
  for (double v : path.numbers)
    if (!std::isfinite(v)) throw std::invalid_argument("path: a number at a point is not finite");
  carries_ = path.carries, each_ = int(n);
  numbers_.assign(curves_.size() * 4 * n, 0);
  std::size_t i = 0, k = 0, start = 0, at = 0;  // the next curve and point; the points of the subpath's start and of where it is
  auto put = [&](int to, const double* from) { std::copy(from, from + n, &numbers_[(4 * i + std::size_t(to)) * n]); };
  for (std::uint8_t v : path.verbs) {
    if (Verb(v) == Verb::Move) {
      start = at = k++;
    } else if (Verb(v) == Verb::Close) {
      if (i < curves_.size() && curves_[i].closing) {
        put(0, &path.numbers[at * n]);
        put(1, &path.numbers[start * n]);
        if (carries_ & bit(Number::Along)) {
          double* p = &numbers_[4 * i * n] + path.place(Number::Along);
          p[n] = p[0] + curve_length(curves_[i]);
        }
        ++i;
      }
      at = start;
    } else {
      const int points = verb_points(Verb(v));
      put(0, &path.numbers[at * n]);
      for (int j = 1; j <= points; ++j) put(j, &path.numbers[k++ * n]);
      at = k - 1;
      ++i;
    }
  }
}

CurvePos Spline::at_proportion(double a) const {
  const double n = double(uncut_.empty() ? curves_.size() : uncut_.size());
  if (a >= 1) return {std::uint32_t(curves_.size() - 1), 1.0};
  if (!(a > 0)) return {0, 0.0};  // NaN too
  // integer_interpolate(0, N, a): int(interpolate(0, N, a)) and ((N - 0) * a) % 1, where
  // interpolate(0, N, a) = (1 - a) * 0 + a * N = a * N.
  const double v = a * n;
  const double index = std::floor(v);
  if (uncut_.empty()) return {std::uint32_t(index), v - index};  // Python's % 1 of a positive float
  const std::size_t i = std::size_t(index);
  const std::uint32_t first = uncut_[i], end = i + 1 < uncut_.size() ? uncut_[i + 1] : std::uint32_t(curves_.size());
  const double u = (v - index) * double(end - first);
  const double piece = std::min(std::floor(u), double(end - first - 1));
  return {first + std::uint32_t(piece), u - piece};
}

Curve partial(const Curve& c, double a, double b) {
  Curve out = c;
  partial(c.p.data(), c.degree, 2, a, b, out.p.data());
  return out;
}

void partial(const double* p, int degree, int each, double a, double b, double* out) {
  const int n = degree + 1;
  if (a == 1 || b == 0) {
    const double* from = a == 1 ? p + degree * each : p;
    for (int k = 0; k < n; ++k) std::copy(from, from + each, out + k * each);
    return;
  }
  auto apply = [&](const double* m) {  // m: n x n, row-major; out = m @ points
    for (int r = 0; r < n; ++r)
      for (int d = 0; d < each; ++d) {
        double acc = m[r * n] * p[d];
        for (int k = 1; k < n; ++k) acc = acc + m[r * n + k] * p[each * k + d];
        out[each * r + d] = acc;
      }
  };
  if (degree == 3) {
    const double ma = 1 - a, mb = 1 - b;
    const double a2 = a * a, b2 = b * b, ma2 = ma * ma, mb2 = mb * mb;
    const double a3 = a2 * a, b3 = b2 * b, ma3 = ma2 * ma, mb3 = mb2 * mb;
    const double m[16] = {ma3,      3 * ma2 * a,                 3 * ma * a2,                 a3,
                          ma2 * mb, 2 * ma * a * mb + ma2 * b,   a2 * mb + 2 * ma * a * b,    a2 * b,
                          ma * mb2, a * mb2 + 2 * ma * mb * b,   2 * a * mb * b + ma * b2,    a * b2,
                          mb3,      3 * mb2 * b,                 3 * mb * b2,                 b3};
    apply(m);
  } else if (degree == 2) {
    const double ma = 1 - a, mb = 1 - b;
    const double m[9] = {ma * ma, 2 * a * ma, a * a, ma * mb, a * mb + ma * b, a * b, mb * mb, 2 * b * mb, b * b};
    apply(m);
  } else {
    // points[0] + a * direction, points[0] + b * direction
    for (int d = 0; d < each; ++d) {
      const double way = p[each + d] - p[d];
      out[d] = p[d] + a * way;
      out[each + d] = p[d] + b * way;
    }
  }
}

std::array<double, 2> curve_point(const Curve& c, double t) {
  const double mt = 1 - t;
  double w[4];
  switch (c.degree) {
    case 1: w[0] = mt, w[1] = t; break;
    case 2: w[0] = mt * mt, w[1] = 2 * mt * t, w[2] = t * t; break;
    default: w[0] = mt * mt * mt, w[1] = 3 * mt * mt * t, w[2] = 3 * mt * t * t, w[3] = t * t * t;
  }
  double x = 0, y = 0;
  for (int k = 0; k <= c.degree; ++k) {
    x = x + w[k] * c.p[2 * k];
    y = y + w[k] * c.p[2 * k + 1];
  }
  return {x, y};
}

std::array<double, 2> curve_derivative(const Curve& c, double t) {
  // The derivative is a Bézier curve of one degree less on the scaled differences.
  const double mt = 1 - t;
  double d[6];
  for (int k = 0; k < c.degree; ++k) {
    d[2 * k] = c.p[2 * k + 2] - c.p[2 * k];
    d[2 * k + 1] = c.p[2 * k + 3] - c.p[2 * k + 1];
  }
  double w[3];
  switch (c.degree) {
    case 1: w[0] = 1; break;
    case 2: w[0] = 2 * mt, w[1] = 2 * t; break;
    default: w[0] = 3 * mt * mt, w[1] = 6 * mt * t, w[2] = 3 * t * t;
  }
  double x = 0, y = 0;
  for (int k = 0; k < c.degree; ++k) {
    x = x + w[k] * d[2 * k];
    y = y + w[k] * d[2 * k + 1];
  }
  return {x, y};
}

namespace {

double speed(const Curve& c, double t) {
  const auto d = curve_derivative(c, t);
  return std::sqrt(d[0] * d[0] + d[1] * d[1]);
}

// 8-point Gauss–Legendre on [-1, 1].
constexpr double kNodes[4] = {0.1834346424956498049394761, 0.5255324099163289858177390,
                              0.7966664774136267395915539, 0.9602898564975362316835609};
constexpr double kWeights[4] = {0.3626837833783619829651504, 0.3137066458778872873379622,
                                0.2223810344533744705443560, 0.1012285362903762591525314};

double gauss(const Curve& c, double t0, double t1) {
  const double h = 0.5 * (t1 - t0), m = 0.5 * (t0 + t1);
  double sum = 0;
  for (int k = 0; k < 4; ++k) sum = sum + kWeights[k] * (speed(c, m - h * kNodes[k]) + speed(c, m + h * kNodes[k]));
  return h * sum;
}

double adaptive(const Curve& c, double t0, double t1, double whole, double tol, int depth) {
  const double m = 0.5 * (t0 + t1);
  const double left = gauss(c, t0, m), right = gauss(c, m, t1);
  const double halves = left + right;
  if (depth >= 40 || !std::isfinite(halves) || std::fabs(halves - whole) <= tol) return halves;
  return adaptive(c, t0, m, left, 0.5 * tol, depth + 1) + adaptive(c, m, t1, right, 0.5 * tol, depth + 1);
}

double hull_length(const Curve& c) {
  double l = 0;
  for (int k = 0; k < c.degree; ++k) {
    const double dx = c.p[2 * k + 2] - c.p[2 * k], dy = c.p[2 * k + 3] - c.p[2 * k + 1];
    l = l + std::sqrt(dx * dx + dy * dy);
  }
  return l;
}

// The curve moved to start at the origin and scaled by a power of two (exact) so its largest
// coordinate is below 1: squares of its differences then neither overflow nor underflow.
// Lengths of the scaled curve times 2^exponent are the curve's.
Curve scaled(const Curve& c, int& exponent) {
  Curve out = c;
  double m = 0;
  for (int k = 0; k <= c.degree; ++k) {
    out.p[2 * k] = c.p[2 * k] - c.p[0];
    out.p[2 * k + 1] = c.p[2 * k + 1] - c.p[1];
    m = std::max({m, std::fabs(out.p[2 * k]), std::fabs(out.p[2 * k + 1])});
  }
  exponent = 0;
  if (!(m > 0) || !std::isfinite(m)) return out;
  std::frexp(m, &exponent);
  for (int k = 0; k <= 2 * c.degree + 1; ++k) out.p[k] = std::ldexp(out.p[k], -exponent);
  return out;
}

// The parameters in (lo, hi) where a coordinate of the derivative is zero: the speed has a kink
// there when the other is zero too (a reversal), which no quadrature node may straddle.
void stationary(const Curve& c, double lo, double hi, std::vector<double>& out) {
  out.clear();
  for (int axis = 0; axis < 2; ++axis) {
    double d[3];
    for (int k = 0; k < c.degree; ++k) d[k] = c.p[2 * (k + 1) + axis] - c.p[2 * k + axis];
    auto add = [&](double t) {
      if (t > lo && t < hi) out.push_back(t);
    };
    if (c.degree == 2) {
      if ((d[0] < 0) != (d[1] < 0) && d[0] != d[1]) add(d[0] / (d[0] - d[1]));
    } else if (c.degree == 3) {
      // (1 - t)^2 d0 + 2 (1 - t) t d1 + t^2 d2 = a t^2 + b t + d0
      const double a = d[0] - 2 * d[1] + d[2], b = 2 * (d[1] - d[0]), cc = d[0];
      if (a == 0) {
        if (b != 0) add(-cc / b);
      } else {
        const double disc = b * b - 4 * a * cc;
        if (disc >= 0) {
          const double q = -0.5 * (b + std::copysign(std::sqrt(disc), b));
          add(q / a);
          if (q != 0) add(cc / q);
        }
      }
    }
  }
  std::sort(out.begin(), out.end());
}

double scaled_length(const Curve& c, double t) {
  if (c.degree == 1) {
    const double dx = c.p[2] - c.p[0], dy = c.p[3] - c.p[1];
    return t * std::sqrt(dx * dx + dy * dy);
  }
  const double hull = hull_length(c);
  if (!(hull > 0)) return 0;
  std::vector<double> cuts;
  stationary(c, 0, t, cuts);
  cuts.push_back(t);
  double sum = 0, a = 0;
  for (double b : cuts) {
    if (b > a) sum = sum + adaptive(c, a, b, gauss(c, a, b), hull * 1e-14 * (b - a), 0);
    a = b;
  }
  return sum;
}

}  // namespace

double curve_length(const Curve& c, double t) {
  if (!(t > 0)) return 0;
  if (t > 1) t = 1;
  int e = 0;
  const Curve u = scaled(c, e);
  return std::ldexp(scaled_length(u, t), e);
}

double curve_parameter_at_length(const Curve& c, double s) {
  int e = 0;
  const Curve u = scaled(c, e);
  s = std::ldexp(s, -e);
  const double total = scaled_length(u, 1);
  if (!(s > 0) || !(total > 0)) return 0;
  if (s >= total) return 1;
  if (u.degree == 1) return s / total;
  // Newton on f(t) = length(0, t) - s, kept inside a bracket that bisection narrows.
  double lo = 0, hi = 1, t = s / total;
  const double tol = total * 1e-13;
  for (int i = 0; i < 100; ++i) {
    const double f = scaled_length(u, t) - s;
    if (std::fabs(f) <= tol) break;
    if (f > 0) hi = t; else lo = t;
    const double v = speed(u, t);
    double next = v > 0 ? t - f / v : lo;
    if (!(next > lo && next < hi)) next = 0.5 * (lo + hi);
    if (next == t) break;
    t = next;
  }
  return t;
}

ArcLengths::ArcLengths(const Spline& spline) {
  lengths.reserve(spline.size());
  cumulative.reserve(spline.size() + 1);
  cumulative.push_back(0);
  for (const Curve& c : spline.curves()) {
    lengths.push_back(curve_length(c));
    cumulative.push_back(cumulative.back() + lengths.back());
  }
}

CurvePos at_length_in(const Spline& spline, std::span<const double> cumulative, std::span<const double> lengths,
                      std::uint32_t first, double s) {
  const std::size_t n = lengths.size();
  const double total = cumulative[n];
  if (!(s > 0)) return {first, 0.0};
  if (s >= total) return {first + std::uint32_t(n - 1), 1.0};
  // The first curve k with cumulative[k + 1] > s (past any zero-length curves).
  auto first_after = [&](double v) {
    return std::size_t(std::upper_bound(cumulative.begin() + 1, cumulative.end(), v) - cumulative.begin()) - 1;
  };
  auto start_of = [&](std::size_t j) -> CurvePos {  // where joint j is, as an exact lookup finds it
    if (cumulative[j] >= total) return {first + std::uint32_t(n - 1), 1.0};
    return {first + std::uint32_t(first_after(cumulative[j])), 0.0};
  };
  const std::size_t k = first_after(s);
  if (s == cumulative[k]) return start_of(k);
  // A length within rounding of a joint is the joint: integration leaves the last bits of a
  // curve's length uncertain, and a joint must not become a sliver of the curve beside it. The
  // tolerance is relative to the shorter of the curves that meet there, so neither a long curve
  // elsewhere nor a long one beside it swallows a short one.
  auto near_joint = [&](std::size_t j) {
    double m = 0;
    for (std::size_t c : {j - 1, j})
      if (c < n && lengths[c] > 0) m = m > 0 ? std::min(m, lengths[c]) : lengths[c];
    return std::fabs(cumulative[j] - s) <= m * 1e-12;
  };
  if (k + 1 < n && near_joint(k + 1)) return start_of(k + 1);
  if (k > 0 && near_joint(k)) return start_of(k);
  return {first + std::uint32_t(k), curve_parameter_at_length(spline.curves()[first + k], s - cumulative[k])};
}

CurvePos ArcLengths::at(const Spline& spline, double s) const {
  return at_length_in(spline, cumulative, lengths, 0, s);
}

double ArcLengths::to(const Spline& spline, CurvePos pos) const {
  return cumulative[pos.index] + curve_length(spline.curves()[pos.index], pos.t);
}

void Spline::extract(CurvePos from, CurvePos to, PathD& out, std::vector<std::uint32_t>* pieces) const {
  if (curves_.empty() || to.index < from.index || (to.index == from.index && to.t < from.t)) return;
  auto whole = [&](const Subpath& sp) {
    const std::uint32_t last = sp.first + sp.count - 1;
    const bool head = from.index < sp.first || (from.index == sp.first && from.t <= 0);
    const bool tail = to.index > last || (to.index == last && to.t >= 1);
    return head && tail;
  };
  if (out.verbs.empty()) out.carries = carries_;
  std::uint32_t current = std::numeric_limits<std::uint32_t>::max();
  bool closing = false;  // the current subpath is whole and closed: end it with a Close
  auto end_subpath = [&] {
    if (closing) out.verbs.push_back(std::uint8_t(Verb::Close));
    closing = false;
  };
  for (std::uint32_t i = from.index; i <= to.index; ++i) {
    const Curve& src = curves_[i];
    const Subpath& sp = subpaths_[src.subpath];
    if (src.subpath != current) {
      end_subpath();
      current = src.subpath;
      closing = sp.closed && whole(sp);
    }
    if (closing && src.closing) continue;  // the Close draws it
    Curve c = from.index == to.index ? partial(src, from.t, to.t)
              : i == from.index      ? partial(src, from.t, 1)
              : i == to.index        ? partial(src, 0, to.t)
                                     : src;
    double cut[4 * 3];
    const double* numbers = this->numbers(i);
    if (numbers && (i == from.index || i == to.index)) {
      partial(numbers, src.degree, each_, i == from.index ? from.t : 0, i == to.index ? to.t : 1, cut);
      numbers = cut;
    }
    if (i == from.index || i == sp.first) {
      if (numbers) out.numbers.insert(out.numbers.end(), numbers, numbers + each_);
      out.verbs.push_back(std::uint8_t(Verb::Move));
      out.points.push_back(c.p[0]);
      out.points.push_back(c.p[1]);
    }
    if (pieces) {
      if (i == from.index || uncut_.empty() || std::binary_search(uncut_.begin(), uncut_.end(), i)) pieces->push_back(0);
      ++pieces->back();
    }
    out.verbs.push_back(std::uint8_t(c.degree == 1 ? Verb::Line : c.degree == 2 ? Verb::Quad : Verb::Cubic));
    if (numbers) out.numbers.insert(out.numbers.end(), numbers + each_, numbers + (c.degree + 1) * each_);
    for (int k = 1; k <= c.degree; ++k) {
      out.points.push_back(c.p[2 * k]);
      out.points.push_back(c.p[2 * k + 1]);
    }
  }
  end_subpath();
}

PathD with_distances(PathD path) {
  if (path.carries & bit(Number::Along)) return path;
  const Spline spline = Spline::of(path);
  const std::size_t had = std::size_t(path.each()), points = path.points.size() / 2;
  std::vector<double> numbers;
  numbers.reserve((had + 1) * points);
  std::size_t i = 0, k = 0;
  double at = 0;
  auto put = [&](double along) {
    const auto own = path.numbers.begin() + std::ptrdiff_t(k++ * had);
    numbers.insert(numbers.end(), own, own + std::ptrdiff_t(had));
    numbers.push_back(along);
  };
  for (std::uint8_t v : path.verbs) {
    if (Verb(v) == Verb::Move) {
      put(at = 0);
    } else if (Verb(v) == Verb::Close) {
      if (i < spline.size() && spline.curves()[i].closing) ++i;
      at = 0;
    } else {
      const Curve& c = spline.curves()[i++];
      const double end = at + curve_length(c);
      auto leg = [&](int a) {
        const double dx = c.p[2 * a + 2] - c.p[2 * a], dy = c.p[2 * a + 3] - c.p[2 * a + 1];
        return std::sqrt(dx * dx + dy * dy);
      };
      if (c.degree == 2) put(0.5 * (at + leg(0) + (end - leg(1))));
      if (c.degree == 3) put(at + leg(0)), put(end - leg(2));
      put(at = end);
    }
  }
  path.carries |= bit(Number::Along);
  path.numbers = std::move(numbers);
  return path;
}

}  // namespace palladion::curve
