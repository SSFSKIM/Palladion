#include "streams_check.h"

#include <gtest/gtest.h>

namespace palladion::render::coverage2d {
namespace {
using namespace scene;

Draw2 polygon(std::vector<Vec2> points, float opacity, uint32_t entity) {
  std::vector<uint8_t> verbs(points.size(), 1);
  verbs[0] = 0;
  verbs.push_back(4);
  Draw2 d;
  d.geometry = GeometryRef::generated(make_path32(std::move(verbs), std::move(points)));
  d.transform = {1, 0, 0, 1, 0, 0};
  d.color = {.2f + .1f * float(entity % 7), .7f, .125f, 1};
  d.opacity = opacity;
  d.entity = entity;
  return d;
}
Draw2 box(float x0, float y0, float x1, float y1, float opacity, uint32_t entity) {
  return polygon({{x0, y0}, {x0, y1}, {x1, y1}, {x1, y0}}, opacity, entity);
}

testing::Seen check(std::vector<Draw2> draws, int w, int h) {
  DescriptionBuilder db;
  View view;
  view.frame_size = {float(w), float(h)};
  db.view(view);
  db.overlay_step(std::move(draws));
  CpuExecutor worker(2);
  CpuFrame frame(db.finish(), w, h);
  return testing::check_streams(frame.sizes(0, worker));
}

TEST(CoverageStreams, EveryKindOfTile) {
  // Solids, one under another; crossing edges; a clear draw between.
  auto clear = box(-40, -40, 40, 40, 0, 77);
  const auto seen = check({box(-100, -70, 20, 60, .5f, 3), clear, box(-90, -60, 0, 50, .25f, 4),
                           polygon({{-60, -50}, {50, 40}, {60, -45}}, .7f, 5), polygon({{-50, 45}, {55, -50}, {40, 55}}, 1, 6)},
                          300, 200);
  EXPECT_GT(seen.empty, 0u);
  EXPECT_GT(seen.flat, 0u);
  EXPECT_GT(seen.values, 1u);
  EXPECT_LT(seen.values, seen.flat);  // neighbours share
  EXPECT_GT(seen.edged, seen.complex);
  EXPECT_GT(seen.complex, 0u);
}

TEST(CoverageStreams, FramesOfOneKind) {
  const auto none = check({}, 47, 23);
  EXPECT_EQ(none.empty, 6u);
  EXPECT_EQ(none.flat + none.values + none.edged + none.complex, 0u);
  const auto whole = check({box(-900, -900, 900, 900, 1, 9)}, 47, 23);  // cut tiles at the right and the bottom
  EXPECT_EQ(whole.flat, 6u);
  EXPECT_EQ(whole.values, 1u);
  EXPECT_EQ(whole.empty + whole.edged, 0u);
}

TEST(CoverageStreams, TwoEdgedEntriesNeedNotMakeATileComplex) {
  // Apart within tiles, so the record carries a complex block of zeros.
  const auto seen = check({box(-7, -7, -4, 7, .5f, 1), box(4, -7, 7, 7, .5f, 2)}, 16, 16);
  EXPECT_EQ(seen.edged, 1u);
  EXPECT_EQ(seen.complex, 0u);
}

TEST(CoverageStreams, ManyEntriesOnOnePixel) {
  std::vector<Draw2> draws;
  for (uint32_t i = 0; i < 700; ++i) draws.push_back(box(-5.3f, -4.7f, 5.1f, 6.2f, .01f, i + 1));
  const auto seen = check(std::move(draws), 16, 16);
  EXPECT_EQ(seen.complex, 1u);
}

TEST(CoverageStreams, ValuesAreSharedOnlyBetweenEqualEntries) {
  // Three plain regions in a row, each at least a tile wide.
  const auto seen = check({box(-100, -40, -24, 40, .5f, 1), box(-24, -40, 40, 40, .5f, 2), box(40, -40, 100, 40, .5f, 1)}, 160, 16);
  EXPECT_EQ(seen.values, 3u);  // the third is another draw
}

TEST(CoverageStreams, ShortRegionsAreRefused) {
  DescriptionBuilder db;
  View view;
  view.frame_size = {32, 32};
  db.view(view);
  db.overlay_step({box(-9, -9, 9, 9, 1, 1)});
  CpuExecutor worker;
  CpuFrame frame(db.finish(), 32, 32);
  const auto& step = frame.sizes(0, worker);
  const auto lists = tile_lists(step);
  const auto n = stream_bytes(lists, step);
  std::vector<std::byte> a(n.tiles), b(n.words), c(n.paints);
  EXPECT_NO_THROW(write_streams(lists, step, a, b, c));
  EXPECT_THROW(write_streams(lists, step, std::span(a).first(a.size() - 1), b, c), std::invalid_argument);
  EXPECT_THROW(write_streams(lists, step, a, std::span(b).first(b.size() - 1), c), std::invalid_argument);
  EXPECT_THROW(write_streams(lists, step, a, b, std::span(c).first(c.size() - 1)), std::invalid_argument);
}
}  // namespace
}  // namespace palladion::render::coverage2d
