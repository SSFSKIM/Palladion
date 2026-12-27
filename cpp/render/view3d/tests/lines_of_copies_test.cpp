// What ViewLines::of makes of Lines that are copied, from the description alone.
#include <gtest/gtest.h>

#include "palladion/eval/tables.h"
#include "palladion/render/view3d/lines.h"
#include "table_build.h"

namespace palladion::render::view3d {
namespace {

namespace S = schema;
using eval::test::Kind;

TEST(ViewLinesOfCopies, CopiesThatSayNothingOfARowAreStillPlaced) {
  eval::test::Rows p;
  const auto strand = p.table(4);
  p.constants(strand, "place", Kind::Place, 3, {0, 0, 0, 1, 0, 0, 2, 0, 0, 3, 0, 0});
  const auto each = p.table(3);
  p.constants(each, "spare", Kind::Number, 1, {0, 1, 2});  // Copies read none of it
  S::CopiesT c;
  c.table = each;
  S::NodeKindUnion k;
  k.Set(std::move(c));
  const auto copies = p.add(std::move(k), 0, "Copies");
  p.camera();
  p.mesh(copies);
  const auto built = eval::test::build(p);
  ASSERT_TRUE(built);
  const ir::Container& container = *built->container;
  const eval::PackageResources from{[&](std::uint32_t i) { return container.resource(i); }, std::uint32_t(container.resources.size())};
  std::string why;
  auto opened = eval::RowTables::open(*container.package(), eval::package_graph(*container.package(), from), from, why);
  ASSERT_TRUE(opened) << why;
  const auto tables = std::make_shared<const eval::RowTables>(std::move(*opened));
  const std::vector<eval::RowTables::Instant> at(1);
  const auto work = [&](eval::RowAsk ask) {
    return std::make_shared<const eval::RowWork>(eval::RowTables::work(tables, std::make_shared<const eval::RowAsk>(std::move(ask)), at));
  };

  auto view = std::make_shared<scene::View>();
  view->frame_size = {16, 9};
  view->steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -6, 1}, S::Projection::Perspective, .8f, 0, .1f, 100.f});
  auto world = std::make_shared<scene::Scene3>();
  scene::Lines line;
  line.places = work(tables->keeping(strand, std::array{0u}));
  line.values[scene::Lines::Place] = 0;
  line.rows = 4, line.width = 1;
  line.pose = {{{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}}};
  line.part = {{0, 1}};
  auto copied = std::make_shared<scene::Copied>();
  copied->places = work(tables->placing(*container.package()->composition()->nodes()->Get(copies)->kind_as_Copies(), 2));
  copied->child = 1;
  copied->below = {scene::Mat4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 5, 6, 7, 1}};
  ASSERT_TRUE(copied->places->ask->plan.wanted.empty());
  line.copied = copied;
  world->lines.push_back(line);

  const auto lines = ViewLines::of(scene::FrameDescription{view, world}, 64, 36, 0);
  ASSERT_TRUE(lines);
  ASSERT_EQ(lines->draws.size(), 1u);
  const ViewLines::Draw& draw = lines->draws[0];
  ASSERT_NE(draw.copies, UINT32_MAX);
  EXPECT_EQ(lines->works.at(draw.copies)->hash, copied->places->hash);
  EXPECT_EQ(draw.draw.count, 12u);
  EXPECT_EQ(lines->head.points, 12u);
  EXPECT_EQ(draw.draw.child, 1u);
  EXPECT_EQ(lines->places.at(0).below[0][3], 5.f);
}

}  // namespace
}  // namespace palladion::render::view3d
