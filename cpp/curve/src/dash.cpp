// manim_dashes() ports the dash pattern of Manim Community 0.20.1's DashedVMobject.__init__ and
// VMobject.get_subcurve (MIT licence, MANIM_LICENSE beside this file).
#include "palladion/curve/dash.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace palladion::curve {

namespace {

constexpr std::size_t kMaxDashes = std::size_t(1) << 20;

// Python's float %: the remainder with the divisor's sign (CPython float_rem).
double py_mod(double x, double m) {
  double r = std::fmod(x, m);
  if (r != 0) {
    if ((m < 0) != (r < 0)) r = r + m;
  } else {
    r = std::copysign(0.0, m);
  }
  return r;
}

bool allclose(double a, double b) { return std::fabs(a - b) <= 1e-6 + 1e-5 * std::fabs(b); }

CurvePos last(const Spline& s) { return {std::uint32_t(s.size() - 1), 1.0}; }

}  // namespace

bool is_closed(const Spline& spline) {
  if (spline.size() == 0) return false;
  const auto p0 = spline.curves().front().start(), p1 = spline.curves().back().end();
  return allclose(p0[0], p1[0]) && allclose(p0[1], p1[1]);
}

std::vector<Dash> manim_dashes(const Spline& spline, const ArcLengths* lengths, const ManimDash& d) {
  std::vector<Dash> out;
  const std::uint32_t n = d.count;
  if (n == 0) return out;
  if (n > kMaxDashes) throw std::length_error("dash: more than 2^20 dashes");
  const bool closed = is_closed(spline);
  const double r = d.ratio;
  const double dash_len = r / n;
  const double void_len = closed ? (1 - r) / n : n == 1 ? 1 - r : (1 - r) / (n - 1);
  const double period = dash_len + void_len;
  const double phase_shift = py_mod(d.offset, 1) * period;
  const double pattern_len = closed ? 1 : 1 + void_len;
  std::vector<double> starts, ends;
  for (std::uint32_t i = 0; i < n; ++i) {
    starts.push_back(py_mod(double(i) * period + phase_shift, pattern_len));
    ends.push_back(py_mod(double(i) * period + dash_len + phase_shift, pattern_len));
  }
  if (!closed) {
    if (ends.back() > 1 && starts.back() > 1) {
      ends.pop_back();
      starts.pop_back();
    } else if (ends.back() < dash_len) {
      if (starts.back() < 1) {
        starts.push_back(0);
        ends.push_back(ends.back());
        ends[ends.size() - 2] = 1;
      } else {
        starts.back() = 0;
      }
    } else if (starts.back() > 1 - dash_len) {
      ends.back() = 1;
    }
  }
  auto at = [&](double f) {
    return d.equal_lengths ? lengths->at(spline, f * lengths->total()) : spline.at_proportion(f);
  };
  for (std::size_t i = 0; i < starts.size(); ++i) {
    Dash dash;
    if (closed && starts[i] > ends[i]) {  // get_subcurve across the start of a closed path
      dash.parts.push_back({at(starts[i]), last(spline)});
      dash.parts.push_back({CurvePos{0, 0.0}, at(ends[i])});
    } else {
      dash.parts.push_back({at(starts[i]), at(ends[i])});
    }
    out.push_back(std::move(dash));
  }
  return out;
}

std::vector<Dash> pattern_dashes(const Spline& spline, const ArcLengths& lengths, const DashPattern& pattern) {
  std::vector<double> l = pattern.lengths;
  double sum = 0;
  for (double v : l) {
    if (!std::isfinite(v) || v < 0) throw std::invalid_argument("dash pattern: a length is negative or not finite");
    sum = sum + v;
  }
  if (l.size() % 2) l.insert(l.end(), pattern.lengths.begin(), pattern.lengths.end());
  if (l.empty() || !(sum > 0)) return {Dash{{Span{CurvePos{0, 0.0}, last(spline)}}}};
  double total = 0;
  for (double v : l) total = total + v;
  if (!std::isfinite(pattern.offset)) throw std::invalid_argument("dash pattern: the offset is not finite");
  std::vector<Dash> out;
  for (const Spline::Subpath& sp : spline.subpaths()) {
    if (sp.count == 0) continue;
    const std::uint32_t first = sp.first, lastc = sp.first + sp.count - 1;
    const double s0 = lengths.cumulative[first], s1 = lengths.cumulative[lastc + 1];
    // The position at arc length s within this subpath.
    auto at = [&](double s) -> CurvePos {
      if (!(s > s0)) return {first, 0.0};
      if (s >= s1) return {lastc, 1.0};
      const auto begin = lengths.cumulative.begin() + first + 1, end = lengths.cumulative.begin() + lastc + 2;
      const std::size_t k = std::size_t(std::upper_bound(begin, end, s) - lengths.cumulative.begin()) - 1;
      return {std::uint32_t(k), curve_parameter_at_length(spline.curves()[k], s - lengths.cumulative[k])};
    };
    // The pattern element at phase `offset`, and how much of it remains.
    double phase = py_mod(pattern.offset, total);
    std::size_t e = 0;
    for (std::size_t k = 0; k < l.size() && phase >= l[e]; ++k) {
      phase = phase - l[e];
      e = (e + 1) % l.size();
    }
    if (phase >= l[e]) phase = l[e];  // rounding past the pattern's end: at the element's end
    double s = s0, remain = l[e] - phase;
    for (;;) {
      const double next = s + remain;
      if (e % 2 == 0) {
        if (out.size() >= kMaxDashes) throw std::length_error("dash: more than 2^20 dashes");
        out.push_back(Dash{{Span{at(s), at(std::min(next, s1))}}});
      }
      if (next >= s1) break;
      s = next;
      e = (e + 1) % l.size();
      remain = l[e];
    }
  }
  return out;
}

void draw_dashes(const Spline& spline, std::span<const Dash> dashes, const std::optional<Span>& trim, PathD& out) {
  for (const Dash& dash : dashes) {
    bool joined = false;  // the previous part reached the path's end uncut
    for (const Span& part : dash.parts) {
      Span cut = part;
      if (trim) {
        if (cut.from < trim->from) cut.from = trim->from;
        if (trim->to < cut.to) cut.to = trim->to;
        if (cut.to < cut.from) {
          joined = false;
          continue;
        }
      }
      const std::size_t verbs = out.verbs.size(), points = out.points.size();
      spline.extract(cut.from, cut.to, out);
      // Continue the previous part's subpath: drop this part's opening move.
      if (joined && cut.from.index == 0 && cut.from.t == 0 && out.verbs.size() > verbs &&
          out.verbs[verbs] == std::uint8_t(Verb::Move)) {
        out.verbs.erase(out.verbs.begin() + std::ptrdiff_t(verbs));
        out.points.erase(out.points.begin() + std::ptrdiff_t(points), out.points.begin() + std::ptrdiff_t(points + 2));
      }
      joined = cut.to.index == spline.size() - 1 && cut.to.t >= 1;
    }
  }
}

PathD dash(const PathD& path, const ManimDash& d) {
  const Spline spline = Spline::of(path);
  if (spline.size() == 0) return path;
  std::optional<ArcLengths> lengths;
  if (d.equal_lengths) lengths.emplace(spline);
  PathD out;
  const auto dashes = manim_dashes(spline, lengths ? &*lengths : nullptr, d);
  draw_dashes(spline, dashes, std::nullopt, out);
  return out;
}

PathD dash(const PathD& path, const DashPattern& pattern) {
  const Spline spline = Spline::of(path);
  if (spline.size() == 0) return path;
  const ArcLengths lengths(spline);
  PathD out;
  draw_dashes(spline, pattern_dashes(spline, lengths, pattern), std::nullopt, out);
  return out;
}

}  // namespace palladion::curve
