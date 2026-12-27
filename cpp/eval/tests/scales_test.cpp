// One scale from value to colour (package.fbs ColorScale): its colours against an independent calculation, the leaf that a
// formula reads it by (its slopes, its bounds, what a kernel runs in its place), what a frame shows of it, and what is
// refused. And chance in a formula (expr.fbs Random), against the shader module's hash.
#include <gtest/gtest.h>

#include <cmath>
#include <functional>
#include <random>
#include <string>
#include <vector>

#include "palladion/eval/expr_program.h"
#include "palladion/eval/scales.h"
#include "palladion/eval/tables.h"
#include "table_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using U = std::uint32_t;
using Colour = std::array<double, 3>;
using Stop = Package::Stop;

const std::vector<Stop> kFour{{0, {0, 0, .3}}, {.3, {.1, .6, .8}}, {.55, {.95, .9, .2}}, {1, {.8, 0, 0}}};
/// Three bands and a way between them, the first and the last held up to the ends.
const std::vector<Stop> kBands{{.1, {1, 0, 0}}, {.4, {1, 0, 0}}, {.4, {0, 1, 0}}, {.6, {0, 1, 0}}, {.6, {0, 0, 1}}, {.8, {1, 1, 1}}};

ColourScale scale_of(const std::vector<Stop>& stops, S::Interpolation mix = S::Interpolation::OkLab, S::ScaleSpacing spacing = S::ScaleSpacing::Even,
                     std::optional<Colour> none = {}) {
  std::vector<ColourScale::Stop> s;
  for (const Stop& x : stops) s.push_back({x.offset, x.color});
  return {std::move(s), mix, spacing, none};
}

/// The colour between two, from Ottosson's page and sRGB's two formulas, written apart from the engine's.
Colour between(const Colour& a, const Colour& b, double s, S::Interpolation mix) {
  const auto light = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
  const auto ink = [](double v) { return v = std::clamp(v, 0.0, 1.0), v <= 0.0031308 ? v * 12.92 : 1.055 * std::pow(v, 1 / 2.4) - 0.055; };
  if (mix == S::Interpolation::Encoded) return {a[0] + s * (b[0] - a[0]), a[1] + s * (b[1] - a[1]), a[2] + s * (b[2] - a[2])};
  const auto into = [&](const Colour& c) -> Colour {
    const double r = light(c[0]), g = light(c[1]), u = light(c[2]);
    if (mix == S::Interpolation::Linear) return {r, g, u};
    const double l = std::cbrt(.4122214708 * r + .5363325363 * g + .0514459929 * u), m = std::cbrt(.2119034982 * r + .6806995451 * g + .1073969566 * u),
                 q = std::cbrt(.0883024619 * r + .2817188376 * g + .6299787005 * u);
    return {.2104542553 * l + .7936177850 * m - .0040720468 * q, 1.9779984951 * l - 2.4285922050 * m + .4505937099 * q, .0259040371 * l + .7827717662 * m - .8086757660 * q};
  };
  const Colour x = into(a), y = into(b);
  const double L = x[0] + s * (y[0] - x[0]), A = x[1] + s * (y[1] - x[1]), B = x[2] + s * (y[2] - x[2]);
  if (mix == S::Interpolation::Linear) return {ink(L), ink(A), ink(B)};
  const double l = std::pow(L + .3963377774 * A + .2158037573 * B, 3), m = std::pow(L - .1055613458 * A - .0638541728 * B, 3), q = std::pow(L - .0894841775 * A - 1.2914855480 * B, 3);
  return {ink(4.0767416621 * l - 3.3077115913 * m + .2309699292 * q), ink(-1.2684380046 * l + 2.6097574011 * m - .3413193965 * q),
          ink(-.0041960863 * l - .7034186147 * m + 1.7076147010 * q)};
}

void near(const std::array<double, 4>& got, const Colour& want, double opacity = 1, double most = 1e-6) {
  for (std::size_t k = 0; k < 3; ++k) EXPECT_NEAR(got[k], want[k], most) << k;
  EXPECT_EQ(got[3], opacity);
}

TEST(Scales, AColourIsTheListsAtItsPlace) {
  for (const auto mix : {S::Interpolation::Encoded, S::Interpolation::Linear, S::Interpolation::OkLab}) {
    const ColourScale s = scale_of(kFour, mix);
    for (double v = -3; v <= 43; v += .37) {
      const double t = std::clamp(v / 40, 0.0, 1.0);
      const std::size_t i = t < .3 ? 0 : t < .55 ? 1 : 2;
      near(s.at(s.place(v, 0, 40)), between(kFour[i].color, kFour[i + 1].color, (t - kFour[i].offset) / (kFour[i + 1].offset - kFour[i].offset), mix));
      near(s.at(s.place(v, 40, 0)), {s.at(1 - t)[0], s.at(1 - t)[1], s.at(1 - t)[2]});  // turned round
    }
  }
  const ColourScale even = scale_of(kFour), ratio = scale_of(kFour, S::Interpolation::OkLab, S::ScaleSpacing::Ratio, Colour{.5, .5, .5});
  EXPECT_NEAR(ratio.place(10, 1, 1000), 1.0 / 3, 1e-15);
  EXPECT_EQ(ratio.place(0, 1, 1000), 0) << "below everything";
  EXPECT_TRUE(std::isnan(ratio.place(-1, 1, 1000)));
  EXPECT_EQ(even.place(7, 3, 3), .5) << "a range of no width";
  EXPECT_EQ(ratio.place(7, 3, 3), .5);
  EXPECT_EQ(even.place(1e30, 0, 1), 1);
  EXPECT_EQ(even.place(-1e30, 0, 1), 0);
  for (const double none : {even.place(NAN, 0, 1), even.place(NAN, 3, 3), even.place(1, NAN, 3), even.place(1, 0, NAN), even.place(INFINITY, 0, 1), even.place(-2e30, 0, 1),
                            even.place(1, 0, 2e30), ratio.place(1, 0, 10), ratio.place(1, 10, 0), ratio.place(1, -1, 10)})
    EXPECT_TRUE(std::isnan(none));
  near(ratio.at(NAN), {.5, .5, .5});
  const auto none = even.at(NAN);
  EXPECT_TRUE(std::isnan(none[0]) && std::isnan(none[1]) && std::isnan(none[2]));
  EXPECT_EQ(none[3], 0);
}

TEST(Scales, TwoColoursAtOnePlaceAreAnEdgeAndTheSecondIsThere) {
  const ColourScale s = scale_of(kBands);
  near(s.at(0), {1, 0, 0});
  near(s.at(std::nextafter(.4, 0.0)), {1, 0, 0});
  near(s.at(.4), {0, 1, 0});
  near(s.at(std::nextafter(.6, 0.0)), {0, 1, 0});
  near(s.at(.6), {0, 0, 1});
  near(s.at(.7), between({0, 0, 1}, {1, 1, 1}, .5, S::Interpolation::OkLab));
  near(s.at(1), {1, 1, 1});
}

TEST(Scales, ANumberThatAColourIsPutAtHasIt) {
  struct Case {
    std::vector<double> at;
    double low, high;
    bool ratio = false;
  };
  std::vector<Case> cases{{{0, 5}, 0, 25}, {{0, .1, .3, .7}, 0, 1}, {{25, 12, 5}, 25, 0}, {{0, 100000, 700000}, 0, 1e6}, {{1, 10, 100}, 1, 1000, true}, {{-100, -3, -1.7}, -100, -1, true}};
  std::mt19937 rng(7);
  for (int k = 0; k < 200; ++k) {
    Case& c = cases.emplace_back();
    c.low = double(rng() % 1000) / 10 - 50, c.high = c.low + (k % 2 ? -1 : 1) * (1 + double(rng() % 1000) / 10);
    for (int i = 0; i < 11; ++i) c.at.push_back(c.low + (c.high - c.low) * i / 11);
  }
  const Colour inks[4] = {{.9, .1, .1}, {.1, .8, .2}, {.2, .3, 1}, {1, .9, .3}};
  for (const Case& c : cases) {
    std::vector<Stop> stops;
    const auto place = [&](double v) { return c.ratio ? std::log(v / c.low) / std::log(c.high / c.low) : (v - c.low) / (c.high - c.low); };
    for (std::size_t i = 0; i < c.at.size(); ++i)
      for (const double p : {place(c.at[i]), i + 1 < c.at.size() ? place(c.at[i + 1]) : 1.}) stops.push_back({p, inks[i % 4]});
    const ColourScale s = scale_of(stops, S::Interpolation::OkLab, c.ratio ? S::ScaleSpacing::Ratio : S::ScaleSpacing::Even);
    for (std::size_t i = 1; i < c.at.size(); ++i) {
      SCOPED_TRACE(std::to_string(c.at[i]) + " from " + std::to_string(c.low) + " to " + std::to_string(c.high));
      const float v = float(c.at[i]), below = std::nextafter(v, -1e30f);
      const Colour &greater = inks[(c.high < c.low ? i - 1 : i) % 4], &smaller = inks[(c.high < c.low ? i : i - 1) % 4];
      near(s.colour(v, c.low, c.high), greater);
      near(s.colour(c.at[i], c.low, c.high), greater);
      near(s.colour(below, c.low, c.high), smaller);
    }
  }
}

/// A graph over Param 0 to 2, the value and the two ends, with the four components of the colour.
struct Leaf {
  Builder b;
  std::vector<U> outputs;
  explicit Leaf(const ColourScale& s) {
    const auto held = std::make_shared<const ColourScale>(s);
    for (U k = 0; k < 4; ++k)
      outputs.push_back(b.scale_color(std::make_shared<const ScaleReading>(ScaleReading{held, k}), k, b.param(0), b.param(1), b.param(2)).id);
  }
  static Program compiled(const Graph& g, std::span<const U> outputs) {
    std::string error;
    auto p = Program::compile(g, outputs, 3, error);
    EXPECT_TRUE(p) << error;
    return *p;
  }
  Program program() const { return compiled(b.graph, outputs); }
  Program written() const {
    std::vector<U> at = outputs;
    const Graph g = without_scales(b.graph, at);
    EXPECT_FALSE(std::any_of(g.nodes.begin(), g.nodes.end(), [](const ExprNode& n) { return n.op == ExprOp::ScaleColor; }));
    std::string error;
    EXPECT_FALSE(validate(g, error).empty()) << error;
    return compiled(g, at);
  }
};

std::vector<ColourScale> every_kind() {
  std::vector<ColourScale> out;
  for (const auto& stops : {kFour, kBands, std::vector<Stop>{{.5, {.2, .4, .6}}}, std::vector<Stop>{{0, {0, 0, 0}}, {0, {1, 1, 1}}, {1, {0, 0, 0}}, {1, {.3, .3, .3}}}})
    for (const auto mix : {S::Interpolation::Encoded, S::Interpolation::Linear, S::Interpolation::OkLab})
      for (const auto spacing : {S::ScaleSpacing::Even, S::ScaleSpacing::Ratio})
        for (const auto& none : {std::optional<Colour>{}, std::optional<Colour>{{.5, .4, .3}}}) out.push_back(scale_of(stops, mix, spacing, none));
  return out;
}

TEST(Scales, TheLeafIsTheScaleAndSoIsWhatAKernelRunsInItsPlace) {
  std::mt19937_64 rng(3);
  std::uniform_real_distribution<double> any(-2, 12);
  for (const ColourScale& s : every_kind()) {
    const Leaf leaf(s);
    const Program p = leaf.program(), w = leaf.written();
    for (int k = 0; k < 400; ++k) {
      std::array<double, 3> x{any(rng), any(rng), any(rng)};
      if (k % 7 == 0) x[1] = x[2];
      if (k % 11 == 0) x[0] = std::array<double, 5>{NAN, INFINITY, -INFINITY, 0, -1}[k / 11 % 5];
      if (k % 29 == 0) x[1] = NAN;
      if (k % 31 == 0) x[0] = k % 2 ? 2e30 : -2e30;
      const auto want = s.colour(x[0], x[1], x[2]);
      double got[4], in_ops[4];
      p.evaluate(Point{0, x}, got), w.evaluate(Point{0, x}, in_ops);
      const double t = s.place(x[0], x[1], x[2]);
      const bool at_edge = std::any_of(s.stops().begin(), s.stops().end(), [&](const auto& stop) { return std::fabs(stop.place - t) < 1e-9; });
      for (int c = 0; c < 4; ++c) {
        ASSERT_TRUE(got[c] == want[std::size_t(c)] || (std::isnan(got[c]) && std::isnan(want[std::size_t(c)])));
        if (std::isnan(want[std::size_t(c)])) ASSERT_TRUE(std::isnan(in_ops[c]));
        else if (!at_edge || t == 0 || t == 1) ASSERT_NEAR(in_ops[c], want[std::size_t(c)], 1e-9) << "at " << t;
      }
    }
  }
}

TEST(Scales, ItsSlopeIsHowTheColourChangesAndItsBoundsHoldIt) {
  std::mt19937_64 rng(5);
  std::uniform_real_distribution<double> any(.5, 9), unit(0, 1);
  int checked = 0;
  for (const ColourScale& s : every_kind()) {
    const Program p = Leaf(s).program();
    for (int k = 0; k < 200; ++k) {
      const std::array<double, 3> x{any(rng), any(rng), any(rng)};
      const double t = s.place(x[0], x[1], x[2]), step = 1e-6;
      Dual d[4];
      p.evaluate(Point{0, x}, std::span<Dual>(d));
      const auto far = [&](const ColourScale::Stop& stop) { return std::fabs(stop.place - t) > 1e-4; };
      if (std::all_of(s.stops().begin(), s.stops().end(), far) && std::fabs(x[1] - x[2]) > .1 && t > 1e-4 && t < 1 - 1e-4)
        for (int axis = 0; axis < 3; ++axis) {
          std::array<double, 3> lo = x, hi = x;
          lo[std::size_t(axis)] -= step, hi[std::size_t(axis)] += step;
          double a[4], b[4];
          p.evaluate(Point{0, lo}, a), p.evaluate(Point{0, hi}, b);
          for (int c = 0; c < 4; ++c) {
            const double slope = (b[c] - a[c]) / (2 * step);
            ASSERT_NEAR(d[c].d[std::size_t(axis)], slope, 1e-4 * (1 + std::fabs(slope))) << "at " << t << " along " << axis;
            ++checked;
          }
        }
      Interval box[3], out[4];
      for (std::size_t a = 0; a < 3; ++a) box[a] = Interval::of(x[a], x[a] + (rng() % 3 ? unit(rng) : 0));
      p.evaluate(Box{Interval::point(0), box}, std::span<Interval>(out));
      for (int n = 0; n < 8; ++n) {
        std::array<double, 3> y;
        for (std::size_t a = 0; a < 3; ++a) y[a] = box[a].lo + (box[a].hi - box[a].lo) * unit(rng);
        double v[4];
        p.evaluate(Point{0, y}, v);
        for (int c = 0; c < 4; ++c) ASSERT_TRUE(out[c].contains(v[c])) << v[c];
      }
    }
  }
  EXPECT_GT(checked, 5000);
}

// ------------------------------------------------------------------ in a package

U square(Package& s) {
  const U n = s.path(0, unit_square());
  s.base(n, P::FillOpacity, constant({1}));
  return n;
}
std::string said_of(const std::function<void(Rows&)>& with) {
  Rows s;
  with(s);
  ir::Diagnostics d;
  ir::build_package(s.wire(), d);
  return messages(d);
}

TEST(Scales, AFrameHasTheColourOfTheRangeOfItsMoment) {
  Rows s;
  const U scale = s.color_scale(kFour, {0, 40}), n = square(s), rows = s.table(3);
  s.tween(scale, P::ScaleRange, 0, constant({0, 40}), constant({0, 80}));  // over the whole second
  const E v = s.b.constant(30);
  std::vector<U> outputs;
  for (U k = 0; k < 3; ++k) outputs.push_back(s.scale_color(scale, v, k).id);
  s.base(n, P::FillColor, expr(outputs));
  s.constants(rows, "speed", Kind::Number, 1, {4, 400, -1});
  const E speed = sqrt(s.b.column(s.reads(rows, 0)));  // which the last row has none of
  s.formula(rows, "tint", {s.scale_color(scale, speed, 0), s.scale_color(scale, speed, 3)});
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const ColourScale want = scale_of(kFour);
  for (const std::int64_t f : {0, 15, 30, 45, 59}) {
    const EvaluatedScene scene = e->evaluate(e->grid().frame_start(f));
    const double high = scene.nodes[scale][P::ScaleRange][1];
    EXPECT_NEAR(high, 40 + 40 * f / 60.0, 1);
    const auto at = want.at(want.place(30, 0, high));
    for (std::size_t k = 0; k < 3; ++k) EXPECT_EQ(scene.nodes[n][P::FillColor][k], at[k]) << f;
  }
  // By the row, and what its key and its kernel hold of it: the colours, and no scale.
  const ir::Container& c = *built->container;
  const PackageResources resources{[&c](U i) { return c.resource(i); }, U(c.resources.size())};
  const Graph graph = package_graph(*c.package(), resources);
  std::string error;
  const auto tables = RowTables::open(*c.package(), graph, resources, error);
  ASSERT_TRUE(tables) << error;
  const double reads[2] = {0, 40};
  const RowTables::Instant now{0, reads};
  for (U row = 0; row < 3; ++row) {
    double got[2];
    ASSERT_TRUE(tables->value(rows, 1, row, now, got));
    const auto at = want.at(want.place(std::array{2.0, 20.0, double(NAN)}[row], 0, 40));
    EXPECT_TRUE(got[0] == at[0] || (std::isnan(got[0]) && std::isnan(at[0]))) << row;
    EXPECT_EQ(got[1], at[3]) << row;
  }
  const double wider[2] = {0, 80};
  EXPECT_NE(tables->key(rows, 1, now), tables->key(rows, 1, RowTables::Instant{0, wider}));
}

/// Where a scale's edges lie at a moment is worked out once for all rows, in 64 bits, and handed to who works them out.
TEST(Scales, AKernelIsHandedTheEdgesOfTheMoment) {
  Rows s;
  const U scale = s.color_scale({{0, {1, 0, 0}}, {3.0 / 11, {1, 0, 0}}, {3.0 / 11, {0, 1, 0}}, {1, {0, 1, 0}}}, {0, 11}), rows = s.table(3);
  s.tween(scale, P::ScaleRange, 0, constant({0, 11}), constant({0, 22}));
  s.constants(rows, "value", Kind::Number, 1, {1, 3, 5});
  s.formula(rows, "red", {s.scale_color(scale, s.b.column(s.reads(rows, 0)), 0)});
  s.formula(rows, "green", {s.scale_color(scale, s.b.column(s.reads(rows, 0)), 1) + s.b.time()});
  const auto built = build(s);
  ASSERT_TRUE(built);
  const ir::Container& c = *built->container;
  const PackageResources resources{[&c](U i) { return c.resource(i); }, U(c.resources.size())};
  std::string error;
  auto tables = RowTables::open(*c.package(), package_graph(*c.package(), resources), resources, error);
  ASSERT_TRUE(tables) << error;
  const auto kept = std::make_shared<const RowTables>(std::move(*tables));
  const U wanted[] = {1, 2};
  const auto ask = std::make_shared<const RowAsk>(kept->keeping(rows, wanted));
  for (const double high : {11., 22., 0., -5.}) {
    const double reads[2] = {0, high};
    const RowTables::Instant now{FrameGrid{30, 1}.frame_start(15), reads};
    const RowWork w = RowTables::work(kept, ask, std::span(&now, 1));
    std::size_t next = 0;
    for (const auto& v : ask->plan.values) {
      if (v.of != RowPlan::Value::Of::Formula) continue;
      ASSERT_TRUE(v.ahead);
      // What a kernel works out of its leaves, here in 64 bits: the same colours as the table's own.
      const std::vector<double> leaves(w.leaves.begin() + std::ptrdiff_t(next), w.leaves.begin() + std::ptrdiff_t(next + v.leaves.size()));
      next += v.leaves.size();
      Graph g = *v.graph;
      U nth = 0;
      for (ExprNode& n : g.nodes)
        if (n.op == ExprOp::Column) n = {.op = ExprOp::Param, .type = ExprType::F64, .index = 0};
        else if (n.op == ExprOp::Time || n.op == ExprOp::Read) n = {.op = ExprOp::Read, .type = ExprType::F64, .index = nth++};
      ASSERT_EQ(nth, v.leaves.size());
      if (high == 11) EXPECT_TRUE(std::find(leaves.begin(), leaves.end(), 3.) != leaves.end()) << "the edge";
      const auto p = Program::compile(g, v.outputs, 1, error);
      ASSERT_TRUE(p) << error;
      for (U row = 0; row < 3; ++row) {
        double got, want;
        const double value[1] = {double(1 + 2 * row)};
        p->evaluate(Point{.time = 0, .params = value, .reads = leaves}, {&got, 1});
        ASSERT_TRUE(kept->value(rows, v.column, row, now, {&want, 1}));
        EXPECT_NEAR(got, want, 1e-6) << value[0] << " of " << high;
      }
    }
    EXPECT_EQ(next, w.leaves.size());
  }
  const double narrow[2] = {0, 11}, wide[2] = {0, 22};
  EXPECT_NE(kept->key(rows, 1, {0, narrow}), kept->key(rows, 1, {0, wide}));
}

TEST(Scales, WhatDoesNotHoldTogetherIsRefusedByName) {
  const auto says = [](const std::string& what, const std::function<void(Rows&, U)>& with, bool none = false) {
    const std::string said = said_of([&](Rows& s) { with(s, s.color_scale(kFour, {0, 40}, S::ScaleSpacing::Even, none ? std::optional(Colour{1, 1, 1}) : std::nullopt)); });
    if (what.empty()) EXPECT_EQ(said, "");
    else EXPECT_NE(said.find(what), std::string::npos) << what << "\nsaid: " << said;
  };
  const auto of = [](Rows& s, U n) -> S::ColorScaleT& { return *s.pkg->composition->nodes[n]->kind.AsColorScale(); };
  const auto wears = [](Rows& s, U scale) -> S::ColorByT& {
    const E u = s.b.param(0), v = s.b.param(1);
    const U n = s.surface(0, u, v, u * v, 5);
    s.camera();
    auto c = std::make_unique<S::ColorByT>();
    c->scale = scale;
    auto& to = s.pkg->composition->nodes[n]->kind.AsSurface()->color_by;
    to = std::move(c);
    return *to;
  };
  says("", [](Rows&, U) {});
  says("", [&](Rows& s, U n) { wears(s, n); });
  says("", [](Rows& s, U n) { s.tween(n, P::ScaleRange, 0, constant({0, 40}), constant({0, 80})); });
  says("the colours of the scale ColorScale", [](Rows& s, U n) { s.tween(n - 1, P::FillColor, 0, constant({0, 0, 0}), constant({1, 1, 1})); });
  says("its range can be animated", [](Rows& s, U n) { s.tween(n - 1, P::StopOffset, 0, constant({1}), constant({.9})); });
  says("give the scale a list of its own", [&](Rows& s, U n) { s.tween(n - 1, P::Opacity, 0, constant({1}), constant({0})); });
  says("is not opaque", [&](Rows& s, U n) { of(s, n).stops = s.stop_list({{0, {1, 1, 1}, .5}}); });
  says("has no colours", [&](Rows& s, U n) { of(s, n).stops = s.stop_list({}); });
  says("has no StopList", [&](Rows& s, U n) { of(s, n).stops = 0xFFFFFFFFu; });
  says("a gradient's stops are a StopList", [&](Rows& s, U n) { of(s, n).stops = square(s); });
  says("colour of what has no value stands still", [](Rows& s, U n) { s.tween(n, P::FillColor, 0, constant({0, 0, 0}), constant({1, 1, 1})); }, true);
  says("is a ColorScale's", [](Rows& s, U) { s.base(square(s), P::ScaleRange, constant({0, 1})); });
  says("which is no ColorScale", [&](Rows& s, U) { wears(s, square(s)); });
  says("a range of its own beside it", [&](Rows& s, U n) { wears(s, n).high = 1; });
  says("a range of its own beside it", [&](Rows& s, U n) { wears(s, n).palette = {S::PaletteStop(0, S::Vec3(0, 0, 1))}; });
  says("it has one column, a colour and its opacity", [&](Rows& s, U n) { s.base(square(s), P::Opacity, expr({s.scale_color(n, s.b.time(), 4).id})); });
  says("which has colours by value", [&](Rows& s, U n) {
    const U rows = s.table(2);
    s.formula(rows, "x", {s.b.column(s.reads(n, 0), s.b.constant(0))});
  });
  says("which is no ColorScale", [&](Rows& s, U) {
    const U rows = s.table(2);
    s.constants(rows, "x", Kind::Number, 1, {1, 2});
    s.base(square(s), P::Opacity, expr({s.scale_color(rows, s.b.time(), 0).id}));
  });
}

// ------------------------------------------------------------------ chance

/// The shader module's words (shaders/package/palladion/shader.slang random), three numbers at a time.
double shaders(U seed, U number, std::array<std::int32_t, 3> cell) {
  std::array<U, 3> v{U(cell[0]) ^ seed, U(cell[1]) ^ (number * 0x9e3779b9u), U(cell[2]) ^ (seed * 0x85ebca6bu + number)};
  for (U& x : v) x = x * 1664525u + 1013904223u;
  const auto mix = [&] { v = {v[0] + v[1] * v[2], v[1] + v[2] * v[0], v[2] + v[0] * v[1]}; };
  mix();
  for (U& x : v) x ^= x >> 16;
  mix();
  return double(float(v[0] >> 8) * 0x1p-24f);
}

TEST(Chance, IsTheShaderModulesOfTheNearestWholeNumbers) {
  Builder b;
  const E n[3] = {b.param(0), b.param(1), b.param(2)};
  std::mt19937_64 rng(9);
  for (const U seed : {0u, 1u, 7u, 0xFFFFFFFFu, U(rng())}) {
    std::vector<U> outputs;
    for (std::size_t k = 1; k <= 3; ++k) outputs.push_back(b.random(seed, {n, k}).id);
    std::string error;
    const auto p = Program::compile(b.graph, outputs, 3, error);
    ASSERT_TRUE(p) << error;
    for (int trial = 0; trial < 500; ++trial) {
      std::array<std::int32_t, 3> cell;
      for (auto& c : cell) c = trial % 3 ? std::int32_t(rng() % 2000) - 1000 : std::int32_t(rng());
      const std::array<double, 3> x{cell[0] + .49, cell[1] - .5, double(cell[2]) + 0x1p32 * (trial % 5)};
      double got[3];
      p->evaluate(Point{0, x}, got);
      EXPECT_EQ(got[0], shaders(seed, 0, {cell[0], 0, 0}));
      EXPECT_EQ(got[1], shaders(seed, 0, {cell[0], cell[1], 0}));
      EXPECT_EQ(got[2], shaders(seed, 0, cell));
    }
    double got[3];
    p->evaluate(Point{0, std::array<double, 3>{1, NAN, 3}}, got);
    EXPECT_FALSE(std::isnan(got[0]));
    EXPECT_TRUE(std::isnan(got[1]) && std::isnan(got[2]));
  }
}

TEST(Chance, ManyRowsAreSpreadEvenlyAndHaveNoPattern) {
  Builder b;
  const E n = b.param(0), m = b.param(1);
  constexpr int kRows = 100000, kBins = 100;
  for (const U seed : {0u, 1u, 2u, 12345u}) {
    const E one[1] = {n}, two[2] = {n, m};
    const std::vector<U> outputs{b.random(seed, one).id, b.random(seed, two).id, b.random(seed + 1, one).id};
    std::string error;
    const auto p = Program::compile(b.graph, outputs, 2, error);
    ASSERT_TRUE(p) << error;
    std::vector<std::array<double, 3>> r(kRows);
    for (int i = 0; i < kRows; ++i) p->evaluate(Point{0, std::array<double, 2>{double(i), double(i % 317)}}, r[std::size_t(i)]);
    for (std::size_t of = 0; of < 3; ++of) {
      std::vector<int> bins(kBins, 0), pairs(kBins, 0);
      double sum = 0, squares = 0;
      for (int i = 0; i < kRows; ++i) {
        const double v = r[std::size_t(i)][of], next = r[std::size_t((i + 1) % kRows)][of];
        ASSERT_TRUE(v >= 0 && v < 1);
        sum += v, squares += v * v, ++bins[std::size_t(v * kBins)], ++pairs[std::size_t(v * 10) * 10 + std::size_t(next * 10)];
      }
      EXPECT_NEAR(sum / kRows, .5, 4 / std::sqrt(12.0 * kRows));
      EXPECT_NEAR(squares / kRows, 1.0 / 3, .004);
      double spread = 0, beside = 0;  // chi squared, each of 99 degrees of freedom: 99 with a deviation of 14
      const double each = double(kRows) / kBins;
      for (const int c : bins) spread += (c - each) * (c - each) / each;
      for (const int c : pairs) beside += (c - each) * (c - each) / each;
      EXPECT_LT(spread, 99 + 5 * 14.1) << of;
      EXPECT_LT(beside, 99 + 5 * 14.1) << of;
    }
    double together = 0;  // two seeds have nothing to do with each other
    for (const auto& x : r) together += (x[0] - .5) * (x[2] - .5);
    EXPECT_LT(std::fabs(together / kRows * 12), 5 / std::sqrt(double(kRows)));
  }
}

}  // namespace
}  // namespace palladion::eval::test
