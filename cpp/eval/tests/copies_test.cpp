// Copies of nodes for the rows of a table (package.fbs Copies): what a package may state, and what is worked out for all rows.
#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include "palladion/eval/copies.h"
#include "palladion/eval/tables.h"
#include "../src/row_columns.h"
#include "table_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using Of = RowPlan::Value::Of;

/// Two meshes copied for the rows of a table of three.
struct Field : Rows {
  std::uint32_t table, copies, first, second;
  explicit Field(bool two = true) {
    camera();
    table = Rows::table(3);
    constants(table, "at", Kind::Place, 3, {0, 0, 0, 1, 0, 0, 2, 0, 0});
    S::CopiesT c;
    c.table = table, c.place = 0;
    S::NodeKindUnion k;
    k.Set(std::move(c));
    copies = add(std::move(k), 0, "Copies");
    first = mesh(copies), second = two ? mesh(copies) : first;
    if (two) of_copies().which = 1, constants(table, "kind", Kind::Whole, 1, {0, 1, 0});
  }
  S::CopiesT& of_copies() { return *pkg->composition->nodes[copies]->kind.AsCopies(); }
};

TEST(Copies, WhatIsWorkedOutStandsInItsOrder) {
  Field s;
  auto& b = s.b;
  s.of(s.table).numbers = std::make_unique<S::ResourceRef>(s.ref(list({7, 8, 9})));
  s.column(s.table, "seen", Kind::Number, 1, S::ColumnSource::Sampled);  // 2
  const std::vector<std::uint32_t> some{0, 2};
  s.samples(s.table, {{1, 1}}, 1, &some);
  s.samples(s.table, {{0, 1, 1}});
  s.formula(s.table, "phase", {b.param(1) * b.time() + b.column(s.reads(s.table, 2))});                                       // 3
  s.formula(s.table, "way", {b.column(s.reads(s.table, 3)), b.column(s.reads(s.table, 3), b.param(0) - 1), b.param(0)}, Kind::Place);  // 4
  s.of_copies().place = 4;
  s.base(s.first, P::Roughness, expr({(b.column(s.reads(s.table, 3)) * b.constant(.5)).id}));
  const auto built = build(s);
  ASSERT_TRUE(built && built->container);
  ASSERT_TRUE(evaluator(*built));
  const ir::Container& c = *built->container;
  const PackageResources resources{[&c](std::uint32_t i) { return c.resource(i); }, std::uint32_t(c.resources.size())};
  std::string error;
  const Graph graph = package_graph(*c.package(), resources);
  const auto tables = RowTables::open(*c.package(), graph, resources, error);
  ASSERT_TRUE(tables) << error;
  const std::uint32_t rough = tables->own(s.first, P::Roughness);
  EXPECT_EQ(rough, 5u) << "one more column, after the table's own";
  EXPECT_EQ(tables->own(s.second, P::Roughness), kNone);
  double r = 0;
  ASSERT_TRUE(tables->value(s.table, rough, 2, {kFlicksPerSecond / 24, {}}, {&r, 1}));
  EXPECT_NEAR(r, .5 * (9 / 24. + 1), 1e-12);

  const std::vector<std::pair<std::uint32_t, std::uint32_t>> wanted{{s.table, 4}, {s.table, 0}, {s.table, rough}};
  const RowPlan plan = tables->plan(wanted);
  std::string order;
  for (const auto& v : plan.values) order += v.of == Of::Formula ? "f" + std::to_string(v.column) : v.of == Of::Stored ? "s" + std::to_string(v.column) : v.of == Of::Row ? "r" : "n";
  EXPECT_EQ(order, "ns2rf3f4s0f5") << "each after what it reads, each once";
  ASSERT_EQ(plan.wanted.size(), 3u);
  EXPECT_EQ(plan.values[plan.wanted[0]].column, 4u);
  const auto& phase = plan.values[3];
  EXPECT_EQ(phase.after, 0u);
  EXPECT_EQ(plan.values[4].after, 1u);
  EXPECT_EQ(phase.leaves, std::vector<std::uint32_t>{kNone});
  EXPECT_EQ(phase.uses, (std::vector<RowPlan::Value::Use>{{0, 0}, {1, 0}}));
  EXPECT_EQ(phase.itself, 2u) << "a row may be absent";
}

TEST(Copies, ASampleIsGivenIn32BitsFromTheMiddle) {
  Rows s;
  const auto t = s.table(40);
  s.column(t, "at", Kind::Place, 3, S::ColumnSource::Sampled);
  std::vector<double> v;
  const std::vector<std::uint32_t> some{1, 33, 39};
  for (int i = 0; i < 9; ++i) v.push_back(1e6 + i / 1024.);
  s.samples(t, {v}, 1, &some);
  const auto built = build(s);
  ASSERT_TRUE(built && built->container);
  const ir::Container& c = *built->container;
  const PackageResources resources{[&c](std::uint32_t i) { return c.resource(i); }, std::uint32_t(c.resources.size())};
  const RowTable table(*c.package()->composition()->nodes()->Get(t)->kind_as_Table(), resources);
  EXPECT_EQ(table.origin(0), (std::array<double, 3>{1e6, 1e6, 1e6}));
  ASSERT_EQ(table.part_size(0, 0), 9u);
  std::vector<float> f(9);
  table.part(0, 0, f);
  EXPECT_EQ(f[8], 8 / 1024.f);
  std::vector<std::uint32_t> places(table.places_size());
  table.places(0, places);
  EXPECT_EQ(places, (std::vector<std::uint32_t>{2, 0, 1u << 1 | 1u << 7, 1}));
  EXPECT_FALSE(table.all_there(0));
  EXPECT_TRUE(table.ever_absent());
}

TEST(Copies, WhatIsWrongIsRefusedByName) {
  struct Case {
    std::string what;
    std::function<void(Field&)> change;
    std::string code = "COPIES_INVALID";
  };
  // A material one of whose fields is the row's.
  const auto by_row = [](Field& s, std::uint32_t table) {
    const auto shader = s.shader(S::ShaderPoint::SurfaceMaterial, "Stone", "stone"), v = s.shader_value(shader, "rough", {0});
    s.pkg->composition->nodes[v]->properties.clear();
    const E x = s.b.column(s.reads(table, 1)), none = s.b.constant(0);
    s.base(v, P::ShaderElement, expr({x.id, none.id, none.id, none.id}));
    return shader;
  };
  const Case cases[] = {
      {"which is no Table", [](Field& s) { s.of_copies().table = s.copies; }},
      {"which has 2", [](Field& s) { s.of_copies().turn = 7; }},
      {"it is a Turn", [](Field& s) { s.of_copies().turn = 0; }},
      {"it is a Number 1 or 3 wide", [](Field& s) { s.of_copies().size = 1; }},
      {"no column that says which", [](Field& s) { s.of_copies().which = kNone; }},
      {"has nothing below it to copy", [](Field& s) {
         S::CopiesT c;
         c.table = s.table;
         S::NodeKindUnion k;
         k.Set(std::move(c));
         s.add(std::move(k), 0, "Copies");
       }},
      {"only 3D surfaces, lines in space and groups of them can be copied yet", [](Field& s) { s.camera(s.copies); }, "NOT_DRAWN_YET"},
      {"is a surface given by a formula below", [](Field& s) { s.surface(s.copies, s.b.param(0), s.b.param(1), s.b.constant(0)); }, "NOT_DRAWN_YET"},
      {"wears that shader without being a copy", [&](Field& s) {
         const auto stone = by_row(s, s.table);
         s.pkg->composition->nodes[s.first]->kind.AsSurface()->shader = stone;
         s.pkg->composition->nodes[s.mesh(0)]->kind.AsSurface()->shader = stone;
       }},
      {"is made of that inside without being a copy", [&](Field& s) {
         const auto stone = by_row(s, s.table);
         s.shader_of(stone).point = S::ShaderPoint::Matter;
         s.pkg->composition->nodes[s.first]->kind.AsSurface()->shader = stone;
         S::NodeKindUnion k;
         k.Set(S::InsideT{});
         const auto inside = s.add(std::move(k), 0, "Inside");
         s.pkg->composition->nodes[inside]->kind.AsInside()->shader = stone;
         s.pkg->composition->nodes[s.mesh(0)]->kind.AsSurface()->inside = inside;
       }},
      // Below the Copies, and no surface wears it: nothing reads the value for a copy.
      {"that each copy has its own of", [](Field& s) {
         const auto stone = s.shader(S::ShaderPoint::SurfaceMaterial, "Stone", "stone", s.copies), v = s.shader_value(stone, "rough", {0});
         s.pkg->composition->nodes[v]->properties.clear();
         const E x = s.b.column(s.reads(s.table, 1)), none = s.b.constant(0);
         s.base(v, P::ShaderElement, expr({x.id, none.id, none.id, none.id}));
       }, "NOT_DRAWN_YET"},
      {"has a value of the row of", [&](Field& s) {
         const auto other = s.Rows::table(1);
         s.constants(other, "grey", Kind::Number, 1, {1}), s.constants(other, "greyer", Kind::Number, 1, {1});
         s.pkg->composition->nodes[s.first]->kind.AsSurface()->shader = by_row(s, other);
       }},
      {"has a BaseColor of the row of", [](Field& s) {
         const auto other = s.Rows::table(1);
         s.constants(other, "grey", Kind::Number, 1, {1});
         const E v = s.b.column(s.reads(other, 0));
         s.base(s.first, P::BaseColor, expr({v.id, v.id, v.id}));
       }},
      {"has a Scale that each copy has its own of", [](Field& s) {
         const E v = s.b.column(s.reads(s.table, 1));
         s.base(s.first, P::Scale, expr({v.id, v.id, v.id}));
       }, "NOT_DRAWN_YET"},
      {"and none is here: name the row", [](Field& s) { s.base(0, P::Opacity, expr({s.b.column(s.reads(s.table, 1)).id})); }, "TABLE_INVALID"},
  };
  for (const Case& c : cases) {
    Field s;
    c.change(s);
    ir::Diagnostics d;
    EXPECT_FALSE(ir::build_package(s.wire(), d)) << c.what;
    EXPECT_NE(messages(d).find(c.what), std::string::npos) << c.what << "\n" << messages(d);
    EXPECT_NE(messages(d).find(c.code), std::string::npos) << messages(d);
  }
}

/// A square and a group of another, copied for the rows of a table of three.
struct Flat : Rows {
  std::uint32_t table, copies, square, inner, other;
  Flat() {
    table = Rows::table(3);
    constants(table, "at", Kind::Place, 2, {0, 0, 1, 0, 2, 0});
    constants(table, "kind", Kind::Whole, 1, {0, 1, 0});
    constants(table, "shade", Kind::Number, 1, {.2f, .5f, 1});
    S::CopiesT c;
    c.table = table, c.place = 0, c.which = 1;
    S::NodeKindUnion k;
    k.Set(std::move(c));
    copies = add(std::move(k), 0, "Copies");
    square = path(copies, unit_square());
    inner = group(copies);
    other = path(inner, unit_square());
  }
  S::CopiesT& of_copies() { return *pkg->composition->nodes[copies]->kind.AsCopies(); }
  S::NodeT& of_node(std::uint32_t i) { return *pkg->composition->nodes[i]; }
  E shade() { return b.column(reads(table, 2)); }
  void grey(std::uint32_t node, P id) { base(node, id, id == P::FillColor || id == P::StrokeColor ? expr({shade().id, shade().id, shade().id}) : expr({shade().id})); }
};

TEST(Copies, OfTwoDimensionsHaveWhatTheySay) {
  const std::vector<std::function<void(Flat&)>> all{
      [](Flat&) {},
      [](Flat& s) { s.of_copies().turn = 3, s.constants(s.table, "angle", Kind::Number, 1, {0, 1, 2}); },
      [](Flat& s) { s.of_copies().turn = 3, s.constants(s.table, "turn", Kind::Turn, 4, {0, 0, 0, 1, 0, 0, 0, 1, 1, 0, 0, 1}); },
      [](Flat& s) { s.of_copies().size = 3, s.constants(s.table, "size", Kind::Number, 2, {1, 1, 2, 1, 1, 2}); },
      [](Flat& s) { s.of_copies().place = 3, s.constants(s.table, "at3", Kind::Place, 3, {1, 1, 2, 1, 1, 2, 0, 0, 0}); },
      [](Flat& s) { s.grey(s.square, P::FillColor), s.grey(s.square, P::StrokeOpacity), s.grey(s.other, P::StrokeColor), s.grey(s.other, P::FillOpacity), s.grey(s.inner, P::Opacity), s.grey(s.other, P::Opacity); },
      [](Flat& s) {  // a sampled function: in 2D the processor works it out
        const std::uint32_t r = s.resource(sampled_function(0, 2, 2, {0, 0, 1, 2, 3, 1}));
        const auto t = std::make_shared<SampledTable>();
        t->domain_max = 2, t->dims = 2, t->values = {0, 0, 1, 2, 3, 1};
        s.of_copies().place = 3;
        s.formula(s.table, "along", {s.b.sampled(t, r, s.b.param(0) * .5 + s.b.time(), 0), s.b.sampled(t, r, s.b.param(0) * .5, 1)}, Kind::Place);
      },
  };
  for (std::size_t k = 0; k < all.size(); ++k) {
    Flat s;
    all[k](s);
    const auto built = build(s);
    ASSERT_TRUE(built && built->container) << k;
    EXPECT_TRUE(evaluator(*built)) << k;
  }
}

TEST(Copies, WhatCannotBeCopiedIn2DYetIsRefusedByName) {
  struct Case {
    std::string what;
    std::function<void(Flat&)> change;
    std::string code = "NOT_DRAWN_YET";
  };
  const auto kind = [](auto of) {
    S::NodeKindUnion k;
    k.Set(std::move(of));
    return k;
  };
  const Case cases[] = {
      {"is 2D and stands beside what is of the 3D scene below", [](Flat& s) { s.camera(), s.mesh(s.inner); }},
      {"is a Camera below", [](Flat& s) { s.camera(s.inner); }},
      {"is a Copies below", [&](Flat& s) {
         S::CopiesT c;
         c.table = s.table;
         s.path(s.add(kind(std::move(c)), s.inner, "Copies"), unit_square());
       }},
      {"on PlanarInWorld content", [](Flat& s) { s.camera(), s.of_node(s.copies).embedding = S::Embedding::PlanarInWorld; }},
      {"is PlanarInWorld content below", [](Flat& s) { s.camera(), s.of_node(s.inner).embedding = S::Embedding::PlanarInWorld; }},
      {"clips its group below", [](Flat& s) { s.of_node(s.other).part = S::Part::Clip; }},
      {"; a group around all the copies can be clipped or masked", [](Flat& s) { s.of_node(s.other).part = S::Part::Mask; }},
      {"is a group that shows as one picture", [](Flat& s) { s.of_node(s.inner).isolate = true; }},
      {"; all the copies together can, and what is a fill or a stroke alone can blend by itself", [](Flat& s) { s.of_node(s.inner).blend = S::BlendMode::Multiply; }},
      {"; all the copies together can be", [](Flat& s) { s.of_node(s.other).order_by.emplace_back(s.square, S::OrderSide::InFront); }},
      {"stands before the camera in a way of its own below Copies (node 2), which cannot be copied yet; all the copies together can", [](Flat& s) {
         auto w = std::make_unique<S::WorldLayerT>();
         w->laid_out_at = std::make_unique<S::TimeAnchor>(scene_start());
         s.of_node(s.inner).world.push_back(std::move(w));
         s.base(s.inner, P::Distance, constant({5}));
         s.base(s.camera(), P::VerticalFov, constant({.5}));
       }},
      {"fades as one picture (LayerOpacity)", [](Flat& s) { s.base(s.inner, P::LayerOpacity, constant({.5})); }},
      {"fades as one picture (LayerOpacity)", [](Flat& s) { s.tween(s.inner, P::LayerOpacity, s.frames(5), constant({0}), constant({1})); }},
      {"has a StrokeWidth that each copy has its own of; only the FillColor", [](Flat& s) { s.grey(s.square, P::StrokeWidth); }},
      {"has a FillColor that each copy has its own of; only", [](Flat& s) { s.base(s.inner, P::FillColor, expr({s.shade().id, s.shade().id, s.shade().id})); }},
      {"has a FillColor that each copy has its own of, and a gradient or a picture paints it", [](Flat& s) {
         s.grey(s.square, P::FillColor);
         s.paint_with(s.square, true, s.gradient<S::LinearGradientT>(s.stop_list({{0, {1, 0, 0}}, {1, {0, 0, 1}}}), {0, 0, 0}, {1, 0, 0}));
       }},
      {"is painted by a picture of", [](Flat& s) { s.paint_with(s.square, true, s.soft_picture(s.path(0, unit_square()), {.1, .1})); }},
      {"; a picture of Copies (node 2) shows all the copies", [](Flat& s) { s.paint_with(s.path(0, unit_square()), true, s.soft_picture(s.inner, {.1, .1})); }},
      {"has a FillOpacity that each copy has its own of, and something follows it", [](Flat& s) {
         s.grey(s.square, P::FillOpacity);
         auto r = std::make_unique<S::ReadT>();
         r->node = s.square, r->channel = S::ReadChannel::Property, r->property = P::FillOpacity;
         s.pkg->composition->reads.push_back(std::move(r));
         s.base(s.other, P::StrokeOpacity, expr({s.b.read(0).id}));
       }},
      {"which is one for all copies yet", [](Flat& s) { s.grey(s.other, P::FillColor), s.paint_with(s.square, true, s.soft_picture(s.inner, {.1, .1})); }},
      {"and an animation of it", [](Flat& s) { s.grey(s.square, P::Opacity), s.tween(s.square, P::Opacity, s.frames(5), constant({0}), constant({1})); }},
      {"are drawn yet in 2D", [](Flat& s) { s.of(s.table).rows = kMostFlatCopies + 1, s.of(s.table).columns.clear(), s.of_copies().place = s.of_copies().which = kNone, s.of_node(s.inner).parent = std::int32_t(s.square); }},
      {"it is a Turn or a Number 1 wide", [](Flat& s) { s.of_copies().turn = 0; }, "COPIES_INVALID"},
      {"it is a Place 2 or 3 wide", [](Flat& s) { s.of_copies().place = 1; }, "COPIES_INVALID"},
      {"has a FillColor of 1 values", [](Flat& s) { s.base(s.square, P::FillColor, expr({s.shade().id})); }, "COPIES_INVALID"},
  };
  for (const Case& c : cases) {
    Flat s;
    c.change(s);
    ir::Diagnostics d;
    EXPECT_FALSE(ir::build_package(s.wire(), d)) << c.what;
    EXPECT_NE(messages(d).find(c.what), std::string::npos) << c.what << "\n" << messages(d);
    EXPECT_NE(messages(d).find(c.code), std::string::npos) << messages(d);
  }
}

TEST(Copies, ABlendOfSeveralDrawsIsRefusedWhateverEachCopyHasItsOwnOf) {
  // A mode acts on a node's fill and stroke together, and copies have only the draws. What each copy has its own share of
  // may show, whatever the property would be without it.
  struct Case {
    double fill, stroke, width;
    std::vector<P> own;
    bool drawn;
  };
  for (const Case& c : {Case{.5, 1, .1, {}, false}, {.5, 0, .1, {}, true}, {.5, 1, 0, {}, true}, {0, 1, .1, {}, true},
                        {0, 1, .1, {P::FillOpacity}, false}, {0, 0, .1, {P::FillOpacity}, true}, {0, 1, 0, {P::FillOpacity}, true},
                        {.5, 0, .1, {P::StrokeOpacity}, false}, {0, 0, .1, {P::StrokeOpacity}, true}, {.5, 0, 0, {P::StrokeOpacity}, true},
                        {0, 0, .1, {P::FillOpacity, P::StrokeOpacity}, false}}) {
    Flat s;
    s.of_node(s.square).blend = S::BlendMode::Multiply;
    const auto say = [&](P id, double v) { std::ranges::find(c.own, id) == c.own.end() ? s.base(s.square, id, constant({v})) : s.grey(s.square, id); };
    say(P::FillOpacity, c.fill), say(P::StrokeOpacity, c.stroke), say(P::StrokeWidth, c.width);
    const auto built = build(s);
    ASSERT_TRUE(built && built->container);
    ir::Diagnostics d;
    const std::string what = std::to_string(c.fill) + " " + std::to_string(c.stroke) + " " + std::to_string(c.width) + ", its own " + std::to_string(c.own.size());
    EXPECT_EQ(bool(SceneEvaluator::create(*built->container, d)), c.drawn) << what << "\n" << messages(d);
    if (!c.drawn) EXPECT_NE(messages(d).find("it blends as one picture below"), std::string::npos) << what << "\n" << messages(d);
  }
}

TEST(Copies, AllRowsAtOnceAreEachRowsOwn) {
  Rows s;
  auto& b = s.b;
  const std::uint32_t n = 21;
  const auto t = s.table(n), other = s.table(5);
  std::vector<std::uint32_t> named;
  std::vector<float> at, turns, light;
  for (std::uint32_t r = 0; r < n; ++r) {
    named.push_back(100 - r);
    for (const double v : {.3 * r, -1. * r}) at.push_back(float(v));
    for (const double v : {std::sin(r), .1 * r, -.4, 1.}) turns.push_back(float(v));
    light.push_back(r == 4 ? 0.f : float(r));
  }
  s.of(t).numbers = std::make_unique<S::ResourceRef>(s.ref(list(named)));
  s.constants(t, "at", Kind::Place, 2, at);       // 0
  s.constants(t, "turn", Kind::Turn, 4, turns);   // 1
  s.column(t, "moves", Kind::Place, 2, S::ColumnSource::Sampled);  // 2
  s.column(t, "kind", Kind::Whole, 1, S::ColumnSource::Sampled);   // 3
  const std::vector<std::uint32_t> some{0, 2, 3, 9, 20};
  const auto sample = [&](std::size_t rows, double k) {
    std::vector<std::vector<double>> v(2);
    for (std::size_t r = 0; r < rows; ++r) v[0].push_back(r == 3 ? -0. : k * double(r)), v[0].push_back(k + double(r)), v[1].push_back(double(r % 3));
    return v;
  };
  s.samples(t, sample(n, 1));
  s.samples(t, sample(n, 4));
  s.samples(t, sample(some.size(), 2), 1, &some);
  s.samples(t, sample(n, 3));
  s.constants(other, "light", Kind::Number, 1, {1, 2, 4, 8, 16});  // of the other table
  const E row = b.param(0), number = b.param(1);
  s.formula(t, "phase", {sin(number * b.time()) + b.column(s.reads(t, 2, 0))});                                                   // 4
  s.formula(t, "beside", {b.column(s.reads(t, 4), row + 1) + b.column(s.reads(other, 0), row - 2), b.column(s.reads(t, 0, 1), b.column(s.reads(t, 3), row - 1) + 3.)}, Kind::Number);  // 5
  s.formula(t, "way", {row, b.constant(1), b.column(s.reads(t, 4)), number * .01}, Kind::Turn);                                   // 6
  std::vector<E> sum = b.loop(3, {b.constant(0)}, [&](E k, std::span<const E> x) { return std::vector<E>{x[0] + b.column(s.reads(t, 0, 0), row + k)}; });
  s.formula(t, "sum", {sum[0]});                                                                                                  // 7
  const auto f = std::make_shared<SampledTable>();
  f->domain_max = 20, f->dims = 1, f->values = {0, 5, 1, 7};
  s.formula(t, "along", {b.sampled(f, s.resource(sampled_function(0, 20, 1, f->values)), row + b.time(), 0)});                      // 8
  (void)light;
  const auto built = build(s);
  ASSERT_TRUE(built && built->container);
  const ir::Container& c = *built->container;
  const PackageResources resources{[&c](std::uint32_t i) { return c.resource(i); }, std::uint32_t(c.resources.size())};
  std::string error;
  const Graph graph = package_graph(*c.package(), resources);
  auto opened = RowTables::open(*c.package(), graph, resources, error);
  ASSERT_TRUE(opened) << error;
  const auto tables = std::make_shared<const RowTables>(std::move(*opened));
  std::vector<std::pair<std::uint32_t, std::uint32_t>> wanted;
  for (std::uint32_t k = 0; k < 9; ++k) wanted.push_back({t, k});
  const auto rows = RowColumns::make(tables, graph, wanted, t, error);
  ASSERT_TRUE(rows) << error;
  EXPECT_EQ(rows->by_row(), 1u) << "only the loop that asks for a row of its own is worked out a row at a time";
  EXPECT_EQ(rows->rows(), n);
  RowColumns::Kept kept;
  for (const std::int64_t flicks : {std::int64_t(0), kStep / 3, kStep, kStep + kStep / 2, 2 * kStep, 2 * kStep + 5, 3 * kStep, 9 * kStep, kStep / 3}) {
    const RowTables::Instant at{flicks, {}};
    rows->at(at, kept);
    for (std::uint32_t k = 0; k < 9; ++k)
      for (std::uint32_t r = 0; r < n; ++r) {
        double one[4] = {NAN, NAN, NAN, NAN};
        const bool there = tables->value(t, k, r, at, {one, tables->width(t, k)});
        EXPECT_EQ(std::isnan(rows->values(9, kept)[r]), !there);
        for (std::uint32_t j = 0; j < rows->width(k); ++j) {
          const double x = rows->values(k, kept)[r * rows->width(k) + j];
          EXPECT_TRUE(there ? std::memcmp(&x, &one[j], sizeof x) == 0 || (std::isnan(x) && std::isnan(one[j])) : std::isnan(x))
              << "column " << k << " row " << r << " component " << j << " at " << flicks << ": " << x << " and " << one[j];
        }
      }
  }
}

TEST(Copies, APlaceFromACurvedGridAndTable) {
  Rows s;
  const auto t = s.table(17), g = s.grid({axis(3, 0, 1)});
  const std::vector<double> samples{0, 1, 0};
  s.grid_column(g, "wave", 1, column_data(samples)).between = S::SamplesBetween::Curve;
  flatbuffers::FlatBufferBuilder fbb;
  fbb.Finish(S::CreateSampledFunctionDirect(fbb, 0, 2, 1, &samples, false, S::SamplesBetween::Curve));
  const auto resource = s.resource({fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()});
  const E u = s.b.param(0) / 16.;
  s.formula(t, "place", {s.b.field(nullptr, s.reads(g, 0), std::array{u, s.b.constant(0)}), s.b.sampled(nullptr, resource, u)}, Kind::Place);
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto& c = *built->container;
  const PackageResources resources{[&c](std::uint32_t i) { return c.resource(i); }, std::uint32_t(c.resources.size())};
  std::string error;
  const Graph graph = package_graph(*c.package(), resources);
  auto opened = RowTables::open(*c.package(), graph, resources, error);
  ASSERT_TRUE(opened) << error;
  const auto tables = std::make_shared<const RowTables>(std::move(*opened));
  const std::vector<std::pair<std::uint32_t, std::uint32_t>> wanted{{t, 0}};
  const auto rows = RowColumns::make(tables, graph, wanted, t, error);
  ASSERT_TRUE(rows) << error;
  RowColumns::Kept kept;
  rows->at({0, {}}, kept);
  for (int i = 0; i <= 16; ++i) {
    const double f = i / 16.;
    for (int j = 0; j < 2; ++j) EXPECT_EQ(rows->values(0, kept)[2 * i + j], f + f * f * (1 - f));
  }
}

TEST(Copies, AColumnOfAScalesColoursIsOfTheRangeOfTheMoment) {
  // Where a scale's edges lie is worked out ahead of the rows, so it is no read of the formula's own: the range is reads 0
  // and 1 of the scene, and the formula has a read, a time and two scales of its own besides.
  Rows s;
  auto& b = s.b;
  const std::uint32_t n = 13;
  const std::vector<Package::Stop> stops{{0, {0, 0, .3}}, {3. / 11, {.1, .6, .8}}, {3. / 11, {.95, .9, .2}}, {1, {.8, 0, 0}}};
  const auto scale = s.color_scale(stops, {0, 11}), other = s.color_scale({{0, {1, 1, 1}}, {1, {0, .5, 0}}}, {2, 5}), rows = s.table(n);
  s.tween(scale, P::ScaleRange, 0, constant({0, 11}), constant({0, 22}));
  s.tween(other, P::ScaleRange, 0, constant({2, 5}), constant({5, 9}));
  std::vector<float> value;
  for (std::uint32_t r = 0; r < n; ++r) value.push_back(r == 6 ? -1.f : float(r * r));  // the seventh has none
  s.constants(rows, "value", Kind::Number, 1, value);
  const E v = sqrt(b.column(s.reads(rows, 0)));
  s.formula(rows, "tint", {s.scale_color(scale, v, 0), s.scale_color(scale, v, 1), s.scale_color(other, v, 2), s.scale_color(scale, v, 3)});
  s.formula(rows, "moving", {s.scale_color(other, v + b.time(), 0) * b.time(), s.scale_color(scale, b.constant(11) - v, 1) + b.param(0)});
  s.formula(rows, "after", {b.column(s.reads(rows, 1, 1)) + b.column(s.reads(rows, 2, 0), b.param(0) + 1)});
  const auto built = build(s);
  ASSERT_TRUE(built && built->container);
  const ir::Container& c = *built->container;
  const PackageResources resources{[&c](std::uint32_t i) { return c.resource(i); }, std::uint32_t(c.resources.size())};
  std::string error;
  const Graph graph = package_graph(*c.package(), resources);
  auto opened = RowTables::open(*c.package(), graph, resources, error);
  ASSERT_TRUE(opened) << error;
  const auto tables = std::make_shared<const RowTables>(std::move(*opened));
  const std::vector<std::pair<std::uint32_t, std::uint32_t>> wanted{{rows, 1}, {rows, 2}, {rows, 3}};
  const auto all = RowColumns::make(tables, graph, wanted, kNone, error);
  ASSERT_TRUE(all) << error;
  EXPECT_EQ(all->by_row(), 0u);
  RowColumns::Kept kept;
  ASSERT_EQ(c.package()->composition()->reads()->size(), 4u);
  std::vector<double> before;
  for (const auto& [flicks, range] : std::vector<std::pair<std::int64_t, std::array<double, 4>>>{
           {0, {0, 11, 2, 5}}, {0, {0, 22, 2, 5}}, {0, {0, 22, 5, 9}}, {kStep, {0, 22, 5, 9}}, {kStep, {11, 0, 5, 5}}, {kStep, {0, 11, 2, 5}}}) {
    const RowTables::Instant at{flicks, range};
    all->at(at, kept);
    std::vector<double> now;
    for (std::uint32_t k = 0; k < 3; ++k)
      for (std::uint32_t r = 0; r < n; ++r) {
        double one[4] = {NAN, NAN, NAN, NAN};
        ASSERT_TRUE(tables->value(rows, k + 1, r, at, {one, all->width(k)}));
        for (std::uint32_t j = 0; j < all->width(k); ++j) {
          const double x = all->values(k, kept)[r * all->width(k) + j];
          EXPECT_TRUE(std::isnan(one[j]) ? std::isnan(x) : std::fabs(x - one[j]) < 1e-9)
              << "column " << k + 1 << " row " << r << " component " << j << " at " << flicks << ", ranges to " << range[1] << " and " << range[3] << ": " << x << " and " << one[j];
          if (k == 0 && !std::isnan(x)) now.push_back(x);
        }
      }
    if (flicks == 0) EXPECT_NE(now, before) << "the ranges are other ones";
    before = now;
  }
}

TEST(Copies, ABoxOfWhatIsCopiedInSpaceTakesInEveryCopy) {
  // Two meshes, one of them a unit up, each a quarter turned about z: the second row goes on along x, and the third stands
  // far off and isn't shown. Read of a group that holds the Copies, and of the Copies in that group's space.
  Field s;
  auto& b = s.b;
  const std::uint32_t t = s.table;
  const float half = std::sqrt(.5f);
  s.formula(t, "way", {b.param(0) * b.time() + b.param(0) * (b.param(0) - 1.) * 50., b.constant(0), b.constant(0)}, Kind::Place);  // 2
  s.constants(t, "turn", Kind::Turn, 4, {0, 0, half, half, 0, 0, half, half, 0, 0, half, half});                                   // 3
  s.constants(t, "shown", Kind::Number, 1, {1, 1, 0});                                                                            // 4
  s.of_copies().place = 2, s.of_copies().turn = 3, s.of_copies().shown = 4;
  s.base(s.second, P::Translation, constant({0, 0, 1}));
  s.base(s.copies, P::Translation, constant({0, 0, 5}));
  s.base(s.copies, P::Scale, constant({2, 2, 2}));
  const auto ask = [&](std::uint32_t node) {
    std::uint32_t of[2];
    for (std::uint32_t side = 0; side < 2; ++side) {
      std::vector<std::uint32_t> at;
      for (std::uint32_t k = 0; k < 3; ++k) {
        auto r = std::make_unique<S::ReadT>();
        r->node = node, r->channel = S::ReadChannel::PointsBox, r->component = 3 * side + k;
        s.pkg->composition->reads.push_back(std::move(r));
        at.push_back(b.read(std::uint32_t(s.pkg->composition->reads.size() - 1)).id);
      }
      s.base(of[side] = s.group(), P::Translation, expr(at));
    }
    return std::pair(of[0], of[1]);
  };
  const auto [low, high] = ask(s.copies);
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (const int frame : {0, 7, 59}) {
    const auto got = e->evaluate(frame * s.frame);
    const double want[2][3] = {{-2, 0, 5}, {2 * FrameGrid::seconds(frame * s.frame), 2, 7}};
    for (int side = 0; side < 2; ++side)
      for (std::size_t k = 0; k < 3; ++k)
        EXPECT_NEAR(got.nodes[side ? high : low][P::Translation][k], want[side][k], 1e-6) << (side ? "greatest " : "least ") << k << " at " << frame;
  }
}

}  // namespace
}  // namespace palladion::eval::test
