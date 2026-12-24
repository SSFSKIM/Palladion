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
  void add(const Stage::Seen& s, double weight = 1) { display += s.display * weight, light += s.light * weight, scene += s.scene * weight; }
  void add(const Sums& s) { display += s.display, light += s.light, scene += s.scene; }
};

/// What a pixel's points sum to: as they are, and weighted by what the overlay leaves open at each.
struct Tally {
  Sums all, open;
  double openness = 0;
  void add(const Stage::Seen& s) { all.add(s); }
  void add(const Stage::Seen& s, double b) { all.add(s), open.add(s, 1 - b), openness += 1 - b; }
  void add(const Tally& t) { all.add(t.all), open.add(t.open), openness += t.openness; }
};

/// O + W TM(S / W) of the means.
Vec backdrop(const Sums& s, double points, const Look& look) {
  Vec c = s.display / points;
  if (s.scene > 0) c += look(s.light / s.scene) * (s.scene / points);
  return c;
}

/// The code, not rounded, of a pixel under `paint`: laid in encoded values over the light that it leaves open (root I4).
Vec coded(const Tally& t, double points, const Look& look, const Over::Paint& paint) {
  const bool none = paint.alpha == 0 && paint.color == Vec{};
  const Vec under = paint.alpha >= 1 ? Vec{} : !none && t.openness > 0 ? backdrop(t.open, t.openness, look) : backdrop(t.all, points, look);
  if (none) return code(under);
  const auto laid = [&](double o, double b) { return 255 * std::clamp(o + (paint.alpha >= 1 ? 0 : (1 - paint.alpha) * encode(b)), 0.0, 1.0); };
  return {laid(paint.color.x, under.x), laid(paint.color.y, under.y), laid(paint.color.z, under.z)};
}

struct Value {
  Vec code, error;
};
/// The code of all batches, and its standard error by leaving each batch out in turn (the jackknife).
Value judged(const Tally (&batch)[kBatches], double points, const Look& look, const Over::Paint& paint) {
  Tally all;
  for (const Tally& b : batch) all.add(b);
  Vec without[kBatches], mean;
  for (int k = 0; k < kBatches; ++k) {
    Tally rest;  // summed, not subtracted: equal batches give equal bits
    for (int j = 0; j < kBatches; ++j)
      if (j != k) rest.add(batch[j]);
    without[k] = coded(rest, points * (kBatches - 1), look, paint);
    mean += without[k] / kBatches;
  }
  Vec squares;
  for (const Vec& w : without) squares += (w - mean) * (w - mean);
  squares = squares * (double(kBatches - 1) / kBatches);
  return {coded(all, points * kBatches, look, paint), {std::sqrt(squares.x), std::sqrt(squares.y), std::sqrt(squares.z)}};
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

namespace {
Picture draw_all(std::span<const Stage* const> instants, const Look& look, const Ask& ask) {
  const auto start = std::chrono::steady_clock::now();
  const int w = ask.width, h = ask.height;
  const Stage& stage = *instants[0];
  const auto instant = [&](const Point& p) -> const Stage& {
    return instants.size() == 1 ? stage : *instants[std::min(instants.size() - 1, std::size_t(p.pair(1).a * double(instants.size())))];
  };
  const auto at = [&](int x, int y) { return std::size_t(y) * std::size_t(w) + std::size_t(x); };
  const double aspect = double(w) / h;
  const auto wanted = [&](int x, int y) { return ask.only.empty() || ask.only[at(x, y)]; };
  const auto near_wanted = [&](int x, int y) {
    for (int j = std::max(0, y - 1); j <= std::min(h - 1, y + 1); ++j)
      for (int i = std::max(0, x - 1); i <= std::min(w - 1, x + 1); ++i)
        if (wanted(i, j)) return true;
    return false;
  };
  const auto add = [&](Tally (&batch)[kBatches], int round, int x, int y, std::uint32_t from, std::uint32_t to, const Stage::Search& search) {
    const std::uint64_t pixel = mix(mix(ask.seed * 4 + std::uint64_t(round)) ^ at(x, y));
    for (std::uint32_t b = 0; b < std::uint32_t(kBatches); ++b)
      for (std::uint32_t i = from; i < to; ++i) {
        const Point point(mix(pixel + b), i);
        const Pair p = point.pair(0);
        const Stage::Seen seen = instant(point).see((x + p.a) / w, (y + p.b) / h, aspect, point, search);
        if (ask.over) batch[b].add(seen, ask.over->alpha(x + p.a, y + p.b));
        else batch[b].add(seen);
      }
  };

  const auto paint_at = [&](int x, int y) { return ask.over ? ask.over->mean(x, y) : Over::Paint{}; };

  Picture out{.width = w, .height = h};
  const std::size_t pixels = std::size_t(w) * std::size_t(h);
  out.value.assign(pixels * 3, std::numeric_limits<float>::quiet_NaN());
  out.error.assign(pixels * 3, std::numeric_limits<float>::quiet_NaN());
  out.samples.assign(pixels, 0);
  out.radiance = out.radiance_error = out.value;
  std::atomic<std::uint64_t> rays = 0;
  const double exposure = stage.world().camera.exposure();

  // Before the points that are kept, two rounds that are thrown away. The first finds where the light from all round
  // comes from, which in a room is a window's worth of directions. The second finds how many points each pixel needs: a
  // number chosen by the points that are kept would favour those that happen to agree. It aims lower than asked, since
  // the kept points' error differs a little.
  const auto around = [&](int x, int y, auto&& f) {
    for (int j = std::max(0, y - 1); j <= std::min(h - 1, y + 1); ++j)
      for (int i = std::max(0, x - 1); i <= std::min(w - 1, x + 1); ++i) f(at(i, j));
  };
  std::vector<Bend> found(pixels);
  rows(h, ask.threads, rays, [&](int y) {
    for (int x = 0; x < w; ++x) {
      if (!near_wanted(x, y)) continue;
      Tally batch[kBatches];
      add(batch, 0, x, y, 0, ask.least, {.learnt = &found[at(x, y)]});
    }
  });
  const auto bend_of = [&](int x, int y) {
    Bend b;
    around(x, y, [&](std::size_t k) { b.add(found[k]); });
    b.make();
    return b;
  };
  // How many directions to look in from each point: as many more as they, and not the place in the pixel or the lamps,
  // are what makes the points differ, against what each costs in rays.
  const double rays_else = 1 + 1.5 * double(stage.world().lamps.size()), rays_way = 2;
  const auto ways_of = [&](int x, int y, const Bend& bend) -> std::uint32_t {
    double parted = 0, all = 0, mean = 0;
    std::uint32_t n = 0;
    const std::uint64_t pixel = mix(mix(ask.seed * 4 + 1) ^ at(x, y));
    for (std::uint32_t i = 0; i < ask.least * 4; ++i, ++n) {
      const Point point(pixel, i);
      const Pair p = point.pair(0);
      const double l = luminance(instant(point).see((x + p.a) / w, (y + p.b) / h, aspect, point, {.ways = 2, .bend = &bend, .parted = &parted}).light);
      all += l * l, mean += l;
    }
    parted /= n, mean /= n, all = std::max(0.0, all / n - mean * mean);  // `parted`: the variance of the two ways' mean
    const double rest = std::max(all - parted, 0.02 * all);
    if (!(parted > 0)) return 1;
    const double best = std::sqrt(2 * parted / rest * rays_else / rays_way);
    return best < 1.5 ? 1 : best < 3 ? 2 : best < 6 ? 4 : best < 12 ? 8 : 16;
  };
  std::vector<std::uint32_t> need(pixels, 0), ways(pixels, 1);
  rows(h, ask.threads, rays, [&](int y) {
    for (int x = 0; x < w; ++x) {
      if (!near_wanted(x, y)) continue;
      const Bend bend = bend_of(x, y);
      const std::uint32_t many = ways[at(x, y)] = ways_of(x, y, bend);
      Tally batch[kBatches];
      std::uint32_t n = 0;
      for (std::uint32_t next = ask.least;; next *= 2) {
        add(batch, 2, x, y, n, next, {.ways = many, .bend = &bend});
        n = next;
        if (n >= ask.most || largest(judged(batch, n, look, paint_at(x, y)).error) <= 0.7 * ask.tolerance) break;
      }
      // The first few to look good enough do so partly by luck, and more of the same cost little where they are few.
      need[at(x, y)] = n <= 16 * ask.least ? std::min(2 * n, ask.most) : n;
    }
  });
  rows(h, ask.threads, rays, [&](int y) {
    for (int x = 0; x < w; ++x) {
      if (!wanted(x, y)) continue;
      // As many as were found, and not under a quarter of a neighbour's: what one pixel's points missed, a thin wire or a
      // glint, another's may have met.
      std::uint32_t n = need[at(x, y)];
      around(x, y, [&](std::size_t k) { n = std::max(n, need[k] / 4); });
      n *= ask.times;
      Tally batch[kBatches];
      const Bend bend = bend_of(x, y);
      add(batch, 3, x, y, 0, n, {.ways = ways[at(x, y)], .bend = &bend});
      const Value v = judged(batch, n, look, paint_at(x, y));
      Vec light, spread;
      for (const Tally& b : batch) light += b.all.light / (double(n) * kBatches * exposure);
      for (const Tally& b : batch) {
        const Vec off = b.all.light / (double(n) * exposure) - light;
        spread += off * off / (kBatches * (kBatches - 1));
      }
      for (int k = 0; k < 3; ++k) {
        out.radiance[at(x, y) * 3 + std::size_t(k)] = float(light[k]);
        out.radiance_error[at(x, y) * 3 + std::size_t(k)] = float(std::sqrt(spread[k]));
        out.value[at(x, y) * 3 + std::size_t(k)] = float(v.code[k] / 255);
        out.error[at(x, y) * 3 + std::size_t(k)] = float(v.error[k] + (ask.over ? ask.over->error(x, y) : 0));
      }
      out.samples[at(x, y)] = n * kBatches;
    }
  });
  out.rays = rays;
  out.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  return out;
}
}  // namespace

Picture draw(std::span<const std::unique_ptr<const Stage>> instants, const Look& look, const Ask& ask) {
  std::vector<const Stage*> all;
  for (const auto& s : instants) all.push_back(s.get());
  return draw_all(all, look, ask);
}
Picture draw(const Stage& stage, const Look& look, const Ask& ask) {
  const Stage* one = &stage;
  return draw_all(std::span(&one, 1), look, ask);
}

}  // namespace palladion::reference::scene
