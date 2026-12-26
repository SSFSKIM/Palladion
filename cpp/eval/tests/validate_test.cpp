// The build stage that validates expressions and binding times (K1.b): a value that
// reads another node is refused in every field marked `baked_sink`, where time alone is
// baked, and allowed wherever the value is evaluated at each frame; expressions are
// checked against their consumers' domains.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <functional>
#include <limits>
#include <tuple>
#include <set>

#include <flatbuffers/reflection.h>

#include "palladion/eval/properties.h"
#include "palladion/eval/validate.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {
namespace {

namespace S = palladion::schema;

/// A package whose expression graph is `b.graph`.
struct Pkg {
  std::unique_ptr<S::ScenePackageT> pkg = std::make_unique<S::ScenePackageT>();
  Builder b;

  Pkg() {
    pkg->schema_version = ir::kSchemaVersion;
    pkg->frame_rate = std::make_unique<S::Rational>(60, 1);
    pkg->composition = std::make_unique<S::CompositionT>();
  }

  /// A read of another node: node 0's angle.
  E other() {
    auto r = std::make_unique<S::ReadT>();
    r->node = 0;
    r->channel = S::ReadChannel::Property;
    r->property = S::PropertyId::Angle;
    pkg->composition->reads.push_back(std::move(r));
    return b.read(std::uint32_t(pkg->composition->reads.size() - 1));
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

TEST(BakedSinks, AReadInAFlexGapIsRefused) {
  Pkg p;
  p.node(group(), 1);
  add_flex(p, p.ref(p.other() * 0.5), constant(0), 7);
  const ir::Diagnostics d = p.validate();
  const ir::Diagnostic* x = find(d, "SCHEMA_MEMBER_UNIMPLEMENTED");
  ASSERT_NE(x, nullptr);
  EXPECT_EQ(x->node_id, 0x1000u + 7);
  EXPECT_EQ(x->file, "scene.py");
  EXPECT_EQ(x->line, 7u);
  EXPECT_NE(x->message.find("FlexContainer.gap"), std::string::npos) << x->message;
  EXPECT_NE(x->message.find("reads another node"), std::string::npos) << x->message;
}

TEST(BakedSinks, TimeTimesAReadIsRefusedAndTimeAloneIsBaked) {
  {
    Pkg p;
    p.node(group(), 1);
    add_flex(p, constant(0), p.ref(p.b.time() * p.other()), 3);
    const ir::Diagnostics d = p.validate();
    const ir::Diagnostic* x = find(d, "SCHEMA_MEMBER_UNIMPLEMENTED");
    ASSERT_NE(x, nullptr);
    EXPECT_NE(x->message.find("FlexContainer.padding"), std::string::npos) << x->message;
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
  grid.column_gap = p.ref(p.other());
  grid.row_gap = p.ref(p.other() + 1.0);
  S::NodeKindUnion k;
  k.Set(std::move(grid));
  p.node(std::move(k), 4);
  // A spring on node 0's opacity whose target reads its angle.
  auto track = std::make_unique<S::TrackT>();
  track->node = 0;
  track->property = S::PropertyId::Opacity;
  auto clip = std::make_unique<S::ClipT>();
  S::SpringT spring;
  spring.target = p.ref(p.other() * p.b.time());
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
    ASSERT_EQ(x.code->code, "SCHEMA_MEMBER_UNIMPLEMENTED") << x.message;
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
            (std::set<std::string>{"FlexContainer.gap", "FlexContainer.padding", "FlexContainer.width",
                                   "FlexContainer.height", "GridContainer.column_gap", "GridContainer.row_gap",
                                   "GridContainer.width", "GridContainer.height", "GridContainer.padding",
                                   "LayoutItem.basis", "LayoutItem.width", "LayoutItem.height", "LayoutPose.rate",
                                   "LayoutTravel.rate", "Spring.target"}));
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

/// Marking ExprRef.outputs itself (only the rule changes) refuses a read in
/// every ExprRef, a property's included.
TEST(BakedSinks, MarkingExprRefOutputsReachesEveryReference) {
  Pkg p;
  S::NodeT& n = p.node(group(), 1);
  auto prop = std::make_unique<S::PropertyT>();
  prop->id = S::PropertyId::Opacity;
  prop->value = p.ref(p.other());
  n.properties.push_back(std::move(prop));
  EXPECT_TRUE(p.validate().items().empty());
  const SinkRule outputs_marked = [](const reflection::Object& o, const reflection::Field& f) {
    return ir::has_attribute(f, "baked_sink") ||
           (o.name()->string_view() == "palladion.schema.ExprRef" && f.name()->string_view() == "outputs");
  };
  const ir::Diagnostics d = p.validate(&outputs_marked);
  ASSERT_EQ(d.items().size(), 1u);
  EXPECT_EQ(d.items()[0].code->code, "SCHEMA_MEMBER_UNIMPLEMENTED");
  EXPECT_NE(d.items()[0].message.find("ExprRef.outputs is baked"), std::string::npos) << d.items()[0].message;
}

TEST(BakedSinks, AReadIsFineWhereAValueIsEvaluatedAtEachFrame) {
  Pkg p;
  S::NodeT& n = p.node(group(), 1);
  auto prop = std::make_unique<S::PropertyT>();
  prop->id = S::PropertyId::Opacity;
  prop->value = p.ref(p.other() * p.b.time());
  n.properties.push_back(std::move(prop));
  EXPECT_TRUE(p.validate().items().empty());
}

TEST(ParametricCurveCuts, OnlyDisjointInteriorOpenGapsInParameterOrder) {
  auto validate = [](std::vector<double> cuts, bool descending) {
    Pkg p;
    p.node(group(), 1);
    S::ParametricCurveT curve;
    curve.x = curve.y = p.b.param(0).id;
    curve.t_min = descending ? 1.0 : 0.0;
    curve.t_max = descending ? 0.0 : 1.0;
    curve.cuts = std::move(cuts);
    S::Path2DT path;
    path.source.Set(std::move(curve));
    S::NodeKindUnion k;
    k.Set(std::move(path));
    p.node(std::move(k), 17);
    return p.validate();
  };
  for (bool descending : {false, true}) {
    EXPECT_TRUE(validate({}, descending).items().empty());
    EXPECT_TRUE(validate({.1, .3, .6, .9}, descending).items().empty());
    const std::vector<std::vector<double>> invalid{
        {.1}, {.3, .1}, {.1, .1}, {.1, .3, .3, .5}, {.1, .4, .2, .8},
        {-.1, .1}, {0, .1}, {.8, 1}, {.9, 1.1},
        {std::numeric_limits<double>::quiet_NaN(), .3}, {.7, std::numeric_limits<double>::infinity()}};
    for (const auto& cuts : invalid) {
      const auto d = validate(cuts, descending);
      ASSERT_EQ(d.items().size(), 1u);
      const auto& x = d.items()[0];
      EXPECT_EQ(x.code->code, "PACKAGE_INVALID");
      EXPECT_EQ(x.line, 17u);
      EXPECT_NE(x.message.find("ParametricCurve.cuts"), std::string::npos) << x.message;
      EXPECT_NE(x.message.find("pairs"), std::string::npos) << x.message;
    }
  }
}

/// The walk applies the sink rule to every field that names expressions, a field
/// naming ExprGraph nodes directly included: marking a curve's y (only the
/// annotation changes) refuses the read there.
TEST(BakedSinks, AFieldNamingNodesDirectlyHonoursTheMark) {
  Pkg p;
  p.node(group(), 1);
  S::ParametricCurveT curve;
  curve.x = p.b.param(0).id;
  curve.y = (p.b.param(0) * p.other()).id;
  S::Path2DT path;
  path.source.Set(std::move(curve));
  S::NodeKindUnion k;
  k.Set(std::move(path));
  p.node(std::move(k), 4);
  EXPECT_TRUE(p.validate().items().empty());  // unmarked: evaluated at each frame

  const SinkRule y_marked = [](const reflection::Object& o, const reflection::Field& f) {
    return ir::has_attribute(f, "baked_sink") ||
           (o.name()->string_view() == "palladion.schema.ParametricCurve" && f.name()->string_view() == "y");
  };
  const ir::Diagnostics d = p.validate(&y_marked);
  ASSERT_EQ(d.items().size(), 1u);
  const ir::Diagnostic& x = d.items()[0];
  EXPECT_EQ(x.code->code, "SCHEMA_MEMBER_UNIMPLEMENTED");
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

// ---------------------------------------------------------------- V8's layout members (C3 Z6)

std::vector<std::string> messages(const ir::Diagnostics& d, std::string_view code) {
  std::vector<std::string> out;
  for (const ir::Diagnostic& x : d.items())
    if (x.code->code == code) out.push_back(x.message);
  return out;
}

bool has(const std::vector<std::string>& messages, std::string_view part) {
  return std::any_of(messages.begin(), messages.end(), [&](const std::string& m) { return m.find(part) != std::string::npos; });
}

/// Node 0 a group; 1 a flex container (line 11) with items 2 and 3, 3 itself a flex container; 4 a grid
/// container with item 5; one leaf interval.
struct LayoutPkg : Pkg {
  LayoutPkg() {
    node(group(), 10);
    add_flex(*this, constant(0), constant(0), 11);
    node(group(), 12).parent = 1;
    add_flex(*this, constant(0), constant(0), 13);
    pkg->composition->nodes[3]->parent = 1;
    S::GridContainerT grid;
    grid.columns = 2;
    grid.column_gap = constant(0);
    grid.row_gap = constant(0);
    S::NodeKindUnion k;
    k.Set(std::move(grid));
    node(std::move(k), 14);
    node(group(), 15).parent = 4;
    pkg->composition->timing = std::make_unique<S::TimingT>();
    auto iv = std::make_unique<S::IntervalT>();
    iv->min = iv->preferred = iv->max = 705'600'000;
    pkg->composition->timing->intervals.push_back(std::move(iv));
  }

  S::FlexContainerT& flex(std::uint32_t i) { return *pkg->composition->nodes[i]->kind.AsFlexContainer(); }
  S::GridContainerT& grid() { return *pkg->composition->nodes[4]->kind.AsGridContainer(); }
  S::LayoutItemT& item(std::uint32_t i) {
    auto& it = pkg->composition->nodes[i]->layout_item;
    if (!it) it = std::make_unique<S::LayoutItemT>();
    return *it;
  }

  /// A pose of `container` with provenance at line 40 + its index.
  S::LayoutPoseT& pose(std::uint32_t container) {
    auto p = std::make_unique<S::LayoutPoseT>();
    p->node = container;
    p->provenance = std::make_unique<S::ProvenanceT>();
    p->provenance->file = "scene.py";
    p->provenance->line = 40 + std::uint32_t(pkg->composition->layout_poses.size());
    pkg->composition->layout_poses.push_back(std::move(p));
    return *pkg->composition->layout_poses.back();
  }

  template <class State>
  S::LayoutSetT& set(S::LayoutPoseT& pose, std::uint32_t node, State state, std::vector<std::uint16_t> fields) {
    auto s = std::make_unique<S::LayoutSetT>();
    s->node = node;
    s->state.Set(std::move(state));
    s->fields = std::move(fields);
    pose.sets.push_back(std::move(s));
    return *pose.sets.back();
  }

  S::LayoutTravelT& travel(std::uint32_t node, std::int64_t start, std::int64_t end, std::int64_t until) {
    if (!pkg->baked) pkg->baked = std::make_unique<S::BakedT>();
    auto t = std::make_unique<S::LayoutTravelT>();
    t->node = node;
    t->start = start;
    t->end = end;
    t->until = until;
    t->from = std::make_unique<S::Vec2>(0, 0);
    t->to = std::make_unique<S::Vec2>(1, 0);
    pkg->baked->layout_travel.push_back(std::move(t));
    return *pkg->baked->layout_travel.back();
  }
};

S::GridTrackT track(S::TrackSizing sizing, double value) {
  S::GridTrackT t;
  t.sizing = sizing;
  t.value = value;
  return t;
}

void add_track(std::vector<std::unique_ptr<S::GridTrackT>>& v, S::TrackSizing sizing, double value) {
  v.push_back(std::make_unique<S::GridTrackT>(track(sizing, value)));
}

TEST(Layout, APackageThatUsesNoneOfV8sMembersIsUnchanged) {
  LayoutPkg p;
  p.item(2);  // an item stating only the defaults reads as absent
  EXPECT_TRUE(p.validate().items().empty());
}

/// The layout stage bakes declared poses (C3 Z6) and the evaluator reads their travels: a pose, and a set that
/// names live members, validate with nothing said.
TEST(Layout, APoseAndItsSetsAreBuildInputTheValidatorAccepts) {
  LayoutPkg p;
  S::FlexContainerT state;
  state.width = constant(3);
  state.gap = constant(1);
  p.set(p.pose(1), 1, std::move(state), {5, 9});  // gap and width
  p.pose(4);                                       // a grid's pose with no sets: it changes nothing
  const ir::Diagnostics d = p.validate();
  EXPECT_TRUE(d.items().empty()) << d.items()[0].code->code << ": " << d.items()[0].message;
}

/// The structural checks of a pose's sets: each adds PACKAGE_INVALID naming the set.
TEST(Layout, ASetNamesLiveMembersOfItsNodesKindInAscendingOrder) {
  auto invalid = [](LayoutPkg& p) { return messages(p.validate(), "PACKAGE_INVALID"); };
  {
    LayoutPkg p;  // valid: the container's own state, and an item's
    S::LayoutPoseT& pose = p.pose(1);
    p.set(pose, 1, S::FlexContainerT{}, {0, 5, 9});  // direction, gap, and width with no value: absent
    p.set(pose, 2, S::LayoutItemT{}, {0, 2});
    p.set(pose, 3, S::LayoutItemT{}, {1});  // a nested container is an item of this pose
    EXPECT_TRUE(invalid(p).empty());
  }
  const std::vector<std::pair<std::vector<std::uint16_t>, std::string>> bad_fields = {
      {{5, 0}, "its fields are not strictly ascending"},
      {{5, 5}, "its fields are not strictly ascending"},
      {{12}, "field 12 is not a member of FlexContainer"},
      {{4}, "field 4 is the type of FlexContainer.gap: a union member is named by its value's id, 5"},
  };
  for (const auto& [fields, why] : bad_fields) {
    LayoutPkg p;
    p.set(p.pose(1), 1, S::FlexContainerT{}, fields);
    const ir::Diagnostics d = p.validate();
    const ir::Diagnostic* x = find(d, "PACKAGE_INVALID");
    ASSERT_NE(x, nullptr) << why;
    EXPECT_NE(x->message.find("Composition.layout_poses[0].sets[0]: " + why), std::string::npos) << x->message;
    EXPECT_EQ(x->line, 40u);  // the pose's provenance
    EXPECT_EQ(x->file, "scene.py");
    EXPECT_EQ(x->node_id, 0x1000u + 11);  // the set's node
  }
  {
    LayoutPkg p;  // a grid state on a flex container; an item state on the container itself
    S::LayoutPoseT& pose = p.pose(1);
    p.set(pose, 1, S::GridContainerT{}, {0});
    p.set(pose, 2, S::FlexContainerT{}, {0});
    p.set(pose, 4, S::LayoutItemT{}, {0});  // the grid is not this pose's container nor its child
    p.set(pose, 9, S::LayoutItemT{}, {0});
    const std::vector<std::string> m = invalid(p);
    EXPECT_TRUE(has(m, "sets[0]: node 1 takes a FlexContainer state, not a GridContainer")) << m.size();
    EXPECT_TRUE(has(m, "sets[1]: node 2 takes a LayoutItem state, not a FlexContainer"));
    EXPECT_TRUE(has(m, "sets[2]: node 4 is neither the pose's container nor one of its children"));
    EXPECT_TRUE(has(m, "sets[3]: node 9 does not exist"));
  }
  {
    LayoutPkg p;
    auto s = std::make_unique<S::LayoutSetT>();
    s->node = 2;
    p.pose(1).sets.push_back(std::move(s));
    EXPECT_TRUE(has(invalid(p), "sets[0]: it has no state"));
  }
}

TEST(Layout, APoseNamesAContainerAndAnIntervalAndItsRateIsAProgressFunctionBakedAtBuild) {
  {
    LayoutPkg p;
    p.set(p.pose(2), 2, S::LayoutItemT{}, {0});  // a group, with a set
    S::LayoutPoseT& late = p.pose(4);
    late.interval = 1;
    const std::vector<std::string> m = messages(p.validate(), "PACKAGE_INVALID");
    EXPECT_TRUE(has(m, "Composition.layout_poses[0]: its container, node 2, is not a flex or grid container"));
    EXPECT_TRUE(has(m, "Composition.layout_poses[1]: interval 1 does not exist"));
  }
  {
    LayoutPkg p;  // a rate of progress: fine; the sentinel: linear
    p.pose(1).rate = (p.b.param(0) * p.b.param(0)).id;
    p.pose(4);
    EXPECT_TRUE(messages(p.validate(), "PACKAGE_INVALID").empty());
  }
  {
    LayoutPkg p;
    p.pose(1).rate = p.b.param(1).id;  // pose 0
    p.pose(1).rate = 999;               // pose 1
    const std::vector<std::string> m = messages(p.validate(), "PACKAGE_INVALID");
    EXPECT_TRUE(has(m, "layout_poses[0].rate: expression node")) << m.size();
    EXPECT_TRUE(has(m, "reads Param 1, but this field defines 1 parameter(s)"));
    EXPECT_TRUE(has(m, "layout_poses[1].rate: expression node 999 does not exist"));
  }
  {
    LayoutPkg p;  // the travels are baked from the rate: no read
    p.pose(1).rate = (p.b.param(0) * p.other()).id;
    const ir::Diagnostics d = p.validate();
    const ir::Diagnostic* x = find(d, "SCHEMA_MEMBER_UNIMPLEMENTED");
    ASSERT_NE(x, nullptr);
    EXPECT_NE(x->message.find("LayoutPose.rate is baked at build"), std::string::npos) << x->message;
    EXPECT_EQ(x->line, 40u);
  }
}

TEST(Layout, TravelsArePerNodeSortedDisjointSpansBetweenFinitePoints) {
  {
    LayoutPkg p;  // valid: two travels of node 2, the first handing over at 6; one of node 3
    p.travel(2, 0, 10, 6);
    p.travel(2, 6, 12, 12).rate = (p.b.param(0) * p.b.param(0)).id;
    p.travel(3, 0, 4, 4);
    EXPECT_TRUE(p.validate().items().empty());  // nothing refused: the evaluator places nodes by them
  }
  const std::vector<std::pair<std::function<void(LayoutPkg&)>, std::string>> bad = {
      {[](LayoutPkg& p) { p.travel(9, 0, 10, 10); }, "layout_travel[0]: node 9 does not exist"},
      {[](LayoutPkg& p) { p.travel(2, 5, 5, 5); }, "layout_travel[0]: its frames are not start < until <= end"},
      {[](LayoutPkg& p) { p.travel(2, 0, 10, 0); }, "layout_travel[0]: its frames are not start < until <= end"},
      {[](LayoutPkg& p) { p.travel(2, 0, 10, 11); }, "layout_travel[0]: its frames are not start < until <= end"},
      {[](LayoutPkg& p) { *p.travel(2, 0, 10, 10).from = S::Vec2(std::numeric_limits<double>::infinity(), 0); },
       "layout_travel[0]: its from and to are finite points"},
      {[](LayoutPkg& p) { p.travel(2, 0, 10, 10).to.reset(); }, "layout_travel[0]: its from and to are finite points"},
      {[](LayoutPkg& p) {
         p.travel(3, 0, 10, 10);
         p.travel(2, 0, 10, 10);
       },
       "layout_travel[1]: the travels are not sorted by node, then start"},
      {[](LayoutPkg& p) {
         p.travel(2, 4, 10, 10);
         p.travel(2, 0, 10, 10);
       },
       "layout_travel[1]: the travels are not sorted by node, then start"},
      {[](LayoutPkg& p) {
         p.travel(2, 0, 10, 8);
         p.travel(2, 6, 12, 12);
       },
       "layout_travel[1]: it overlaps the node's travel before it ([0, 8) and [6, 12))"},
  };
  for (const auto& [edit, why] : bad) {
    LayoutPkg p;
    edit(p);
    const ir::Diagnostics d = p.validate();
    const ir::Diagnostic* x = find(d, "PACKAGE_INVALID");
    ASSERT_NE(x, nullptr) << why;
    EXPECT_NE(x->message.find(why), std::string::npos) << x->message;
  }
  {
    LayoutPkg p;  // located at the travel's node
    p.travel(2, 0, 10, 11);
    const ir::Diagnostics d = p.validate();
    const ir::Diagnostic* x = find(d, "PACKAGE_INVALID");
    ASSERT_NE(x, nullptr);
    EXPECT_EQ(x->node_id, 0x1000u + 12);
    EXPECT_EQ(x->line, 12u);
  }
  {
    LayoutPkg p;  // a travel's rate is a function of progress alone, naming a node of the graph
    p.travel(2, 0, 10, 10).rate = p.b.param(1).id;
    p.travel(3, 0, 10, 10).rate = 999;
    const std::vector<std::string> m = messages(p.validate(), "PACKAGE_INVALID");
    EXPECT_EQ(m.size(), 2u);
    EXPECT_TRUE(has(m, "layout_travel[0].rate: expression node"));
    EXPECT_TRUE(has(m, "reads Param 1, but this field defines 1 parameter(s)"));
    EXPECT_TRUE(has(m, "layout_travel[1].rate: expression node 999 does not exist"));
  }
  {
    LayoutPkg p;  // a travel's rate: one parameter, no read
    p.travel(2, 0, 10, 10).rate = p.other().id;
    const ir::Diagnostics d = p.validate();
    const ir::Diagnostic* x = find(d, "SCHEMA_MEMBER_UNIMPLEMENTED");
    ASSERT_NE(x, nullptr);
    EXPECT_NE(x->message.find("LayoutTravel.rate is baked at build"), std::string::npos) << x->message;
  }
}

/// A track's value is bounded only in the modes that read it (Fixed, Fraction): a content-sized track's is
/// unread, so any value, NaN included, is fine there.
TEST(Layout, TracksHaveLengthsAndFractionsAndSpansAreWholeAndAContainerHasItsOwnSize) {
  {
    LayoutPkg p;
    auto& cols = p.grid().column_tracks;
    add_track(cols, S::TrackSizing::Fixed, 0);       // fine
    add_track(cols, S::TrackSizing::Auto, -5);       // unread
    add_track(cols, S::TrackSizing::Fixed, -1);      // refused
    add_track(cols, S::TrackSizing::Fraction, 0);    // refused
    add_track(cols, S::TrackSizing::MaxContent, std::numeric_limits<double>::infinity());  // unread
    add_track(p.grid().row_tracks, S::TrackSizing::MinContent, std::nan(""));             // unread
    add_track(p.grid().row_tracks, S::TrackSizing::Fixed, std::numeric_limits<double>::infinity());
    p.item(5).column_span = 0;
    p.item(5).row_span = 0;
    p.item(3).width = constant(1);  // node 3 is a flex container
    p.item(3).height = constant(1);
    const std::vector<std::string> m = messages(p.validate(), "PACKAGE_INVALID");
    EXPECT_EQ(m.size(), 7u);
    EXPECT_TRUE(has(m, "node 4: GridContainer.column_tracks[2]: a Fixed track's value is a length, finite and >= 0"));
    EXPECT_TRUE(has(m, "node 4: GridContainer.column_tracks[3]: a Fraction track's value is finite and > 0"));
    EXPECT_TRUE(has(m, "node 4: GridContainer.row_tracks[1]: a Fixed track's value is a length, finite and >= 0, "
                       "not inf"));
    EXPECT_TRUE(has(m, "node 5: LayoutItem.column_span: a span is >= 1"));
    EXPECT_TRUE(has(m, "node 5: LayoutItem.row_span: a span is >= 1"));
    EXPECT_TRUE(has(m, "node 3: LayoutItem.width: the node is a container"));
    EXPECT_TRUE(has(m, "node 3: LayoutItem.height: the node is a container"));
  }
  {
    LayoutPkg p;  // in a pose's set, as on a node
    S::LayoutPoseT& pose = p.pose(1);
    S::LayoutItemT span;
    span.column_span = 0;
    p.set(pose, 3, std::move(span), {11});
    S::LayoutItemT size;
    size.width = constant(1);
    p.set(pose, 3, std::move(size), {14});
    S::GridContainerT grid;
    add_track(grid.column_tracks, S::TrackSizing::Fraction, -1);
    p.set(p.pose(4), 4, std::move(grid), {12});
    const std::vector<std::string> m = messages(p.validate(), "PACKAGE_INVALID");
    EXPECT_EQ(m.size(), 3u);
    EXPECT_TRUE(has(m, "layout_poses[0].sets[0]: LayoutItem.column_span: a span is >= 1"));
    EXPECT_TRUE(has(m, "layout_poses[0].sets[1]: LayoutItem.width: the node is a container"));
    EXPECT_TRUE(has(m, "layout_poses[1].sets[0]: GridContainer.column_tracks[0]: a Fraction track's value is finite and > 0"));
  }
}

/// An item's growth and shrink are finite and >= 0 (CSS flex-grow, flex-shrink), on a node and in a set.
TEST(Layout, AnItemsGrowAndShrinkAreFiniteAndNotNegative) {
  LayoutPkg p;
  p.item(2).grow = -1;
  p.item(2).shrink = std::numeric_limits<double>::infinity();
  p.item(5).grow = std::nan("");
  p.item(5).shrink = 0.5;  // fine
  S::LayoutItemT state;
  state.grow = 2;  // fine
  state.shrink = -0.25;
  p.set(p.pose(1), 3, std::move(state), {2, 3});
  const std::vector<std::string> m = messages(p.validate(), "PACKAGE_INVALID");
  EXPECT_EQ(m.size(), 4u);
  EXPECT_TRUE(has(m, "node 2: LayoutItem.grow is finite and >= 0, not -1"));
  EXPECT_TRUE(has(m, "node 2: LayoutItem.shrink is finite and >= 0, not inf"));
  EXPECT_TRUE(has(m, "node 5: LayoutItem.grow is finite and >= 0, not nan"));
  EXPECT_TRUE(has(m, "layout_poses[0].sets[0]: LayoutItem.shrink is finite and >= 0, not -0.25"));
}

/// The new Value members are baked sinks by their schema attribute alone: the reflective walk refuses
/// a read in each, on a node and in a pose's state, with no code of its own.
TEST(Layout, AReadInAnyLayoutValueIsRefusedByTheWalk) {
  LayoutPkg p;
  auto value = [&] { return p.ref(p.other()); };
  p.flex(1).width = value();
  p.flex(1).height = value();
  p.grid().width = value();
  p.grid().height = value();
  p.grid().padding = value();
  p.item(2).basis = value();
  p.item(2).width = value();
  p.item(5).height = value();
  S::FlexContainerT state;
  state.gap = value();
  p.set(p.pose(1), 1, std::move(state), {5});
  const std::vector<std::string> m = messages(p.validate(), "SCHEMA_MEMBER_UNIMPLEMENTED");
  for (const char* sink : {"FlexContainer.width", "FlexContainer.height", "GridContainer.width",
                           "GridContainer.height", "GridContainer.padding", "LayoutItem.basis", "LayoutItem.width",
                           "LayoutItem.height"})
    EXPECT_TRUE(has(m, std::string(sink) + " is baked at build")) << sink;
  EXPECT_TRUE(has(m, "(composition.layout_poses[0].sets[0].state<FlexContainer>.gap<ExprRef>) reads another node"));
  EXPECT_EQ(m.size(), 9u);
}

/// A set's state holds only what its fields name, wherever presence can be told: so every value the walk
/// reaches in a set is one the set assigns, and an unnamed one is malformed, not a live baked value.
TEST(Layout, ASetsStateHoldsOnlyTheMembersItNames) {
  {
    LayoutPkg p;  // named: a read in a baked sink
    S::FlexContainerT state;
    state.width = p.ref(p.other());
    p.set(p.pose(1), 1, std::move(state), {9});
    const ir::Diagnostics d = p.validate();
    EXPECT_TRUE(messages(d, "PACKAGE_INVALID").empty());
    EXPECT_TRUE(has(messages(d, "SCHEMA_MEMBER_UNIMPLEMENTED"), "FlexContainer.width is baked at build"));
  }
  {
    LayoutPkg p;  // the same expression unnamed: refused as unnamed, and not walked
    S::FlexContainerT state;
    state.width = p.ref(p.other());
    p.set(p.pose(1), 1, std::move(state), {0});
    const ir::Diagnostics d = p.validate();
    const ir::Diagnostic* x = find(d, "PACKAGE_INVALID");
    ASSERT_NE(x, nullptr);
    EXPECT_NE(x->message.find("Composition.layout_poses[0].sets[0]: its state holds FlexContainer.width, which its "
                              "fields do not name"),
              std::string::npos)
        << x->message;
    EXPECT_EQ(x->node_id, 0x1000u + 11);
    EXPECT_EQ(x->line, 40u);
    EXPECT_TRUE(messages(d, "SCHEMA_MEMBER_UNIMPLEMENTED").empty());
  }
  {
    LayoutPkg p;  // a vector, a string and a scalar off its default, unnamed; a scalar at its default is unread
    S::GridContainerT grid;
    add_track(grid.row_tracks, S::TrackSizing::Auto, 0);
    grid.columns = 3;
    p.set(p.pose(4), 4, std::move(grid), {14});
    S::LayoutItemT item;
    item.area = "a";
    item.grow = 1;
    item.order = 0;
    p.set(p.pose(4), 5, std::move(item), {0});
    const std::vector<std::string> m = messages(p.validate(), "PACKAGE_INVALID");
    EXPECT_EQ(m.size(), 4u);
    EXPECT_TRUE(has(m, "layout_poses[0].sets[0]: its state holds GridContainer.columns,"));
    EXPECT_TRUE(has(m, "layout_poses[0].sets[0]: its state holds GridContainer.row_tracks,"));
    EXPECT_TRUE(has(m, "layout_poses[1].sets[0]: its state holds LayoutItem.grow,"));
    EXPECT_TRUE(has(m, "layout_poses[1].sets[0]: its state holds LayoutItem.area,"));
  }
}

/// FromCurrent is valid only as a Tween's from: refused in every Value member of a layout table on a node,
/// the members containers had before V8 included (a package that built with one there is refused now), and
/// in any Value a set's state holds.
TEST(Layout, FromCurrentIsNoLayoutValue) {
  LayoutPkg p;
  auto from_current = [] {
    S::ValueUnion v;
    v.Set(S::FromCurrentT{});
    return v;
  };
  p.flex(1).width = from_current();
  p.grid().padding = from_current();
  p.item(2).basis = from_current();
  p.flex(3).gap = from_current();
  p.flex(3).padding = from_current();
  p.grid().column_gap = from_current();
  p.grid().row_gap = from_current();
  S::FlexContainerT state;
  state.gap = from_current();
  p.set(p.pose(1), 1, std::move(state), {5});
  const std::vector<std::string> m = messages(p.validate(), "PACKAGE_INVALID");
  EXPECT_EQ(m.size(), 8u);
  EXPECT_TRUE(has(m, "node 1: FlexContainer.width is from_current(), valid only as an absolute Tween's from"));
  EXPECT_TRUE(has(m, "node 3: FlexContainer.gap is from_current()"));
  EXPECT_TRUE(has(m, "node 3: FlexContainer.padding is from_current()"));
  EXPECT_TRUE(has(m, "node 4: GridContainer.column_gap is from_current()"));
  EXPECT_TRUE(has(m, "node 4: GridContainer.row_gap is from_current()"));
  EXPECT_TRUE(has(m, "node 4: GridContainer.padding is from_current()"));
  EXPECT_TRUE(has(m, "node 2: LayoutItem.basis is from_current()"));
  EXPECT_TRUE(has(m, "layout_poses[0].sets[0]: FlexContainer.gap is from_current()"));
}

/// A present layout length is one component, on a node and in a set's named members: a Constant of one value
/// or an ExprRef of one output. An absent one is legal (a set naming it makes the member absent).
TEST(Layout, ALayoutLengthIsOneComponent) {
  LayoutPkg p;
  auto constants = [](std::vector<double> values) {
    S::ValueUnion u;
    S::ConstantT c;
    c.values = std::move(values);
    u.Set(std::move(c));
    return u;
  };
  auto outputs = [](std::vector<std::uint32_t> outputs) {
    S::ValueUnion u;
    S::ExprRefT r;
    r.outputs = std::move(outputs);
    u.Set(std::move(r));
    return u;
  };
  const std::uint32_t t = p.b.time().id;
  p.flex(1).width = constants({});
  p.flex(1).height = constants({1, 2});
  p.grid().padding = outputs({});
  p.item(2).basis = outputs({t, t});
  p.item(5).width = constants({1});  // fine
  p.item(5).height = outputs({t});   // fine
  S::FlexContainerT state;
  state.gap = constants({0.5, 0.5});
  p.set(p.pose(1), 1, std::move(state), {5, 9});  // width named with no value: absent, fine
  const std::vector<std::string> m = messages(p.validate(), "PACKAGE_INVALID");
  EXPECT_EQ(m.size(), 5u);
  EXPECT_TRUE(has(m, "node 1: FlexContainer.width is a length of one component, not 0 (a Constant's values)"));
  EXPECT_TRUE(has(m, "node 1: FlexContainer.height is a length of one component, not 2 (a Constant's values)"));
  EXPECT_TRUE(has(m, "node 4: GridContainer.padding is a length of one component, not 0 (an ExprRef's outputs)"));
  EXPECT_TRUE(has(m, "node 2: LayoutItem.basis is a length of one component, not 2 (an ExprRef's outputs)"));
  EXPECT_TRUE(has(m, "layout_poses[0].sets[0]: FlexContainer.gap is a length of one component, not 2"));
}

/// An enum member holds one of its enum's declared values, on a node and in a set's named members: the
/// verifier checks only the storage.
TEST(Layout, AnEnumMemberIsADeclaredValue) {
  LayoutPkg p;
  p.item(2).align_self = S::ItemAlign(9);
  p.item(5).justify_self = S::ItemAlign(6);
  p.item(3).align_self = S::ItemAlign::Baseline;  // fine: the last declared
  p.grid().align = S::FlexAlign(5);
  p.grid().justify_items = S::FlexAlign(200);
  p.flex(1).direction = S::FlexDirection(2);
  add_track(p.grid().column_tracks, S::TrackSizing(5), 1);
  add_track(p.grid().column_tracks, S::TrackSizing::MaxContent, 0);  // fine
  S::LayoutItemT state;
  state.justify_self = S::ItemAlign(7);
  p.set(p.pose(4), 5, std::move(state), {7});
  const std::vector<std::string> m = messages(p.validate(), "PACKAGE_INVALID");
  EXPECT_EQ(m.size(), 7u);
  EXPECT_TRUE(has(m, "node 2: LayoutItem.align_self: 9 is not a value of ItemAlign"));
  EXPECT_TRUE(has(m, "node 5: LayoutItem.justify_self: 6 is not a value of ItemAlign"));
  EXPECT_TRUE(has(m, "node 4: GridContainer.align: 5 is not a value of FlexAlign"));
  EXPECT_TRUE(has(m, "node 4: GridContainer.justify_items: 200 is not a value of FlexAlign"));
  EXPECT_TRUE(has(m, "node 1: FlexContainer.direction: 2 is not a value of FlexDirection"));
  EXPECT_TRUE(has(m, "node 4: GridContainer.column_tracks[0]: sizing 5 is not a TrackSizing"));
  EXPECT_TRUE(has(m, "layout_poses[0].sets[0]: LayoutItem.justify_self: 7 is not a value of ItemAlign"));
}

/// An item's area is a name (a letter or _, then letters, digits, _ and -, ASCII), on a node and in a set. An
/// empty one never reaches here: intake refuses it on the wire, before it repacks as absent (build.cpp).
TEST(Layout, AnItemsAreaIsAName) {
  LayoutPkg p;
  p.item(5).area = "_title-2";  // fine
  p.item(2).area = "2col";
  p.item(3).area = "a b";
  S::LayoutItemT state;
  state.area = "\xc3\xa9t\xc3\xa9";
  p.set(p.pose(4), 5, std::move(state), {8});
  const std::vector<std::string> m = messages(p.validate(), "PACKAGE_INVALID");
  EXPECT_EQ(m.size(), 3u);
  EXPECT_TRUE(has(m, "node 2: LayoutItem.area \"2col\" is not a name"));
  EXPECT_TRUE(has(m, "node 3: LayoutItem.area \"a b\" is not a name"));
  EXPECT_TRUE(has(m, "layout_poses[0].sets[0]: LayoutItem.area"));
}

// ---------------------------------------------------------------- avoidance (C3 V8, Node.avoid)

std::string dump(const ir::Diagnostics& d) {
  std::string out;
  for (const ir::Diagnostic& x : d.items()) out += std::string(x.code->code) + ": " + x.message + "\n";
  return out;
}

/// LayoutPkg, and: 6 a label at the root (line 16) that avoids 8; 7 a group (17) holding 8 (18), a group
/// holding 9 (19), a path, the part of the obstacle that draws. Node 6's provenance names every refusal of its
/// Avoid.
struct AvoidPkg : LayoutPkg {
  AvoidPkg() {
    node(group(), 16);
    node(group(), 17);
    node(group(), 18).parent = 7;
    add_path(*this, 19, [](S::Path2DT&) {});
    pkg->composition->nodes[9]->parent = 8;
    avoid(6, {{0, 0}, {1, 1}}, {8}, 0.1);
  }

  S::AvoidT& avoid(std::uint32_t n, std::vector<S::Vec2> candidates, std::vector<std::uint32_t> obstacles,
                   double clearance) {
    auto a = std::make_unique<S::AvoidT>();
    a->candidates = std::move(candidates);
    a->obstacles = std::move(obstacles);
    a->clearance = clearance;
    pkg->composition->nodes[n]->avoid = std::move(a);
    return *pkg->composition->nodes[n]->avoid;
  }

  /// A property's base value: an expression of one output per component.
  void base(std::uint32_t n, S::PropertyId id, std::vector<E> outputs) {
    auto prop = std::make_unique<S::PropertyT>();
    prop->id = id;
    S::ExprRefT r;
    for (const E& e : outputs) r.outputs.push_back(e.id);
    prop->value.Set(std::move(r));
    pkg->composition->nodes[n]->properties.push_back(std::move(prop));
  }
};

TEST(Avoid, ANodeThatAvoidsAndItsRechoicesAreValid) {
  {
    AvoidPkg p;
    p.pose(6).rate = (p.b.param(0) * p.b.param(0)).id;  // a re-choice: no sets
    const ir::Diagnostics d = p.validate();
    EXPECT_TRUE(d.items().empty()) << dump(d);
  }
  {
    AvoidPkg p;  // an item out of its container's flow, set by no pose; no obstacles at all
    p.item(2).in_flow = false;
    p.avoid(2, {{0.5, -0.5}}, {}, 1e-9);
    p.avoid(9, {{0, 0}}, {6, 2}, 2);  // obstacles may avoid too
    const ir::Diagnostics d = p.validate();
    EXPECT_TRUE(d.items().empty()) << dump(d);
  }
}

/// Each malformed member is PACKAGE_INVALID at the node, as the layout stage's own check says it.
TEST(Avoid, ItsMembersAreRefusedAtTheNode) {
  const double nan = std::numeric_limits<double>::quiet_NaN(), inf = std::numeric_limits<double>::infinity();
  const std::vector<std::pair<std::function<void(AvoidPkg&)>, std::string>> bad = {
      {[](AvoidPkg& p) { p.avoid(6, {}, {8}, 0.1); }, "node 6: its Avoid has no candidates"},
      {[&](AvoidPkg& p) { p.avoid(6, {{0, 0}, {nan, 0}}, {8}, 0.1); }, "node 6: its Avoid candidate 1 is not finite"},
      {[&](AvoidPkg& p) { p.avoid(6, {{0, -inf}}, {8}, 0.1); }, "node 6: its Avoid candidate 0 is not finite"},
      {[](AvoidPkg& p) { p.avoid(6, {{0, 0}}, {8, 99}, 0.1); },
       "node 6: its Avoid obstacle 1 names node 99, which does not exist"},
      {[](AvoidPkg& p) { p.avoid(6, {{0, 0}}, {6}, 0.1); },
       "node 6: its Avoid names N (node 6) as an obstacle, which is the node, its ancestor or its descendant"},
      {[](AvoidPkg& p) { p.avoid(6, {{0, 0}}, {0}, 0.1); },
       "node 6: its Avoid names N (node 0) as an obstacle, which is the node, its ancestor or its descendant"},
      {[](AvoidPkg& p) { p.avoid(6, {{0, 0}}, {8}, 0); }, "node 6: its Avoid clearance 0 is not a finite positive length"},
      {[](AvoidPkg& p) { p.avoid(6, {{0, 0}}, {8}, -1); }, "node 6: its Avoid clearance -1 is not a finite positive"},
      {[&](AvoidPkg& p) { p.avoid(6, {{0, 0}}, {8}, nan); }, "node 6: its Avoid clearance nan is not a finite positive"},
      {[&](AvoidPkg& p) { p.avoid(6, {{0, 0}}, {8}, inf); }, "node 6: its Avoid clearance inf is not a finite positive"},
  };
  for (const auto& [edit, why] : bad) {
    AvoidPkg p;
    edit(p);
    const ir::Diagnostics d = p.validate();
    ASSERT_EQ(d.items().size(), 1u) << why << ": " + dump(d);
    const ir::Diagnostic& x = d.items()[0];
    EXPECT_EQ(std::string_view(x.code->code), "PACKAGE_INVALID") << why;
    EXPECT_NE(x.message.find(why), std::string::npos) << x.message;
    EXPECT_EQ(x.node_id, 0x1000u + 16) << why;
    EXPECT_EQ(x.line, 16u) << why;
  }
  AvoidPkg p;  // a descendant, from the group that holds the obstacle
  p.avoid(7, {{0, 0}}, {9}, 0.1);
  const std::vector<std::string> m = messages(p.validate(), "PACKAGE_INVALID");
  ASSERT_EQ(m.size(), 1u);
  EXPECT_TRUE(has(m, "node 7: its Avoid names N (node 9) as an obstacle, which is the node, its ancestor or its "
                     "descendant")) << m[0];
}

/// A flex or grid container cannot avoid, nor an item in a container's flow (LAYOUT_UNSUPPORTED, the layout
/// stage's code and remedy): an item stating in_flow false that no pose's set names may.
TEST(Avoid, AContainerOrAnItemInAFlowCannotAvoid) {
  const auto refused = [](AvoidPkg& p) { return messages(p.validate(), "LAYOUT_UNSUPPORTED"); };
  {
    AvoidPkg p;
    p.avoid(1, {{0, 0}}, {8}, 0.1);
    const auto m = refused(p);
    ASSERT_EQ(m.size(), 1u);
    EXPECT_TRUE(has(m, "N (node 1) states avoid and is a flex or grid container")) << m[0];
    EXPECT_TRUE(has(m, "place the container by its own transform, or let a node that holds no container avoid"));
  }
  for (const int in_flow : {-1, 1}) {  // no item stated (in the flow by default); in_flow stated true
    AvoidPkg p;
    if (in_flow > 0) p.item(2).in_flow = true;
    p.avoid(2, {{0, 0}}, {8}, 0.1);
    const auto m = refused(p);
    ASSERT_EQ(m.size(), 1u) << in_flow;
    EXPECT_TRUE(has(m, "N (node 2) states avoid and is an item of a container")) << m[0];
    EXPECT_TRUE(has(m, "take it out of the flow (in_flow false, set by no pose)")) << m[0];
  }
  {
    AvoidPkg p;  // out of the flow, but a pose's set names it
    p.item(5).in_flow = false;
    p.avoid(5, {{0, 0}}, {8}, 0.1);
    S::LayoutItemT state;
    state.grow = 1;
    p.set(p.pose(4), 5, std::move(state), {2});
    const auto m = refused(p);
    ASSERT_EQ(m.size(), 1u);
    EXPECT_TRUE(has(m, "N (node 5) states avoid and is an item of a container")) << m[0];
  }
}

/// Each remedy, applied as its refusal words it, gives a package that validates.
TEST(Avoid, EachRefusalsRemedyAppliedValidates) {
  {
    // "place the container by its own transform, or let a node that holds no container avoid": the container
    // states no avoid and keeps its transform; a node that holds none (the label) avoids, and the container may
    // be its obstacle.
    AvoidPkg p;
    p.avoid(1, {{0, 0}}, {8}, 0.1);
    ASSERT_EQ(messages(p.validate(), "LAYOUT_UNSUPPORTED").size(), 1u);
    p.pkg->composition->nodes[1]->avoid.reset();
    p.base(1, S::PropertyId::Translation, {p.b.constant(2), p.b.constant(0), p.b.constant(0)});
    p.avoid(6, {{0, 0}, {3, 3}}, {1, 8}, 0.1);
    const ir::Diagnostics d = p.validate();
    EXPECT_TRUE(d.items().empty()) << dump(d);
  }
  // "take it out of the flow (in_flow false, set by no pose)": an item that stated nothing, one that stated
  // in_flow true, and one out of the flow that a pose's set named.
  for (const int start : {0, 1, 2}) {
    AvoidPkg p;
    if (start == 1) p.item(2).in_flow = true;
    if (start == 2) {
      p.item(2).in_flow = false;
      S::LayoutItemT state;
      state.grow = 1;
      p.set(p.pose(1), 2, std::move(state), {2});
    }
    p.avoid(2, {{0, 0}}, {8}, 0.1);
    ASSERT_EQ(messages(p.validate(), "LAYOUT_UNSUPPORTED").size(), 1u) << start;
    p.item(2).in_flow = false;                     // out of the flow
    p.pkg->composition->layout_poses.clear();      // set by no pose
    const ir::Diagnostics d = p.validate();
    EXPECT_TRUE(d.items().empty()) << start << ": " << dump(d);
  }
}

/// A pose with no sets is a re-choice, valid on a node that states avoid; on a flex or grid container it changes
/// nothing; on any other node it is refused. A pose with sets names a container, as before.
TEST(Avoid, APoseWithNoSetsIsARechoiceOfANodeThatAvoids) {
  {
    AvoidPkg p;
    p.pose(7);  // a group that states no avoid
    p.pose(1);  // a container: valid
    const ir::Diagnostics d = p.validate();
    ASSERT_EQ(d.items().size(), 1u) << dump(d);
    const ir::Diagnostic& x = d.items()[0];
    EXPECT_EQ(std::string_view(x.code->code), "PACKAGE_INVALID");
    EXPECT_NE(x.message.find("Composition.layout_poses[0]: it has no sets, and its node 7 is neither a flex or grid "
                             "container nor a node that states avoid"),
              std::string::npos)
        << x.message;
    EXPECT_EQ(x.line, 40u);
  }
  {
    AvoidPkg p;  // a set on the node that avoids: a pose with sets re-lays out a container
    p.set(p.pose(6), 6, S::LayoutItemT{}, {0});
    const std::vector<std::string> m = messages(p.validate(), "PACKAGE_INVALID");
    EXPECT_TRUE(has(m, "Composition.layout_poses[0]: its container, node 6, is not a flex or grid container"))
        << (m.empty() ? "" : m[0]);
  }
  {
    AvoidPkg p;
    p.pose(99);
    EXPECT_TRUE(has(messages(p.validate(), "PACKAGE_INVALID"), "Composition.layout_poses[0]: its node 99 does not exist"));
  }
}

// ------------------------------------------------- C3 AD13: the step clip's step

/// Node 0 a group, node 1 (line 4) with a StepClip on `property` stepped by `step`
/// (clip provenance line 9), node 2 (line 5) a group another node's step may read.
struct StepPkg : Pkg {
  StepPkg() {
    node(group(), 3);
    node(group(), 4);
    node(group(), 5);
    auto iv = std::make_unique<S::IntervalT>();
    iv->min = iv->preferred = iv->max = 705'600'000;
    pkg->composition->timing = std::make_unique<S::TimingT>();
    pkg->composition->timing->intervals.push_back(std::move(iv));
  }
  void step(S::PropertyId property, std::vector<E> outputs) {
    auto track = std::make_unique<S::TrackT>();
    track->node = 1;
    track->property = property;
    auto clip = std::make_unique<S::ClipT>();
    S::StepClipT st;
    st.step = std::make_unique<S::ExprRefT>();
    for (const E& e : outputs) st.step->outputs.push_back(e.id);
    clip->content.Set(std::move(st));
    clip->provenance = std::make_unique<S::ProvenanceT>();
    clip->provenance->file = "scene.py";
    clip->provenance->line = 9;
    track->clips.push_back(std::move(clip));
    pkg->composition->tracks.push_back(std::move(track));
  }
  void base_of(std::uint32_t n, S::PropertyId id, E value) {
    auto prop = std::make_unique<S::PropertyT>();
    prop->id = id;
    prop->value = ref(value);
    pkg->composition->nodes[n]->properties.push_back(std::move(prop));
  }
  E read(std::uint32_t n, S::PropertyId property, bool captured = false) {
    auto r = std::make_unique<S::ReadT>();
    r->node = n;
    r->channel = S::ReadChannel::Property;
    r->property = property;
    r->captured = captured;
    pkg->composition->reads.push_back(std::move(r));
    return b.read(std::uint32_t(pkg->composition->reads.size() - 1));
  }
};

std::string all(const ir::Diagnostics& d) {
  std::string s;
  for (const auto& x : d.items()) s += std::string(x.code->code) + ": " + x.message + "\n";
  return s;
}

TEST(StepClip, AStepMayReadTheSceneLiveOrCaptured) {
  // D4: StepClip.step is no baked sink (SCHEMA_MEMBER_UNIMPLEMENTED), since the step
  // stage evaluates what it reads; a captured read stands in a step (Read.captured).
  StepPkg p;
  p.step(S::PropertyId::Translation,
         {p.b.param(1) + p.read(2, S::PropertyId::Opacity) * p.b.param(5),
          p.b.param(2) + p.read(2, S::PropertyId::Angle, true), p.b.param(3) + p.b.param(0) + p.b.param(4)});
  const ir::Diagnostics d = p.validate();
  EXPECT_TRUE(d.items().empty()) << all(d);
}

TEST(StepClip, ABakedSinkOnAnotherClipThatReadsIsRefused) {
  // A spring's target is one.
  StepPkg p;
  auto track = std::make_unique<S::TrackT>();
  track->node = 1;
  track->property = S::PropertyId::Opacity;
  auto clip = std::make_unique<S::ClipT>();
  S::SpringT spring;
  spring.target = p.ref(p.read(2, S::PropertyId::Opacity));
  spring.stiffness = 100;
  spring.damping = 10;
  clip->content.Set(std::move(spring));
  track->clips.push_back(std::move(clip));
  p.pkg->composition->tracks.push_back(std::move(track));
  const ir::Diagnostics d = p.validate();
  EXPECT_NE(all(d).find("SCHEMA_MEMBER_UNIMPLEMENTED: Spring.target is baked at build, and its value "
                        "(composition.tracks[0].clips[0].content<Spring>.target<ExprRef>) reads another node"),
            std::string::npos)
      << all(d);
}

TEST(StepClip, AStepDefinesNPlusThreeParameters) {
  // Refusal 9's parameter count: progress, n components, elapsed seconds, the frame period.
  {
    StepPkg p;  // opacity: Params 0..3
    p.step(S::PropertyId::Opacity, {p.b.param(0) + p.b.param(1) + p.b.param(2) * p.b.param(3)});
    const ir::Diagnostics d = p.validate();
    EXPECT_TRUE(d.items().empty()) << all(d);
  }
  {
    StepPkg p;
    p.step(S::PropertyId::Opacity, {p.b.param(1) + p.b.param(4)});
    const ir::Diagnostics d = p.validate();
    ASSERT_EQ(d.items().size(), 1u) << all(d);
    EXPECT_EQ(std::string_view(d.items()[0].code->code), "PACKAGE_INVALID");
    EXPECT_NE(d.items()[0].message.find("reads Param 4, but this field defines 4 parameter(s)"), std::string::npos)
        << all(d);
  }
  {
    StepPkg p;  // translation: Params 0..5
    p.step(S::PropertyId::Translation, {p.b.param(5), p.b.param(2), p.b.param(6)});
    const ir::Diagnostics d = p.validate();
    ASSERT_EQ(d.items().size(), 1u) << all(d);
    EXPECT_NE(d.items()[0].message.find("reads Param 6, but this field defines 6 parameter(s)"), std::string::npos)
        << all(d);
  }
}

// ------------------------------------------------- C3's redraw floor (package.fbs PathChoice, SampleMode)

/// A redraw slot's geometry (package.fbs PathChoice) of `n` alternates, each resource 0 placed by `place`.
S::PathChoiceT path_choice(std::uint32_t n = 1, std::array<double, 6> place = {1, 0, 0, 1, 0, 0}) {
  S::PathChoiceT choice;
  for (std::uint32_t k = 0; k < n; ++k)
    choice.alternates.emplace_back(S::ResourceRef(0), S::Affine2d(flatbuffers::span<const double, 6>(place)));
  return choice;
}

/// StepPkg with node 1 a redraw slot of three alternates (line 4): a StepClip on its Choice is p.step(Choice, ...).
struct SlotPkg : StepPkg {
  explicit SlotPkg(std::function<void(S::Path2DT&)> style = {}) {
    S::Path2DT path;
    path.source.Set(path_choice(3));
    if (style) style(path);
    pkg->composition->nodes[1]->kind.Set(std::move(path));
  }
  S::ClipT& clip(std::uint32_t t = 0) { return *pkg->composition->tracks[t]->clips[0]; }
  /// Node `n`'s `id` set to the Constant `v`.
  void set(std::uint32_t n, S::PropertyId id, double v) {
    auto prop = std::make_unique<S::PropertyT>();
    prop->id = id;
    prop->value = constant(v);
    pkg->composition->nodes[n]->properties.push_back(std::move(prop));
  }
};

TEST(RedrawFloor, ASlotWithAChoiceStepValidates) {
  // Its Choice set (0 to 3) and stepped, read by another node, a StepClip held or mixed: nothing to refuse.
  for (const S::SampleMode mode : {S::SampleMode::Mix, S::SampleMode::Hold})
    for (const double base : {0.0, 1.0, 3.0}) {
      SlotPkg p;
      p.set(1, S::PropertyId::Choice, base);
      p.step(S::PropertyId::Choice, {p.b.param(1) + 1.0});
      p.clip().content.AsStepClip()->sample_mode = mode;
      p.base_of(2, S::PropertyId::Opacity, p.read(1, S::PropertyId::Choice));
      const ir::Diagnostics d = p.validate();
      EXPECT_TRUE(d.items().empty()) << all(d);
    }
  // With no Choice at all (the empty choice throughout), and with no alternates.
  SlotPkg p;
  EXPECT_TRUE(p.validate().items().empty());
  SlotPkg none([](S::Path2DT& x) { x.source.Set(path_choice(0)); });
  EXPECT_TRUE(none.validate().items().empty());
  // A held StepClip on any other property validates too.
  StepPkg q;
  q.step(S::PropertyId::Opacity, {q.b.param(1) + q.b.param(3)});
  q.pkg->composition->tracks[0]->clips[0]->content.AsStepClip()->sample_mode = S::SampleMode::Hold;
  EXPECT_TRUE(q.validate().items().empty()) << all(q.validate());
}

/// The one PACKAGE_INVALID `d` holds, its message.
std::string refusal(const ir::Diagnostics& d) {
  EXPECT_EQ(d.items().size(), 1u) << all(d);
  if (d.items().empty()) return {};
  EXPECT_EQ(std::string_view(d.items()[0].code->code), "PACKAGE_INVALID");
  EXPECT_EQ(d.items()[0].node_id, 0x1004u);  // the slot
  return d.items()[0].message;
}

TEST(RedrawFloor, APathOperationOrAWarpOnASlotIsRefused) {
  constexpr const char* kSlot = "N (node 1): a redraw slot's Path2D takes no path operation or warp: ";
  {
    SlotPkg p([](S::Path2DT& x) { x.dash = std::make_unique<S::DashT>(); });
    EXPECT_EQ(refusal(p.validate()), std::string(kSlot) + "it has a dash (C3's redraw floor)");
  }
  {
    SlotPkg p([](S::Path2DT& x) { x.trim_mode = S::TrimMode::ArcLength; });
    EXPECT_EQ(refusal(p.validate()), std::string(kSlot) + "its trim_mode is ArcLength, not Proportion (C3's redraw floor)");
  }
  {  // a trim base off its default; at its default it states nothing
    SlotPkg p;
    for (const auto& [id, v] : {std::pair{S::PropertyId::TrimStart, 0.0}, std::pair{S::PropertyId::TrimEnd, 1.0}}) {
      auto prop = std::make_unique<S::PropertyT>();
      prop->id = id;
      prop->value = constant(v);
      p.pkg->composition->nodes[1]->properties.push_back(std::move(prop));
    }
    EXPECT_TRUE(p.validate().items().empty()) << all(p.validate());
    SlotPkg q;
    q.base_of(1, S::PropertyId::TrimEnd, q.b.constant(0.5));
    EXPECT_EQ(refusal(q.validate()), std::string(kSlot) + "it sets trim_end (its base is not 1) (C3's redraw floor)");
  }
  for (const S::PropertyId id : {S::PropertyId::TrimStart, S::PropertyId::TrimEnd, S::PropertyId::DashOffset}) {
    SlotPkg p;
    p.step(id, {p.b.param(1)});
    const ir::Diagnostics d = p.validate();
    EXPECT_NE(all(d).find(std::string("PACKAGE_INVALID: ") + kSlot + "Composition.tracks[0] animates its " +
                          std::string(property_info(id)->name) + " (C3's redraw floor)"),
              std::string::npos)
        << all(d);
  }
  {  // a warp
    SlotPkg p;
    auto track = std::make_unique<S::TrackT>();
    track->node = 1;
    track->property = S::PropertyId::Geometry;
    auto clip = std::make_unique<S::ClipT>();
    S::WarpClipT w;
    w.map = std::make_unique<S::ExprRefT>();
    w.map->outputs = {p.b.param(1).id, p.b.param(2).id};
    clip->content.Set(std::move(w));
    track->clips.push_back(std::move(clip));
    p.pkg->composition->tracks.push_back(std::move(track));
    const ir::Diagnostics d = p.validate();
    EXPECT_NE(all(d).find(std::string(kSlot) + "Composition.tracks[0] animates its geometry (C3's redraw floor)"),
              std::string::npos)
        << all(d);
  }
}

TEST(RedrawFloor, APlaceThatIsNotFiniteIsRefused) {
  for (const double v : {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()}) {
    SlotPkg p([&](S::Path2DT& x) { x.source.Set(path_choice(2, {1, 0, 0, 1, v, 0})); });
    const ir::Diagnostics d = p.validate();
    ASSERT_EQ(d.items().size(), 2u) << all(d);  // one per alternate
    EXPECT_EQ(d.items()[1].message, "N (node 1): a redraw slot's alternates[1].place holds " +
                                        std::string(std::isnan(v) ? "nan" : "inf") +
                                        " (term 4), not finite: a placement is finite (C3's redraw floor)");
  }
}

TEST(RedrawFloor, AnOutlineFromOrToASlotIsRefused) {
  for (const bool target : {false, true}) {
    SlotPkg p;
    S::LinearPathT l;
    l.captured = std::make_unique<S::OutlineCaptureT>();
    l.captured->source = std::make_unique<S::OutlineEndT>(), l.captured->target = std::make_unique<S::OutlineEndT>();
    l.captured->source->node = target ? 2 : 1, l.captured->target->node = target ? 1 : 2;
    S::PathSwitchT x;
    x.alternates.push_back(std::make_unique<S::PathAlternateT>());
    x.alternates[0]->source.Set(std::move(l));
    S::Path2DT path;
    path.source.Set(std::move(x));
    S::NodeKindUnion k;
    k.Set(std::move(path));
    p.node(std::move(k), 8);
    const ir::Diagnostics d = p.validate();
    const std::string want = std::string("N (node 3): its captured outline 1's ") + (target ? "target" : "source") +
                             " N (node 1) is a redraw slot (PathChoice), whose shape is another one at each frame";
    EXPECT_NE(all(d).find("PACKAGE_INVALID: " + want), std::string::npos) << all(d);
  }
}

TEST(RedrawFloor, AChoiceClipThatIsNotAStepClipIsRefused) {
  SlotPkg p;
  auto track = std::make_unique<S::TrackT>();
  track->node = 1;
  track->property = S::PropertyId::Choice;
  auto clip = std::make_unique<S::ClipT>();
  S::TweenT tw;
  tw.from = constant(1);
  tw.to = constant(2);
  clip->content.Set(std::move(tw));
  track->clips.push_back(std::move(clip));
  p.pkg->composition->tracks.push_back(std::move(track));
  EXPECT_EQ(refusal(p.validate()), "N (node 1): a redraw slot's Choice takes StepClips only: "
                                   "Composition.tracks[0].clips[0] is a Tween (C3's redraw floor)");
}

TEST(RedrawFloor, AChoiceBaseThatIsNotAnIntegerFromZeroToTheAlternatesIsRefused) {
  const std::string tail = ": it is an integer from 0 (none) to 3, the number of its alternates; a StepClip selects "
                           "one per frame (C3's redraw floor)";
  for (const double v : {0.5, 4.0, -1.0, std::numeric_limits<double>::quiet_NaN()}) {
    SlotPkg p;
    p.set(1, S::PropertyId::Choice, v);
    EXPECT_EQ(refusal(p.validate()),
              "N (node 1): a redraw slot's Choice base is " + (std::isnan(v) ? std::string("nan") : [&] {
                char out[32];
                return std::string(out, std::to_chars(out, out + sizeof out, v).ptr);
              }()) + ", which selects no alternate" + tail);
  }
  for (const bool varies : {false, true}) {  // an expression, even a constant one, is refused (fails closed)
    SlotPkg p;
    p.base_of(1, S::PropertyId::Choice, varies ? floor(p.b.time()) : p.b.constant(1.0) + 1.0);
    EXPECT_EQ(refusal(p.validate()), "N (node 1): a redraw slot's Choice base is not a constant" + tail);
  }
}

TEST(RedrawFloor, ChoiceIsRefusedOnEveryOtherNodeThatIsNotAGlyph) {
  // On a Path2D of another source, set or read: refused as before, the slot named as the other node it may sit on.
  Pkg p;
  p.node(group(), 1);
  add_path(p, 7, [](S::Path2DT&) {});
  p.pkg->composition->nodes[1]->properties.push_back(std::make_unique<S::PropertyT>());
  p.pkg->composition->nodes[1]->properties.back()->id = S::PropertyId::Choice;
  p.pkg->composition->nodes[1]->properties.back()->value = constant(0);
  const ir::Diagnostics d = p.validate();
  EXPECT_NE(all(d).find("node 1 (Path2D): choice selects the item a Glyph draws; this node is not a Glyph or a redraw "
                        "slot (a PathChoice Path2D) (C3 AD9)"),
            std::string::npos)
      << all(d);
}

TEST(RedrawFloor, ASampleModeTheSchemaDoesNotDeclareIsInvalid) {
  // The container's load refuses it first (Container.RefusesAnEnumValueNoMemberDeclares); a package
  // validated without that load is refused here too, never read as Mix.
  StepPkg p;
  p.step(S::PropertyId::Opacity, {p.b.param(1)});
  p.pkg->composition->tracks[0]->clips[0]->content.AsStepClip()->sample_mode = S::SampleMode(2);
  const ir::Diagnostics d = p.validate();
  ASSERT_EQ(d.items().size(), 1u) << all(d);
  EXPECT_EQ(std::string_view(d.items()[0].code->code), "PACKAGE_INVALID");
  EXPECT_EQ(d.items()[0].message,
            "Composition.tracks[0].clips[0]: a StepClip's sample_mode is 2, not a member of SampleMode");
}

}  // namespace
}  // namespace palladion::eval
