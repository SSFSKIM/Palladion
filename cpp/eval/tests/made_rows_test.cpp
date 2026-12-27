// A table as declared and as checked against the built Row type, independent of shader compilation.
#include <gtest/gtest.h>

#include <functional>
#include <limits>
#include <stdexcept>
#include <string>

#include "../src/scene_impl.h"
#include "palladion/eval/shaders.h"
#include "palladion/eval/tables.h"
#include "table_build.h"

namespace palladion::eval::test {
namespace {

using U = std::uint32_t;
using Type = S::ShaderFieldType;
using Point = S::ShaderPoint;
using Source = S::ColumnSource;
using P = S::PropertyId;

struct Drawing : Rows {
  U maker = shader(Point::DataRow, "Crease"), data = table(6), ink = lines(data, 1);
  S::LinesT& line = of_lines(ink);
  S::ColumnT& strip = constants(data, "strip", Kind::Whole, 1, {0, 0, 0, 1, 1, 1});
  S::ColumnT& place = column(data, "tip", Kind::Place, 3, Source::Made);
  S::ColumnT& there = column(data, "there", Kind::Whole, 1, Source::Made);

  Drawing() {
    line.line = 0, line.shown = 2;
    place.maker = there.maker = maker;
    place.least = {-2, -3, -4}, place.greatest = {2, 3, 4};
    there.output = 1, there.least = {0}, there.greatest = {1};
    formula(data, "weight", {b.param(0) + 1.0});
    line.width = 3;
  }

  S::BakedShaderT& reflect() {
    pkg->baked = std::make_unique<S::BakedT>();
    auto row = std::make_unique<S::BakedShaderT>();
    row->source = std::make_unique<S::ResourceRef>(*shader_of(maker).source);
    row->type_name = "Crease", row->point = Point::DataRow, row->run = 3;
    row->outputs.push_back(std::make_unique<S::ShaderFieldT>(shader_field("tip", Type::Float, 3)));
    row->outputs.push_back(std::make_unique<S::ShaderFieldT>(shader_field("there", Type::Uint)));
    pkg->baked->shaders.push_back(std::move(row));
    return *pkg->baked->shaders.front();
  }

  std::unique_ptr<Built> built(const std::map<std::string, std::vector<S::ShaderFieldT>>& fields,
                               const std::vector<S::ShaderFieldT>& outputs) {
    return build(*this, [&](ir::PackageBuild& pb) {
      add_shaders(pb, fields);
      auto& row = *pb.object().baked->shaders.front();
      row.run = 3;
      for (const auto& f : outputs) row.outputs.push_back(std::make_unique<S::ShaderFieldT>(f));
    });
  }

  template <class T>
  U add_kind(T kind, std::string name, U parent = 0) {
    S::NodeKindUnion k;
    k.Set(std::move(kind));
    return add(std::move(k), parent, std::move(name));
  }
  void points(U node) {
    auto p = std::make_unique<S::ShaderPointsT>();
    p->field = "skin", p->surface = node;
    shader_of(maker).points.push_back(std::move(p));
  }
  U surface(U parent = 0) {
    S::SampledMeshT m;
    m.mesh = std::make_unique<S::ResourceRef>(0);
    S::SurfaceT s;
    s.source.Set(std::move(m));
    return add_kind(std::move(s), "Body", parent);
  }
  E ask(U node, S::ReadChannel channel, P property = P::Translation) {
    auto r = std::make_unique<S::ReadT>();
    r->node = node, r->channel = channel, r->property = property;
    pkg->composition->reads.push_back(std::move(r));
    return b.read(U(pkg->composition->reads.size() - 1));
  }
  U input(U by, E value) {
    const U node = shader_value(by, "bend", {0});
    pkg->composition->nodes[node]->properties.clear();
    auto zero = b.constant(0).id;
    base(node, P::ShaderElement, expr({value.id, zero, zero, zero}));
    return node;
  }
  std::string problem() {
    const auto& p = pack();
    ir::Diagnostics d;
    const bool ok = check_tables(p, d) && check_fields(p, d) && check_column_reads(p, b.graph, d) && check_row_dependencies(p, b.graph, d);
    EXPECT_EQ(ok, d.items().empty()) << messages(d);
    return messages(d);
  }
};

void refuses(std::string_view why, const std::function<void(Drawing&)>& change) {
  Drawing s;
  change(s);
  const auto bad = s.problem();
  EXPECT_NE(bad.find(why), std::string::npos) << why << " in " << bad;
}

TEST(MadeRows, ALineNeedsItsMakerEvenWithoutAColumnExpression) {
  Drawing s;
  const auto unused = s.shader(Point::DataRow, "Unused");
  ASSERT_NE(unused, s.maker);
  EXPECT_EQ(shaders_in_use(*s.pack().composition()), std::vector<U>{s.maker});
}

TEST(MadeRows, OrdinaryColumnsCanSurroundACompleteSetOfOutputs) {
  Drawing s;
  EXPECT_EQ(s.problem(), "");
  auto& row = s.reflect();
  EXPECT_EQ(s.problem(), "");
  std::swap(row.outputs[0], row.outputs[1]);
  std::swap(s.place.output, s.there.output);
  EXPECT_EQ(s.problem(), "");
  s.of(s.data).columns.erase(s.of(s.data).columns.begin() + 2);
  row.outputs.erase(row.outputs.begin());
  s.line.shown = kNone, s.line.width = 2, s.place.output = 0;
  EXPECT_EQ(s.problem(), "");
  s.line.shown = 0;
  EXPECT_EQ(s.problem(), "");
  s.line.shown = 2;
  EXPECT_NE(s.problem().find("weight"), std::string::npos);
}

TEST(MadeRows, TheReaderTakesTheShaderOutputsWithoutAskingForStoredColumns) {
  Drawing s;
  s.camera();
  std::swap(s.place.output, s.there.output);  // opposite to the order of the columns in Lines
  const auto built = s.built({{"Crease", {}}}, {shader_field("there", Type::Uint), shader_field("tip", Type::Float, 3)});
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const auto& prep = impl_of(*e);
  const auto& line = *prep.nodes[s.ink].space_lines;
  EXPECT_TRUE(prep.materials);
  EXPECT_EQ(line.maker, s.maker);
  EXPECT_TRUE(line.made_shown);
  EXPECT_FALSE(prep.rows->stored(s.data, 1));
  EXPECT_FALSE(prep.rows->stored(s.data, 2));
  EXPECT_THROW(prep.rows->keeping(s.data, std::array<U, 1>{1}), std::invalid_argument);
  EXPECT_THROW(prep.rows->key(s.data, 1, {}), std::invalid_argument);
  EXPECT_EQ(line.values[std::size_t(LineValue::Place)], 1u);
  EXPECT_EQ(line.values[std::size_t(LineValue::Shown)], 0u);
  std::vector<double> points;
  EXPECT_THROW(line_points(*line.lines, *prep.rows, {}, 0, 1, points), std::invalid_argument);
  ASSERT_TRUE(line.places);
  EXPECT_TRUE(line.places->plan.values.empty());
  EXPECT_TRUE(line.places->plan.wanted.empty());
  const auto held = RowTables::work(prep.rows, line.places, std::array<RowTables::Instant, 2>{});
  EXPECT_TRUE(held.of.empty());
  EXPECT_TRUE(held.leaves.empty());
  ASSERT_TRUE(line.looks);
  const auto& looks = line.looks->plan;
  EXPECT_EQ(looks.values.at(looks.wanted.at(line.values[std::size_t(LineValue::Line)])).column, 0u);
  EXPECT_EQ(looks.values.at(looks.wanted.at(line.values[std::size_t(LineValue::Width)])).column, 3u);
}

TEST(MadeRows, AConstantPresenceAndChangingTrimStayInTheOrdinaryAsk) {
  Drawing s;
  s.camera();
  s.of(s.data).columns.erase(s.of(s.data).columns.begin() + 2);
  s.line.shown = 0, s.line.width = 2;
  s.formula(s.data, "last", {s.b.time()});
  s.line.end = 3;
  const auto built = s.built({{"Crease", {}}}, {shader_field("tip", Type::Float, 3)});
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const auto& prep = impl_of(*e);
  const auto& line = *prep.nodes[s.ink].space_lines;
  EXPECT_EQ(line.maker, s.maker);
  EXPECT_FALSE(line.made_shown);
  ASSERT_TRUE(line.places);
  const auto& plan = line.places->plan;
  ASSERT_EQ(plan.wanted.size(), 2u);
  EXPECT_EQ(plan.values.at(plan.wanted.at(line.values[std::size_t(LineValue::Shown)])).column, 0u);
  EXPECT_EQ(plan.values.at(plan.wanted.at(line.values[std::size_t(LineValue::End)])).column, 3u);
  EXPECT_EQ(line.values[std::size_t(LineValue::Start)], kNone);
  EXPECT_TRUE(line.time);
  const RowTables::Instant at[] = {{}, {kFlicksPerSecond / 4, {}, {}}};
  const auto places = RowTables::work(prep.rows, line.places, at);
  EXPECT_EQ(places.leaves, (std::vector<float>{0, .25f}));
}

TEST(MadeRows, EachLineTakesMakerAndTextureInputsAtItsOwnInstant) {
  Drawing s;
  s.camera();
  const U map = s.shader(Point::DataTexel, "Map");
  s.shader_texture(s.maker, "map", {}, map);
  const U bend = s.input(s.maker, s.b.time() * 2.0);
  const U stretch = s.input(map, s.b.time() + 1.0);
  const U late = s.lines(s.data, 1);
  s.of_lines(late).shown = 2;
  auto& clock = s.pkg->composition->nodes[late]->own_time = std::make_unique<S::ExprRefT>();
  clock->outputs = {(s.b.time() - 0.25).id};
  const auto built = s.built({{"Crease", {shader_field("bend", Type::Float), shader_field("map", Type::Texture)}},
                              {"Map", {shader_field("bend", Type::Float)}}},
                             {shader_field("tip", Type::Float, 3), shader_field("there", Type::Uint)});
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const std::int64_t times[] = {kFlicksPerSecond / 2, kFlicksPerSecond / 2 + kStep / 4};
  std::vector<EvaluatedScene> steps;
  impl_of(*e).evaluate_steps(times, steps);
  ASSERT_EQ(steps.size(), 2u);
  for (const auto& scene : steps) {
    for (U node : {s.ink, late}) {
      const double seconds = FrameGrid::seconds(scene.time) - (node == late ? .25 : 0);
      EXPECT_EQ(impl_of(*e).nodes[node].shader_values, (std::vector<U>{bend, stretch}));
      const auto& paint = scene.nodes[node].paints;
      ASSERT_TRUE(paint);
      ASSERT_EQ(paint->shader.size(), 2u);
      EXPECT_DOUBLE_EQ(paint->shader[0][0], 2 * seconds);
      EXPECT_DOUBLE_EQ(paint->shader[1][0], seconds + 1);
    }
  }
}

TEST(MadeRows, TheLineDependsOnThePoseAndFrameButOnlyAnEyeTakesTheView) {
  using K = EvalStep::Kind;
  Drawing s;
  const U camera = s.camera(), surface = s.surface(), frame = s.group();
  s.points(surface);
  s.shader_of(s.maker).frame = frame;
  auto& row = s.reflect();
  row.fields.push_back(std::make_unique<S::ShaderFieldT>(shader_field("skin", Type::Points)));
  for (bool eye : {false, true}) {
    if (eye) row.fields.push_back(std::make_unique<S::ShaderFieldT>(shader_field("view", Type::Eye)));
    ir::Diagnostics d;
    const auto graph = read_graph(s.pack(), s.b.graph, d);
    ASSERT_TRUE(graph) << messages(d);
    const auto waits = graph->waits[graph->position[step_index(s.ink, K::Geometry)]];
    const auto follows = [&](U node, K kind, P id = {}) {
      return std::ranges::find(waits, graph->position[step_index(node, kind, id)]) != waits.end();
    };
    EXPECT_TRUE(follows(frame, K::Transform));
    EXPECT_TRUE(follows(surface, K::Transform));
    EXPECT_TRUE(follows(surface, K::Geometry));
    EXPECT_FALSE(follows(surface, K::Paint));
    EXPECT_EQ(follows(camera, K::Transform), eye);
    EXPECT_EQ(follows(camera, K::Property, P::VerticalFov), eye);
    EXPECT_EQ(follows(camera, K::Property, P::LensShift), eye);
  }
}

TEST(MadeRows, ExclusiveMakerAndOutputBindings) {
  refuses("DataRow", [](Drawing& s) { s.shader_of(s.maker).point = Point::DataTexel; });
  refuses("tip", [](Drawing& s) { s.place.maker = 999; });
  refuses("maker", [](Drawing& s) { s.there.maker = s.shader(Point::DataRow, "Other"); });
  refuses("another table", [](Drawing& s) { s.column(s.table(3), "tip", Kind::Place, 3, Source::Made) = s.place; });
  refuses("output", [](Drawing& s) { s.there.output = s.place.output; });
  refuses("strip", [](Drawing& s) { s.strip.output = 2; });
  refuses("mist", [](Drawing& s) {
    const auto g = s.grid({axis(64), axis(32)});
    auto& c = s.grid_column(g, "mist", 1);
    c.source = Source::Made, c.maker = s.shader(Point::DataTexel, "Fog"), c.least = {0}, c.greatest = {1}, c.output = 1;
  });
  refuses("finite", [](Drawing& s) { s.place.greatest[1] = std::numeric_limits<double>::infinity(); });
  refuses("component", [](Drawing& s) { s.place.least[0] = 8; });
}

TEST(MadeRows, ReflectedOutputsAndRunMustMatchTheDeclarations) {
  refuses("run", [](Drawing& s) { s.reflect().run = 4; });
  refuses("run", [](Drawing& s) { s.reflect().run = 0; });
  refuses("other", [](Drawing& s) { s.reflect().outputs[0]->name = "other"; });
  refuses("wide", [](Drawing& s) { s.reflect().outputs[0]->size = 2; });
  refuses("Int", [](Drawing& s) { s.reflect().outputs[0]->type = Type::Int; });
  refuses("Int", [](Drawing& s) { s.reflect().outputs[1]->type = Type::Int; });
  refuses("Float", [](Drawing& s) { s.reflect().outputs[1]->type = Type::Float; });
  refuses("12", [](Drawing& s) { s.reflect(), s.place.output = 12; });
  refuses("extra", [](Drawing& s) { s.reflect().outputs.push_back(std::make_unique<S::ShaderFieldT>(shader_field("extra", Type::Float))); });
}

TEST(MadeRows, PresenceSurvivesEveryLineReaderAndMembershipIsFixed) {
  refuses("Whole", [](Drawing& s) { s.there.kind = Kind::Number; });
  refuses("there", [](Drawing& s) { s.there.greatest = {2}; });
  refuses("there", [](Drawing& s) { s.there.least.clear(); });
  refuses("there", [](Drawing& s) { s.there.width = 2, s.there.least = {0, 0}, s.there.greatest = {1, 1}; });
  refuses("shown", [](Drawing& s) { s.line.shown = 0; });
  refuses("shown", [](Drawing& s) { s.lines(s.data, 1); });
  refuses("strip", [](Drawing& s) {
    s.strip.source = Source::Formula, s.strip.data.reset();
    s.strip.formula = std::make_unique<S::ExprRefT>(*s.of(s.data).columns[3]->formula);
  });
  refuses("Lines", [](Drawing& s) {
    s.constants(s.data, "rest", Kind::Place, 3, std::vector<float>(18));
    s.line.place = 4;
  });
  refuses("Lines", [](Drawing& s) { s.line.line = 2; });
  refuses("Lines", [](Drawing& s) { s.line.color = 1; });
  refuses("Lines", [](Drawing& s) { s.line.start = 2; });
}

TEST(MadeRows, UnsupportedReadersNameTheMadeColumnOrDrawing) {
  refuses("tip", [](Drawing& s) { s.base(0, P::Opacity, expr({s.b.column(s.reads(s.data, 1), s.b.constant(0)).id})); });
  refuses("there", [](Drawing& s) { s.formula(s.data, "indirect", {s.b.column(s.reads(s.data, 2))}); });
  refuses("Copies", [](Drawing& s) {
    S::CopiesT copies;
    copies.table = s.data, copies.place = 1;
    s.add_kind(std::move(copies), "Copies");
  });
  refuses("Cloud", [](Drawing& s) {
    const U n = s.density(S::DensityKind::Cloud);
    auto& cloud = s.pkg->composition->nodes[n]->kind.AsDensity()->cloud;
    cloud = std::make_unique<S::CloudOfT>();
    cloud->table = s.data, cloud->place = 1, cloud->radius = 3;
  });
  refuses("Lines", [](Drawing& s) {
    auto names = std::make_unique<S::NamesT>();
    auto& name = names->names.emplace_back(std::make_unique<S::NameT>());
    name->words = s.ink;
    s.pkg->composition->names.push_back(std::move(names));
  });
  refuses("Lines", [](Drawing& s) { s.ask(s.ink, S::ReadChannel::PointsBox); });
  refuses("Lines", [](Drawing& s) { s.ask(0, S::ReadChannel::AnchorBox); });
  refuses("Lines", [](Drawing& s) { s.pkg->composition->nodes[0]->kind.Set(S::FlexContainerT{}); });
  refuses("Lines", [](Drawing& s) {
    auto avoid = std::make_unique<S::AvoidT>();
    avoid->obstacles = {s.ink};
    const U node = s.group();
    s.pkg->composition->nodes[node]->avoid = std::move(avoid);
  });
  refuses("Lines", [](Drawing& s) {
    auto names = std::make_unique<S::NamesT>();
    names->around = {s.ink};
    s.pkg->composition->names.push_back(std::move(names));
  });
}

TEST(MadeRows, IndependentUsesDoNotConsumeTheGeneratedValues) {
  Drawing s;
  s.ask(s.ink, S::ReadChannel::World);
  s.formula(s.data, "index", {s.b.column(s.reads(s.data, 1, kRowNumber))});
  auto& nodes = s.pkg->composition->nodes;
  nodes[0]->kind.Set(S::GridContainerT{});
  nodes[s.ink]->layout_item = std::make_unique<S::LayoutItemT>();
  nodes[s.ink]->layout_item->in_flow = false;
  EXPECT_EQ(s.problem(), "");
}

TEST(MadeRows, AnEyeDependentLineDrawsForItsViewOnly) {
  Drawing s;
  s.reflect().fields.push_back(std::make_unique<S::ShaderFieldT>(shader_field("eye", Type::Eye)));
  EXPECT_EQ(s.problem(), "");
  s.line.casts_shadows = true;
  EXPECT_NE(s.problem().find("Eye"), std::string::npos);
}

TEST(MadeRows, PointsAreOfASinglePosedSurface) {
  Drawing s;
  s.points(s.surface());
  EXPECT_EQ(s.problem(), "");
  refuses("skin", [](Drawing& s) { s.points(s.ink); });
  refuses("skin", [](Drawing& s) { s.points(200); });
  refuses("Body", [](Drawing& s) { s.points(s.surface(s.add_kind(S::CopiesT{}, "Copies"))); });
  refuses("Body", [](Drawing& s) {
    const auto n = s.surface();
    s.pkg->composition->nodes[n]->kind.AsSurface()->source.Set(S::MeshResourceT{});
    s.points(n);
  });
  refuses("Body", [](Drawing& s) {
    const auto n = s.surface();
    s.pkg->composition->nodes[n]->kind.AsSurface()->source.Set(S::SkinnedMeshT{});
    s.points(n);
  });
}

TEST(MadeRows, AFrameMustNameASinglePlaceEvenWithoutPoints) {
  Drawing s;
  s.shader_of(s.maker).frame = s.group();
  EXPECT_EQ(s.problem(), "");
  refuses("frame", [](Drawing& s) { s.shader_of(s.maker).frame = 500; });
  refuses("Copies", [](Drawing& s) {
    const U copies = s.add_kind(S::CopiesT{}, "Copies");
    s.shader_of(s.maker).frame = s.group(s.group(copies));
  });
}

TEST(MadeRows, WholeBoundsAreExactForTheReaderAndTheReflectedType) {
  Drawing s;
  auto& row = s.reflect();
  auto& id = s.column(s.data, "id", Kind::Whole, 1, Source::Made);
  id.maker = s.maker, id.output = 2, id.least = {-16777216}, id.greatest = {16777216};
  auto& field = row.outputs.emplace_back(std::make_unique<S::ShaderFieldT>(shader_field("id", Type::Int)));
  EXPECT_EQ(s.problem(), "");
  field->type = Type::Uint;
  EXPECT_NE(s.problem().find("id"), std::string::npos);
  id.least = {0};
  EXPECT_EQ(s.problem(), "");
  id.greatest = {16777217};
  EXPECT_NE(s.problem().find("id"), std::string::npos);
  id.greatest = {1.5};
  EXPECT_NE(s.problem().find("id"), std::string::npos);
}

TEST(MadeRows, TheMakerMustNotDependEvenOnAnOrdinaryColumnOrTimeOfItsTable) {
  const auto time = [](Drawing& s) { return s.ask(s.data, S::ReadChannel::Property, P::SampleTime); };
  refuses("cycle", [](Drawing& s) { s.input(s.maker, s.b.column(s.reads(s.data, 0), s.b.constant(1))); });
  refuses("cycle", [&](Drawing& s) {
    const U other = s.group();
    s.base(other, P::Opacity, expr({time(s).id}));
    s.input(s.maker, s.ask(other, S::ReadChannel::Property, P::Opacity));
  });
  refuses("cycle", [&](Drawing& s) {
    const U texture = s.shader(Point::DataTexel, "Map");
    s.shader_texture(s.maker, "map", {}, texture);
    s.input(texture, time(s));
  });
  refuses("cycle", [&](Drawing& s) {
    const U skin = s.surface();
    s.points(skin);
    s.base(skin, P::SampleTime, expr({time(s).id}));
  });
  refuses("cycle", [&](Drawing& s) {
    const U frame = s.group();
    s.shader_of(s.maker).frame = frame;
    const U zero = s.b.constant(0).id;
    s.base(frame, P::Translation, expr({time(s).id, zero, zero}));
  });
  refuses("cycle", [&](Drawing& s) {
    s.reflect().fields.push_back(std::make_unique<S::ShaderFieldT>(shader_field("eye", Type::Eye)));
    s.base(s.camera(), P::VerticalFov, expr({time(s).id}));
  });
  Drawing s;
  s.input(s.maker, s.ask(s.table(6), S::ReadChannel::Property, P::SampleTime));
  EXPECT_EQ(s.problem(), "");
}

}  // namespace
}  // namespace palladion::eval::test
