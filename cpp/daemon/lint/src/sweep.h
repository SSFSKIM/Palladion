// What the lint and the settled frames share: work over many instants on a few threads, and the
// order 2D content is painted in.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <exception>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "palladion/eval/scene.h"

namespace palladion::daemon::lint {

/// The instants looked at: the frame shown at each tenth of a second, or every frame where frames
/// are no closer than that. Never a rounded number of frames apart, so a second holds ten of them
/// wherever it starts, at 25 fps too.
struct Instants {
  std::int64_t frames;           // the scene's length
  std::int64_t num = 1, den = 1;  // frames between two instants
  double seconds;                // the same in seconds

  Instants(const eval::FrameGrid& grid, std::int64_t length) : frames(length) {
    if (grid.num() > 10 * grid.den()) num = grid.num(), den = 10 * grid.den();
    seconds = double(num) / double(den) * double(grid.den()) / double(grid.num());
  }
  std::size_t count() const { return std::size_t((frames * den + num - 1) / num); }
  std::int64_t frame(std::size_t k) const { return std::int64_t(k) * num / den; }
  /// Whether some instant looks at `frame`.
  bool look_at(std::int64_t f) const { return frame(std::size_t((f * den + num - 1) / num)) == f; }
  /// How many instants in a row make `length` seconds.
  std::size_t in(double length) const { return std::max<std::size_t>(1, std::size_t(std::ceil(length / seconds - 1e-6))); }
};

/// Runs `work(k, own)` once for each k in [0, count), on at most eight threads and half the
/// machine's and one for each `share` of them, `own` made by `make()` once per thread. The first
/// exception is rethrown here.
template <class Make, class Work>
void in_parallel(std::size_t count, const Make& make, const Work& work, std::size_t share = 16) {
  const std::size_t threads =
      std::min<std::size_t>({std::max(1u, std::thread::hardware_concurrency() / 2), 8, count / share + 1});
  std::atomic<std::size_t> next{0};
  std::exception_ptr failed;
  std::mutex mutex;
  auto run = [&] {
    try {
      auto own = make();
      for (std::size_t k; (k = next.fetch_add(1)) < count;) work(k, own);
    } catch (...) {
      const std::lock_guard lock(mutex);
      if (!failed) failed = std::current_exception();
      next = count;
    }
  };
  {
    std::vector<std::jthread> pool;  // joined where it ends
    for (std::size_t t = 1; t < threads; ++t) pool.emplace_back(run);
    run();
  }
  if (failed) std::rethrow_exception(failed);
}

/// The visible nodes in paint order, the snapshot's: siblings by ZIndex, PaintRank, then node
/// order, a parent before its children.
inline std::vector<std::uint32_t> paint_order(const std::vector<std::vector<std::uint32_t>>& children,
                                              const std::vector<std::uint32_t>& roots, const eval::EvaluatedScene& s) {
  using P = schema::PropertyId;
  std::vector<std::uint32_t> order;
  order.reserve(s.nodes.size());
  auto z = [](double v) { return std::isnan(v) ? 0.0 : v; };
  auto key = [&](std::uint32_t i) {
    return std::pair{z(s.nodes[i][P::ZIndex][0]), z(s.nodes[i][P::PaintRank][0])};
  };
  auto paint = [&](auto&& self, std::vector<std::uint32_t> siblings) -> void {
    std::stable_sort(siblings.begin(), siblings.end(), [&](std::uint32_t a, std::uint32_t b) { return key(a) < key(b); });
    for (std::uint32_t i : siblings) {
      if (!s.nodes[i].visible) continue;
      order.push_back(i);
      if (!children[i].empty()) self(self, children[i]);
    }
  };
  paint(paint, roots);
  return order;
}

/// Flat content on the screen, whose bounds are frame units. A surface inherits Screen from a root
/// that states nothing, and is not.
inline bool flat(const eval::EvaluatedNode& n) {
  using K = eval::NodeGeometry::Kind;
  return n.embedding == schema::Embedding::Screen &&
         (n.geometry.kind == K::PathResource || n.geometry.kind == K::Path || n.geometry.kind == K::Trail);
}

}  // namespace palladion::daemon::lint
