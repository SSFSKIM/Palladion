// Tables of rows (package.fbs Table) from a package to a row's values at an instant: how samples mix, which rows are there,
// what a formula reads, what a column's key holds, and what is refused by name.
#include <gtest/gtest.h>

#include <cmath>
#include <functional>
#include <string>
#include <vector>

#include "palladion/eval/tables.h"
#include "rig_build.h"
#include "table_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;

/// The tables of a built package.
struct Open {
  std::unique_ptr<Built> built;
  std::optional<RowTables> tables;
  std::vector<double> reads;

  explicit Open(Rows& s, bool scene = true) : built(build(s)) {
    if (!built) return;
    const ir::Container& c = *built->container;
    const PackageResources resources{[&c](std::uint32_t i) { return c.resource(i); }, std::uint32_t(c.resources.size())};
    std::string error;
    tables = RowTables::open(*c.package(), package_graph(*c.package(), resources), resources, error);
    EXPECT_TRUE(tables) << error;
    if (scene) EXPECT_TRUE(evaluator(*built)) << "a scene that has a table opens";
  }
  std::vector<double> value(std::uint32_t node, std::uint32_t column, std::uint32_t row, double at, std::size_t width = 1) {
    std::vector<double> out(width, NAN);
    return tables->value(node, column, row, instant(at), out) ? out : std::vector<double>{};
  }
  ir::Hash key(std::uint32_t node, std::uint32_t column, double at) { return tables->key(node, column, instant(at)); }
  RowTables::Instant instant(double at) const { return {std::int64_t(std::nearbyint(at * double(kStep))), reads}; }
};

void near(const std::vector<double>& got, const std::vector<double>& want, double most = 1e-12) {
  ASSERT_EQ(got.size(), want.size());
  for (std::size_t i = 0; i < got.size(); ++i) EXPECT_NEAR(got[i], want[i], most) << i;
}

TEST(Tables, SamplesMixByTheKindOfTheirColumn) {
  Rows s;
  const auto t = s.table(1);
  using Source = S::ColumnSource;
  s.column(t, "place", Kind::Place, 3, Source::Sampled);
  s.column(t, "turn", Kind::Turn, 4, Source::Sampled);
  s.column(t, "tint", Kind::Color, 3, Source::Sampled);
  s.column(t, "glow", Kind::Light, 4, Source::Sampled);
  s.column(t, "which", Kind::Whole, 1, Source::Sampled);
  const double h = std::sqrt(.5);
  s.samples(t, {{0, 2, 4}, {0, 0, 0, 2}, {0, .5, 1}, {1, 0, 0, 1}, {3}});
  s.samples(t, {{2, 2, 0}, {0, 0, -h, -h}, {1, .5, 0}, {0, 1, 0, 0}, {5}});  // a quarter turn, the other sign
  Open o(s);
  ASSERT_TRUE(o.tables);
  near(o.value(t, 0, 0, .25, 3), {.5, 2, 3});
  // The shorter way: the mix of (0, 0, 0, 1) and (0, 0, h, h), of length 1. An eighth of a turn at the middle.
  near(o.value(t, 1, 0, .5, 4), {0, 0, std::sin(M_PI / 8), std::cos(M_PI / 8)});
  near(o.value(t, 1, 0, 0, 4), {0, 0, 0, 1});  // made of length 1
  near(o.value(t, 2, 0, .5, 3), {.5, .5, .5});
  near(o.value(t, 3, 0, .5, 4), {1, 0, 0, .5});  // what has no alpha gives no colour
  EXPECT_EQ(o.value(t, 4, 0, .99), std::vector<double>{3});
  EXPECT_EQ(o.value(t, 4, 0, 1), std::vector<double>{5});
  near(o.value(t, 0, 0, -3, 3), {0, 2, 4});
  near(o.value(t, 0, 0, 90, 3), {2, 2, 0});
  EXPECT_TRUE(o.value(t, 0, 1, 0, 3).empty()) << "a row past the last";
}

TEST(Tables, ARateMakesTheWaySmooth) {
  Rows s;
  const auto t = s.table(1);
  s.column(t, "place", Kind::Place, 2, S::ColumnSource::Sampled).rate = 1;
  s.column(t, "speed", Kind::Number, 2, S::ColumnSource::Sampled);
  s.column(t, "turn", Kind::Turn, 4, S::ColumnSource::Sampled).rate = 3;
  s.column(t, "spin", Kind::Number, 3, S::ColumnSource::Sampled);
  // A throw, x = 6 t and y = 3 t - 5 t^2, and a turn of 4 radians a second about a slanted axis; two samples 1/24 s apart.
  const double h = 1.0 / 24, w = 4, a[3] = {.6, 0, .8};
  const auto y = [](double t) { return 3 * t - 5 * t * t; };
  const auto q = [&](double t, double sign) {
    const double k = std::sin(w * t / 2) * sign;
    return std::vector<double>{a[0] * k, a[1] * k, a[2] * k, std::cos(w * t / 2) * sign};
  };
  s.samples(t, {{0, 0}, {6, 3}, q(0, 1), {w * a[0], 0, w * a[2]}});
  s.samples(t, {{6 * h, y(h)}, {6, 3 - 10 * h}, q(h, -1), {w * a[0], 0, w * a[2]}});
  Open o(s);
  ASSERT_TRUE(o.tables);
  for (const double at : {0., .2, .5, .9, 1.}) {
    const double seconds = at * h;
    near(o.value(t, 0, 0, at, 2), {6 * seconds, y(seconds)}, 1e-9);
    near(o.value(t, 2, 0, at, 4), q(seconds, at == 1 ? -1 : 1), 1e-6);  // a sample is as it was given, either sign
  }
}

TEST(Tables, WhatANodeIsMayBeARowsOfATable) {
  Rows s;
  const auto t = s.table(2);
  s.column(t, "place", Kind::Place, 3, S::ColumnSource::Sampled).rate = 1;
  s.column(t, "speed", Kind::Number, 3, S::ColumnSource::Sampled);
  s.samples(t, {{0, 0, 0, 1, 1, 1}, {0, 0, 0, 0, 0, 0}});
  s.samples(t, {{0, 0, 0, 1, 3, 1}, {0, 0, 0, 0, 0, 0}});
  s.along(t, s.b.time());
  const auto g = s.group(), under = s.group(g);
  const auto of = [&](std::uint32_t k) { return s.b.column(s.reads(t, 0, k), s.b.constant(1)); };
  s.base(g, P::Translation, expr({of(0).id, (of(1) + 1).id, of(2).id}));
  s.t().root = s.frames(100);
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (const double at : {0., .5, 1., 7.}) {
    const auto now = e->evaluate(std::int64_t(at * double(kStep)));
    EXPECT_NEAR(now.nodes[under].world[13], at == 0 ? 2 : at == .5 ? 3 : 4, 1e-12) << at;
    EXPECT_NEAR(now.nodes[under].world[12], 1, 1e-12);
  }
  EXPECT_FALSE(e->stands_still(under));
}

TEST(Tables, ARigMayBeToldARowsNumbers) {
  Rows s;
  s.camera(), s.light();
  const auto t = s.table(2);
  s.column(t, "bend", Kind::Number, 1, S::ColumnSource::Sampled);
  s.samples(t, {{5, .2}});
  s.samples(t, {{5, .6}});
  s.along(t, s.b.time());
  const auto [rig, mesh] = add_bent(s, s.b.column(s.reads(t, 0), s.b.constant(1)));
  s.t().root = s.frames(100);
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (const auto& [at, angle] : {std::pair{0., .2}, {.5, .4}, {1., .6}, {5., .6}}) {
    const auto now = e->evaluate(std::int64_t(at * double(kStep)));
    ASSERT_TRUE(now.nodes[mesh].geometry.bent);
    EXPECT_NEAR(now.nodes[mesh].geometry.bent->at(12 + 5), std::sin(angle), 1e-6) << at;
  }
}

TEST(Tables, ARowComesWholeAndGoesAtTheNextSample) {
  Rows s;
  const auto t = s.table(4);
  s.of(t).numbers = std::make_unique<S::ResourceRef>(s.ref(list({7, 9, 0, 40})));
  s.column(t, "place", Kind::Number, 1, S::ColumnSource::Sampled);
  s.constants(t, "size", Kind::Number, 1, {1, 2, 3, 4});
  const std::vector<std::uint32_t> first{0, 2}, then{2, 3};
  s.samples(t, {{10, 20}}, 1, &first);
  s.samples(t, {{30, 40, 50, 60}}, 2, &then);
  s.samples(t, {{0, 1, 2, 3}});
  Open o(s);
  ASSERT_TRUE(o.tables);
  EXPECT_EQ(o.value(t, 0, 0, .75), std::vector<double>{10}) << "row 0 is not in the next sample and keeps its value";
  EXPECT_TRUE(o.value(t, 0, 0, 1).empty()) << "and is gone at its moment";
  EXPECT_EQ(o.value(t, 0, 2, .5), std::vector<double>{25});
  EXPECT_TRUE(o.value(t, 0, 3, .99).empty());
  EXPECT_EQ(o.value(t, 0, 3, 1), std::vector<double>{40});
  EXPECT_EQ(o.value(t, 0, 3, 1.5), std::vector<double>{50}) << "the two samples of one entry";
  EXPECT_EQ(o.value(t, 0, 3, 2.5), std::vector<double>{31.5}) << "from one entry to the next";
  EXPECT_EQ(o.value(t, 1, 3, 1), std::vector<double>{4}) << "a constant is a row's, whichever are there";
  EXPECT_TRUE(o.value(t, 1, 3, 0).empty());
  EXPECT_EQ(o.tables->table(t)->number(3), 40u);
}

TEST(Tables, AFormulaReadsItsRowOtherRowsAndTheScene) {
  Rows s;
  const auto t = s.table(3), edges = s.table(2);
  auto& b = s.b;
  s.of(t).numbers = std::make_unique<S::ResourceRef>(s.ref(list({5, 6, 9})));
  s.constants(t, "size", Kind::Number, 1, {1, 10, 100});
  const E size = b.column(s.reads(t, 0)), row = b.param(0), number = b.param(1);
  s.formula(t, "place", {size * b.time() + row, number * b.read(0)}, Kind::Place);
  const auto beside = s.reads(t, 1, 0);
  s.formula(t, "before", {b.column(beside, row - 1)});
  s.constants(edges, "from", Kind::Whole, 1, {2, 0});
  s.formula(edges, "end", {b.column(beside, b.column(s.reads(edges, 0)) + .4), b.column(s.reads(t, 0, kRowNumber), b.constant(1.5))});
  const auto tracker = s.group();
  s.base(tracker, P::Translation, constant({4, 0, 0}));
  auto read = std::make_unique<S::ReadT>();
  read->node = tracker, read->channel = S::ReadChannel::Property, read->property = P::Translation;
  s.pkg->composition->reads.push_back(std::move(read));
  Open o(s);
  ASSERT_TRUE(o.tables);
  o.reads = {4};
  near(o.value(t, 1, 2, 12, 2), {100 * .5 + 2, 9 * 4});
  EXPECT_EQ(o.value(t, 2, 1, 12), std::vector<double>{.5});
  EXPECT_TRUE(std::isnan(o.value(t, 2, 0, 12)[0])) << "there is no row before the first";
  near(o.value(edges, 1, 0, 12, 2), {52, 9});  // the nearest row, that of 1.5 the one after it
}

TEST(Tables, ATurnOfAFormulaHasLengthOneAndALongWayRoundCostsNoMore) {
  Rows s;
  auto& b = s.b;
  const auto t = s.table(1);
  s.formula(t, "turn", {b.constant(0), b.constant(0), b.constant(3), b.constant(4)}, Kind::Turn);
  // Each reads all three numbers of the one before it, so a walk leaf by leaf would take 3^40 steps.
  s.formula(t, "0", {b.time(), b.param(0), b.constant(1)}, Kind::Place);
  for (std::uint32_t k = 1; k < 40; ++k) {
    const E x = b.column(s.reads(t, k, 0)), y = b.column(s.reads(t, k, 1)), z = b.column(s.reads(t, k, 2));
    s.formula(t, std::to_string(k), {y, z, x}, Kind::Place);
  }
  Open o(s);
  ASSERT_TRUE(o.tables);
  near(o.value(t, 0, 0, 0, 4), {0, 0, .6, .8});
  near(o.value(t, 40, 0, 24, 3), {1, 0, 1});
  EXPECT_NE(o.key(t, 40, 24), o.key(t, 40, 25));
}

TEST(Tables, EachStandsAlongItsSamplesWhereItsNodeSays) {
  Rows s;
  const auto t = s.table(1), still = s.table(1), other = s.table(1);
  for (const auto n : {t, other}) s.column(n, "place", Kind::Number, 1, S::ColumnSource::Sampled), s.samples(n, {{0, 1, 2, 3}}, 4);
  s.constants(still, "size", Kind::Number, 1, {7});
  s.formula(t, "both", {s.b.column(s.reads(t, 0)) * 10 + s.b.column(s.reads(other, 0), s.b.constant(0))});
  Open o(s);
  ASSERT_TRUE(o.tables);
  EXPECT_EQ(o.tables->nodes(), (std::vector<std::uint32_t>{t, still, other}));
  const auto at = [&](double first, double third) {
    const std::vector<double> along{first / 24, 0, third / 24};
    double v = NAN;
    EXPECT_TRUE(o.tables->value(t, 1, 0, {0, {}, along}, {&v, 1}));
    return v;
  };
  EXPECT_NEAR(at(3, .5), 30.5, 1e-7);
  EXPECT_NEAR(at(1.5, -4), 15, 1e-7);
  EXPECT_NEAR(at(NAN, 99), 3, 1e-7);
}

TEST(Tables, AKeyHoldsWhatTheValuesFollowFromAlone) {
  const auto film = [](double third, double step = 1, bool rate = false, double speed = 0) {
    auto s = std::make_unique<Rows>();
    const auto t = s->table(2);
    s->of(t).sample_step = std::int64_t(kStep * step);
    s->column(t, "place", Kind::Number, 1, S::ColumnSource::Sampled).rate = rate ? 1 : 0xFFFFFFFF;
    s->column(t, "speed", Kind::Number, 1, S::ColumnSource::Sampled);
    const std::vector<double> v{speed, speed};
    s->samples(t, {{0, 1}, v});
    s->samples(t, {{5, 6}, v});
    s->samples(t, {{third, 6}, v});
    s->samples(t, {{9, 9, 9, 9}, {speed, speed, speed, speed}}, 2);
    s->formula(t, "twice", {s->b.column(s->reads(t, 0)) * 2.0});
    return std::make_unique<Open>(*s, false);
  };
  const auto a = film(5), edited = film(7);
  ASSERT_TRUE(a->tables && edited->tables);
  for (const std::uint32_t c : {0u, 2u}) {
    EXPECT_EQ(a->key(1, c, .5), edited->key(1, c, .5)) << "before the edited sample's neighbour";
    EXPECT_NE(a->key(1, c, 1.5), edited->key(1, c, 1.5));
    EXPECT_NE(a->key(1, c, 2.5), edited->key(1, c, 2.5));
    EXPECT_EQ(a->key(1, c, 3), edited->key(1, c, 3));
    EXPECT_NE(a->key(1, c, .5), a->key(1, c, .25));
    EXPECT_EQ(a->key(1, c, 1.25), a->key(1, c, 1.75)) << "two equal samples are one still thing";
    EXPECT_EQ(a->key(1, c, 3.5), a->key(1, c, 70)) << "and so is the end";
  }
  // The seconds from one sample to the next count where a rate is, and only there.
  const auto wide = film(5, 2);
  EXPECT_EQ(a->key(1, 0, .5), wide->key(1, 0, 1));
  EXPECT_NE(film(5, 1, true, 1)->key(1, 0, .5), film(5, 2, true, 1)->key(1, 0, 1));
  EXPECT_NE(film(5, 1, true, 1)->key(1, 0, .5), film(5, 1, true, 2)->key(1, 0, .5));
  EXPECT_NE(film(5, 1, true, 1)->key(1, 0, 1.5), film(5, 1, true, 1)->key(1, 0, 1.25)) << "it moves between two equal samples";
}

TEST(Tables, AFormulasKeyIsItsOwn) {
  const auto film = [](int before, double factor, bool number) {
    auto s = std::make_unique<Rows>();
    auto& b = s->b;
    for (int k = 0; k < before; ++k) s->group();  // another scene around it
    const E other = sin(b.time() + double(before));
    s->base(0, P::Opacity, expr({(other * 0.0 + 1.0).id}));
    const auto t = s->table(2);
    s->of(t).numbers = std::make_unique<S::ResourceRef>(s->ref(list({3, std::uint32_t(4 + before)})));
    s->formula(t, "still", {b.param(number ? 1 : 0) * factor});
    s->formula(t, "moving", {b.param(0) * b.time()});
    return std::make_pair(std::make_unique<Open>(*s, false), t);
  };
  const auto [a, at] = film(0, 2, false);
  const auto [c, ct] = film(5, 2, false);
  const auto [e, et] = film(0, 3, false);
  ASSERT_TRUE(a->tables && c->tables && e->tables);
  EXPECT_EQ(a->key(at, 0, 0), c->key(ct, 0, 9)) << "whatever else the scene holds, and whenever";
  EXPECT_NE(a->key(at, 0, 0), e->key(et, 0, 0));
  EXPECT_EQ(a->key(at, 1, 7), c->key(ct, 1, 7));
  EXPECT_NE(a->key(at, 1, 7), a->key(at, 1, 8));
  const auto [n, nt] = film(0, 2, true);
  const auto [m, mt] = film(5, 2, true);
  EXPECT_NE(n->key(nt, 0, 0), m->key(mt, 0, 0)) << "the author's numbers count where they are read";
}

TEST(Tables, WhatDoesNotHoldTogetherIsRefusedByName) {
  struct Case {
    const char* what;
    std::function<void(Rows&, std::uint32_t)> change;
    const char* code = "TABLE_INVALID";
  };
  const auto first = [](Rows& s, std::uint32_t t) -> S::ColumnT& { return *s.of(t).columns[0]; };
  const Case cases[] = {
      {"has 0 rows", [](Rows& s, std::uint32_t t) { s.of(t).rows = 0; }},
      {"has 0 rows", [](Rows& s, std::uint32_t t) {
         s.of(t).rows = 0, s.of(t).columns.clear();
         s.of(t).numbers = std::make_unique<S::ResourceRef>(s.ref(list({})));
       }},
      {"with values for 0 columns, and 1 that are sampled",
       [](Rows& s, std::uint32_t t) { s.column(t, "at", Kind::Number, 1, S::ColumnSource::Sampled), s.samples(t, {}); }},
      {"through more than 64 columns", [](Rows& s, std::uint32_t t) {
         for (std::uint32_t k = 0; k < 65; ++k) s.formula(t, std::to_string(k), {s.b.column(s.reads(t, k)) + 1.0});
       }},
      {"what it is between two of its rows", [&](Rows& s, std::uint32_t t) { first(s, t).between = S::SamplesBetween::Curve; }},
      {"which has no name", [&](Rows& s, std::uint32_t t) { first(s, t).name.clear(); }},
      {"\"size\", whose name another column has too", [](Rows& s, std::uint32_t t) { s.constants(t, "size", Kind::Number, 1, {1, 2}); }},
      {"4 wide, which a Place is not", [](Rows& s, std::uint32_t t) { s.constants(t, "at", Kind::Place, 4, std::vector<float>(8)); }},
      {"which is Constant and has no data", [&](Rows& s, std::uint32_t t) { first(s, t).data.reset(); }},
      {"\"size\" holds 3 values in place of 2", [&](Rows& s, std::uint32_t t) { *first(s, t).data = s.ref(numbers({1, 2, 3})); }},
      {"value 1", [&](Rows& s, std::uint32_t t) { *first(s, t).data = s.ref(numbers({1, INFINITY})); }},
      {"in several widths", [&](Rows& s, std::uint32_t t) { *first(s, t).data = s.ref(numbers({1}, {1})); }},
      {"a quaternion without a length, turn 1",
       [](Rows& s, std::uint32_t t) { s.constants(t, "turn", Kind::Turn, 4, {0, 0, 0, 1, 0, 0, 0, 0}); }},
      {"only a sampled Number, Place or Turn has one", [&](Rows& s, std::uint32_t t) { first(s, t).rate = 0; }},
      {"whose rate, column \"size\", is no sampled Number 2 wide",
       [](Rows& s, std::uint32_t t) {
         s.column(t, "at", Kind::Place, 2, S::ColumnSource::Sampled).rate = 0;
         s.samples(t, {{0, 0, 0, 0}});
       }},
      {"has a sampled column and no samples", [](Rows& s, std::uint32_t t) { s.column(t, "at", Kind::Number, 1, S::ColumnSource::Sampled); }},
      {"flicks apart", [](Rows& s, std::uint32_t t) { s.samples(t, {}), s.of(t).sample_step = 0; }},
      {"with values for 1 columns, and 0 that are sampled", [](Rows& s, std::uint32_t t) { s.samples(t, {{1, 2}}); }},
      {"holds 6 twice", [](Rows& s, std::uint32_t t) { s.of(t).numbers = std::make_unique<S::ResourceRef>(s.ref(list({6, 6}))); }},
      {"not ascending or names a row past", [](Rows& s, std::uint32_t t) {
         const std::vector<std::uint32_t> back{1, 0};
         s.samples(t, {}, 1, &back);
       }},
      {"with a formula of 1 values", [](Rows& s, std::uint32_t t) { s.formula(t, "at", {s.b.time()}).width = 2; }},
      {"reads Param 2", [](Rows& s, std::uint32_t t) { s.formula(t, "at", {s.b.param(2)}); }, "PACKAGE_INVALID"},
      {"reads column 9", [](Rows& s, std::uint32_t t) { s.formula(t, "at", {s.b.column(s.reads(t, 9))}); }},
      {"which is no Table", [](Rows& s, std::uint32_t t) { s.formula(t, "at", {s.b.column(s.reads(0, 0))}); }},
      {"reads component 1", [](Rows& s, std::uint32_t t) { s.formula(t, "at", {s.b.column(s.reads(t, 0, 1))}); }},
      {"names no row of it", [](Rows& s, std::uint32_t t) { s.formula(s.table(1), "at", {s.b.column(s.reads(t, 0))}); }},
      {"column \"a\" reads column \"b\" reads column \"a\"",
       [](Rows& s, std::uint32_t t) {
         s.formula(t, "a", {s.b.column(s.reads(t, 2), s.b.param(0) - 1)});
         s.formula(t, "b", {s.b.column(s.reads(t, 1))});
       }},
      {"and none is here: name the row",
       [](Rows& s, std::uint32_t t) { s.base(0, P::Opacity, expr({s.b.column(s.reads(t, 0)).id})); }},
      {"that is not drawn yet",
       [](Rows& s, std::uint32_t t) { s.formula(t, "at", {s.b.time()}), s.base(0, P::Opacity, expr({s.b.column(s.reads(t, 1), s.b.constant(1)).id})); }, "NOT_DRAWN_YET"},
      {"which holds nothing", [](Rows& s, std::uint32_t t) { s.group(t); }},
  };
  for (const Case& c : cases) {
    Rows s;
    const auto t = s.table(2);
    s.constants(t, "size", Kind::Number, 1, {1, 2});
    c.change(s, t);
    ir::Diagnostics d;
    EXPECT_FALSE(ir::build_package(s.wire(), d)) << c.what;
    EXPECT_NE(messages(d).find(c.what), std::string::npos) << c.what << "\n" << messages(d);
    EXPECT_NE(messages(d).find(c.code), std::string::npos) << messages(d);
  }
}

}  // namespace
}  // namespace palladion::eval::test
