#include "palladion/scene/overlay_motion.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>

#include "palladion/scene/compose.h"

namespace palladion::scene {
namespace {
using Step = std::shared_ptr<const OverlayStep>;
using V = std::array<double, 2>;

constexpr double kStray = 1. / 16;           // px that a point may go beside a step's
constexpr double kLeast = 1. / 4, kShare = 1. / 6;  // px, and of the way: how far what the steps beside foretell may lie from a step
constexpr double kOutside = 1e-3;            // what a length outside the frame counts for
constexpr std::size_t kSamples = 48;         // points at which two outlines are held against each other
constexpr std::size_t kMostContours = 512;   // of an outline that is cut as another is

V on(const Affine2d& m, const V& v) { return {m[0] * v[0] + m[2] * v[1] + m[4], m[1] * v[0] + m[3] * v[1] + m[5]}; }
double apart(const V& a, const V& b) { return std::hypot(b[0] - a[0], b[1] - a[1]); }
V wide(const Vec2& v) { return {v[0], v[1]}; }

Affine2d place_of(const Draw2& d, const std::optional<OverlayHeader>& h) {
  if (d.place == Place::InView && h) return composed_affine(h->transform, d.placement);
  Affine2d out;
  std::ranges::copy(d.transform, out.begin());
  return out;
}

template <class T>
bool same(const std::shared_ptr<const T>& a, const std::shared_ptr<const T>& b) {
  return a == b || (a && b && a->hash == b->hash);
}
/// Whether a draw is one thing at two steps, whatever its outline does.
bool alike(const Draw2& a, const Draw2& b) {
  const auto gradient = [](const Gradient* x, const Gradient* y) {
    return !x == !y && (!x || (x->spread == y->spread && x->stops->hash == y->stops->hash && x->grain.hash == y->grain.hash));
  };
  const auto stroke = [](const std::optional<Stroke>& x, const std::optional<Stroke>& y) {
    return !x == !y && (!x || (x->join == y->join && x->cap == y->cap && x->miter_limit == y->miter_limit));
  };
  return a.entity == b.entity && a.place == b.place && !a.scene_map == !b.scene_map && a.fill_rule == b.fill_rule && a.paint == b.paint &&
         a.blend == b.blend && a.geometry.kind == b.geometry.kind && stroke(a.stroke, b.stroke) && gradient(a.gradient.get(), b.gradient.get()) &&
         !a.picture == !b.picture && !a.edge == !b.edge && !a.rest == !b.rest;
}
bool alike(const DrawGroup& a, DrawGroup b) { return b.opacity = a.opacity, a == b; }

std::size_t points_of(schema::PathVerb v) {
  switch (v) {
    case schema::PathVerb::MoveTo:
    case schema::PathVerb::LineTo: return 1;
    case schema::PathVerb::QuadTo: return 2;
    case schema::PathVerb::CubicTo: return 3;
    default: return 0;
  }
}

/// The weights of `n` steps from `first` on, in the middle of their parts, at a time in steps: of the curve through them all.
std::array<double, 4> weights(std::size_t first, std::size_t n, double time) {
  std::array<double, 4> w{};
  for (std::size_t i = 0; i < n; ++i) {
    w[i] = 1;
    for (std::size_t j = 0; j < n; ++j)
      if (j != i) w[i] *= (time - (double(first + j) + .5)) / (double(i) - double(j));
  }
  return w;
}

/// An outline as lines, contour by contour, and by each point what share of its contour's length lies before it.
struct Contour {
  std::vector<V> points;
  std::vector<double> share;
  bool closed = false;
  V at(double s) const {
    const std::size_t k = std::size_t(std::clamp<std::ptrdiff_t>(std::ranges::upper_bound(share, s) - share.begin(), 1, std::ptrdiff_t(share.size()) - 1));
    const double wide = share[k] - share[k - 1], t = wide > 0 ? std::clamp((s - share[k - 1]) / wide, 0., 1.) : 0;
    return {points[k - 1][0] + t * (points[k][0] - points[k - 1][0]), points[k - 1][1] + t * (points[k][1] - points[k - 1][1])};
  }
};
struct Box {
  double x0 = -HUGE_VAL, y0 = -HUGE_VAL, x1 = HUGE_VAL, y1 = HUGE_VAL;
};
/// A line whose way outside the box goes along its border instead: inside it is as it was, and so is what it goes round. How far out
/// it goes changes by any amount from one step to the next, and nobody sees it.
std::vector<V> held_in(const std::vector<V>& line, const Box& box) {
  std::vector<V> out;
  const auto put = [&](const V& p) {
    const V q{std::clamp(p[0], box.x0, box.x1), std::clamp(p[1], box.y0, box.y1)};
    if (!out.empty() && out.back() == q) return;
    // Along one border only the last place counts.
    const std::size_t n = out.size();
    const auto along = [&](std::size_t c, double at) { return q[c] == at && out[n - 1][c] == at && out[n - 2][c] == at; };
    if (n > 1 && (along(0, box.x0) || along(0, box.x1) || along(1, box.y0) || along(1, box.y1))) out.pop_back();
    if (out.empty() || out.back() != q) out.push_back(q);
  };
  put(line[0]);
  for (std::size_t i = 1; i < line.size(); ++i) {
    const V &a = line[i - 1], d{line[i][0] - a[0], line[i][1] - a[1]};
    // Cut at the four borders, each piece lies in the box or on one side or corner of it.
    std::array<std::pair<double, V>, 4> cuts;
    std::size_t n = 0;
    for (const std::size_t c : {0, 1})
      for (const double at : {c ? box.y0 : box.x0, c ? box.y1 : box.x1}) {
        const double s = (at - a[c]) / d[c];
        if (!(s > 0 && s < 1)) continue;
        V p{a[0] + s * d[0], a[1] + s * d[1]};
        p[c] = at;
        cuts[n++] = {s, p};
      }
    std::sort(cuts.begin(), cuts.begin() + std::ptrdiff_t(n));
    for (std::size_t k = 0; k < n; ++k) put(cuts[k].second);
    put(line[i]);
  }
  return out;
}
/// A stroke's outline without its ways to the middle of the line and back, which it goes on the inner side of each corner: where the line
/// turns by little that side's two edges meet instead. On which side that is changes from moment to moment, and an outline that goes in
/// at one of three and at the others doesn't has no points alike there.
void drop_ways_in(std::vector<V>& line) {
  std::vector<V> out;
  const std::size_t n = line.size();
  for (std::size_t i = 0; i < n; ++i) {
    if (!out.empty() && i > 0 && i + 2 < n) {
      const V &p = out.back(), &a = line[i], &c = line[i + 1], &b = line[i + 2], &q = line[i + 3 < n ? i + 3 : 1];
      const double base = apart(a, b), in = apart(a, c), before = apart(p, a);
      const double along = (a[0] - p[0]) * (c[0] - a[0]) + (a[1] - p[1]) * (c[1] - a[1]);
      if (base < .25 * in && base < before && base < apart(b, q) && std::fabs(along) < .3 * before * in) {
        out.push_back({(a[0] + b[0]) / 2, (a[1] + b[1]) / 2});
        i += 2;
        continue;
      }
    }
    out.push_back(line[i]);
  }
  line = std::move(out);
}
std::vector<Contour> contours_of(const Path32& path, double tolerance, const Box& box, bool stroked = false) {
  std::vector<Contour> out;
  std::size_t k = 0;
  for (const std::uint8_t byte : path.verbs) {
    const auto verb = schema::PathVerb(byte);
    if (verb == schema::PathVerb::MoveTo) out.push_back({{wide(path.points[k])}, {}, false});
    else if (out.empty()) return {};
    else if (verb == schema::PathVerb::Close) {
      out.back().points.push_back(out.back().points.front());
      out.back().closed = true;
    } else {
      auto& to = out.back().points;
      const std::size_t n = points_of(verb);
      std::array<V, 4> p{to.back()};
      for (std::size_t i = 0; i < n; ++i) p[i + 1] = wide(path.points[k + i]);
      double bend = 0;
      for (std::size_t i = 0; i + 2 <= n; ++i) bend = std::max(bend, std::hypot(p[i][0] - 2 * p[i + 1][0] + p[i + 2][0], p[i][1] - 2 * p[i + 1][1] + p[i + 2][1]));
      const std::size_t chords = n == 1 ? 1 : std::size_t(std::clamp(std::ceil(std::sqrt(bend * (n == 2 ? .25 : .75) / tolerance)), 1., 256.));
      for (std::size_t c = 1; c <= chords; ++c) {
        const double t = double(c) / double(chords), s = 1 - t;
        std::array<V, 4> q = p;
        for (std::size_t m = n; m > 0; --m)
          for (std::size_t i = 0; i < m; ++i) q[i] = {s * q[i][0] + t * q[i + 1][0], s * q[i][1] + t * q[i + 1][1]};
        to.push_back(c == chords ? p[n] : q[0]);
      }
    }
    k += points_of(verb);
  }
  for (Contour& c : out) {
    if (stroked) drop_ways_in(c.points);
    c.points = held_in(c.points, box);
    c.share.push_back(0);
    for (std::size_t i = 1; i < c.points.size(); ++i) {
      const V &a = c.points[i - 1], &b = c.points[i];
      const bool on_border = (a[0] == b[0] && (a[0] == box.x0 || a[0] == box.x1)) || (a[1] == b[1] && (a[1] == box.y0 || a[1] == box.y1));
      c.share.push_back(c.share.back() + apart(a, b) * (on_border ? kOutside : 1));
    }
    if (c.points.size() == 1) c.points.push_back(c.points[0]), c.share.push_back(0);
    if (const double all = c.share.back(); all > 0)
      for (double& s : c.share) s /= all;
  }
  return out;
}

/// By contour of `a` which of `b`'s it is, or kNone: two are one where each is the other's nearest. `to_a`, `to_b`: a point on the
/// screen. They are held against each other there or in the drawing's own space, wherever they lie nearer: a camera that goes nearer to
/// a fine grid takes a line past where the next one was.
constexpr std::size_t kNone = std::size_t(-1);
template <class A, class B>
std::vector<std::size_t> matched(const std::vector<Contour>& a, const std::vector<Contour>& b, const A& to_a, const B& to_b) {
  std::vector<std::size_t> best(a.size(), kNone);
  if (a.size() > kMostContours || b.size() > kMostContours) return best;
  double apart_all = HUGE_VAL;
  const auto hold = [&](const auto& to_other) {
    std::vector<std::size_t> nearest(a.size(), kNone), back(b.size(), kNone);
    std::vector<double> least(a.size(), HUGE_VAL), least_back(b.size(), HUGE_VAL);
    for (std::size_t i = 0; i < a.size(); ++i)
      for (std::size_t j = 0; j < b.size(); ++j) {
        if (a[i].closed != b[j].closed) continue;
        double d = 0;
        if (a[i].points.size() == 2 && b[j].points.size() == 2) {
          // One line: where it ends depends on what is in view, and says little.
          const V p = to_a(a[i].points[0]), q = to_a(a[i].points[1]);
          const double long_ = std::max(apart(p, q), 1e-30), u = (q[0] - p[0]) / long_, v = (q[1] - p[1]) / long_;
          for (const std::size_t e : {0, 1}) {
            const V is = to_other(b[j].points[e]), &from = e ? q : p;
            const double x = is[0] - from[0], y = is[1] - from[1];
            d += 2.5 * (std::fabs(u * y - v * x) + .1 * std::fabs(u * x + v * y));
          }
        } else {
          for (const double s : {0., .25, .5, .75, 1.}) d += apart(to_a(a[i].at(s)), to_other(b[j].at(s)));
        }
        if (d < least[i]) least[i] = d, nearest[i] = j;
        if (d < least_back[j]) least_back[j] = d, back[j] = i;
      }
    double all = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
      if (nearest[i] != kNone) all += least[i];
      if (nearest[i] != kNone && back[nearest[i]] != i) nearest[i] = kNone;
    }
    if (all < apart_all) apart_all = all, best = std::move(nearest);
  };
  hold(to_a), hold(to_b);
  return best;
}
/// The points of `b`, cut as `a` is: a contour that `a` has alone stays as it is. None: it has them all alone.
std::optional<std::vector<V>> as_cut(const std::vector<Contour>& a, const std::vector<Contour>& b, const std::vector<std::size_t>& is) {
  std::vector<V> out;
  bool any = false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    any = any || is[i] != kNone;
    const std::size_t n = a[i].points.size() - (a[i].closed ? 1 : 0);
    for (std::size_t k = 0; k < n; ++k) out.push_back(is[i] != kNone ? b[is[i]].at(a[i].share[k]) : a[i].points[k]);
  }
  if (!any) return std::nullopt;
  return out;
}
std::vector<std::uint8_t> verbs_of(const std::vector<Contour>& contours) {
  std::vector<std::uint8_t> out;
  for (const Contour& c : contours) {
    const std::size_t n = c.points.size() - (c.closed ? 1 : 0);
    for (std::size_t k = 0; k < n; ++k) out.push_back(std::uint8_t(k == 0 ? schema::PathVerb::MoveTo : schema::PathVerb::LineTo));
    if (c.closed) out.push_back(std::uint8_t(schema::PathVerb::Close));
  }
  return out;
}
std::vector<V> points_of(const std::vector<Contour>& contours) {
  std::vector<V> out;
  for (const Contour& c : contours) out.insert(out.end(), c.points.begin(), c.points.end() - (c.closed ? 1 : 0));
  return out;
}

/// A draw over the steps.
struct Track {
  std::vector<const Draw2*> at;        // by step; null: it isn't there
  std::vector<Affine2d> place;         // to the frame
  std::vector<Box> frame;              // in the outline's own space, with a border
  std::vector<bool> goes;              // from each step on to the next as one thing
  std::map<std::size_t, std::vector<Contour>> lines;
  std::map<std::pair<std::size_t, std::size_t>, std::vector<std::size_t>> links;
  double tolerance = 0;

  bool same_outline(std::size_t a, std::size_t b) const { return at[a]->geometry.hash == at[b]->geometry.hash; }
  /// Point by point, as they are.
  bool paired(std::size_t a, std::size_t b) const {
    const GeometryRef &x = at[a]->geometry, &y = at[b]->geometry;
    return x.path && y.path && x.path->points.size() == y.path->points.size() && x.path->widths.size() == y.path->widths.size() &&
           std::ranges::equal(x.path->verbs, y.path->verbs);
  }
  const std::vector<Contour>& cut(std::size_t step) {
    const auto [found, fresh] = lines.try_emplace(step);
    if (fresh) found->second = contours_of(*at[step]->geometry.path, tolerance, frame[step]);
    return found->second;
  }
  /// The points of step `other`'s outline, cut as that of `own` is: a contour that is there at `own` alone stays as it is.
  /// None: they can't be told from each other.
  std::optional<std::vector<V>> as(std::size_t own, std::size_t other) {
    if (!at[own]->geometry.path || !at[other]->geometry.path || !at[own]->geometry.path->widths.empty() || !at[other]->geometry.path->widths.empty()) return std::nullopt;
    // From step to step: over several a line of a grid has gone nearer to where another was.
    std::vector<std::size_t> is(cut(own).size());
    for (std::size_t i = 0; i < is.size(); ++i) is[i] = i;
    for (std::size_t k = own; k != other;) {
      const std::size_t to = k < other ? k + 1 : k - 1;
      if (!at[to] || !at[to]->geometry.path) return std::nullopt;
      const std::vector<std::size_t>& next = beside(k, to);
      for (std::size_t& i : is) i = i == kNone ? kNone : next[i];
      k = to;
    }
    return as_cut(cut(own), cut(other), is);
  }
  const std::vector<std::size_t>& beside(std::size_t k, std::size_t to) {
    const auto [found, fresh] = links.try_emplace({k, to});
    if (fresh) found->second = matched(cut(k), cut(to), [&](const V& v) { return on(place[k], v); }, [&](const V& v) { return on(place[to], v); });
    return found->second;
  }
  /// The outline of `own` as those lines.
  std::vector<std::uint8_t> verbs(std::size_t own) { return verbs_of(cut(own)); }
  std::vector<V> own_points(std::size_t own) { return points_of(cut(own)); }
};

class Motion {
 public:
  Motion(std::span<const Step> steps, double px, const Vec2& frame, const PathExtent& extent) : steps_(steps.begin(), steps.end()), px_(px), frame_(frame), extent_(extent) {
    const std::size_t n = steps_.size();
    std::map<std::pair<std::uint32_t, std::uint32_t>, std::size_t> known;
    of_.resize(n);
    for (std::size_t k = 0; k < n; ++k) {
      std::map<std::uint32_t, std::uint32_t> seen;
      for (const Draw2* d : steps_[k]->draws) {
        const auto [it, fresh] = known.try_emplace({d->entity, seen[d->entity]++}, tracks_.size());
        if (fresh) tracks_.push_back({std::vector<const Draw2*>(n), std::vector<Affine2d>(n), std::vector<Box>(n), std::vector<bool>(n), {}, {}, 0});
        tracks_[it->second].at[k] = d;
        of_[k].push_back(it->second);
      }
    }
    alike_ = true;
    for (std::size_t k = 1; k < n; ++k) {
      alike_ = alike_ && of_[k] == of_[0] && std::ranges::equal(steps_[k]->groups, steps_[0]->groups, [](const DrawGroup& a, const DrawGroup& b) { return alike(a, b); }) &&
               !steps_[k]->header == !steps_[0]->header && steps_[k]->base == steps_[0]->base;
    }
    for (Track& t : tracks_) look(t);
  }

  std::vector<OverlayPart> parts() {
    const std::size_t n = steps_.size();
    std::size_t count = n;
    if (alike_ && std::ranges::all_of(tracks_, [&](const Track& t) { return std::all_of(t.goes.begin(), t.goes.end() - 1, [](bool b) { return b; }); }))
      for (std::size_t c = 1; c < n; c *= 2)
        if (n % c == 0 && evenly(c)) {
          count = c;
          break;
        }
    std::vector<OverlayPart> out;
    for (std::size_t p = 0; p < count; ++p) {
      const std::size_t each = n / count, own = p * each + each / 2;
      const double from = double(p * each), to = double((p + 1) * each);
      OverlayPart part;
      // The poses of a part are cut alike.
      const bool shared = p && each > 1 && uncut(own) && uncut(own - each);
      for (std::size_t k = 0; k < 3; ++k) part.pose[k] = shared && !k ? out.back().pose[2] : pose(own, k == 0 ? from : k == 2 ? to : (from + to) / 2);
      out.push_back(std::move(part));
    }
    return out;
  }

 private:
  /// The steps whose curve tells a track at a time, as `own` sees it: how many, and from which on.
  std::pair<std::size_t, std::size_t> around(const Track& t, std::size_t own, double time) const {
    std::size_t lo = own, hi = own;
    while (lo > 0 && t.at[lo - 1] && t.goes[lo - 1]) --lo;
    while (hi + 1 < t.at.size() && t.at[hi + 1] && t.goes[hi]) ++hi;
    const std::size_t n = std::min<std::size_t>(hi - lo + 1, 4);
    const std::ptrdiff_t first = std::ptrdiff_t(std::floor(time - .5)) - std::ptrdiff_t(n / 2) + 1;
    return {std::size_t(std::clamp<std::ptrdiff_t>(first, std::ptrdiff_t(lo), std::ptrdiff_t(hi + 1 - n))), n};
  }

  /// Points of the draw at step `other` in pixels, which are the same ones as those of `own`.
  std::optional<std::vector<V>> sampled(Track& t, std::size_t own, std::size_t other) {
    std::vector<V> out;
    const GeometryRef& g = t.at[own]->geometry;
    if (t.same_outline(own, other)) {
      if (g.path) {
        const std::size_t each = g.path->points.size() / kSamples + 1;
        for (std::size_t k = 0; k < g.path->points.size(); k += each) out.push_back(wide(g.path->points[k]));
      } else {
        const auto box = g.kind == GeometryRef::Kind::Resource ? extent_(g.hash) : std::nullopt;
        const std::array<float, 4> e = box.value_or(std::array<float, 4>{0, 0, 1, 1});
        for (const std::size_t x : {0, 2})
          for (const std::size_t y : {1, 3}) out.push_back({e[x], e[y]});
      }
    } else if (!g.path || !t.at[other]->geometry.path) {
      return std::nullopt;
    } else if (t.paired(own, other)) {
      const std::size_t each = g.path->points.size() / kSamples + 1;
      for (std::size_t k = 0; k < g.path->points.size(); k += each) out.push_back(wide(t.at[other]->geometry.path->points[k]));
    } else {
      return std::nullopt;
    }
    for (V& p : out) p = scaled(on(t.place[other], p));
    return out;
  }
  V scaled(V p) const { return {p[0] * px_, p[1] * px_}; }

  /// Whether step k lies where the two beside it say.
  bool foretold(Track& t, std::size_t k, std::size_t a, std::size_t b, double wa, double wb) {
    const auto near = [&](const V& p, const V& q, const V& is) { return apart({wa * p[0] + wb * q[0], wa * p[1] + wb * q[1]}, is) <= std::max(kLeast, kShare * apart(p, q)); };
    const auto x = sampled(t, k, a), y = sampled(t, k, b), own = sampled(t, k, k);
    if (x && y && own) {
      bool all = true;
      for (std::size_t i = 0; i < own->size() && all; ++i) all = near((*x)[i], (*y)[i], (*own)[i]);
      if (all) return true;
    }
    if (!t.at[k]->geometry.path) return false;
    const auto p = t.same_outline(k, a) ? std::optional(t.own_points(k)) : t.as(k, a), q = t.same_outline(k, b) ? std::optional(t.own_points(k)) : t.as(k, b);
    if (!p || !q) return false;
    // Along the outline a point may lie anywhere: the two are cut by their lengths.
    std::size_t first = 0;
    for (const Contour& c : t.cut(k)) {
      const std::size_t n = c.points.size() - (c.closed ? 1 : 0), each = n / kSamples + 1;
      std::vector<V> line(c.points.size());
      std::ranges::transform(c.points, line.begin(), [&](const V& v) { return scaled(on(t.place[k], v)); });
      const auto put = [&](const Affine2d& place, const std::vector<V>& of, std::size_t i, bool half) {
        const V &x = of[first + i], &y = of[first + (half ? (i + 1) % n : i)];
        return scaled(on(place, {(x[0] + y[0]) / 2, (x[1] + y[1]) / 2}));
      };
      // Of an edge its middle too: the ends alone can go along the outline while the edge crosses what it goes round.
      for (std::size_t j = 0; j < 2 * n; j += j % 2 ? 2 * each - 1 : 1) {
        const std::size_t i = j / 2;
        if (j % 2 && i + 1 == n && !c.closed) continue;
        const V u = put(t.place[a], *p, i, j % 2), v = put(t.place[b], *q, i, j % 2), is{wa * u[0] + wb * v[0], wa * u[1] + wb * v[1]};
        if (!seen(is)) continue;  // a line that has left the frame needn't be there at the next step
        double least = HUGE_VAL;
        for (std::size_t s = 1; s < line.size(); ++s) {
          const V d{line[s][0] - line[s - 1][0], line[s][1] - line[s - 1][1]};
          const double square = d[0] * d[0] + d[1] * d[1];
          const double at = square > 0 ? std::clamp(((is[0] - line[s - 1][0]) * d[0] + (is[1] - line[s - 1][1]) * d[1]) / square, 0., 1.) : 0;
          least = std::min(least, apart(is, {line[s - 1][0] + at * d[0], line[s - 1][1] + at * d[1]}));
        }
        if (least > std::max(kLeast, kShare * apart(u, v))) return false;
      }
      first += n;
    }
    return true;
  }
  bool seen(const V& p) const { return std::fabs(p[0]) <= .5 * px_ * double(frame_[0]) && std::fabs(p[1]) <= .5 * px_ * double(frame_[1]); }

  void look(Track& t) {
    const std::size_t n = t.at.size();
    double scale = 0;
    for (std::size_t k = 0; k < n; ++k) {
      if (!t.at[k]) continue;
      const Affine2d& m = t.place[k] = place_of(*t.at[k], steps_[k]->header);
      scale = std::max(scale, std::hypot(m[0], m[1]) + std::hypot(m[2], m[3]));
      const double by = 1 / (m[0] * m[3] - m[1] * m[2]);
      if (!std::isfinite(by)) continue;
      Box box{HUGE_VAL, HUGE_VAL, -HUGE_VAL, -HUGE_VAL};
      const double wide_ = t.at[k]->stroke ? double(t.at[k]->stroke->width) : 0;
      for (const double x : {-1., 1.})
        for (const double y : {-1., 1.}) {
          const double u = x * (.625 * double(frame_[0]) + wide_) - m[4], v = y * (.625 * double(frame_[1]) + wide_) - m[5];
          const V p{(m[3] * u - m[2] * v) * by, (m[0] * v - m[1] * u) * by};
          box = {std::min(box.x0, p[0]), std::min(box.y0, p[1]), std::max(box.x1, p[0]), std::max(box.y1, p[1])};
        }
      t.frame[k] = box;
    }
    t.tolerance = scale > 0 ? 1. / 32 / (scale * px_) : 1;
    std::vector<bool> can(n);  // from k to k + 1
    for (std::size_t k = 0; k + 1 < n; ++k)
      can[k] = t.at[k] && t.at[k + 1] && (t.at[k] == t.at[k + 1] || (alike(*t.at[k], *t.at[k + 1]) && (t.same_outline(k, k + 1) || (t.at[k]->geometry.path && t.at[k + 1]->geometry.path))));
    const bool still = std::all_of(can.begin(), can.end() - 1, [](bool b) { return b; }) &&
                       [&] { for (std::size_t k = 1; k < n; ++k) if (!t.same_outline(0, k) || t.place[k] != t.place[0]) return false; return true; }();
    if (still || n < 3) {
      for (std::size_t k = 0; k + 1 < n; ++k) t.goes[k] = can[k];
      return;
    }
    // Two steps are one thing unless every step that they tell something of says otherwise.
    std::vector<int> says(n);  // of step k by its neighbours: 1 yes, -1 no, 0 there aren't two
    for (std::size_t k = 1; k + 1 < n; ++k)
      if (can[k - 1] && can[k]) says[k] = foretold(t, k, k - 1, k + 1, .5, .5) ? 1 : -1;
    for (std::size_t k = 0; k + 1 < n; ++k) {
      const int a = k ? says[k] : 0, b = k + 2 < n ? says[k + 1] : 0;
      t.goes[k] = can[k] && (a == 1 || b == 1 || (a == 0 && b == 0));
    }
  }

  /// Whether `count` parts tell every step.
  bool evenly(std::size_t count) {
    const std::size_t n = steps_.size(), each = n / count;
    for (Track& t : tracks_) {
      if (t.at[0]->picture || t.at[0]->gradient || t.at[0]->field || t.at[0]->form || t.at[0]->shader || t.at[0]->edge || t.at[0]->rest) {
        for (std::size_t k = 1; k < n; ++k)
          if (t.at[k] != t.at[0] || t.place[k] != t.place[0]) return false;  // what paints it stands at a pose
        continue;
      }
      for (std::size_t p = 0; p < count; ++p) {
        const std::size_t own = p * each + each / 2;
        const double from = double(p * each), to = double(from + double(each));
        const auto told = [&](const std::vector<std::vector<V>>& of, std::size_t i, double time) {
          const auto [f, c] = around(t, own, time);
          const auto w = weights(f, c, time);
          V out{};
          for (std::size_t j = 0; j < c; ++j) out[0] += w[j] * of[f + j][i][0], out[1] += w[j] * of[f + j][i][1];
          return out;
        };
        std::vector<std::vector<V>> all(n);
        bool points = true;
        for (std::size_t k = 0; k < n && points; ++k) {
          auto s = sampled(t, own, k);
          if (!s) points = false;
          else all[k] = std::move(*s);
        }
        if (!points) {  // cut as `own` is
          std::vector<std::array<std::size_t, 2>> some;  // points, and the middles of the lines from them
          std::size_t first = 0;
          for (const Contour& c : t.cut(own)) {
            const std::size_t n = c.points.size() - (c.closed ? 1 : 0), each = n / kSamples + 1;
            for (std::size_t i = 0; i < n; i += each) {
              some.push_back({first + i, first + i});
              if (i + 1 < n || c.closed) some.push_back({first + i, first + (i + 1) % n});
            }
            first += n;
          }
          for (std::size_t k = 0; k < n; ++k) {
            auto s = t.same_outline(own, k) ? std::optional(t.own_points(own)) : t.as(own, k);
            if (!s) return false;
            all[k].clear();
            for (const auto& [i, j] : some) all[k].push_back(scaled(on(t.place[k], {((*s)[i][0] + (*s)[j][0]) / 2, ((*s)[i][1] + (*s)[j][1]) / 2})));
          }
        }
        for (std::size_t i = 0; i < all[own].size(); ++i) {
          const V a = told(all, i, from), b = told(all, i, (from + to) / 2), c = told(all, i, to);
          for (std::size_t k = p * each; k < (p + 1) * each; ++k) {
            const double s = (double(k) + .5 - from) / double(each), u = (2 * s - 1) * (s - 1), v = 4 * s * (1 - s), w = s * (2 * s - 1);
            const V at{u * a[0] + v * b[0] + w * c[0], u * a[1] + v * b[1] + w * c[1]};
            if (points ? std::fabs(at[0]) > 1.1 * px_ * double(frame_[0]) || std::fabs(at[1]) > 1.1 * px_ * double(frame_[1]) : !seen(at)) continue;
            if (apart(at, all[k][i]) > kStray) return false;
          }
        }
      }
      for (std::size_t c = 0; c < 5; ++c)
        if (!held(count, [&](std::size_t k) { return double(c < 4 ? t.at[k]->color[c] : t.at[k]->opacity * t.at[k]->brightness); })) return false;
    }
    for (std::size_t g = 0; g < steps_[0]->groups.size(); ++g)
      if (!held(count, [&](std::size_t k) { return double(steps_[k]->groups[g].opacity); })) return false;
    return true;
  }
  /// Whether a colour or an opacity is as good as held in each part: who draws one takes it as in the part's middle.
  template <class F>
  bool held(std::size_t count, const F& of) const {
    const std::size_t each = steps_.size() / count;
    for (std::size_t p = 0; p < steps_.size() && each > 1; p += each) {
      double least = HUGE_VAL, most = -HUGE_VAL, mean = 0;
      for (std::size_t k = p; k < p + each; ++k) least = std::min(least, of(k)), most = std::max(most, of(k)), mean += of(k) / double(each);
      // Where no edge goes by, a pixel shows the mean, and the middle has to be that. An edge that goes by in the wrong half of the
      // change is off by a quarter of it: 2 codes of white on black.
      if (std::fabs((of(p + each / 2 - 1) + of(p + each / 2)) / 2 - mean) > 1. / 512 || most - least > 1. / 32) return false;
    }
    return true;
  }

  OverlayHeader header_at(double time, std::size_t own) const {
    const std::size_t n = steps_.size();
    std::size_t lo = own, hi = own;
    while (lo > 0 && steps_[lo - 1]->header) --lo;
    while (hi + 1 < n && steps_[hi + 1]->header) ++hi;
    const std::size_t m = std::min<std::size_t>(hi - lo + 1, 4);
    const std::size_t first = std::size_t(std::clamp<std::ptrdiff_t>(std::ptrdiff_t(std::floor(time - .5)) - std::ptrdiff_t(m / 2) + 1, std::ptrdiff_t(lo), std::ptrdiff_t(hi + 1 - m)));
    const auto w = weights(first, m, time);
    OverlayHeader out{{}, 0};
    for (std::size_t j = 0; j < m; ++j) {
      for (std::size_t c = 0; c < 6; ++c) out.transform[c] += w[j] * steps_[first + j]->header->transform[c];
      out.stroke_scale += w[j] * steps_[first + j]->header->stroke_scale;
    }
    // What doesn't change is to the bit what it is, or all that it holds would seem to move.
    const auto held = [&](auto&& f) { return std::all_of(steps_.begin() + std::ptrdiff_t(first), steps_.begin() + std::ptrdiff_t(first + m), [&](const Step& s) { return f(*s->header) == f(*steps_[own]->header); }); };
    for (std::size_t c = 0; c < 6; ++c)
      if (held([c](const OverlayHeader& h) { return h.transform[c]; })) out.transform[c] = steps_[own]->header->transform[c];
    if (held([](const OverlayHeader& h) { return h.stroke_scale; })) out.stroke_scale = steps_[own]->header->stroke_scale;
    out.stroke_scale = std::max(out.stroke_scale, steps_[own]->header->stroke_scale / 4);
    return out;
  }

  /// The draw at a time; `made` holds one that is new.
  const Draw2* draw_at(Track& t, std::size_t own, double time, std::vector<std::unique_ptr<Draw2>>& made) {
    const Draw2* is = t.at[own];
    const auto [first, n] = around(t, own, time);
    if (n == 1) return is;
    std::array<const Draw2*, 4> of{};
    bool same_all = true, same_lines = true, pairs = true;
    // Not by the curve's own steps alone: a part's poses are cut alike.
    std::size_t lo = own, hi = own;
    while (lo > 0 && t.at[lo - 1] && t.goes[lo - 1]) --lo;
    while (hi + 1 < t.at.size() && t.at[hi + 1] && t.goes[hi]) ++hi;
    for (std::size_t k = lo; k <= hi; ++k) same_lines = same_lines && t.same_outline(own, k), pairs = pairs && (t.same_outline(own, k) || t.paired(own, k));
    for (std::size_t j = 0; j < n; ++j) of[j] = t.at[first + j], same_all = same_all && of[j] == is;
    if (same_all && same_lines) return is;
    const auto w = weights(first, n, time);
    bool changes = !same_lines;
    const auto sum = [&](auto&& f) {  // to the bit what it is all the while
      double s = 0;
      bool one = true;
      for (std::size_t j = 0; j < n; ++j) s += w[j] * double(f(*of[j])), one = one && f(*of[j]) == f(*is);
      changes = changes || !one;
      return one ? double(f(*is)) : s;
    };
    const auto shown = [&](auto&& f) {  // of a width or an opacity, which wouldn't be there at 0
      double least = HUGE_VAL;
      for (std::size_t j = 0; j < n; ++j) least = std::min(least, double(f(*of[j])));
      return std::max(sum(f), least / 4);
    };
    Draw2 d = *is;
    if (!same_lines) {
      std::vector<std::vector<V>> points(n);
      bool as_it_is = pairs && pairs_hold(t, lo, hi);
      std::vector<std::uint8_t> verbs;
      std::vector<float> widths;
      if (as_it_is) {
        const Path32& own_path = *is->geometry.path;
        verbs.assign(own_path.verbs.begin(), own_path.verbs.end());
        for (std::size_t j = 0; j < n; ++j)
          for (const Vec2& p : of[j]->geometry.path->points) points[j].push_back(wide(p));
        for (std::size_t k = 0; k < own_path.widths.size(); ++k) widths.push_back(float(std::max(sum([&](const Draw2& x) { return x.geometry.path->widths[k]; }), 0.)));
      } else {
        verbs = t.verbs(own);
        for (std::size_t j = 0; j < n; ++j) {
          auto p = first + j == own || t.same_outline(own, first + j) ? std::optional(t.own_points(own)) : t.as(own, first + j);
          if (!p) return is;
          points[j] = std::move(*p);
        }
      }
      std::vector<Vec2> at(points[0].size());
      for (std::size_t k = 0; k < at.size(); ++k)
        for (std::size_t c = 0; c < 2; ++c) {
          double s = 0;
          for (std::size_t j = 0; j < n; ++j) s += w[j] * points[j][k][c];
          at[k][c] = float(s);
        }
      d.geometry = GeometryRef::generated(make_path32(verbs, at, widths));
    }
    for (std::size_t c = 0; c < 6; ++c) {
      d.transform[c] = float(sum([&](const Draw2& x) { return x.transform[c]; }));
      d.placement[c] = sum([&](const Draw2& x) { return x.placement[c]; });
      if (d.scene_map) (*d.scene_map)[c] = float(sum([&](const Draw2& x) { return (*x.scene_map)[c]; }));
    }
    if (d.stroke) d.stroke->width = float(shown([](const Draw2& x) { return x.stroke->width; }));
    d.width_in_view = shown([](const Draw2& x) { return x.width_in_view; });
    for (std::size_t c = 0; c < 3; ++c) d.color[c] = float(std::clamp(sum([&](const Draw2& x) { return x.color[c]; }), 0., 1.));
    d.color[3] = float(std::clamp(shown([](const Draw2& x) { return x.color[3]; }), 0., 1.));
    d.opacity = float(std::clamp(shown([](const Draw2& x) { return x.opacity; }), 0., 1.));
    d.brightness = float(std::max(sum([](const Draw2& x) { return x.brightness; }), 0.));
    if (std::all_of(of.begin(), of.begin() + std::ptrdiff_t(n), [](const Draw2* x) { return x->brightness <= 1; })) d.brightness = std::min(d.brightness, 1.f);
    if (d.gradient) {
      auto g = std::make_shared<Gradient>(*d.gradient);
      for (std::size_t c = 0; c < 6; ++c) g->place[c] = sum([&](const Draw2& x) { return x.gradient->place[c]; });
      for (std::size_t c = 0; c < 2; ++c) g->from[c] = sum([&](const Draw2& x) { return x.gradient->from[c]; }), g->to[c] = sum([&](const Draw2& x) { return x.gradient->to[c]; });
      g->from_radius = std::max(sum([](const Draw2& x) { return x.gradient->from_radius; }), 0.), g->to_radius = std::max(sum([](const Draw2& x) { return x.gradient->to_radius; }), 0.);
      d.gradient = std::move(g);
    }
    if (d.picture && std::all_of(of.begin(), of.begin() + std::ptrdiff_t(n), [&](const Draw2* x) {
          return x->picture->image == is->picture->image && !x->picture->soft == !is->picture->soft && (!is->picture->soft || x->picture->soft->hash == is->picture->soft->hash);
        })) {
      auto p = std::make_shared<PictureUse>(*d.picture);
      for (std::size_t c = 0; c < 6; ++c) p->place[c] = sum([&](const Draw2& x) { return x.picture->place[c]; });
      d.picture = std::move(p);
    }
    if (!changes) return is;
    return made.emplace_back(std::make_unique<Draw2>(std::move(d))).get();
  }
  /// Whether the outlines of these steps are each other's point by point, and not only by their verbs.
  bool pairs_hold(Track& t, std::size_t lo, std::size_t hi) {
    for (std::size_t k = lo + 1; k < hi; ++k) {
      const auto a = sampled(t, k, k - 1), b = sampled(t, k, k + 1), own = sampled(t, k, k);
      if (!a || !b || !own) return false;
      for (std::size_t i = 0; i < own->size(); ++i) {
        const V is{((*a)[i][0] + (*b)[i][0]) / 2, ((*a)[i][1] + (*b)[i][1]) / 2};
        if (apart(is, (*own)[i]) > std::max(kLeast, kShare * apart((*a)[i], (*b)[i]))) return false;
      }
    }
    return true;
  }

  Step pose(std::size_t own, double time) {
    const Step& is = steps_[own];
    if (time == double(own) + .5 && uncut(own)) return is;
    std::optional<OverlayHeader> header;
    if (is->header) header = header_at(time, own);
    std::vector<std::unique_ptr<Draw2>> made;
    std::vector<const Draw2*> order;
    for (const std::size_t k : of_[own]) order.push_back(draw_at(tracks_[k], own, time, made));
    Step out;
    if (made.empty()) {
      out = with_header(is, header);
    } else {
      auto held = std::make_shared<std::vector<std::unique_ptr<Draw2>>>(std::move(made));
      std::vector<std::shared_ptr<const void>> blocks(steps_.begin(), steps_.end());
      blocks.push_back(std::move(held));
      out = make_overlay_step(std::move(order), std::move(blocks), header);
      if (is->base) out = with_base(std::move(out), *is->base);
      if (is->over_scene) out = with_over_scene(std::move(out));
      if (is->above) out = with_above(std::move(out));
    }
    if (!is->groups.empty()) {
      std::vector<DrawGroup> groups = is->groups;
      if (alike_) {
        const std::size_t n = std::min<std::size_t>(steps_.size(), 4);
        const std::size_t first = std::size_t(std::clamp<std::ptrdiff_t>(std::ptrdiff_t(std::floor(time - .5)) - std::ptrdiff_t(n / 2) + 1, 0, std::ptrdiff_t(steps_.size() - n)));
        const auto w = weights(first, n, time);
        for (std::size_t g = 0; g < groups.size(); ++g) {
          double s = 0, least = 1;
          for (std::size_t j = 0; j < n; ++j) s += w[j] * double(steps_[first + j]->groups[g].opacity), least = std::min(least, double(steps_[first + j]->groups[g].opacity));
          const bool held = std::all_of(steps_.begin() + std::ptrdiff_t(first), steps_.begin() + std::ptrdiff_t(first + n), [&](const Step& o) { return o->groups[g].opacity == groups[g].opacity; });
          if (!held) groups[g].opacity = float(std::clamp(s, least / 4, 1.));
        }
      }
      if (groups != is->groups || out->groups.empty()) out = with_groups(std::move(out), std::move(groups));
    }
    return out;
  }
  /// Whether every draw's outline in this step's poses is the step's own.
  bool uncut(std::size_t own) {
    return std::ranges::all_of(of_[own], [&](std::size_t k) {
      Track& t = tracks_[k];
      std::size_t lo = own, hi = own;
      bool same_lines = true, pairs = true;
      while (lo > 0 && t.at[lo - 1] && t.goes[lo - 1]) --lo;
      while (hi + 1 < t.at.size() && t.at[hi + 1] && t.goes[hi]) ++hi;
      for (std::size_t j = lo; j <= hi; ++j) same_lines = same_lines && t.same_outline(own, j), pairs = pairs && (t.same_outline(own, j) || t.paired(own, j));
      return same_lines || (pairs && pairs_hold(t, lo, hi));
    });
  }

  std::vector<Step> steps_;
  double px_;
  Vec2 frame_;
  const PathExtent& extent_;
  std::vector<Track> tracks_;
  std::vector<std::vector<std::size_t>> of_;  // by step, its draws' tracks
  bool alike_ = false;                        // all steps have the same draws, in one order and in the same groups
};
}  // namespace

std::vector<OverlayPart> overlay_parts(std::span<const Step> steps, double pixels_per_unit, const Vec2& frame, const PathExtent& extent) {
  if (steps.size() < 2 || std::ranges::all_of(steps, [&](const Step& s) { return s->hash == steps[0]->hash; })) return {};
  return Motion(steps, pixels_per_unit, frame, extent).parts();
}

std::optional<std::array<Path32, 3>> cut_alike(const std::array<Path32, 3>& outlines, const Vec2& picture, bool stroked) {
  const double x = .125 * double(picture[0]), y = .125 * double(picture[1]);
  const Box box{-x, -y, double(picture[0]) + x, double(picture[1]) + y};
  std::array<std::vector<Contour>, 3> cut;
  for (std::size_t k = 0; k < 3; ++k) cut[k] = contours_of(outlines[k], 1. / 32, box, stroked);
  const auto here = [](const V& v) { return v; };
  const auto as = [&](const std::vector<Contour>& other) {
    // Poses of one part have their contours in one order.
    std::vector<std::size_t> is(cut[1].size());
    bool alike = other.size() == is.size();
    for (std::size_t i = 0; i < is.size(); ++i) is[i] = i, alike = alike && other[i].closed == cut[1][i].closed;
    return as_cut(cut[1], other, alike ? is : matched(cut[1], other, here, here));
  };
  std::array<Path32, 3> out;
  // Every contour's last line is there by itself: who packs an outline leaves out one that closes what ends where it began, and at one
  // of the three times it may.
  std::vector<std::uint8_t> verbs;
  for (const Contour& c : cut[1]) {
    verbs.push_back(std::uint8_t(schema::PathVerb::MoveTo));
    verbs.insert(verbs.end(), c.points.size() - 1, std::uint8_t(schema::PathVerb::LineTo));
    if (c.closed) verbs.push_back(std::uint8_t(schema::PathVerb::Close));
  }
  for (std::size_t k = 0; k < 3; ++k) {
    const auto points = k == 1 ? std::optional(points_of(cut[1])) : as(cut[k]);
    if (!points) return std::nullopt;
    out[k].verbs.assign(verbs.begin(), verbs.end());
    out[k].points.reserve(points->size() + cut[1].size());
    std::size_t first = 0;
    for (const Contour& c : cut[1]) {
      for (std::size_t i = 0; i < c.points.size(); ++i) {
        const V& v = (*points)[first + (i + 1 == c.points.size() && c.closed ? 0 : i)];
        out[k].points.push_back({float(v[0]), float(v[1])});
      }
      first += c.points.size() - (c.closed ? 1 : 0);
    }
  }
  return out;
}

}  // namespace palladion::scene
