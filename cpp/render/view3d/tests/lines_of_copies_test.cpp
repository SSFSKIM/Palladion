// What ViewLines::of makes of Lines that are copied, from the description alone.
#include <gtest/gtest.h>

#include "palladion/eval/tables.h"
#include "palladion/render/rows/rows.h"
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
  const auto more = p.table(5);
  p.constants(more, "spare", Kind::Number, 1, {0, 1, 2, 3, 4});
  S::CopiesT c2;
  c2.table = more;
  S::NodeKindUnion k2;
  k2.Set(std::move(c2));
  const auto others = p.add(std::move(k2), 0, "Copies");
  p.camera();
  p.mesh(copies);
  p.mesh(others);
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
  auto second = std::make_shared<scene::Copied>(*copied);
  second->places = work(tables->placing(*container.package()->composition()->nodes()->Get(others)->kind_as_Copies(), 2));
  line.copied = second;
  world->lines.push_back(line);

  const auto lines = ViewLines::of(scene::FrameDescription{view, world}, 64, 36, 0);
  ASSERT_TRUE(lines);
  ASSERT_EQ(lines->draws.size(), 2u);
  const ViewLines::Draw& draw = lines->draws[0];
  ASSERT_NE(draw.copies, UINT32_MAX);
  EXPECT_EQ(lines->works.at(draw.copies)->hash, copied->places->hash);
  EXPECT_EQ(draw.draw.count, 12u);
  EXPECT_EQ(lines->head.points, 32u);
  // Nothing of either table's rows is wanted: their number alone tells the two works apart.
  EXPECT_NE(copied->places->hash, second->places->hash);
  ASSERT_NE(lines->draws[1].copies, UINT32_MAX);
  EXPECT_EQ(lines->draws[1].draw.count, 20u);
  EXPECT_EQ(rows::layout_of(*lines->works.at(lines->draws[1].copies)).rows, 5u);
  EXPECT_EQ(draw.draw.child, 1u);
  EXPECT_EQ(lines->places.at(0).below[0][3], 5.f);
}

}  // namespace
}  // namespace palladion::render::view3d
