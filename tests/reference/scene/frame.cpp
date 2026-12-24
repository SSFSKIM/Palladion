#include "frame.h"

#include <atomic>
#include <bit>
#include <chrono>
#include <limits>
#include <mutex>
#include <optional>
#include <stdexcept>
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
  Vec radiance;  // before the exposure
  void add(const Stage::Seen& s) { all.add(s), radiance += s.radiance; }
  void add(const Stage::Seen& s, double b) { add(s), open.add(s, 1 - b), openness += 1 - b; }
  void add(const Tally& t) { all.add(t.all), open.add(t.open), openness += t.openness, radiance += t.radiance; }
};

/// O + W TM(S / W) of the means.
Vec backdrop(const Sums& s, double points, const Look& look) {
  Vec c = s.display / points;
  if (s.scene > 0) c += look(s.light / s.scene) * (s.scene / points);
  return c;
}

/// Whether nothing of what is behind it shows. Light laid on by `plus` past white is held at the brighter of white and
/// the backdrop, which is then asked for.
bool covers(const Paint& p) { return p.alpha == 1 && largest(p.color) <= 1; }

/// A class's light under its overlay: laid in encoded values over the light that it leaves open (root I4).
Vec laid(const Tally& t, double points, const Look& look, const Paint& paint) {
  const auto decoded = [&](double o, double b) {
    const double behind = encode(b), sum = o + (1 - paint.alpha) * behind;
    return decode(o > paint.alpha ? std::min(sum, std::max(1.0, behind)) : sum);
  };
  if (paint.alpha == 0 && paint.color == Vec{}) return backdrop(t.all, points, look);
  if (covers(paint)) return decode(paint.color);
  const Vec b = t.openness > 0 ? backdrop(t.open, t.openness, look) : backdrop(t.all, points, look);
  return {decoded(paint.color.x, b.x), decoded(paint.color.y, b.y), decoded(paint.color.z, b.z)};
}

/// The classes of a pixel's instants.
struct Classes {
  std::vector<std::uint32_t> of;     // by instant; empty: all in one
  std::vector<double> share{1};      // of the shutter
  std::vector<Paint> paint{{}};
};

/// A round of a pixel's points: for each batch and class, their sums and how many they are.
struct Round {
  explicit Round(std::size_t classes) : tally(classes * std::size_t(kBatches)), points(tally.size()) {}
  std::vector<Tally> tally;
  std::vector<double> points;
};

struct Value {
  Vec code, error;
};
/// The code of all batches, and its standard error by leaving each batch out in turn (the jackknife).
Value judged(const Round& round, const Classes& classes, const Look& look) {
  const std::size_t many = classes.share.size();
  // `skip`: the batch that is left out, or none.
  const auto of = [&](int skip) {
    Vec light;
    for (std::size_t c = 0; c < many; ++c) {
      Tally sum;  // summed, not subtracted: equal batches give equal bits
      double points = 0;
      for (int k = 0; k < kBatches; ++k)
        if (k != skip) sum.add(round.tally[std::size_t(k) * many + c]), points += round.points[std::size_t(k) * many + c];
      if (points > 0) light += laid(sum, points, look, classes.paint[c]) * classes.share[c];
    }
    return code(light);
  };
  Vec without[kBatches], mean;
  for (int k = 0; k < kBatches; ++k) without[k] = of(k), mean += without[k] / kBatches;
  Vec squares;
  for (const Vec& w : without) squares += (w - mean) * (w - mean);
  squares = squares * (double(kBatches - 1) / kBatches);
  Value v{of(-1), {std::sqrt(squares.x), std::sqrt(squares.y), std::sqrt(squares.z)}};
  if (many > 1) {
    // Each class is tone-mapped by itself, on few points, and the look of a mean that is off is not the mean of the looks:
    // an error alike in all batches. To its first order the jackknife finds and removes it; what it removes is stated too.
    const Vec bias = (mean - v.code) * double(kBatches - 1);
    v.code = v.code - bias;
    v.code = {std::clamp(v.code.x, 0.0, 255.0), std::clamp(v.code.y, 0.0, 255.0), std::clamp(v.code.z, 0.0, 255.0)};
    v.error = {std::hypot(v.error.x, bias.x), std::hypot(v.error.y, bias.y), std::hypot(v.error.z, bias.z)};
  }
  return v;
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

std::vector<Pair> sample_places(int n) {
  const auto sixteenths = [](std::initializer_list<Pair> at) {
    std::vector<Pair> out;
    for (const Pair& p : at) out.push_back({p.a / 16, p.b / 16});
    return out;
  };
  if (n == 4) return sixteenths({{6, 2}, {14, 6}, {2, 10}, {10, 14}});
  if (n == 8) return sixteenths({{9, 5}, {7, 11}, {13, 9}, {5, 3}, {3, 13}, {1, 7}, {11, 15}, {15, 1}});
  if (n == 16)
    return sixteenths({{9, 9}, {7, 5}, {5, 10}, {12, 7}, {3, 6}, {10, 13}, {13, 11}, {11, 3}, {6, 14}, {8, 1}, {4, 2}, {2, 12}, {0, 8}, {15, 4}, {14, 15}, {1, 0}});
  if (n != 64) throw std::invalid_argument("sample places are 4, 8, 16 or 64");
  std::vector<Pair> out;
  for (std::uint32_t i = 0; i < 64; ++i) out.push_back({(i + 0.5) / 64, double(reversed(i)) * 0x1p-32 + 0.5 / 64});
  return out;
}

namespace {
Picture draw_all(std::span<const Stage* const> instants, const Look& look, const Ask& ask) {
  if (!ask.places.empty() && (ask.least % ask.places.size() || ask.most % ask.places.size())) throw std::invalid_argument("a batch holds each of a pixel's places as often");
  const auto start = std::chrono::steady_clock::now();
  const int w = ask.width, h = ask.height;
  const Stage& stage = *instants[0];
  const auto instant = [&](const Point& p) {
    return instants.size() == 1 ? 0 : std::min(instants.size() - 1, std::size_t(p.pair(1).a * double(instants.size())));
  };
  const auto over = [&](std::size_t k) { return ask.over.empty() ? nullptr : ask.over[ask.over.size() == 1 ? 0 : k]; };
  const auto classes_of = [&](int x, int y) {
    Classes c;
    if (ask.over.empty()) return c;
    c.paint = {over(0)->mean(x, y)};
    if (ask.over.size() == 1) return c;
    c.of.assign(instants.size(), 0), c.share = {0};
    for (std::size_t k = 0; k < instants.size(); ++k) {
      if (k && !over(k)->same(*over(k - 1), x, y)) c.paint.push_back(over(k)->mean(x, y)), c.share.push_back(0);
      c.of[k] = std::uint32_t(c.share.size() - 1), c.share.back() += 1 / double(instants.size());
    }
    if (c.share.size() == 1) c.of.clear(), c.share = {1};
    return c;
  };
  const auto at = [&](int x, int y) { return std::size_t(y) * std::size_t(w) + std::size_t(x); };
  const double aspect = double(w) / h;
  const auto wanted = [&](int x, int y) { return ask.only.empty() || ask.only[at(x, y)]; };
  const auto near_wanted = [&](int x, int y, int reach) {
    for (int j = std::max(0, y - reach); j <= std::min(h - 1, y + reach); ++j)
      for (int i = std::max(0, x - reach); i <= std::min(w - 1, x + reach); ++i)
        if (wanted(i, j)) return true;
    return false;
  };
  const auto add_batch = [&](std::uint32_t b, Round& to_round, const Classes& classes, int round, int x, int y, std::uint32_t from, std::uint32_t to, const Stage::Search& search) {
    const std::uint64_t pixel = mix(mix(ask.seed * 4 + std::uint64_t(round)) ^ at(x, y));
    for (std::uint32_t i = from; i < to; ++i) {
      // Of places, each has its own points for the light that arrives there.
      const std::uint32_t many = std::uint32_t(ask.places.size()), place = many ? i % many : 0;
      const Point point(mix(pixel + b) + place, many ? i / many : i);
      const Pair p = many ? ask.places[place] : point.pair(0);
      const std::size_t k = instant(point), c = b * classes.share.size() + (classes.of.empty() ? 0 : classes.of[k]);
      if (!ask.covered && covers(classes.paint[c % classes.share.size()])) {
        ++to_round.points[c];  // whatever is behind it
        continue;
      }
      const Stage::Seen seen = instants[k]->see((x + p.a) / w, (y + p.b) / h, aspect, point, search);
      ++to_round.points[c];
      if (const Over* o = over(k)) to_round.tally[c].add(seen, o->alpha(x + p.a, y + p.b));
      else to_round.tally[c].add(seen);
    }
  };
  const auto add = [&](Round& to_round, const Classes& classes, int round, int x, int y, std::uint32_t from, std::uint32_t to, const Stage::Search& search) {
    for (std::uint32_t b = 0; b < std::uint32_t(kBatches); ++b) add_batch(b, to_round, classes, round, x, y, from, to, search);
  };

  Picture out{.width = w, .height = h};
  const std::size_t pixels = std::size_t(w) * std::size_t(h);
  out.value.assign(pixels * 3, std::numeric_limits<float>::quiet_NaN());
  out.error.assign(pixels * 3, std::numeric_limits<float>::quiet_NaN());
  out.samples.assign(pixels, 0);
  out.radiance = out.radiance_error = out.value;
  std::atomic<std::uint64_t> rays = 0;

  // Before the points that are kept, two rounds that are thrown away. The first finds where the light from all round
  // comes from, which in a room is a window's worth of directions. The second finds how many points each pixel needs: a
  // number chosen by the points that are kept would favour those that happen to agree. It aims lower than asked, since
  // the kept points' error differs a little.
  const auto around = [&](int x, int y, auto&& f) {
    for (int j = std::max(0, y - 1); j <= std::min(h - 1, y + 1); ++j)
      for (int i = std::max(0, x - 1); i <= std::min(w - 1, x + 1); ++i) f(at(i, j));
  };
  const bool neighbours = stage.world().steps > 0;
  std::vector<Bend> found(pixels), found_mirrored(neighbours ? pixels : 0);
  rows(h, ask.threads, rays, [&](int y) {
    for (int x = 0; x < w; ++x) {
      if (!near_wanted(x, y, 2)) continue;  // each pixel takes from those around it, and a wanted one from those around these
      const Classes one;
      Round round(1);
      const Stage::Search learn{.learnt = &found[at(x, y)], .learnt_mirrored = neighbours ? &found_mirrored[at(x, y)] : nullptr};
      if (ask.over.empty()) add(round, one, 0, x, y, 0, ask.least, learn);
      else {
        const Classes classes = classes_of(x, y);
        Round many(classes.share.size());
        add(many, classes, 0, x, y, 0, ask.least, learn);
      }
    }
  });
  const auto bend_of = [&](const std::vector<Bend>& learnt, int x, int y) {
    Bend b;
    if (learnt.empty()) return b;
    around(x, y, [&](std::size_t k) { b.add(learnt[k]); });
    b.make();
    return b;
  };
  // How many directions to look in from each point: as many more as they, and not the place in the pixel or the lamps,
  // are what makes the points differ, against what each costs in rays.
  const double rays_else = 1 + 1.5 * double(stage.world().lamps.size()), rays_way = 2;
  struct Ways {
    std::uint32_t even = 1, mirrored = 0;
  };
  const auto ways_of = [&](int x, int y, const Bend& bend, const Bend& mirrored) -> Ways {
    Stage::Search::Parts parts;
    const std::uint64_t rays_before = Stage::rays();
    double parted = 0, all = 0, mean = 0;
    std::uint32_t n = 0;
    const std::uint64_t pixel = mix(mix(ask.seed * 4 + 1) ^ at(x, y));
    for (std::uint32_t i = 0; i < ask.least * 4; ++i, ++n) {
      const Point point(pixel, i);
      const Pair p = point.pair(0);
      const double l = luminance(instants[instant(point)]->see((x + p.a) / w, (y + p.b) / h, aspect, point, {.ways = 2, .bend = &bend, .parted = &parted, .bend_mirrored = neighbours ? &mirrored : nullptr, .parts = &parts}).light);
      all += l * l, mean += l;
    }
    // `parted`: the variance of the two ways' mean.
    parted /= n, mean /= n, all = std::max(0.0, all / n - mean * mean), parts.even /= n, parts.mirrored /= n;
    if (neighbours) {
      // The two numbers under which the rays times the variance come out least. A mirrored direction's rays are what the
      // others leave of those counted. What the place in the pixel and the lamps make differ evens out far sooner than by
      // chance, the points being even in them, and counts for a hundredth.
      const double rest = 0.01 * std::max(all - parts.even - parts.mirrored, 0.02 * all);
      const double rays_mirrored = 1 + std::max(1.0, (double(Stage::rays() - rays_before) / n - rays_else - 2) / 2);
      Ways best;
      double least = std::numeric_limits<double>::infinity();
      for (std::uint32_t even = 1; even <= 16; even *= 2)
        for (std::uint32_t mirrored = 1; mirrored <= 16; mirrored *= 2) {
          const double cost = (rays_else + rays_way * even + rays_mirrored * mirrored) * (rest + 2 * parts.even / even + 2 * parts.mirrored / mirrored);
          if (cost < least) least = cost, best = {even, mirrored};
        }
      return best;
    }
    const double rest = std::max(all - parted, 0.02 * all);
    if (!(parted > 0)) return {};
    const double best = std::sqrt(2 * parted / rest * rays_else / rays_way);
    return {best < 1.5 ? 1u : best < 3 ? 2u : best < 6 ? 4u : best < 12 ? 8u : 16u};
  };
  std::vector<std::uint32_t> need(pixels, 0);
  std::vector<Ways> ways(pixels);
  // What a pixel's points need beside their number.
  struct How {
    Classes classes;
    Bend bend, mirrored;
    Ways many;
    bool neighbours;
    Stage::Search search() const { return search(many); }
    Stage::Search search(const Ways& w) const { return {.ways = w.even, .bend = &bend, .mirrored = w.mirrored, .bend_mirrored = neighbours ? &mirrored : nullptr}; }
  };
  const auto how = [&](int x, int y) { return How{classes_of(x, y), bend_of(found, x, y), bend_of(found_mirrored, x, y), ways[at(x, y)], neighbours}; };
  // A pixel that needs many points is not one thread's: its batches are drawn side by side, after the others.
  constexpr std::uint32_t kMany = 1024;
  struct Hard {
    int x, y;
    std::uint32_t n;
    std::size_t classes;
    std::uint32_t drawn = 0;     // of `n`, in `round`
    std::optional<Round> round;  // or none, and nothing is drawn
    std::size_t room() const { return classes * kBatches * (sizeof(Tally) + sizeof(double)); }
  };
  std::mutex mutex;
  std::vector<Hard> hard;
  // They are taken so many at a time that their sums have room, and those of the search's first points are kept as long as
  // they have, and else drawn once more.
  std::size_t kept = 0;
  const auto by_room = [&](auto&& take) {
    while (!hard.empty()) {
      std::vector<Hard> these;
      for (std::size_t used = 0; !hard.empty() && (these.empty() || used + hard.back().room() <= ask.room); hard.pop_back()) {
        used += hard.back().room(), these.push_back(std::move(hard.back()));
        if (Hard& p = these.back(); !p.round) p.round.emplace(p.classes);
      }
      take(these);
    }
  };
  // Adds to each of `these` its batches' points as far as its `n`, of a round of points.
  const auto side_by_side = [&](std::span<Hard> these, int round) {
    rows(int(these.size()) * kBatches, ask.threads, rays, [&](int k) {
      Hard& p = these[std::size_t(k / kBatches)];
      const How h = how(p.x, p.y);
      add_batch(std::uint32_t(k % kBatches), *p.round, h.classes, round, p.x, p.y, p.drawn, p.n, h.search());
    });
    for (Hard& p : these) p.drawn = p.n;
  };
  const auto good = [&](const Round& r, const Classes& classes) { return largest(judged(r, classes, look).error) <= 0.7 * ask.tolerance; };
  // The first few to look good enough do so partly by luck, and more of the same cost little where they are few.
  const auto needs = [&](int x, int y, std::uint32_t n) { need[at(x, y)] = n <= 16 * ask.least ? std::min(2 * n, ask.most) : n; };
  rows(h, ask.threads, rays, [&](int y) {
    for (int x = 0; x < w; ++x) {
      if (!near_wanted(x, y, 1)) continue;
      How p = how(x, y);
      const bool hidden = !ask.covered && std::all_of(p.classes.paint.begin(), p.classes.paint.end(), covers);
      if (neighbours && !hidden && p.classes.of.empty()) {
        Round few(p.classes.share.size());
        add(few, p.classes, 2, x, y, 0, ask.least, p.search({}));
        if (good(few, p.classes)) {
          needs(x, y, ask.least);
          continue;
        }
      }
      if (!hidden) ways[at(x, y)] = p.many = ways_of(x, y, p.bend, p.mirrored);
      Round round(p.classes.share.size());
      std::uint32_t n = 0;
      bool enough = false;
      // Where the overlay changes, every class has points in every batch.
      for (std::uint32_t next = p.classes.of.empty() ? ask.least : std::max(ask.least, std::uint32_t(std::bit_ceil(2 * instants.size())));; next *= 2) {
        add(round, p.classes, 2, x, y, n, next, p.search());
        n = next;
        enough = n >= ask.most || good(round, p.classes);
        if (enough || n >= kMany) break;
      }
      if (enough) needs(x, y, n);
      else {
        const std::scoped_lock lock(mutex);
        Hard q{x, y, n, p.classes.share.size()};
        if (kept + q.room() <= ask.room) kept += q.room(), q.drawn = n, q.round = std::move(round);
        hard.push_back(std::move(q));
      }
    }
  });
  by_room([&](std::vector<Hard>& hard) {
    while (!hard.empty()) {
      for (Hard& p : hard) p.n *= 2;
      side_by_side(hard, 2);
      std::vector<std::uint8_t> done(hard.size());
      rows(int(hard.size()), ask.threads, rays, [&](int k) {
        const Hard& p = hard[std::size_t(k)];
        if (p.n < ask.most && !good(*p.round, classes_of(p.x, p.y))) return;
        needs(p.x, p.y, p.n), done[std::size_t(k)] = 1;
      });
      std::vector<Hard> left;
      for (std::size_t k = 0; k < hard.size(); ++k)
        if (!done[k]) left.push_back(std::move(hard[k]));
      hard = std::move(left);
    }
  });

  const auto finish = [&](int x, int y, std::uint32_t n, const Round& round, const Classes& classes) {
    const Value v = judged(round, classes, look);
    Vec light, spread;
    double over_error = 0;
    for (const Over* o : ask.over) over_error = std::max(over_error, o->error(x, y));
    const auto batch_light = [&](int k) {
      Vec sum;
      for (std::size_t c = 0; c < classes.share.size(); ++c) sum += round.tally[std::size_t(k) * classes.share.size() + c].radiance;
      return sum / double(n);
    };
    for (int k = 0; k < kBatches; ++k) light += batch_light(k) / kBatches;
    for (int k = 0; k < kBatches; ++k) {
      const Vec off = batch_light(k) - light;
      spread += off * off / (kBatches * (kBatches - 1));
    }
    for (int k = 0; k < 3; ++k) {
      out.radiance[at(x, y) * 3 + std::size_t(k)] = float(light[k]);
      out.radiance_error[at(x, y) * 3 + std::size_t(k)] = float(std::sqrt(spread[k]));
      out.value[at(x, y) * 3 + std::size_t(k)] = float(v.code[k] / 255);
      out.error[at(x, y) * 3 + std::size_t(k)] = float(v.error[k] + over_error);
    }
    out.samples[at(x, y)] = n * kBatches;
  };
  rows(h, ask.threads, rays, [&](int y) {
    for (int x = 0; x < w; ++x) {
      if (!wanted(x, y)) continue;
      // As many as were found, and not under a quarter of a neighbour's: what one pixel's points missed, a thin wire or a
      // glint, another's may have met.
      std::uint32_t n = need[at(x, y)];
      around(x, y, [&](std::size_t k) { n = std::max(n, need[k] / 4); });
      n *= ask.times;
      const Classes classes = classes_of(x, y);
      Round round(classes.share.size());
      if (n > kMany) {
        const std::scoped_lock lock(mutex);
        hard.push_back({x, y, n, classes.share.size()});
        continue;
      }
      const How p = how(x, y);
      add(round, classes, 3, x, y, 0, n, p.search());
      finish(x, y, n, round, classes);
    }
  });
  by_room([&](std::vector<Hard>& these) {
    side_by_side(these, 3);
    rows(int(these.size()), ask.threads, rays, [&](int k) {
      const Hard& p = these[std::size_t(k)];
      finish(p.x, p.y, p.n, *p.round, classes_of(p.x, p.y));
    });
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
