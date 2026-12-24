#include "jump.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <set>
#include <tuple>
#include <utility>

#include "sweep.h"

namespace palladion::daemon::lint {

using P = S::PropertyId;

namespace {

constexpr double kStill = 0.125;  // of the step: an eased move of three frames has more on either side
constexpr double kMoving = 1e-3;   // units a frame
constexpr double kElsewhere = 8;   // of its size: too far for the eye to take for the same thing

// An element at a frame. What the camera carries is measured in the camera's group, so that a pan, a
// zoom or a cut moves nothing in it.
struct Spot {
  double x = 0, y = 0, w = 0, h = 0;
  double scale = 1;  // of that to the frame's units
  bool there = false, seen = false;  // painted; and in the frame
};
using Spots = std::vector<Spot>;  // by node

double far(const Spot& a, const Spot& b) { return std::hypot(a.x - b.x, a.y - b.y); }

bool same_size(const Spot& a, const Spot& b) {
  const double slack = 0.02 * std::max(a.w, a.h);
  return std::abs(a.w - b.w) <= slack && std::abs(a.h - b.h) <= slack;
}

// Of four frames in a row, whether the step from the second to the third is a jump. The first and
// the last count where the element is there; there in neither, it has no place to have left.
bool jumped(const Spot& p, const Spot& a, const Spot& b, const Spot& q) {
  if (!p.there && !q.there) return false;
  const double step = far(a, b), before = p.there ? far(p, a) : 0, after = q.there ? far(b, q) : 0;
  if (before > step * kStill) return false;
  if (after > step * kStill) return far(a, q) <= step * kStill;  // there for one frame and back
  // Under way on both sides and many times its size apart, it is read as one gone and another come:
  // a particle that wraps round its box, a slot used again.
  return !((!p.there || before > kMoving) && (!q.there || after > kMoving) && step > kElsewhere * std::max(b.w, b.h));
}

}  // namespace

std::vector<Jump> jumps(const Elements& e, const S::Composition& c, const eval::SceneEvaluator& evaluator, const Box& frame,
                        const EveryFrame& also) {
  const std::uint32_t n = e.nodes.size(), view = c.view_group();
  const eval::FrameGrid& grid = evaluator.grid();
  const std::int64_t frames = evaluator.duration();
  const double least = least_jump(frame);
  std::vector<char> carried(n);  // by the camera
  for (std::uint32_t i = 0; i < n; ++i)  // parents come first
    carried[i] = i == view || (e.nodes[i]->parent() >= 0 && carried[std::size_t(e.nodes[i]->parent())]);
  auto look = [&](std::int64_t at) {
    Spots out(n);
    if (at < 0 || at >= frames) return out;
    const eval::EvaluatedScene s = seen_at(evaluator, c, grid.frame_start(at));
    if (also) also(at, s);
    // The camera's group in the plane, and its inverse.
    double xx = 1, xy = 0, yx = 0, yy = 1, x0 = 0, y0 = 0;
    if (view < n) {
      const eval::Mat4& m = s.nodes[view].world;
      xx = m[0], xy = m[4], yx = m[1], yy = m[5], x0 = m[12], y0 = m[13];
    }
    const double det = xx * yy - xy * yx, scale = std::sqrt(std::abs(det));
    for (std::uint32_t i = 0; i < n; ++i) {
      const eval::EvaluatedNode& x = s.nodes[i];
      // A trail's box is all its history's.
      if (!flat(x) || x.geometry.kind == eval::NodeGeometry::Kind::Trail || !x.visible || x.bounds.empty()) continue;
      if (x.opacity * std::max(x[P::FillOpacity][0], half_stroke(x) > 0 ? x[P::StrokeOpacity][0] : 0.0) < 0.5) continue;
      const Box b{x.bounds.min[0], x.bounds.min[1], x.bounds.max[0], x.bounds.max[1]};
      if (!std::isfinite(b.x0 + b.x1 + b.y0 + b.y1)) continue;
      const bool seen = b.x1 >= frame.x0 && b.x0 <= frame.x1 && b.y1 >= frame.y0 && b.y0 <= frame.y1;
      const double cx = (b.x0 + b.x1) / 2, cy = (b.y0 + b.y1) / 2;
      if (!carried[i]) out[i] = {cx, cy, b.width(), b.height(), 1, true, seen};
      else if (scale > 0)
        out[i] = {(yy * (cx - x0) - xy * (cy - y0)) / det, (xx * (cy - y0) - yx * (cx - x0)) / det, b.width() / scale, b.height() / scale, scale, true, seen};
    }
    return out;
  };
  std::vector<Jump> out;
  std::mutex mutex;
  // Into the frame `at`, whose spots are `b`.
  auto look_at = [&](std::int64_t at, const Spots& p, const Spots& a, const Spots& b, const Spots& q) {
    std::vector<std::uint32_t> moved;
    for (std::uint32_t i = 0; i < n; ++i)
      if (a[i].seen && b[i].seen && far(a[i], b[i]) * b[i].scale >= least && same_size(a[i], b[i]) && jumped(p[i], a[i], b[i], q[i]))
        moved.push_back(i);
    if (moved.empty()) return;
    // A number that gains or loses a digit makes room for it, and what stands in its row moves up by as much.
    std::set<std::uint32_t> made_room;
    for (std::uint32_t i = 0; i < n; ++i)
      if (e.text[i] >= 0 && a[i].there != b[i].there) made_room.insert(std::uint32_t(e.text[i]));
    struct Number {
      Box was, is;
      bool carried;
    };
    std::vector<Number> numbers;
    for (const std::uint32_t text : made_room) {
      if (!e.live(text) && !one_of(e.type_of(std::int32_t(text)), {"DecimalNumber", "Integer", "Variable"})) continue;
      Number x{{}, {}, carried[text] != 0};
      for (std::uint32_t i = 0; i < n; ++i) {
        if (e.text[i] != std::int32_t(text)) continue;
        for (const auto& [spot, box] : {std::pair{&a[i], &x.was}, std::pair{&b[i], &x.is}})
          if (spot->there) box->add({spot->x - spot->w / 2, spot->y - spot->h / 2, spot->x + spot->w / 2, spot->y + spot->h / 2});
      }
      if (!x.was.empty() && !x.is.empty()) numbers.push_back(x);
    }
    auto moved_up = [&](std::uint32_t i) {
      return std::any_of(numbers.begin(), numbers.end(), [&](const Number& x) {
        return x.carried == (carried[i] != 0) && std::abs(b[i].y - a[i].y) < 0.1 * x.was.height() &&
               a[i].y + a[i].h / 2 > x.was.y0 && a[i].y - a[i].h / 2 < x.was.y1 &&
               std::abs(b[i].x - a[i].x) <= 1.5 * std::abs(x.was.width() - x.is.width());
      });
    };
    std::map<std::pair<std::int64_t, std::int64_t>, std::pair<double, std::set<std::uint32_t>>> together;  // by where it went
    for (const std::uint32_t i : moved) {
      const std::uint32_t thing = e.text[i] >= 0 ? std::uint32_t(e.text[i]) : i;
      if (made_room.contains(thing) || moved_up(i)) continue;
      auto& [step, nodes] = together[{std::llround((b[i].x - a[i].x) * b[i].scale * 20), std::llround((b[i].y - a[i].y) * b[i].scale * 20)}];
      step = std::max(step, far(a[i], b[i]) * b[i].scale);
      nodes.insert(thing);
    }
    const std::lock_guard lock(mutex);
    for (const auto& [where, what] : together) out.push_back({at, {what.second.begin(), what.second.end()}, what.first});
  };
  // Every frame: a flash of one is what nobody finds by eye.
  constexpr std::int64_t kBlock = 64;
  in_parallel(std::size_t((frames + kBlock - 1) / kBlock), [] { return 0; }, [&](std::size_t block, int) {
    const std::int64_t first = std::int64_t(block) * kBlock, end = std::min(frames, first + kBlock);
    Spots p = look(first - 2), a = look(first - 1), b = look(first);
    for (std::int64_t at = first; at < end; ++at) {
      Spots q = look(at + 1);
      look_at(at, p, a, b, q);
      p = std::move(a), a = std::move(b), b = std::move(q);
    }
  }, 1);
  std::sort(out.begin(), out.end(), [](const Jump& a, const Jump& b) { return std::tie(a.at, a.nodes) < std::tie(b.at, b.nodes); });
  return out;
}

}  // namespace palladion::daemon::lint
