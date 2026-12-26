// Copies of nodes for the rows of a table (package.fbs Copies): what a package may state, and what is worked out for all rows.
#include <gtest/gtest.h>

#include <cmath>
#include <functional>
#include <string>
#include <vector>

#include "palladion/eval/copies.h"
#include "palladion/eval/tables.h"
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
      {"only 3D surfaces and groups of them can be copied yet", [](Field& s) { s.camera(s.copies); }, "NOT_DRAWN_YET"},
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

}  // namespace
}  // namespace palladion::eval::test
