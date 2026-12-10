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

/// The origin avoidance chose for `node` at frame 0, under a view group of scale `zoom`, or nothing
/// (the build's refusal in `d`).
std::optional<std::array<double, 2>> chosen(double zoom, ir::Diagnostics& d) {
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
  auto built = daemon::jobs::build_package(s.wire(), d);
  if (!built) return std::nullopt;
  const auto c = ir::parse_container(built->file, ir::Verify::Full, d);
  EXPECT_TRUE(c) << messages(d);
  if (!c) return std::nullopt;
  for (const S::LayoutBox* box : *c->package()->baked()->layout())
    if (box->node() == label && box->frame() == 0) return std::array<double, 2>{box->origin()->x(), box->origin()->y()};
  ADD_FAILURE() << "no box for the label";
  return std::nullopt;
}

// Avoidance under the view group is refused on this head: layout_avoid.cpp (about 332-351, 436-448)
// measures the clearance in frame units through the camera, on range.cpp's world boxes and
// footprints, so a zoom of the view group would change which candidate is clear. V8, which makes
// avoidance measure below the group, admits it and turns this test into the property.
TEST(ViewGroupBuild, AnAvoiderUnderTheViewGroupIsRefused) {
  for (const double zoom : {1.0, 0.5}) {
    SCOPED_TRACE(zoom);
    ir::Diagnostics d;
    EXPECT_FALSE(chosen(zoom, d));
    EXPECT_NE(messages(d).find("PACKAGE_INVALID: Composition.view_group: Path (node 3) is placed by avoidance under "
                               "the view group Group (node 1)"),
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

}  // namespace
}  // namespace palladion::eval::test
