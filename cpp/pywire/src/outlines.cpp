#include "palladion/pywire/outlines.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <utility>

namespace palladion::pywire {
namespace {

struct Point {
  double x, y;
  bool operator==(const Point&) const = default;
};

Point at(std::span<const double> points, std::size_t i) { return {points[2 * i], points[2 * i + 1]}; }

/// Twice the area of o, a, b, above 0 where they turn to the left.
double cross(Point o, Point a, Point b) { return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x); }

}  // namespace

void needed(std::span<const double> points, std::span<std::uint8_t> keep, double error, const std::function<double(double, double)>& length) {
  if (points.size() != 2 * keep.size()) throw std::invalid_argument("needed takes a mark for each point");
  std::vector<std::pair<std::size_t, std::size_t>> todo;
  std::size_t before = keep.size();
  for (std::size_t i = 0; i < keep.size(); ++i) {
    if (!keep[i]) continue;
    if (before != keep.size()) todo.emplace_back(before, i);
    before = i;
  }
  while (!todo.empty()) {
    const auto [a, b] = todo.back();
    todo.pop_back();
    if (b - a < 2) continue;
    const Point p = at(points, a), q = at(points, b), d{q.x - p.x, q.y - p.y};
    const double size = length(d.x, d.y);
    double most = -1;
    std::size_t far = a;
    for (std::size_t i = a + 1; i < b; ++i) {
      const Point s = at(points, i), r{s.x - p.x, s.y - p.y};
      const double off = size > 0 ? std::abs(d.x * r.y - d.y * r.x) / size : std::hypot(r.x, r.y);
      if (std::isnan(off)) {  // NumPy's argmax takes it, and it is above no error
        far = a;
        break;
      }
      if (off > most) most = off, far = i;
    }
    if (far == a || !(most > error)) continue;
    keep[far] = 1;
    todo.emplace_back(a, far);
    todo.emplace_back(far, b);
  }
}

std::vector<std::int64_t> ears(std::span<const double> points, double tol) {
  const std::size_t n = points.size() / 2;
  if (points.size() % 2 != 0) throw std::invalid_argument("ears takes two numbers for each point");
  std::vector<std::int64_t> out;
  if (n < 3) return out;
  std::vector<std::size_t> after(n), before(n), inward, place(n, n);  // `inward`: the corners left that turn inwards or not at all
  std::vector<double> turn(n);
  const auto measure = [&](std::size_t i) {
    turn[i] = cross(at(points, before[i]), at(points, i), at(points, after[i]));
    const bool is = turn[i] <= tol, was = place[i] != n;
    if (is && !was) place[i] = inward.size(), inward.push_back(i);
    if (!is && was) {
      place[inward.back()] = place[i];
      inward[place[i]] = inward.back();
      inward.pop_back();
      place[i] = n;
    }
  };
  for (std::size_t i = 0; i < n; ++i) after[i] = (i + 1) % n, before[i] = (i + n - 1) % n;
  for (std::size_t i = 0; i < n; ++i) measure(i);
  const auto triangle = [&](std::size_t a, std::size_t i, std::size_t c) {
    for (const std::size_t k : {a, i, c}) out.push_back(std::int64_t(k));
  };
  std::size_t i = 0, since = 0, left = n;
  while (left > 3) {
    const std::size_t a = before[i], c = after[i];
    bool ear = turn[i] > tol;
    if (ear) {  // no corner that turns inwards stands in it
      const Point u = at(points, a), v = at(points, i), w = at(points, c);
      const Point lo{std::min({u.x, v.x, w.x}), std::min({u.y, v.y, w.y})}, hi{std::max({u.x, v.x, w.x}), std::max({u.y, v.y, w.y})};
      ear = std::none_of(inward.begin(), inward.end(), [&](std::size_t k) {
        const Point s = at(points, k);
        return s.x >= lo.x && s.y >= lo.y && s.x <= hi.x && s.y <= hi.y && cross(u, v, s) >= 0 && cross(v, w, s) >= 0 && cross(w, u, s) >= 0 &&
               s != u && s != v && s != w;
      });
    }
    const bool flat = std::abs(turn[i]) <= tol;
    if (ear || (flat && since > left) || since > 2 * left) {  // or a point on a straight side, or all but one
      if (std::abs(turn[i]) > tol) triangle(a, i, c);
      after[a] = c;
      before[c] = a;
      if (place[i] != n) {
        place[inward.back()] = place[i];
        inward[place[i]] = inward.back();
        inward.pop_back();
        place[i] = n;
      }
      measure(a);
      measure(c);
      --left;
      since = 0;
      i = ear ? after[c] : c;
    } else {
      ++since;
      i = c;
    }
  }
  triangle(before[i], i, after[i]);
  return out;
}

bool crossing(std::span<const double> from, std::span<const double> to, double tol) {
  if (from.size() != to.size() || from.size() % 2 != 0) throw std::invalid_argument("crossing takes two ends for each side");
  const std::size_t n = from.size() / 2;
  const auto apart = [tol](double s, double t) { return (s > tol && t < -tol) || (s < -tol && t > tol); };
  for (std::size_t r = 0; r < n; ++r) {
    const Point a = at(from, r), b = at(to, r);
    const Point lo{std::min(a.x, b.x), std::min(a.y, b.y)}, hi{std::max(a.x, b.x), std::max(a.y, b.y)};
    for (std::size_t k = r + 1; k < n; ++k) {
      const Point c = at(from, k), d = at(to, k);
      if (!(lo.x < std::max(c.x, d.x) && lo.y < std::max(c.y, d.y) && hi.x > std::min(c.x, d.x) && hi.y > std::min(c.y, d.y))) continue;
      if (apart(cross(a, b, c), cross(a, b, d)) && apart(cross(c, d, a), cross(c, d, b))) return true;
    }
  }
  return false;
}

}  // namespace palladion::pywire
