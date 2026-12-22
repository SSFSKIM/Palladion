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

constexpr double kMoving = 1e-3;   // units a frame
constexpr double kElsewhere = 8;   // of its size: too far for the eye to take for the same thing

struct Spot {
  Box box;
  bool on = false;
  double x() const { return (box.x0 + box.x1) / 2; }
  double y() const { return (box.y0 + box.y1) / 2; }
};
using Spots = std::vector<Spot>;  // by node, then the view: where the camera's group puts the frame

double far(const Spot& a, const Spot& b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }

bool same_size(const Spot& a, const Spot& b) {
  const double slack = 0.02 * std::max(a.box.width(), a.box.height());
  return std::abs(a.box.width() - b.box.width()) <= slack && std::abs(a.box.height() - b.box.height()) <= slack;
}

// Of four frames in a row, whether the step from the second to the third is a jump. The first and
// the last count where the element is there.
bool jumped(const Spot& p, const Spot& a, const Spot& b, const Spot& q) {
  const double step = far(a, b), before = p.on ? far(p, a) : 0, after = q.on ? far(b, q) : 0;
  if (before > step / 4) return false;
  if (after > step / 4) return far(a, q) <= step / 4;  // there for one frame and back
  // Under way on both sides and many times its size apart, it is read as one gone and another come:
  // a particle that wraps round its box, a slot used again.
  return !((!p.on || before > kMoving) && (!q.on || after > kMoving) && step > kElsewhere * std::max(b.box.width(), b.box.height()));
}

}  // namespace

std::vector<Jump> jumps(const Elements& e, const S::Composition& c, const eval::SceneEvaluator& evaluator, const Box& frame) {
  const std::uint32_t n = e.nodes.size(), view = c.view_group();
  const eval::FrameGrid& grid = evaluator.grid();
  const std::int64_t frames = evaluator.duration();
  auto look = [&](std::int64_t at) {
    Spots out(n + 1);
    if (at < 0 || at >= frames) return out;
    const eval::EvaluatedScene s = evaluator.evaluate(grid.frame_start(at));
    for (std::uint32_t i = 0; i < n; ++i) {
      const eval::EvaluatedNode& x = s.nodes[i];
      // A trail's box is all its history's.
      if (!flat(x) || x.geometry.kind == eval::NodeGeometry::Kind::Trail || !x.visible || x.bounds.empty()) continue;
      if (x.opacity * std::max(x[P::FillOpacity][0], half_stroke(x) > 0 ? x[P::StrokeOpacity][0] : 0.0) < 0.5) continue;
      const Box b{x.bounds.min[0], x.bounds.min[1], x.bounds.max[0], x.bounds.max[1]};
      out[i] = {b, std::isfinite(b.x0 + b.x1 + b.y0 + b.y1) && b.x1 >= frame.x0 && b.x0 <= frame.x1 && b.y1 >= frame.y0 && b.y0 <= frame.y1};
    }
    if (view < n) {
      const eval::Mat4& m = s.nodes[view].world;
      for (const auto& [x, y] : {std::pair{frame.x0, frame.y0}, std::pair{frame.x1, frame.y0}, std::pair{frame.x0, frame.y1}, std::pair{frame.x1, frame.y1}})
        out[n].box.add(m[0] * x + m[4] * y + m[12], m[1] * x + m[5] * y + m[13]);
      out[n].on = true;
    }
    return out;
  };
  std::vector<Jump> out;
  std::mutex mutex;
  // Into the frame `at`, whose spots are `b`.
  auto look_at = [&](std::int64_t at, const Spots& p, const Spots& a, const Spots& b, const Spots& q) {
    std::map<std::pair<std::int64_t, std::int64_t>, std::pair<double, std::set<std::uint32_t>>> together;  // by where it went
    for (std::uint32_t i = 0; i < n; ++i)
      if (a[i].on && b[i].on && far(a[i], b[i]) >= kJump && same_size(a[i], b[i]) && jumped(p[i], a[i], b[i], q[i])) {
        auto& [step, nodes] = together[{std::llround((b[i].x() - a[i].x()) * 20), std::llround((b[i].y() - a[i].y()) * 20)}];
        step = std::max(step, far(a[i], b[i]));
        nodes.insert(e.text[i] >= 0 ? std::uint32_t(e.text[i]) : i);
      }
    if (together.empty()) return;
    if (a[n].on && far(a[n], b[n]) + std::abs(a[n].box.width() - b[n].box.width()) > kJump / 4 && jumped(p[n], a[n], b[n], q[n])) return;
    // A number that gains or loses a digit makes room for it.
    std::set<std::uint32_t> made_room;
    for (std::uint32_t i = 0; i < n; ++i)
      if (e.text[i] >= 0 && a[i].on != b[i].on) made_room.insert(std::uint32_t(e.text[i]));
    const std::lock_guard lock(mutex);
    for (auto& [where, what] : together) {
      std::erase_if(what.second, [&](std::uint32_t i) { return made_room.contains(i); });
      if (!what.second.empty()) out.push_back({at, {what.second.begin(), what.second.end()}, what.first});
    }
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
  });
  std::sort(out.begin(), out.end(), [](const Jump& a, const Jump& b) { return std::tie(a.at, a.nodes) < std::tie(b.at, b.nodes); });
  return out;
}

}  // namespace palladion::daemon::lint
