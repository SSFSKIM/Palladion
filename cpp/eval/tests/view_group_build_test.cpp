// C3 V1's view group through the build job (jobs::build_package): what its stages do with content
// under the 2D camera's view group (package.fbs Composition.view_group). Strict expected failures
// of other owners' sites; view_group_test.cpp holds the property.
#include <gtest/gtest.h>

#include <array>
#include <optional>

#include "palladion/daemon/jobs/build.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;

/// The origin avoidance chose for `node` at frame 0, under a view group of scale `zoom`, or nothing.
std::optional<std::array<double, 2>> chosen(double zoom) {
  Package s;
  s.t().root = s.frames(10);
  const std::uint32_t mark = s.group();
  s.pkg->composition->view_group = mark;
  s.base(mark, P::Scale, constant({zoom, zoom, 1}));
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
  EXPECT_TRUE(built) << messages(d);
  if (!built) return std::nullopt;
  const auto c = ir::parse_container(built->file, ir::Verify::Full, d);
  EXPECT_TRUE(c) << messages(d);
  if (!c) return std::nullopt;
  for (const S::LayoutBox* box : *c->package()->baked()->layout())
    if (box->node() == label && box->frame() == 0) return std::array<double, 2>{box->origin()->x(), box->origin()->y()};
  ADD_FAILURE() << "no box for the label";
  return std::nullopt;
}

// V8's sites, layout_avoid.cpp test (about 332-351) and meets (about 436-448), on range.cpp's world
// boxes and footprints: avoidance measures the clearance in frame units through the camera, so a
// zoom of the view group changes which candidate is clear. Expected failure: the choice under the
// camera equals the identity's once avoidance measures below the view group.
TEST(ViewGroupBuild, ExpectedFailureAvoidanceMeasuresThroughTheCamera) {
  const auto plain = chosen(1), zoomed = chosen(0.5);
  ASSERT_TRUE(plain && zoomed);
  EXPECT_EQ(*plain, (std::array<double, 2>{0.85, 0}));
  EXPECT_NE(*zoomed, *plain) << "avoidance chooses the same under the camera: V8 fixed layout_avoid.cpp and "
                                "range.cpp's world; turn this test into the property";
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

}  // namespace
}  // namespace palladion::eval::test
