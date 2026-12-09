// The build stage that validates expressions and binding times (K1.b): a value that
// depends on a RuntimeInput is refused in every field marked `baked_sink`, Time x
// RuntimeInput included, and allowed wherever the value is evaluated at run time;
// expressions are checked against their consumers' domains.
#include <gtest/gtest.h>

#include <algorithm>
#include <functional>
#include <limits>
#include <tuple>
#include <set>

#include <flatbuffers/reflection.h>

#include "palladion/eval/validate.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {
namespace {

namespace S = palladion::schema;

/// A package whose expression graph is `g`, with one runtime-input slot "slider".
struct Pkg {
  std::unique_ptr<S::ScenePackageT> pkg = std::make_unique<S::ScenePackageT>();
  Builder b;

  Pkg() {
    pkg->schema_version = ir::kSchemaVersion;
    pkg->frame_rate = std::make_unique<S::Rational>(60, 1);
    pkg->composition = std::make_unique<S::CompositionT>();
    auto slot = std::make_unique<S::RuntimeInputSlotT>();
    slot->name = "slider";
    slot->max = 1;
    pkg->runtime_inputs.push_back(std::move(slot));
  }

  /// A node with provenance at `line`, its id set as the build would.
  S::NodeT& node(S::NodeKindUnion kind, std::uint32_t line) {
    auto n = std::make_unique<S::NodeT>();
    n->id = 0x1000 + line;
    n->parent = pkg->composition->nodes.empty() ? -1 : 0;
    n->type_name = "N";
    n->kind = std::move(kind);
    n->provenance = std::make_unique<S::ProvenanceT>();
    n->provenance->file = "scene.py";
    n->provenance->line = line;
    pkg->composition->nodes.push_back(std::move(n));
    return *pkg->composition->nodes.back();
  }

  S::ValueUnion ref(E e) {
    S::ValueUnion v;
    S::ExprRefT r;
    r.outputs = {e.id};
    v.Set(std::move(r));
    return v;
  }

  ir::Diagnostics validate(const SinkRule* is_sink = nullptr) {
    pkg->composition->expr = to_schema(b.graph);
    flatbuffers::FlatBufferBuilder fbb;
    fbb.ForceDefaults(true);
    fbb.Finish(S::ScenePackage::Pack(fbb, pkg.get()));
    bytes.assign(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
    ir::Diagnostics d;
    if (is_sink)
      validate_expressions(*S::GetScenePackage(bytes.data()), d, *is_sink);
    else
      validate_expressions(*S::GetScenePackage(bytes.data()), d);
    return d;
  }

  std::vector<std::uint8_t> bytes;
};

S::NodeKindUnion group() {
  S::NodeKindUnion k;
  k.Set(S::GroupT{});
  return k;
}

/// A flex container whose gap and padding are `gap` and `padding`.
void add_flex(Pkg& p, S::ValueUnion gap, S::ValueUnion padding, std::uint32_t line) {
  S::FlexContainerT flex;
  flex.gap = std::move(gap);
  flex.padding = std::move(padding);
  S::NodeKindUnion k;
  k.Set(std::move(flex));
  p.node(std::move(k), line);
}

S::ValueUnion constant(double v) {
  S::ValueUnion u;
  S::ConstantT c;
  c.values = {v};
  u.Set(std::move(c));
  return u;
}

const ir::Diagnostic* find(const ir::Diagnostics& d, std::string_view code) {
  for (const ir::Diagnostic& x : d.items())
    if (x.code->code == code) return &x;
  return nullptr;
}

TEST(BakedSinks, RuntimeInputInAFlexGapIsRefused) {
  Pkg p;
  p.node(group(), 1);
  add_flex(p, p.ref(p.b.runtime_input(0) * 0.5), constant(0), 7);
  const ir::Diagnostics d = p.validate();
  const ir::Diagnostic* x = find(d, "RUNTIME_INPUT_IN_BAKED_SINK");
  ASSERT_NE(x, nullptr);
  EXPECT_EQ(x->node_id, 0x1000u + 7);
  EXPECT_EQ(x->file, "scene.py");
  EXPECT_EQ(x->line, 7u);
  EXPECT_NE(x->message.find("FlexContainer.gap"), std::string::npos) << x->message;
  EXPECT_NE(x->message.find("'slider'"), std::string::npos) << x->message;
}

TEST(BakedSinks, TimeTimesRuntimeInputIsRefusedAndTimeAloneIsBaked) {
  {
    Pkg p;
    p.node(group(), 1);
    add_flex(p, constant(0), p.ref(p.b.time() * p.b.runtime_input(0)), 3);
    const ir::Diagnostics d = p.validate();
    const ir::Diagnostic* x = find(d, "RUNTIME_INPUT_IN_BAKED_SINK");
    ASSERT_NE(x, nullptr);
    EXPECT_NE(x->message.find("FlexContainer.padding"), std::string::npos) << x->message;
    EXPECT_NE(x->message.find("and on time"), std::string::npos) << x->message;
  }
  {
    Pkg p;
    p.node(group(), 1);
    add_flex(p, p.ref(sin(p.b.time()) + 1.0), constant(0), 3);
    EXPECT_TRUE(p.validate().items().empty());
  }
}

TEST(BakedSinks, GridGapsAndSpringTargetsAreSinks) {
  Pkg p;
  p.node(group(), 1);
  S::GridContainerT grid;
  grid.columns = 2;
  grid.column_gap = p.ref(p.b.runtime_input(0));
  grid.row_gap = p.ref(p.b.runtime_input(0) + 1.0);
  S::NodeKindUnion k;
  k.Set(std::move(grid));
  p.node(std::move(k), 4);
  // A spring on node 0's opacity whose target follows the slider.
  auto track = std::make_unique<S::TrackT>();
  track->node = 0;
  track->property = S::PropertyId::Opacity;
  auto clip = std::make_unique<S::ClipT>();
  S::SpringT spring;
  spring.target = p.ref(p.b.runtime_input(0) * p.b.time());
  spring.stiffness = 100;
  spring.damping = 10;
  clip->content.Set(std::move(spring));
  clip->provenance = std::make_unique<S::ProvenanceT>();
  clip->provenance->file = "scene.py";
  clip->provenance->line = 9;
  track->clips.push_back(std::move(clip));
  p.pkg->composition->tracks.push_back(std::move(track));
  const ir::Diagnostics d = p.validate();
  std::set<std::string> fields;
  for (const ir::Diagnostic& x : d.items()) {
    ASSERT_EQ(x.code->code, "RUNTIME_INPUT_IN_BAKED_SINK") << x.message;
    for (const char* f : {"GridContainer.column_gap", "GridContainer.row_gap", "Spring.target"})
      if (x.message.starts_with(f)) fields.insert(f);
    if (x.message.starts_with("Spring.target")) {
      EXPECT_EQ(x.node_id, 0x1001u);  // the track's node
      EXPECT_EQ(x.line, 9u);          // the clip's line
    }
  }
  EXPECT_EQ(fields.size(), 3u);
}

TEST(BakedSinks, EveryMarkedFieldIsCoveredAndWalkable) {
  // The validator finds sinks by the schema attribute; this pins which fields carry
  // it today, so a new one gets a fixture here (and needs no validator code).
  const std::vector<std::string> fields = baked_sink_fields();
  EXPECT_EQ(std::set<std::string>(fields.begin(), fields.end()),
            (std::set<std::string>{"FlexContainer.gap", "FlexContainer.padding", "GridContainer.column_gap",
                                   "GridContainer.row_gap", "Spring.target"}));
  // A sink names expressions in a form the walk reads: a table or union field
  // (holding ExprRefs), or a field naming ExprGraph nodes directly.
  const std::vector<std::string> direct = direct_expression_fields();
  const std::set<std::string> direct_set(direct.begin(), direct.end());
  for (const reflection::Object* o : *ir::schema().objects())
    for (const reflection::Field* f : *o->fields())
      if (ir::has_attribute(*f, "baked_sink")) {
        std::string n = o->name()->str();
        n = n.substr(n.rfind('.') + 1) + "." + f->name()->str();
        const auto t = f->type()->base_type();
        EXPECT_TRUE(t == reflection::Union || t == reflection::Obj || direct_set.contains(n)) << n;
      }
  // Every direct form names a field of the schema, an index or a vector of indices.
  for (const std::string& n : direct) {
    const auto dot = n.find('.');
    const reflection::Object& o = ir::object("palladion.schema." + n.substr(0, dot));
    const reflection::Field* f = o.fields()->LookupByKey(n.substr(dot + 1).c_str());
    ASSERT_NE(f, nullptr) << n;
    const auto t = f->type()->base_type();
    EXPECT_TRUE(t == reflection::UInt || (t == reflection::Vector && f->type()->element() == reflection::UInt)) << n;
  }
}

/// Marking ExprRef.outputs itself (only the rule changes) refuses a slider in
/// every ExprRef, a property's included.
TEST(BakedSinks, MarkingExprRefOutputsReachesEveryReference) {
  Pkg p;
  S::NodeT& n = p.node(group(), 1);
  auto prop = std::make_unique<S::PropertyT>();
  prop->id = S::PropertyId::Opacity;
  prop->value = p.ref(p.b.runtime_input(0));
  n.properties.push_back(std::move(prop));
  EXPECT_TRUE(p.validate().items().empty());
  const SinkRule outputs_marked = [](const reflection::Object& o, const reflection::Field& f) {
    return ir::has_attribute(f, "baked_sink") ||
           (o.name()->string_view() == "palladion.schema.ExprRef" && f.name()->string_view() == "outputs");
  };
  const ir::Diagnostics d = p.validate(&outputs_marked);
  ASSERT_EQ(d.items().size(), 1u);
  EXPECT_EQ(d.items()[0].code->code, "RUNTIME_INPUT_IN_BAKED_SINK");
  EXPECT_NE(d.items()[0].message.find("ExprRef.outputs is baked"), std::string::npos) << d.items()[0].message;
}

TEST(BakedSinks, RuntimeInputsAreFineWhereValuesAreEvaluatedAtRunTime) {
  Pkg p;
  S::NodeT& n = p.node(group(), 1);
  auto prop = std::make_unique<S::PropertyT>();
  prop->id = S::PropertyId::Opacity;
  prop->value = p.ref(p.b.runtime_input(0) * p.b.time());
  n.properties.push_back(std::move(prop));
  EXPECT_TRUE(p.validate().items().empty());
}

/// The walk applies the sink rule to every field that names expressions, a field
/// naming ExprGraph nodes directly included: marking a curve's y (only the
/// annotation changes) refuses the slider there.
TEST(BakedSinks, AFieldNamingNodesDirectlyHonoursTheMark) {
  Pkg p;
  p.node(group(), 1);
  S::ParametricCurveT curve;
  curve.x = p.b.param(0).id;
  curve.y = (p.b.param(0) * p.b.runtime_input(0)).id;
  S::Path2DT path;
  path.source.Set(std::move(curve));
  S::NodeKindUnion k;
  k.Set(std::move(path));
  p.node(std::move(k), 4);
  EXPECT_TRUE(p.validate().items().empty());  // unmarked: evaluated at run time

  const SinkRule y_marked = [](const reflection::Object& o, const reflection::Field& f) {
    return ir::has_attribute(f, "baked_sink") ||
           (o.name()->string_view() == "palladion.schema.ParametricCurve" && f.name()->string_view() == "y");
  };
  const ir::Diagnostics d = p.validate(&y_marked);
  ASSERT_EQ(d.items().size(), 1u);
  const ir::Diagnostic& x = d.items()[0];
  EXPECT_EQ(x.code->code, "RUNTIME_INPUT_IN_BAKED_SINK");
  EXPECT_NE(x.message.find("ParametricCurve.y is baked"), std::string::npos) << x.message;
  EXPECT_EQ(x.line, 4u);
}

TEST(Consumers, DomainParametersMatchTheField) {
  {
    Pkg p;  // a property has no domain parameter
    S::NodeT& n = p.node(group(), 1);
    auto pr = std::make_unique<S::PropertyT>();
    pr->id = S::PropertyId::Opacity;
    pr->value = p.ref(p.b.param(0));
    n.properties.push_back(std::move(pr));
    const ir::Diagnostics d = p.validate();
    const ir::Diagnostic* x = find(d, "PACKAGE_INVALID");
    ASSERT_NE(x, nullptr);
    EXPECT_NE(x->message.find("reads Param 0, but this field defines 0"), std::string::npos) << x->message;
    EXPECT_EQ(x->line, 1u);
  }
  {
    Pkg p;  // a curve has one parameter, a surface two
    p.node(group(), 1);
    S::ParametricCurveT curve;
    curve.x = p.b.param(0).id;
    curve.y = p.b.param(1).id;
    S::Path2DT path;
    path.source.Set(std::move(curve));
    S::NodeKindUnion k;
    k.Set(std::move(path));
    p.node(std::move(k), 2);
    S::ParametricSurfaceT surf;
    surf.x = p.b.param(0).id;
    surf.y = p.b.param(1).id;
    surf.z = (p.b.param(0) * p.b.param(1)).id;
    S::SurfaceT s;
    s.source.Set(std::move(surf));
    S::NodeKindUnion ks;
    ks.Set(std::move(s));
    p.node(std::move(ks), 3);
    const ir::Diagnostics d = p.validate();
    ASSERT_EQ(d.items().size(), 1u);
    EXPECT_NE(d.items()[0].message.find("ParametricCurve>.y"), std::string::npos) << d.items()[0].message;
  }
}

TEST(Consumers, AnInvalidGraphIsRefused) {
  Pkg p;
  p.node(group(), 1);
  p.b.graph.nodes.push_back({.op = ExprOp::Add, .a = 0, .b = 5});  // an operand after its user
  const ir::Diagnostics d = p.validate();
    const ir::Diagnostic* x = find(d, "PACKAGE_INVALID");
  ASSERT_NE(x, nullptr);
  EXPECT_NE(x->message.find("topological"), std::string::npos) << x->message;
}

/// A Path2D drawn from a resource, with the stroke style `style` sets.
void add_path(Pkg& p, std::uint32_t line, const std::function<void(S::Path2DT&)>& style) {
  S::PathResourceT r;
  r.data = std::make_unique<S::ResourceRef>(0);
  S::Path2DT path;
  path.source.Set(std::move(r));
  style(path);
  S::NodeKindUnion k;
  k.Set(std::move(path));
  p.node(std::move(k), line);
}

TEST(StrokeStyle, EveryJoinCapAndMiterLimitOfOneOrMoreIsAccepted) {
  using J = S::LineJoin;
  using C = S::LineCap;
  for (auto [join, cap, limit] : {std::tuple{J::Round, C::Round, 4.0}, {J::Bevel, C::Square, 4.0},
                                  {J::Miter, C::Butt, 10.0}, {J::Miter, C::Butt, 1.0}, {J::Round, C::Butt, 1e300}}) {
    Pkg p;
    p.node(group(), 1);
    add_path(p, 2, [&](S::Path2DT& x) {
      x.join = join;
      x.cap = cap;
      x.miter_limit = limit;
    });
    const ir::Diagnostics d = p.validate();
    EXPECT_TRUE(d.items().empty()) << int(join) << " " << int(cap) << " " << limit << ": " << d.items()[0].message;
  }
}

TEST(StrokeStyle, AMiterLimitBelowOneOrNotFiniteIsInvalid) {
  const double nan = std::numeric_limits<double>::quiet_NaN(), inf = std::numeric_limits<double>::infinity();
  for (auto [limit, shown] :
       {std::pair{0.5, "0.5"}, {0.9999999, "0.9999999"}, {nan, "nan"}, {inf, "inf"}, {-inf, "-inf"}}) {
    for (S::LineJoin join : {S::LineJoin::Miter, S::LineJoin::Round}) {  // whatever the join
      Pkg p;
      p.node(group(), 1);
      add_path(p, 7, [&](S::Path2DT& x) {
        x.join = join;
        x.miter_limit = limit;
      });
      const ir::Diagnostics d = p.validate();
      ASSERT_EQ(d.items().size(), 1u) << limit;
      const ir::Diagnostic& x = d.items()[0];
      EXPECT_EQ(std::string_view(x.code->code), "PACKAGE_INVALID");
      EXPECT_EQ(x.message, std::string("node 1: a Path2D's miter_limit is ") + shown + "; it must be finite and >= 1");
      EXPECT_EQ(x.line, 7u);
    }
  }
}

}  // namespace
}  // namespace palladion::eval
