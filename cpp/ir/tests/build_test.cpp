// The build stages as library calls (K1.c, C1 FD3): a malformed track or base value
// is refused by the validation stage, before anything typesets or solves; a frame
// rate without whole Flicks per frame is refused before any stage; the entity table
// names every node (K1.d).
#include <gtest/gtest.h>

#include <algorithm>
#include <tuple>

#include "palladion/ir/build.h"
#include "test_support.h"

namespace palladion::ir {
namespace {

namespace S = palladion::schema;

std::unique_ptr<S::ScenePackageT> with_a_track_on_a_missing_interval() {
  auto pkg = test::minimal_package();
  pkg->composition->nodes.push_back(test::node(-1, "Circle"));
  auto track = std::make_unique<S::TrackT>();
  track->node = 0;
  track->property = S::PropertyId::Opacity;
  auto clip = std::make_unique<S::ClipT>();
  clip->interval = 3;  // the package has no timing
  S::TweenT tween;
  S::ConstantT zero, one;
  zero.values = {0};
  one.values = {1};
  tween.from.Set(std::move(zero));
  tween.to.Set(std::move(one));
  clip->content.Set(std::move(tween));
  track->clips.push_back(std::move(clip));
  pkg->composition->tracks.push_back(std::move(track));
  return pkg;
}

TEST(BuildStages, TheValidationStageRefusesAMalformedTrack) {
  const auto w = test::wire(*with_a_track_on_a_missing_interval(), {});
  Diagnostics d;
  auto build = PackageBuild::from_wire(w, d);
  ASSERT_TRUE(build);
  EXPECT_FALSE(validate_stage(*build, d));
  EXPECT_TRUE(d.contains("PACKAGE_INVALID"));
  Diagnostics whole;
  EXPECT_FALSE(build_package(w, whole));
}

TEST(BuildStages, AFrameRateWithoutWholeFlicksPerFrameIsRefused) {
  auto pkg = test::minimal_package();
  pkg->frame_rate = std::make_unique<S::Rational>(11, 1);
  Diagnostics d;
  EXPECT_FALSE(PackageBuild::from_wire(test::wire(*pkg, {}), d));
  ASSERT_EQ(d.items().size(), 1u);
  EXPECT_NE(d.items()[0].message.find("whole number of Flicks per frame"), std::string::npos);
  for (auto [num, den] : {std::pair<std::int64_t, std::int64_t>{24000, 1001}, {25, 1}, {60000, 1001}, {240, 1}}) {
    pkg->frame_rate = std::make_unique<S::Rational>(num, den);
    Diagnostics ok;
    EXPECT_TRUE(build_package(test::wire(*pkg, {}), ok)) << num << "/" << den;
  }
}

TEST(BuildStages, AWireCarryingBakedResultsIsRefused) {
  // The wire form carries no baked results (FD4): a built package's IR rewrapped as
  // a wire would keep stale layout or outlines, so intake refuses it.
  auto with = [](auto fill) {
    auto pkg = test::minimal_package();
    pkg->composition->nodes.push_back(test::node(-1, "Scene"));
    fill(*pkg);
    Diagnostics d;
    EXPECT_FALSE(PackageBuild::from_wire(test::wire(*pkg, {}), d));
    return d.contains("PACKAGE_INVALID") && !d.items().empty() &&
           d.items()[0].message.find("baked results") != std::string::npos;
  };
  EXPECT_TRUE(with([](S::ScenePackageT& p) {
    p.baked = std::make_unique<S::BakedT>();
    p.baked->layout.push_back(std::make_unique<S::LayoutBoxT>());
  }));
  EXPECT_TRUE(with([](S::ScenePackageT& p) {
    p.baked = std::make_unique<S::BakedT>();
    p.baked->typeset.push_back(std::make_unique<S::TypesetResultT>());
  }));
  EXPECT_TRUE(with([](S::ScenePackageT& p) { p.entities.push_back(std::make_unique<S::EntityT>()); }));
  EXPECT_TRUE(with([](S::ScenePackageT& p) {
    p.baked = std::make_unique<S::BakedT>();
    p.baked->layout_travel.push_back(std::make_unique<S::LayoutTravelT>());
  }));
  EXPECT_TRUE(with([](S::ScenePackageT& p) {
    p.baked = std::make_unique<S::BakedT>();
    p.baked->jumps = {4};
  }));
  // A built package's own IR, rewrapped.
  auto pkg = test::minimal_package();
  pkg->composition->nodes.push_back(test::node(-1, "Scene"));
  Diagnostics d;
  auto built = build_package(test::wire(*pkg, {}), d);
  ASSERT_TRUE(built);
  auto c = parse_container(built->file, Verify::Full, d);
  ASSERT_TRUE(c);
  std::unique_ptr<S::ScenePackageT> back(c->package()->UnPack());
  Diagnostics again;
  EXPECT_FALSE(PackageBuild::from_wire(test::wire(*back, {}), again));
  // A stage still writes them through object() after intake.
  const auto fresh_wire = test::wire(*pkg, {});  // from_wire reads it in place: it outlives the build
  auto fresh = PackageBuild::from_wire(fresh_wire, d);
  ASSERT_TRUE(fresh);
  fresh->object().baked = std::make_unique<S::BakedT>();
  fresh->object().baked->layout.push_back(std::make_unique<S::LayoutBoxT>());
  EXPECT_EQ(fresh->view().baked()->layout()->size(), 1u);
}

TEST(BuildStages, AFinishedPackageHoldsOnlyTheResourcesItRefersTo) {
  // A node names resource 0 of the wire. Resources nothing refers to (another of the
  // wire's, an added one, an added copy of the named one) leave no trace: the file is
  // the one built without them.
  auto pkg = test::minimal_package();
  auto n = test::node(-1, "Path");
  S::PathResourceT data;
  data.data = std::make_unique<S::ResourceRef>(0);
  S::Path2DT path;
  path.source.Set(std::move(data));
  n->kind.Set(std::move(path));
  pkg->composition->nodes.push_back(std::move(n));
  const std::vector<std::uint8_t> named{1, 2, 3, 4}, other{5, 6, 7, 8};
  auto finished = [&](bool extra) {
    const auto w = test::wire(*pkg, extra ? std::vector<std::vector<std::uint8_t>>{named, other} : std::vector<std::vector<std::uint8_t>>{named});
    Diagnostics d;
    auto build = PackageBuild::from_wire(w, d);
    EXPECT_TRUE(build) << (d.items().empty() ? "" : d.items()[0].message);
    if (extra) {
      build->add_resource({9, 9});
      build->add_resource(named);
    }
    auto out = build->finish(d);
    EXPECT_TRUE(out);
    return out ? out->file : std::vector<std::uint8_t>{};
  };
  const std::vector<std::uint8_t> lean = finished(false);
  EXPECT_EQ(finished(true), lean);
  Diagnostics d;
  auto c = parse_container(lean, Verify::Full, d);
  ASSERT_TRUE(c);
  EXPECT_EQ(c->package()->resources()->size(), 1u);
}

TEST(BuildStages, WhatStandsSoFarIsWhatItsFileHolds) {
  auto pkg = test::minimal_package();
  auto n = test::node(-1, "Path");
  S::PathResourceT data;
  data.data = std::make_unique<S::ResourceRef>(1);
  S::Path2DT path;
  path.source.Set(std::move(data));
  n->kind.Set(std::move(path));
  pkg->composition->nodes.push_back(std::move(n));
  const auto w = test::wire(*pkg, {{1, 2, 3, 4}, {5, 6, 7}});
  Diagnostics d;
  auto build = PackageBuild::from_wire(w, d);
  ASSERT_TRUE(build);
  const auto file = build->closed_so_far(d);
  const auto stands = build->standing(d);
  ASSERT_TRUE(file && stands);
  const auto c = parse_container(file->file, Verify::Full, d);
  ASSERT_TRUE(c);
  EXPECT_TRUE(std::ranges::equal(stands->container.ir, c->ir));
  EXPECT_EQ(stands->container.verified, Verify::Full);
  ASSERT_EQ(stands->container.resources.size(), 1u);
  EXPECT_EQ(stands->container.resources[0].hash, c->resources[0].hash);
  EXPECT_TRUE(std::ranges::equal(stands->container.resource(0), c->resource(0)));
}

/// A wire of a flex container (node 0) with an item (node 1) whose LayoutItem.area is `area`, stated on the
/// node or, with `in_pose`, named by a pose's set. Built by hand: the object API packs an empty string as
/// absent, which is the repacking the intake guards against.
std::vector<std::uint8_t> wire_with_area(const char* area, bool in_pose) {
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  auto item = [&] {
    auto a = fbb.CreateString(area);
    S::LayoutItemBuilder ib(fbb);
    ib.add_area(a);
    return ib.Finish();
  };
  std::vector<flatbuffers::Offset<S::Node>> nodes;
  for (int i = 0; i < 2; ++i) {
    auto stated = i == 1 && !in_pose ? item() : flatbuffers::Offset<S::LayoutItem>();
    auto type = fbb.CreateString(i == 0 ? "Flex" : "Circle");
    auto kind = i == 0 ? S::CreateFlexContainer(fbb).Union() : S::CreateGroup(fbb).Union();
    S::NodeBuilder n(fbb);
    n.add_parent(i - 1);
    n.add_type_name(type);
    n.add_kind_type(i == 0 ? S::NodeKind::FlexContainer : S::NodeKind::Group);
    n.add_kind(kind);
    if (!stated.IsNull()) n.add_layout_item(stated);
    nodes.push_back(n.Finish());
  }
  auto nodes_vec = fbb.CreateVector(nodes);
  flatbuffers::Offset<flatbuffers::Vector<flatbuffers::Offset<S::LayoutPose>>> poses;
  if (in_pose) {
    auto state = item();
    auto fields = fbb.CreateVector(std::vector<std::uint16_t>{8});
    auto set = S::CreateLayoutSet(fbb, 1, S::LayoutState::LayoutItem, state.Union(), fields);
    auto sets = fbb.CreateVector(std::vector{set});
    poses = fbb.CreateVector(std::vector{S::CreateLayoutPose(fbb, 0, 0, 0xFFFFFFFFu, sets)});
  }
  S::CompositionBuilder cb(fbb);
  cb.add_nodes(nodes_vec);
  if (in_pose) cb.add_layout_poses(poses);
  auto comp = cb.Finish();
  S::Rational fps(60, 1);
  S::ScenePackageBuilder p(fbb);
  p.add_schema_version(kSchemaVersion);
  p.add_frame_rate(&fps);
  p.add_composition(comp);
  fbb.Finish(p.Finish(), S::ScenePackageIdentifier());
  std::span<const std::uint8_t> ir(fbb.GetBufferPointer(), fbb.GetSize());
  return serialize_container(ir, {}, {}, 0, Hash{});
}

TEST(BuildStages, AnEmptyAreaIsRefusedBeforeItRepacksAsAutomaticPlacement) {
  // An empty LayoutItem.area would repack as absent (automatic placement): intake refuses it on the wire as
  // it is, on a node and in a pose's set, as it does an empty key. A name passes intake.
  for (bool in_pose : {false, true}) {
    Diagnostics ok;
    EXPECT_TRUE(PackageBuild::from_wire(wire_with_area("title", in_pose), ok)) << in_pose;
    Diagnostics d;
    EXPECT_FALSE(PackageBuild::from_wire(wire_with_area("", in_pose), d)) << in_pose;
    ASSERT_TRUE(d.contains("PACKAGE_INVALID")) << in_pose;
    EXPECT_NE(d.items()[0].message.find(in_pose ? "Composition.layout_poses[0].sets[0]: LayoutItem.area is empty"
                                                 : "node 1: LayoutItem.area is empty"),
              std::string::npos)
        << d.items()[0].message;
  }
}

/// A wire of one flex container (node 0) whose `width` holds a Constant of 2, its tag `width_tag`, and whose
/// node kind's tag is `kind_tag`. Built by hand: the object API never writes a value under tag NONE.
std::vector<std::uint8_t> wire_with_tags(S::Value width_tag, S::NodeKind kind_tag) {
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  auto values = fbb.CreateVector(std::vector<double>{2.0});
  auto width = S::CreateConstant(fbb, values);
  S::FlexContainerBuilder fc(fbb);
  if (width_tag != S::Value::NONE) fc.add_width_type(width_tag);
  fc.add_width(width.Union());
  auto flex = fc.Finish();
  auto type = fbb.CreateString("Flex");
  S::NodeBuilder n(fbb);
  n.add_parent(-1);
  n.add_type_name(type);
  if (kind_tag != S::NodeKind::NONE) n.add_kind_type(kind_tag);
  n.add_kind(flex.Union());
  auto node = n.Finish();
  auto nodes = fbb.CreateVector(std::vector{node});
  auto comp = S::CreateComposition(fbb, nodes);
  S::Rational fps(60, 1);
  S::ScenePackageBuilder p(fbb);
  p.add_schema_version(kSchemaVersion);
  p.add_frame_rate(&fps);
  p.add_composition(comp);
  fbb.Finish(p.Finish(), S::ScenePackageIdentifier());
  std::span<const std::uint8_t> ir(fbb.GetBufferPointer(), fbb.GetSize());
  return serialize_container(ir, {}, {}, 0, Hash{});
}

TEST(BuildStages, AUnionValueUnderTagNoneIsRefusedBeforeItRepacksAsAbsent) {
  // The verifier lets a value under tag NONE through, and unpacking drops it: the member would vanish before
  // its checks. Intake refuses it on the wire as it is, wherever the union is (a node's kind, a Value).
  {
    Diagnostics ok;
    const auto wire = wire_with_tags(S::Value::Constant, S::NodeKind::FlexContainer);  // outlives the build
    auto b = PackageBuild::from_wire(wire, ok);
    ASSERT_TRUE(b) << (ok.items().empty() ? "" : ok.items()[0].message);
    EXPECT_EQ(b->view().composition()->nodes()->Get(0)->kind_as_FlexContainer()->width_type(), S::Value::Constant);
  }
  for (const auto& [width, kind, path] :
       {std::tuple{S::Value::NONE, S::NodeKind::FlexContainer, "composition.nodes[0].kind.width"},
        std::tuple{S::Value::Constant, S::NodeKind::NONE, "composition.nodes[0].kind"}}) {
    Diagnostics d;
    EXPECT_FALSE(PackageBuild::from_wire(wire_with_tags(width, kind), d)) << path;
    ASSERT_TRUE(d.contains("PACKAGE_INVALID")) << path;
    EXPECT_NE(d.items()[0].message.find(std::string(path) + ": a union holds a value but its tag is NONE"),
              std::string::npos)
        << d.items()[0].message;
  }
}

TEST(BuildStages, TheEntityTableNamesEveryNode) {
  auto pkg = test::minimal_package();
  pkg->composition->nodes.push_back(test::node(-1, "Scene", {}, 3));
  pkg->composition->nodes.push_back(test::node(0, "Circle", {}, 7));
  pkg->composition->nodes.push_back(test::node(0, "Square", "sq", 9));
  Diagnostics d;
  auto built = build_package(test::wire(*pkg, {}), d);
  ASSERT_TRUE(built);
  auto c = parse_container(built->file, Verify::Full, d);
  ASSERT_TRUE(c);
  const auto& entities = *c->package()->entities();
  ASSERT_EQ(entities.size(), 4u);
  EXPECT_EQ(entities.Get(0)->node_id(), 0u);  // the null entity
  EXPECT_EQ(entities.Get(0)->sub_element(), -1);
  EXPECT_EQ(entities.Get(0)->provenance(), nullptr);
  for (std::uint32_t i = 0; i < 3; ++i) {
    const S::Entity& e = *entities.Get(i + 1);
    const S::Node& n = *c->package()->composition()->nodes()->Get(i);
    EXPECT_EQ(e.node(), i);
    EXPECT_EQ(e.node_id(), n.id());
    EXPECT_NE(e.node_id(), 0u);
    EXPECT_EQ(e.sub_element(), -1);
    EXPECT_EQ(e.provenance()->line(), n.provenance()->line());
  }
}

}  // namespace
}  // namespace palladion::ir
