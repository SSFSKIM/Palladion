// C3 V1's view group through the build job (jobs::build_package): what its stages do with content
// under the 2D camera's view group (package.fbs Composition.view_group). view_group_test.cpp holds
// the property; layout_avoid_test.cpp's ViewGroupLayout tests hold it for every camera's baked rows.
#include <gtest/gtest.h>

#include <array>
#include <optional>
#include <string>

#include "palladion/daemon/jobs/build.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;

/// The origin avoidance chose for `node` at frame 0, under a view group of scale `zoom` whose
/// StrokeScale is `stroke` (the zoom itself where none is given, as the SDK's camera writes it),
/// or nothing, with the refusal in `refusal` when one is given.
std::optional<std::array<double, 2>> chosen(double zoom, std::optional<double> stroke = std::nullopt,
                                            std::string* refusal = nullptr) {
  Package s;
  s.t().root = s.frames(10);
  const std::uint32_t mark = s.group();
  s.pkg->composition->view_group = mark;
  s.base(mark, P::Scale, constant({zoom, zoom, 1}));
  s.base(mark, P::StrokeScale, constant({stroke.value_or(zoom)}));
  const std::uint32_t obstacle = s.path(mark, unit_square());
  s.base(obstacle, P::Scale, constant({0.5, 0.5, 1}));
  s.base(obstacle, P::FillOpacity, constant({1}));
  const std::uint32_t label = s.path(mark, unit_square());
  s.base(label, P::Scale, constant({0.1, 0.1, 1}));
  s.base(label, P::FillOpacity, constant({1}));
  auto a = std::make_unique<S::AvoidT>();
  a->candidates.emplace_back(0.85, 0);  // 0.25 clear of the obstacle in the group's units
  a->candidates.emplace_back(3, 0);
  a->obstacles = {obstacle};
  a->clearance = 0.2;
  s.pkg->composition->nodes[label]->avoid = std::move(a);
  ir::Diagnostics d;
  auto built = daemon::jobs::build_package(s.wire(), d);
  if (refusal) *refusal = messages(d);
  if (!built) return std::nullopt;
  const auto c = ir::parse_container(built->file, ir::Verify::Full, d);
  EXPECT_TRUE(c) << messages(d);
  if (!c) return std::nullopt;
  for (const S::LayoutBox* box : *c->package()->baked()->layout())
    if (box->node() == label && box->frame() == 0) return std::array<double, 2>{box->origin()->x(), box->origin()->y()};
  ADD_FAILURE() << "no box for the label";
  return std::nullopt;
}

// Avoidance measures below the view group (layout_avoid.cpp test and meets, on range.cpp's boxes
// and footprints in the group's coordinates): the clearance is in the group's units, so a zoom of
// the camera changes no choice. The first candidate keeps 0.25 from the obstacle in those units
// (0.125 in frame units at a zoom of 0.5), clear of a clearance of 0.2 at every zoom.
TEST(ViewGroupBuild, AvoidanceMeasuresBelowTheCamera) {
  for (const double zoom : {1.0, 0.5, 3.0, -2.0, 1e-4, 1e4}) {
    SCOPED_TRACE(zoom);
    std::string why;
    const auto got = chosen(zoom, std::nullopt, &why);
    ASSERT_TRUE(got) << why;
    EXPECT_EQ(*got, (std::array<double, 2>{0.85, 0}));
  }
}

// Where the group's StrokeScale is not its magnification by structure, a stroked obstacle's reach
// in the group's units is not known: refused by name, naming the group and the remedy. The remedy
// as worded (the group's stroke_scale equal to its scale, as a constant or as abs() of a live read
// of its own scale's x) builds.
TEST(ViewGroupBuild, AStrokeScaleThatIsNotTheZoomIsRefusedWithItsRemedy) {
  std::string why;
  EXPECT_FALSE(chosen(0.5, 1.0, &why));
  EXPECT_NE(why.find("LAYOUT_UNSUPPORTED"), std::string::npos) << why;
  EXPECT_NE(why.find("stroke_scale (1"), std::string::npos) << why;
  EXPECT_NE(why.find("write the group's stroke_scale as abs() of a live read of its own scale's x"), std::string::npos)
      << why;
  const auto fixed = chosen(0.5, 0.5, &why);
  ASSERT_TRUE(fixed) << why;
  EXPECT_EQ(*fixed, (std::array<double, 2>{0.85, 0}));
}

// The stroke check (range.cpp view_group_stroke_problem) asks only where avoidance needs a
// stroke's reach below the group: a camera scene with no avoidance builds whatever its camera
// does, a tilt out of the plane, a Spring on its scale and an uneven stretch included, with its
// stroked content and its StrokeScale left alone.
TEST(ViewGroupBuild, ACameraSceneWithNoAvoidanceBuildsWhateverItsCamera) {
  Package s;
  const std::uint32_t a = s.frames(10), b = s.frames(10);
  s.t().root = s.seq({a, b});
  const std::uint32_t mark = s.group();
  s.pkg->composition->view_group = mark;
  s.tween(mark, P::Rotation, a, constant({0, 0, 0, 1}), constant({0.3, 0.1, 0, 0.95}));
  s.spring(mark, P::Scale, b, constant({2, 0.5, 1}), 100, 10);
  const std::uint32_t shape = s.path(mark, unit_square());
  s.base(shape, P::StrokeWidth, constant({0.04}));
  s.base(shape, P::FillOpacity, constant({0.5}));
  ir::Diagnostics d;
  EXPECT_TRUE(daemon::jobs::build_package(s.wire(), d)) << messages(d);
}

/// The origin avoidance chose at frame 0 for a group that holds a camera's content (zoomed by
/// `zoom`) and avoids a sibling outside it, the view group set or not; nothing when the build
/// refuses it (its reasons in `d`).
std::optional<std::array<double, 2>> held_choice(double zoom, bool view, ir::Diagnostics& d) {
  Package s;
  s.t().root = s.frames(10);
  const std::uint32_t holder = s.group();
  const std::uint32_t mark = s.group(holder);
  if (view) s.pkg->composition->view_group = mark;
  s.base(mark, P::Scale, constant({zoom, zoom, 1}));
  const std::uint32_t content = s.path(mark, unit_square());
  s.base(content, P::Scale, constant({0.5, 0.5, 1}));
  s.base(content, P::FillOpacity, constant({1}));
  const std::uint32_t sibling = s.path(0, unit_square());
  s.base(sibling, P::Translation, constant({1.5, 0, 0}));
  s.base(sibling, P::Scale, constant({0.1, 0.1, 1}));
  s.base(sibling, P::FillOpacity, constant({1}));
  // The one obstacle is outside the camera: neither under the view group nor holding it.
  const auto& nodes = s.pkg->composition->nodes;
  for (std::int32_t a = std::int32_t(sibling); a >= 0; a = nodes[std::size_t(a)]->parent)
    EXPECT_NE(std::uint32_t(a), mark);
  EXPECT_NE(nodes[mark]->parent, std::int32_t(sibling));
  EXPECT_NE(nodes[holder]->parent, std::int32_t(sibling));
  auto a = std::make_unique<S::AvoidT>();
  a->candidates.emplace_back(0, 0);  // the content's box, 0.5 * zoom about it, 0.9 clear at a zoom of 1
  a->candidates.emplace_back(-5, 0);
  a->obstacles = {sibling};
  a->clearance = 0.2;
  s.pkg->composition->nodes[holder]->avoid = std::move(a);
  auto built = daemon::jobs::build_package(s.wire(), d);
  if (!built) return std::nullopt;
  const auto c = ir::parse_container(built->file, ir::Verify::Full, d);
  EXPECT_TRUE(c) << messages(d);
  if (!c) return std::nullopt;
  for (const S::LayoutBox* box : *c->package()->baked()->layout())
    if (box->node() == holder && box->frame() == 0) return std::array<double, 2>{box->origin()->x(), box->origin()->y()};
  ADD_FAILURE() << "no box for the holder";
  return std::nullopt;
}

// A node that holds the view group (an ancestor of it) is not placed by avoidance, whatever its
// obstacles: its footprint takes in camera content, so a zoom changes the choice. Without the
// view group, the same scene shows the dependence the refusal closes: at a zoom of 3 the content
// reaches the sibling and the second candidate is taken.
TEST(ViewGroupBuild, AnAvoiderHoldingTheViewGroupIsRefused) {
  {
    ir::Diagnostics d1, d3;
    const auto plain = held_choice(1, false, d1), zoomed = held_choice(3, false, d3);
    ASSERT_TRUE(plain) << messages(d1);
    ASSERT_TRUE(zoomed) << messages(d3);
    EXPECT_EQ(*plain, (std::array<double, 2>{0, 0}));
    EXPECT_EQ(*zoomed, (std::array<double, 2>{-5, 0}));
  }
  for (const double zoom : {1.0, 3.0}) {
    SCOPED_TRACE(zoom);
    ir::Diagnostics d;
    EXPECT_FALSE(held_choice(zoom, true, d));
    EXPECT_NE(messages(d).find("PACKAGE_INVALID: Composition.view_group: Group (node 1) is placed by avoidance and "
                               "holds the view group Group (node 2)"),
              std::string::npos)
        << messages(d);
  }
}

// A view group that is a child of a flex container and states no LayoutItem is the container's
// item in its flow (an absent item is in flow), and the build refuses it.
TEST(ViewGroupBuild, AViewGroupThatIsAnImplicitFlexItemIsRefused) {
  Package s;
  s.t().root = s.frames(4);
  S::NodeKindUnion k;
  k.Set(S::FlexContainerT{});
  const std::uint32_t flex = s.add(std::move(k), 0, "Flex");
  const std::uint32_t mark = s.group(flex);
  s.pkg->composition->view_group = mark;
  const std::uint32_t inside = s.path(mark, unit_square());
  s.base(inside, P::FillOpacity, constant({1}));
  ASSERT_FALSE(s.pkg->composition->nodes[mark]->layout_item);
  ir::Diagnostics d;
  EXPECT_FALSE(daemon::jobs::build_package(s.wire(), d));
  EXPECT_NE(messages(d).find("PACKAGE_INVALID: Composition.view_group: Group (node 2) is an item of a layout container"),
            std::string::npos)
      << messages(d);
}

// A Group item that holds the view group is refused by the build when it is in its container's
// flow (no LayoutItem: in flow by default), and builds out of it, beside an in-flow sibling.
TEST(ViewGroupBuild, AnItemThatHoldsTheViewGroupBuildsOnlyOutOfTheFlow) {
  for (const bool out : {false, true}) {
    SCOPED_TRACE(out ? "out of the flow" : "in the flow by default");
    Package s;
    s.t().root = s.frames(4);
    S::NodeKindUnion k;
    k.Set(S::FlexContainerT{});
    const std::uint32_t flex = s.add(std::move(k), 0, "Flex");
    const std::uint32_t sibling = s.path(flex, unit_square());
    s.base(sibling, P::FillOpacity, constant({1}));
    const std::uint32_t item = s.group(flex);
    if (out) {
      auto li = std::make_unique<S::LayoutItemT>();
      li->in_flow = false;
      s.pkg->composition->nodes[item]->layout_item = std::move(li);
    }
    const std::uint32_t mark = s.group(item);
    s.pkg->composition->view_group = mark;
    s.base(mark, P::Scale, constant({2, 2, 1}));
    const std::uint32_t inside = s.path(mark, unit_square());
    s.base(inside, P::FillOpacity, constant({1}));
    ir::Diagnostics d;
    const bool built = daemon::jobs::build_package(s.wire(), d).has_value();
    EXPECT_EQ(built, out) << messages(d);
    if (!out)
      EXPECT_NE(messages(d).find("PACKAGE_INVALID: Composition.view_group: Group (node 3), which holds the view group "
                                 "Group (node 4), is an in-flow item of Flex (node 1)"),
                std::string::npos)
          << messages(d);
  }
}

}  // namespace
}  // namespace palladion::eval::test
