// What straight edges miss of a formula (misses.h): no edge that is tried misses more than the bound says, over random
// formulas of every operation and over the surfaces of the trial that the rule comes from
// (docs/doperpowers/ledgers/2026-12-25-triangles-by-the-picture-trial.md); and the bound isn't much more than what is missed.
#include "palladion/eval/misses.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <functional>
#include <random>

#include "../src/misses_lanes.h"
#include "palladion/eval/testing/surfaces.h"

namespace palladion::eval {
namespace {
constexpr int W = Misses::kWidths;

Program compiled(const Builder& b, std::vector<std::uint32_t> outputs, std::uint32_t params = 2) {
  std::string error;
  auto p = Program::compile(b.graph, outputs, params, error);
  EXPECT_TRUE(p) << error;
  return std::move(*p);
}
Misses misses_of(const Program& p) {
  std::string error;
  const Program* chain[] = {&p};
  auto m = Misses::compile(chain, error);
  EXPECT_TRUE(m) << error;
  return std::move(*m);
}

struct Tried {
  double most = 0;      // of what an edge misses by what it may miss, at most
  long edges = 0, bounded = 0, over = 0;
};
/// Edges with their middles anywhere in each tile, against the bound.
Tried try_edges(const std::function<void(double, double, std::span<double>)>& at, const Misses& m, const Misses::Instant& now,
                std::span<const MissTile> tiles, std::mt19937_64& rng, int each, const std::string& what) {
  const std::size_t n = m.outputs();
  std::vector<float> e(Misses::place(n, tiles.size(), 0, 0, 0));
  m.bound(now, tiles, e);
  Tried out;
  std::vector<double> a(n), b(n), c(n);
  std::uniform_real_distribution<double> some(0, 1);
  for (std::size_t t = 0; t < tiles.size(); ++t)
    for (int way = 0; way < Misses::kWays; ++way)
      for (int k = 0; k < W; ++k)
        for (int i = 0; i < each; ++i) {
          const MissTile& x = tiles[t];
          const double u = std::lerp(x.u0, x.u1, some(rng)), v = std::lerp(x.v0, x.v1, some(rng));
          const double du = way == 1 ? 0 : std::ldexp(x.du, -k - 1), dv = way == 0 ? 0 : std::ldexp(x.dv, -k - 1);
          at(u, v, a), at(u - du, v - dv, b), at(u + du, v + dv, c);
          for (std::size_t o = 0; o < n; ++o) {
            const double missed = std::fabs(a[o] - .5 * (b[o] + c[o])), may = e[Misses::place(n, t, o, way, k)];
            if (!std::isfinite(missed)) continue;
            ++out.edges;
            if (!std::isfinite(may)) continue;
            ++out.bounded;
            const double rounding = 1e-11 * (std::fabs(a[o]) + std::fabs(b[o]) + std::fabs(c[o]) + 1);
            if (may > 1e3 * rounding) out.most = std::max(out.most, missed / may);
            if (missed <= may * 1.0001 + rounding) continue;
            if (++out.over <= 3) ADD_FAILURE() << what << ", output " << o << ": an edge of way " << way << ", width " << k << " round (" << u << ", " << v << ") misses " << missed << " and may miss " << may;
          }
        }
  return out;
}

/// The formula's own numbers, as the interpreter has them.
void same_places(const Program& p, const Misses& m, const Misses::Instant& now, double time, std::span<const MissTile> tiles, const std::string& what) {
  std::vector<double> uv, got(tiles.size() * m.outputs()), want(m.outputs());
  for (const MissTile& t : tiles) uv.push_back(t.u0), uv.push_back(t.v1);
  m.places(now, uv, got);
  for (std::size_t i = 0; i < tiles.size(); ++i) {
    p.evaluate(Point{time, std::span(uv).subspan(2 * i, 2)}, want);
    for (std::size_t o = 0; o < want.size(); ++o) {
      const double g = got[i * want.size() + o];
      if (!std::isfinite(want[o]) || std::fabs(want[o]) > 1e6) continue;
      ASSERT_NEAR(g, want[o], 1e-6 * (std::fabs(want[o]) + 1)) << what << ", output " << o << " at (" << uv[2 * i] << ", " << uv[2 * i + 1] << ")";
    }
  }
}

/// Random formulas of u, v and constants, out of every operation.
struct Any {
  Builder b;
  std::mt19937_64 rng;
  std::vector<E> have;
  std::shared_ptr<const SampledTable> table;
  explicit Any(std::uint64_t seed) : rng(seed) {
    SampledTable t;
    t.domain_min = -2, t.domain_max = 2;
    for (int i = 0; i < 9; ++i) t.values.push_back(number(-1, 1));
    table = std::make_shared<const SampledTable>(t);
  }
  double number(double a, double z) { return std::uniform_real_distribution<double>(a, z)(rng); }
  int pick(int n) { return int(rng() % std::uint64_t(n)); }
  E of() {
    if (pick(3) && !have.empty()) return have[std::size_t(pick(int(have.size())))];
    return pick(5) ? b.param(std::uint32_t(pick(2))) * number(-4, 4) + number(-2, 2) : b.constant(number(-3, 3));
  }
  E wave(E x) { return pick(2) ? sin(x) : cos(x); }
  E step(int kind) {
    const E x = of(), y = of();
    switch (kind) {
      case 0: return x + y;
      case 1: return x - y;
      case 2: return x * y;
      case 3: return x / (y * y + number(.05, 2));
      case 4: return x / y;
      case 5: return -x;
      case 6: return pow(x, b.constant(double(pick(5) - 1)));
      case 7: return pow(abs(x) + .1, y);
      case 8: return wave(x);
      case 9: return wave(x * number(1, 40));
      case 10: return tan(x);
      case 11: return b.op(ExprOp::Asin, wave(x) * .9);
      case 12: return b.op(ExprOp::Acos, wave(x));
      case 13: return b.op(ExprOp::Atan, x);
      case 14: return b.op(ExprOp::Atan2, x, y);
      case 15: return b.op(ExprOp::Sinh, x);
      case 16: return b.op(ExprOp::Cosh, x);
      case 17: return b.op(ExprOp::Tanh, x);
      case 18: return exp(x);
      case 19: return log(abs(x) + .01);
      case 20: return sqrt(abs(x));
      case 21: return abs(x);
      case 22: return floor(x);
      case 23: return b.op(ExprOp::Ceil, x);
      case 24: return min(x, y);
      case 25: return max(x, y);
      case 26: return select(lt(x, y), of(), of());
      case 27: return select(b.op(ExprOp::Or, b.op(ExprOp::Le, x, y), b.op(ExprOp::Not, eq(y, x))), of(), of());
      case 28: return b.op(ExprOp::Mod, x, b.constant(number(.5, 3)));
      case 29: return b.op(ExprOp::Mod, x, y);
      case 30: return b.sampled(table, 0, x);
      case 31: return sqrt(x * x + y * y);
      case 32: return sqrt(x * x + pow(y, b.constant(2)) + number(0, .1));
      case 33: { const E r = sqrt(x * x + y * y) + 1e-9; return sin(r) * number(-3, 3) / r; }
      case 34: return b.loop(4, {x, y}, [&](E k, std::span<const E> s) { return std::vector<E>{sin(s[0] * (k + 1.)) + s[1], s[1] * .5}; })[0];
      default: return x * x;
    }
  }
  static constexpr int kSteps = 36;
};

TEST(Misses, NoEdgeOfARandomFormulaMissesMoreThanItsBound) {
  long edges = 0, bounded = 0;
  for (std::uint64_t seed = 0; seed < 600; ++seed) {
    Any a(seed);
    std::vector<std::uint32_t> outputs;
    for (int i = 0; i < 3; ++i) {
      E last = a.step(int(seed + std::uint64_t(i) * 7) % Any::kSteps);
      a.have.push_back(last);
      for (int n = a.pick(5); n > 0; --n) a.have.push_back(last = a.step(a.pick(Any::kSteps)));
      if (a.b.graph.nodes[last.id].type == ExprType::F64) outputs.push_back(last.id);
    }
    const Program p = compiled(a.b, outputs);
    const Misses m = misses_of(p);
    Misses::Instant now;
    m.at(0, {}, now);
    std::vector<MissTile> tiles;
    for (int i = 0; i < 20; ++i) {
      const double w = std::exp2(a.number(-9, 0)), u = a.number(-2, 2), v = a.number(-2, 2), f = std::exp2(a.pick(3));
      tiles.push_back({u, u + w, v, v + w * a.number(.3, 2), w * f, w * f * a.number(.3, 2)});
    }
    const Tried t = try_edges([&](double u, double v, std::span<double> out) { const double at[] = {u, v}; p.evaluate(Point{0, at}, out); }, m, now, tiles, a.rng, 4,
                              "formula " + std::to_string(seed));
    edges += t.edges, bounded += t.bounded;
    if (HasFailure()) return;
  }
  EXPECT_GT(bounded, edges * 9 / 10);
}

TEST(Misses, NoEdgeOfTheTrialsSurfacesMissesMoreAndMostMissNearlyAsMuch) {
  std::mt19937_64 rng(5);
  for (const testing::Shape& s : testing::shapes()) {
    const Program p = compiled(s.graph, s.outputs);
    const Misses m = misses_of(p);
    Misses::Instant now;
    m.at(s.time, {}, now);
    std::vector<MissTile> tiles;
    constexpr int n = 24;
    const double du = (s.u1 - s.u0) / n, dv = (s.v1 - s.v0) / n;
    for (int y = 0; y < n; ++y)
      for (int x = 0; x < n; ++x)
        for (const double part : {1., 1 / 16.}) {
          const double u = s.u0 + du * x, v = s.v0 + dv * y;
          tiles.push_back({u, u + du * part, v, v + dv * part, 4 * du * part, 4 * dv * part});
        }
    const Tried t = try_edges([&](double u, double v, std::span<double> out) { const double at[] = {u, v}; p.evaluate(Point{s.time, at}, out); }, m, now, tiles, rng, 6, s.name);
    printf("%-14s %3zu steps of %4zu nodes; an edge misses at most %.3f of its bound\n", s.name.c_str(), m.steps(), s.graph.graph.nodes.size(), t.most);
    same_places(p, m, now, s.time, tiles, s.name);
    EXPECT_EQ(t.bounded, t.edges) << s.name;
    EXPECT_GT(t.most, s.tight) << s.name;
  }
}

/// What an edge along a way misses of output 0 over one tile, at each width.
std::array<float, W> bound_at(const Program& p, MissTile t, int way = 0, double time = 0, std::span<const double> reads = {}) {
  const Misses m = misses_of(p);
  Misses::Instant now;
  m.at(time, reads, now);
  std::vector<float> e(Misses::place(m.outputs(), 1, 0, 0, 0));
  m.bound(now, {&t, 1}, e);
  std::array<float, W> out;
  for (int k = 0; k < W; ++k) out[std::size_t(k)] = e[Misses::place(m.outputs(), 0, 0, way, k)];
  return out;
}

TEST(Misses, AWaveShorterThanAnEdgeCountsWithItsHeightAndALongerOneWithItsBend) {
  Builder b;
  const E x = sin(b.param(0) * 100.0) * .01 + b.param(1) * 3;
  const Program p = compiled(b, {x.id});
  const auto e = bound_at(p, {0, 1, 0, 1, 1, 1});
  EXPECT_NEAR(e[0], .02, 1e-4);                                      // 16 waves an edge
  EXPECT_NEAR(e[7], .01 * 100 * 100 / 8 / std::pow(2, 14), 1e-6);    // an edge of an eighth of a radian and some
  for (const float along_v : bound_at(p, {0, 1, 0, 1, 1, 1}, 1)) EXPECT_EQ(along_v, 0);
}

TEST(Misses, ALengthAndASineOverItsAngleAreOneOperationEach) {
  Builder b;
  const E x = b.param(0), y = b.param(1), r = sqrt(x * x + y * y + 1e-6), s = r + 1e-9;
  const Program p = compiled(b, {r.id});
  // Half of the change along an edge of 1/8, over a tile that holds nought.
  EXPECT_NEAR(bound_at(p, {-.1, .1, -.1, .1, 1, 1})[3], .0625, 1e-4);
  const Program q = compiled(b, {(sin(s) * 6.0 / s).id});
  const auto e = bound_at(q, {-.1, .1, -.1, .1, 1, 1});
  EXPECT_LT(e[0], 2.5);
  EXPECT_LT(e[7], .02);
  // sin(x) / x bends by a third at nought.
  const E x1 = x + 1e-9;
  const Program line = compiled(b, {(sin(x1) / x1).id});
  const auto f = bound_at(line, {-.001, .001, 0, 1, .1, .1});
  EXPECT_GE(f[7] * 1.001, .1 * .1 / std::pow(2, 14) / 8 / 3);
  EXPECT_LE(f[7], 1.1 * .1 * .1 / std::pow(2, 14) / 8 / 3);
}

TEST(Misses, AFormulaIsNotAskedPastTheEndOfItsRange) {
  Builder b;
  const E x = b.param(0);
  const Program p = compiled(b, {log(x + .02).id});
  MissTile t{0, 1 / 64., 0, 1, 1 / 16., 1 / 16.};
  EXPECT_TRUE(std::isinf(bound_at(p, t)[0]));
  t.inside = {0, 1, 0, 1};
  EXPECT_LT(bound_at(p, t)[0], 1.3);  // the width of its range
}

TEST(Misses, ConstantsAndReadsAreTheInstants) {
  Builder b;
  const E x = sin(b.param(0) * b.read(1) + b.time()) * (b.read(0) + 1.0);
  const Program p = compiled(b, {x.id, b.constant(4).id, b.param(1).id});
  const double reads[] = {2, 3};
  const auto e = bound_at(p, {0, 1, 0, 1, .1, .1}, 0, 5, reads);
  EXPECT_NEAR(e[7], 3 * 9 * .01 / std::pow(2, 14) / 8, 1e-8);
}

TEST(Misses, AChainOfMapsIsBoundedAsOneFormula) {
  // A sheet with waves, bent into a tube by a map of the place that comes in.
  Builder sheet, map;
  const E u = sheet.param(0), v = sheet.param(1), h = sin(u * 9.0) * .1;
  const Program first = compiled(sheet, {u.id, v.id, h.id});
  const E x = map.param(0), y = map.param(1), z = map.param(2), r = z + .5;
  const Program second = compiled(map, {(sin(x * 2.0) * r).id, y.id, (.5 - cos(x * 2.0) * r).id}, 3);
  std::string error;
  const Program* chain[] = {&first, &second};
  const auto m = Misses::compile(chain, error);
  ASSERT_TRUE(m) << error;
  Misses::Instant now;
  m->at(0, {}, now);
  std::vector<MissTile> tiles;
  for (int i = 0; i < 64; ++i) tiles.push_back({i / 64., (i + 1) / 64., 0, 1 / 64., 1 / 16., 1 / 16.});
  std::mt19937_64 rng(1);
  const Tried t = try_edges([&](double a, double c, std::span<double> out) {
    const double at[] = {a, c};
    double mid[3];
    first.evaluate(Point{0, at}, std::span<double>(mid));
    second.evaluate(Point{0, mid}, out);
  }, *m, now, tiles, rng, 20, "a bent sheet");
  EXPECT_GT(t.most, .5);
}

TEST(Misses, EveryBuildOfItsKernelsGivesTheSame) {
  std::mt19937_64 rng(3);
  std::uniform_real_distribution<double> some(-3, 3), small(0, 1);
  using namespace misses;
  static Row a, b, want, got;
  for (Row* r : {&a, &b})
    for (int i = 0; i < kTiles; ++i)
      for (int s = 0; s < kRanges; ++s) {
        r->lo[s][i] = some(rng), r->hi[s][i] = r->lo[s][i] + small(rng) * (i % 4 ? 1 : 9), r->w[s][i] = float(r->hi[s][i] - r->lo[s][i]);
        for (int k = 0; k < kWidths; ++k)
          for (int way = 0; way < kWays; ++way) r->d[way][k][i] = float(small(rng)), r->e[way][k][i] = float(small(rng) * .1);
      }
  const Kernels& base = *kernels_named("base");
  int builds = 0;
  for (const char* name : {"avx2", "avx512"}) {
    const Kernels* k = kernels_named(name);
    if (!k) continue;
    ++builds;
    const auto same = [&](const char* what) {
      const float *x = &want.d[0][0][0], *y = &got.d[0][0][0];
      for (int i = 0; i < 2 * kWays * kWidths * kTiles; ++i) ASSERT_EQ(x[i], y[i]) << name << ", " << what;
      for (int i = 0; i < kRanges * kTiles; ++i) ASSERT_EQ((&want.lo[0][0])[i], (&got.lo[0][0])[i]) << name << ", " << what;
    };
    const Row* both[] = {&a, &b};
    base.add(want, a, b), k->add(got, a, b), same("add");
    base.sub(want, a, b), k->sub(got, a, b), same("sub");
    base.mul(want, a, b), k->mul(got, a, b), same("mul");
    base.square(want, a), k->square(got, a), same("square");
    base.wave(want, a, .3), k->wave(got, a, .3), same("wave");
    base.length(want, both, 2, {.1, .2}), k->length(got, both, 2, {.1, .2}), same("length");
    base.either(want, a, b, true), k->either(got, a, b, true), same("max");
    base.scale(want, a, {-2.5, 1}), k->scale(got, a, {-2.5, 1}), same("scale");
    base.more(want, a, b, {-2.5, -2}), k->more(got, a, b, {-2.5, -2}), same("more");
    Block t;
    for (int i = 0; i < kTiles; ++i) {
      t.du[i] = float(small(rng)), t.dv[i] = float(small(rng));
      for (int r = 0; r < kRanges; ++r) t.u[r][i] = some(rng), t.v[r][i] = some(rng), t.hu[r][i] = small(rng), t.hv[r][i] = small(rng);
    }
    const Both line[3] = {{.1, .3}, {-2, -1.5}, {4, 4}};
    base.line(want, line, t), k->line(got, line, t), same("line");
    base.wave_of(want, line, t, .7), k->wave_of(got, line, t, .7), same("wave_of");
  }
  if (!builds) GTEST_SKIP() << "one build here";
}

TEST(Misses, OverAStretchOfTimeItHoldsAtEachInstantAndIsLittleWider) {
  std::mt19937_64 rng(5);
  for (const testing::Shape& s : testing::shapes()) {
    if (s.name != "storm" && s.name != "wind" && !s.morphs) continue;
    const Program p = compiled(s.graph, s.outputs);
    const Misses m = misses_of(p);
    std::vector<MissTile> tiles;
    constexpr int n = 64;
    const double du = (s.u1 - s.u0) / n, dv = (s.v1 - s.v0) / n;
    for (int i = 0; i < 400; ++i) {
      const double u = s.u0 + du * double(rng() % n), v = s.v0 + dv * double(rng() % n);
      tiles.push_back({u, u + du, v, v + dv, 4 * du, 4 * dv});
    }
    std::vector<float> one(Misses::place(3, tiles.size(), 0, 0, 0)), many(one);
    Misses::Instant now, all;
    m.at(s.time, {}, now);
    m.bound(now, tiles, one);
    printf("%-6s the bound over so many frames of 24 a second, by the one at an instant, at each width:\n", s.name.c_str());
    for (const int frames : {4, 8, 16}) {
      const Interval time = Interval::of(s.time - frames / 48., s.time + frames / 48.);
      m.over(time, {}, all);
      m.bound(all, tiles, many);
      printf("  %2d:", frames);
      for (int k = 0; k < W; ++k) {
        double sum = 0, count = 0;
        for (std::size_t t = 0; t < tiles.size(); ++t)
          for (int way = 0; way < 3; ++way) {
            const auto size = [&](const std::vector<float>& e) { return std::hypot(double(e[Misses::place(3, t, 0, way, k)]), double(e[Misses::place(3, t, 1, way, k)]), double(e[Misses::place(3, t, 2, way, k)])); };
            const double a = size(one), b = size(many);
            ASSERT_GE(b * 1.0001 + 1e-9, a);
            if (a > 0) sum += std::log(b / a), ++count;
          }
        printf(" %.2f", count ? std::exp(sum / count) : 1);
      }
      printf("\n");
      for (const double part : {-1., -.3, .7, 1.}) {
        const double t = s.time + part * frames / 48;
        try_edges([&](double u, double v, std::span<double> out) { const double at[] = {u, v}; p.evaluate(Point{t, at}, out); }, m, all, tiles, rng, 1, s.name + " meanwhile");
      }
    }
  }
}

TEST(Misses, AFormulaThatIsTooLongIsRefused) {
  Builder b;
  const E x = b.loop(40'000, {b.param(0)}, [](E k, std::span<const E> s) { return std::vector<E>{sin(s[0] + k)}; })[0];
  const Program p = compiled(b, {x.id});
  const Program* chain[] = {&p};
  std::string error;
  EXPECT_FALSE(Misses::compile(chain, error));
  EXPECT_NE(error.find("65536"), std::string::npos) << error;
}

TEST(Misses, WhatATableOfTheTrialsSizeTakes) {
  for (const testing::Shape& s : testing::shapes()) {
    const Program p = compiled(s.graph, s.outputs);
    const Misses m = misses_of(p);
    Misses::Instant now;
    std::vector<MissTile> tiles;
    const double du = (s.u1 - s.u0) / 65, dv = (s.v1 - s.v0) / 65;
    for (int y = 0; y < 65; ++y)
      for (int x = 0; x < 65; ++x) tiles.push_back({s.u0 + du * x, s.u0 + du * (x + 1), s.v0 + dv * y, s.v0 + dv * (y + 1), 4 * du, 4 * dv});
    std::vector<float> e(Misses::place(3, tiles.size(), 0, 0, 0));
    double best = 1e9;
    for (int i = 0; i < 20; ++i) {
      const auto from = std::chrono::steady_clock::now();
      m.at(s.time, {}, now);
      m.bound(now, tiles, e);
      best = std::min(best, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count());
    }
    std::vector<double> uv, at(3 * tiles.size());
    for (const MissTile& t : tiles) uv.push_back(t.u0), uv.push_back(t.v0);
    double places = 1e9;
    for (int i = 0; i < 20; ++i) {
      const auto from = std::chrono::steady_clock::now();
      m.places(now, uv, at);
      places = std::min(places, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count());
    }
    printf("%-14s %4zu steps, 4,225 tiles: %.2f ms; 4,225 places: %.2f ms\n", s.name.c_str(), m.steps(), best, places);
  }
}

// It keeps the samples that a formula reads, however long the program lives that it was made of.
TEST(Misses, ItsSamplesAreItsOwn) {
  std::optional<Misses> m;
  std::weak_ptr<const SampledTable> samples;
  {
    Any any(3);
    samples = any.table;
    const E u = any.b.param(0), v = any.b.param(1), z = any.b.sampled(any.table, 0, u);
    std::string error;
    const std::uint32_t outputs[] = {u.id, v.id, z.id};
    const auto p = Program::compile(any.b.graph, outputs, 2, error);
    ASSERT_TRUE(p) << error;
    const Program* chain[] = {&*p};
    m = Misses::compile(chain, error);
    ASSERT_TRUE(m) << error;
  }
  EXPECT_FALSE(samples.expired());
}

}  // namespace
}  // namespace palladion::eval
