// manim_dashes() ports the dash pattern of Manim Community 0.20.1's DashedVMobject.__init__ and
// VMobject.get_subcurve (MIT licence, MANIM_LICENSE beside this file).
#include "palladion/curve/dash.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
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

bool closed_for_dashing(const Spline& spline, const Spline::Subpath& subpath) {
  if (subpath.closed) return true;
  if (subpath.count == 0) return false;
  const auto& curves = spline.curves();
  return ends_meet(curves[subpath.first].start(), curves[subpath.first + subpath.count - 1].end());
}

bool is_closed(const Spline& spline) {
  if (spline.size() == 0) return false;
  const auto p0 = spline.first_point(), p1 = spline.last_point();
  return allclose(p0[0], p1[0]) && allclose(p0[1], p1[1]);
}

std::optional<std::uint32_t> manim_dash_count(const Spline& spline, double dash_length, double ratio) {
  const auto p0 = spline.first_point(), p1 = spline.last_point();
  const double dx = p1[0] - p0[0], dy = p1[1] - p0[1];
  const double chord = std::sqrt(dx * dx + dy * dy);
  const double count = std::ceil((chord / dash_length) * ratio);
  if (count > double(kMaxDashes)) return std::nullopt;
  if (!(count >= 2)) return 2;  // below two, or not a number
  return std::uint32_t(count);
}

std::vector<Dash> manim_dashes(const Spline& spline, const ArcLengths* lengths, const ManimDash& d) {
  std::vector<Dash> out;
  const std::uint32_t n = d.count;
  if (n == 0) return out;
  if (n > kMaxDashes) throw std::length_error("dash: more than 2^20 dashes");
  if (!std::isfinite(d.ratio)) throw std::invalid_argument("dash: the ratio is not finite");
  const bool closed = is_closed(spline);
  const double r = d.ratio;
  const double dash_len = r / n;
  const double void_len = closed ? (1 - r) / n : n == 1 ? 1 - r : (1 - r) / (n - 1);
  const double period = dash_len + void_len;
  const double phase_shift = py_mod(std::isfinite(d.offset) ? d.offset : 0.0, 1) * period;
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
    if (!d.equal_lengths) return spline.at_proportion(f);
    const double s = f * lengths->total();
    if (!(s > 0)) {
      // numpy.interp maps a distance shared by several samples to the last of them: past any
      // zero-length curves at the start.
      const auto it = std::upper_bound(lengths->cumulative.begin() + 1, lengths->cumulative.end(), 0.0);
      if (it != lengths->cumulative.end())
        return CurvePos{std::uint32_t(it - lengths->cumulative.begin() - 1), 0.0};
      return last(spline);  // no length at all: the last sample
    }
    return lengths->at(spline, s);
  };
  for (std::size_t i = 0; i < starts.size(); ++i) {
    Dash dash;
    const CurvePos a = at(starts[i]), b = at(ends[i]);
    if (closed && b < a) {  // get_subcurve across the start of a closed path, by the mapped positions
      dash.parts.push_back({a, last(spline)});
      dash.parts.push_back({CurvePos{0, 0.0}, b});
    } else {
      dash.parts.push_back({a, b});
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
  const double offset = std::isfinite(pattern.offset) ? pattern.offset : 0.0;
  std::vector<Dash> out;
  std::vector<double> loc;
  for (const Spline::Subpath& sp : spline.subpaths()) {
    if (sp.count == 0) continue;
    const std::uint32_t first = sp.first, lastc = sp.first + sp.count - 1;
    // Distances within this subpath, from its own start, so earlier contours cost no precision.
    loc.assign(1, 0.0);
    for (std::uint32_t k = first; k <= lastc; ++k) loc.push_back(loc.back() + lengths.lengths[k]);
    const double len = loc.back();
    const std::span<const double> own(lengths.lengths.data() + first, sp.count);
    auto at = [&](double u) { return at_length_in(spline, loc, own, first, u); };
    // The pattern element at phase `offset`, and how much of it remains; a zero-length
    // element at the phase is where it is, not passed over.
    double phase = py_mod(offset, total);
    std::size_t e = 0;
    for (std::size_t k = 0; k < l.size() && (phase > l[e] || (phase == l[e] && l[e] > 0)); ++k) {
      phase = phase - l[e];
      e = (e + 1) % l.size();
    }
    if (phase > l[e]) phase = l[e];  // rounding past the pattern's end: at the element's end
    auto emit = [&](double a, double b) {
      if (out.size() >= kMaxDashes) throw std::length_error("dash: more than 2^20 dashes");
      out.push_back(Dash{{Span{at(a), at(b)}}});
    };
    double u = 0, remain = l[e] - phase;
    // The dashes of positive length that touch the subpath's start and its end.
    std::size_t head = SIZE_MAX, tail = SIZE_MAX;
    if (!(len > 0)) {  // a contour of no length: a dot if it starts in a dash
      for (std::size_t k = 0; k < l.size() && e % 2 == 1 && l[e] == 0; ++k) e = (e + 1) % l.size();
      if (e % 2 == 0) emit(0, 0);
      continue;
    }
    for (;;) {
      const double next = u + remain;
      if (e % 2 == 0 && (u < len || remain == 0)) {
        if (u == 0 && remain > 0) head = out.size();
        if (next >= len && u < len) tail = out.size();
        emit(u, std::min(next, len));
      }
      if (next >= len) {
        if (next > len) break;
        // At the end: zero-length elements there are dots, up to the first element with length.
        for (std::size_t k = 0; k < l.size(); ++k) {
          e = (e + 1) % l.size();
          if (l[e] > 0) break;
          if (e % 2 == 0) emit(len, len);
        }
        break;
      }
      u = next;
      e = (e + 1) % l.size();
      remain = l[e];
    }
    // A contour closed for dashing (closed_for_dashing) painted across its start is one dash
    // through the seam (as SVG renderers join it), unless one dash already covers the whole contour.
    if (closed_for_dashing(spline, sp) && head != SIZE_MAX && tail != SIZE_MAX && head != tail) {
      Dash merged = std::move(out[tail]);
      merged.seam = !sp.closed;  // only a seam the source's Close does not close
      merged.parts.insert(merged.parts.end(), out[head].parts.begin(), out[head].parts.end());
      out[head] = std::move(merged);
      out.erase(out.begin() + std::ptrdiff_t(tail));
    }
  }
  return out;
}

void draw_dashes(const Spline& spline, std::span<const Dash> dashes, const Span* trim, PathD& out) {
  auto subpath_end = [&](CurvePos p) {
    const auto& sp = spline.subpaths()[spline.curves()[p.index].subpath];
    return p.index == sp.first + sp.count - 1 && p.t >= 1;
  };
  for (const Dash& dash : dashes) {
    std::optional<CurvePos> joint;  // where the previous part ended uncut, at a subpath's end
    for (const Span& part : dash.parts) {
      Span cut = part;
      if (trim) {
        if (cut.from < trim->from) cut.from = trim->from;
        if (trim->to < cut.to) cut.to = trim->to;
        if (cut.to < cut.from) {
          joint.reset();
          continue;
        }
      }
      const std::size_t verbs = out.verbs.size(), points = out.points.size();
      spline.extract(cut.from, cut.to, out);
      // Continue the previous part through the seam it reached: the same contour's start, or
      // the path's start after its end (a Manim dash across a closed path's start).
      // A pattern's dash through a seam closed for dashing joins at its contour's start by that
      // decision (closed_for_dashing, ends_meet: relative to the last point), not by the joint's
      // test, whose order is the other one; it still writes no Close.
      bool joins = false;
      if (joint && cut.from.t == 0 && points >= 2 && out.verbs.size() > verbs &&
          out.verbs[verbs] == std::uint8_t(Verb::Move)) {
        const auto& sp = spline.subpaths()[spline.curves()[joint->index].subpath];
        if (dash.seam && cut.from.index == sp.first)
          joins = true;
        else if (allclose(out.points[points - 2], out.points[points]) &&
                 allclose(out.points[points - 1], out.points[points + 1]))  // (previous end, next start), Manim's order
          joins = cut.from.index == sp.first || (joint->index == spline.size() - 1 && cut.from.index == 0);
      }
      if (joins) {
        if (const auto n = std::size_t(out.each()); n) {
          // Through the seam the distance along goes on.
          if (out.carries & bit(Number::Along)) {
            const std::size_t at = points / 2 * n + std::size_t(out.place(Number::Along));
            const double on = out.numbers[at - n] - out.numbers[at];
            for (std::size_t k = at; k < out.numbers.size(); k += n) out.numbers[k] = out.numbers[k] + on;
          }
          const auto from = out.numbers.begin() + std::ptrdiff_t(points / 2 * n);
          out.numbers.erase(from, from + std::ptrdiff_t(n));
        }
        out.verbs.erase(out.verbs.begin() + std::ptrdiff_t(verbs));
        out.points.erase(out.points.begin() + std::ptrdiff_t(points), out.points.begin() + std::ptrdiff_t(points + 2));
      }
      if (subpath_end(cut.to)) joint = cut.to; else joint.reset();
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
  draw_dashes(spline, dashes, nullptr, out);
  return out;
}

PathD dash(const PathD& path, const DashPattern& pattern) {
  const Spline spline = Spline::of(path);
  if (spline.size() == 0) return path;
  const ArcLengths lengths(spline);
  PathD out;
  draw_dashes(spline, pattern_dashes(spline, lengths, pattern), nullptr, out);
  return out;
}

}  // namespace palladion::curve
