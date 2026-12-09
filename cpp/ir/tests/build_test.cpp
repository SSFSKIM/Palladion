// The build stages as library calls (K1.c, C1 FD3): a malformed track or base value
// is refused by the validation stage, before anything typesets or solves; a frame
// rate without whole Flicks per frame is refused before any stage; the entity table
// names every node (K1.d).
#include <gtest/gtest.h>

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
  auto fresh = PackageBuild::from_wire(test::wire(*pkg, {}), d);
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
