#include "frame.h"

#include <atomic>
#include <chrono>
#include <limits>
#include <mutex>
#include <thread>

namespace palladion::reference::scene {
namespace {

struct Sums {
  Vec display, light;
  double scene = 0;
  void add(const Stage::Seen& s) { display += s.display, light += s.light, scene += s.scene; }
  void add(const Sums& s) { display += s.display, light += s.light, scene += s.scene; }
};

/// The code, not rounded, of a pixel whose points sum to `s`: O + W TM(S / W) of their means.
Vec coded(const Sums& s, double points, const Look& look) {
  Vec c = s.display / points;
  if (s.scene > 0) c += look(s.light / s.scene) * (s.scene / points);
  return code(c);
}

struct Value {
  Vec code, error;
};
/// The code of all batches, and its standard error by leaving each batch out in turn (the jackknife).
Value judged(const Sums (&batch)[kBatches], double points, const Look& look) {
  Sums all;
  for (const Sums& b : batch) all.add(b);
  Vec without[kBatches], mean;
  for (int k = 0; k < kBatches; ++k) {
    Sums rest;  // summed, not subtracted: equal batches give equal bits
    for (int j = 0; j < kBatches; ++j)
      if (j != k) rest.add(batch[j]);
    without[k] = coded(rest, points * (kBatches - 1), look);
    mean += without[k] / kBatches;
  }
  Vec squares;
  for (const Vec& w : without) squares += (w - mean) * (w - mean);
  squares = squares * (double(kBatches - 1) / kBatches);
  return {coded(all, points * kBatches, look), {std::sqrt(squares.x), std::sqrt(squares.y), std::sqrt(squares.z)}};
}

template <class F>
void rows(int height, int threads, std::atomic<std::uint64_t>& rays, F&& row) {
  std::atomic<int> next = 0;
  std::vector<std::jthread> pool;
  for (int i = 0; i < std::max(1, threads); ++i)
    pool.emplace_back([&] {
      const std::uint64_t before = Stage::rays();
      for (int y; (y = next++) < height;) row(y);
      rays += Stage::rays() - before;
    });
}

}  // namespace

Picture draw(const Stage& stage, const Look& look, const Ask& ask) {
  const auto start = std::chrono::steady_clock::now();
  const int w = ask.width, h = ask.height;
  const auto at = [&](int x, int y) { return std::size_t(y) * std::size_t(w) + std::size_t(x); };
  const double aspect = double(w) / h;
  const auto wanted = [&](int x, int y) { return ask.only.empty() || ask.only[at(x, y)]; };
  const auto near_wanted = [&](int x, int y) {
    for (int j = std::max(0, y - 1); j <= std::min(h - 1, y + 1); ++j)
      for (int i = std::max(0, x - 1); i <= std::min(w - 1, x + 1); ++i)
        if (wanted(i, j)) return true;
    return false;
  };
  const auto add = [&](Sums (&batch)[kBatches], int round, int x, int y, std::uint32_t from, std::uint32_t to) {
    const std::uint64_t pixel = mix(mix(ask.seed * 2 + std::uint64_t(round)) ^ at(x, y));
    for (std::uint32_t b = 0; b < std::uint32_t(kBatches); ++b)
      for (std::uint32_t i = from; i < to; ++i) {
        const Point point(mix(pixel + b), i);
        const Pair p = point.pair(0);
        batch[b].add(stage.see((x + p.a) / w, (y + p.b) / h, aspect, point));
      }
  };

  Picture out{.width = w, .height = h};
  const std::size_t pixels = std::size_t(w) * std::size_t(h);
  out.value.assign(pixels * 3, std::numeric_limits<float>::quiet_NaN());
  out.error.assign(pixels * 3, std::numeric_limits<float>::quiet_NaN());
  out.samples.assign(pixels, 0);
  std::atomic<std::uint64_t> rays = 0;

  // First how many points each pixel needs, by points that are thrown away: a number chosen by the points that are kept
  // would favour those that happen to agree. It aims lower than asked, since the kept points' error differs a little.
  std::vector<std::uint32_t> need(pixels, 0);
  rows(h, ask.threads, rays, [&](int y) {
    for (int x = 0; x < w; ++x) {
      if (!near_wanted(x, y)) continue;
      Sums batch[kBatches];
      std::uint32_t n = 0;
      for (std::uint32_t next = ask.least;; next *= 2) {
        add(batch, 0, x, y, n, next);
        n = next;
        if (n >= ask.most || largest(judged(batch, n, look).error) <= 0.7 * ask.tolerance) break;
      }
      need[at(x, y)] = n;
    }
  });
  rows(h, ask.threads, rays, [&](int y) {
    for (int x = 0; x < w; ++x) {
      if (!wanted(x, y)) continue;
      std::uint32_t n = 0;  // as many as a neighbour needs: what one pixel's points missed another's may have met
      for (int j = std::max(0, y - 1); j <= std::min(h - 1, y + 1); ++j)
        for (int i = std::max(0, x - 1); i <= std::min(w - 1, x + 1); ++i) n = std::max(n, need[at(i, j)]);
      n *= ask.times;
      Sums batch[kBatches];
      add(batch, 1, x, y, 0, n);
      const Value v = judged(batch, n, look);
      for (int k = 0; k < 3; ++k) {
        out.value[at(x, y) * 3 + std::size_t(k)] = float(v.code[k] / 255);
        out.error[at(x, y) * 3 + std::size_t(k)] = float(v.error[k]);
      }
      out.samples[at(x, y)] = n * kBatches;
    }
  });
  out.rays = rays;
  out.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  return out;
}

}  // namespace palladion::reference::scene
