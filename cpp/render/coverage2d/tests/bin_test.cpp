#include "palladion/render/coverage2d/bin.h"

#include <flatbuffers/flatbuffers.h>
#include <gtest/gtest.h>

namespace palladion::render::coverage2d::bin {
namespace {
using namespace scene;

Draw2 box() {
  Draw2 d;
  d.geometry = GeometryRef::generated(make_path32({0,1,1,1,4}, {{-16,-16},{16,-16},{16,16},{-16,16}}));
  d.color = {.25f,.5f,1,1};
  d.opacity = .5f;
  d.entity = 12;
  d.transform = {1,0,0,1,0,0};
  return d;
}

std::shared_ptr<const FrameDescription> frame(std::vector<Draw2> draws) {
  View v;
  v.frame_size = {64,64};
  DescriptionBuilder b;
  b.view(v);
  b.overlay_step(std::move(draws), OverlayHeader{{1,0,0,1,0,0},1});
  return b.finish();
}

TEST(Bin, TransparentNeverResolvesEvenWithUnderflowButKeepsItsIndex) {
  auto a = box(), clear = a, hidden = a;
  clear.geometry = GeometryRef::resource({});
  clear.color[3] = 0x1p-100f;
  clear.opacity = 0x1p-100f;
  hidden.place = Place::InView;
  hidden.transform = {};
  hidden.placement = {1,0,0,1,0,0};
  hidden.stroke = Stroke{};
  OutlineStore store;
  auto u = build(*frame({hidden, clear, a, clear, a}), 0, 64, 64, store);
  ASSERT_TRUE(u) << u.refusal;
  ASSERT_EQ(u.paths.size(), 1u);
  ASSERT_EQ(u.draws.size(), 2u);
  EXPECT_EQ(u.draws[0].original, 1u);
  EXPECT_EQ(u.draws[1].original, 3u);
  EXPECT_EQ(u.draws[0].path, u.draws[1].path);
  EXPECT_EQ(u.draws[1].paint.entity, 12u);
  EXPECT_EQ(u.draws[1].paint.color, (Vec4{.125f,.25f,.5f,.5f}));
  // Closed edges touch the tiles either side of both seams on both axes.
  EXPECT_GE(u.bounds.path_tiles, 32u);
  EXPECT_GE(u.bounds.rank_pairs, 64u);
  EXPECT_GE(u.bounds.incidences, 64u);
  EXPECT_GE(u.bounds.max_tile_segments, 4u);
  clear.color[0] = -1;
  EXPECT_THROW(build(*frame({clear}), 0, 64, 64, store), std::invalid_argument);
}

TEST(Bin, StrokeSharesAnUnplacedOutlineAcrossTranslationsAndSteps) {
  auto a = box(), b = a;
  a.stroke = Stroke{3};
  auto c = a;
  c.transform[4] = 7;
  OutlineStore store;
  for (int i = 0; i < 2; ++i) {
    auto u = build(*frame({a,b,c}), 0, 64, 64, store);
    ASSERT_TRUE(u) << u.refusal;
    ASSERT_EQ(u.paths.size(), 2u);
    ASSERT_EQ(u.draws.size(), 3u);
    EXPECT_EQ(u.draws[0].path, u.draws[2].path);
    EXPECT_NE(u.draws[0].path, u.draws[1].path);
    EXPECT_NE(u.draws[0].map, u.draws[2].map);
    EXPECT_EQ(u.draws[0].path, u.paths[0].offset);
    EXPECT_EQ(u.draws[1].path, u.paths[1].offset);
    EXPECT_EQ(u.path_words, u.paths[0].words->words.size()+u.paths[1].words->words.size());
    EXPECT_TRUE(u.paths[0].key.outline);
    EXPECT_EQ(store.built(), 1u);
  }
}

TEST(Bin, KeptPathsGiveTheSameUploadAndAreSharedAcrossFrames) {
  auto a = box(), b = a, c = a;
  b.stroke = Stroke{3};
  c.geometry = GeometryRef::generated(make_path32({0,1,1,4}, {{-9,-9},{9,-9},{0,14}}));
  OutlineStore outlines;
  PathStore kept, small(size_t(1) << 11);
  const auto words = [](const Upload& u) {
    std::vector<uint32_t> w(u.path_words);
    write_paths(u, std::as_writable_bytes(std::span(w)));
    return w;
  };
  for (int i = 0; i < 3; ++i) {
    std::vector<Draw2> draws{a, b, a};
    if (i) draws.insert(draws.begin(), c);  // moves every offset
    const auto f = frame(draws);
    const auto fresh = build(*f, 0, 64, 64, outlines);
    for (PathStore* store : {&kept, &small}) {
      const auto u = build(*f, 0, 64, 64, outlines, {}, .05f, store);
      EXPECT_EQ(words(u), words(fresh));
      EXPECT_EQ(u.constants, fresh.constants);
      ASSERT_EQ(u.draws.size(), fresh.draws.size());
      for (size_t k = 0; k < u.draws.size(); ++k) EXPECT_EQ(u.draws[k].path, fresh.draws[k].path);
    }
    const auto again = build(*f, 0, 64, 64, outlines, {}, .05f, &kept);
    EXPECT_EQ(again.paths.back().words, build(*f, 0, 64, 64, outlines, {}, .05f, &kept).paths.back().words);
  }
  EXPECT_LE(small.bytes(), size_t(1) << 11);
  EXPECT_GT(small.bytes(), 0u);
}

// Whether the kernels stay within them is bin_gpu_test.cpp's to say.
TEST(Bin, EightCurvesAtOnceAreBoundedNoCloserThanEachByItself) {
  // Curves of each degree at every scale: inside a tile, across several,
  // partly and wholly out of view, far out, and doubled back on themselves.
  uint32_t seed = 7;
  const auto next = [&](float span) {
    seed = seed*1664525u+1013904223u;
    return span*(float(seed>>8)/float(1<<23)-1);
  };
  OutlineStore outlines;
  for (const float size : {.5f, 4.f, 30.f, 300.f, 20000.f}) {
    std::vector<Draw2> draws;
    for (int k = 0; k < 12; ++k) {
      std::vector<uint8_t> verbs{0};
      std::vector<Vec2> points{{next(40), next(40)}};
      const int count = 1 + int(next(20)+20);
      for (int i = 0; i < count; ++i) {
        const uint8_t v = uint8_t(1+(seed>>13)%3);
        verbs.push_back(v);
        const Vec2 from = points.back();
        for (int j = 0; j < v; ++j) points.push_back({from[0]+next(size), from[1]+next(size)});
        if (i % 9 == 8) verbs.push_back(4);
      }
      auto d = box();
      d.geometry = GeometryRef::generated(make_path32(std::move(verbs), std::move(points)));
      d.transform = {1+next(.5f), next(.3f), next(.3f), -1+next(.5f), next(20), next(20)};
      draws.push_back(d);
    }
    const auto f = frame(draws);
    const auto lanes = build(*f, 0, 650, 650, outlines), each = build(*f, 0, 650, 650, outlines, {}, .05f, nullptr, false);
    EXPECT_EQ(lanes.refusal, each.refusal) << size;
    const auto &x = lanes.bounds, &y = each.bounds;
    EXPECT_EQ(x.verbs, y.verbs) << size;
    EXPECT_EQ(x.path_tiles, y.path_tiles) << size;
    for (const auto of : {&Bounds::chords, &Bounds::max_chords, &Bounds::steps, &Bounds::row_visits, &Bounds::incidences,
                          &Bounds::max_tile_segments, &Bounds::max_path_segments, &Bounds::work_words}) {
      EXPECT_GE(x.*of, y.*of) << size;
      EXPECT_LE(x.*of, 4*uint64_t(y.*of)) << size;
    }
    if (size < 1000) EXPECT_TRUE(each) << each.refusal;
  }
}

TEST(Bin, AKeptResourceIsNotReadAgain) {
  const auto a = box();
  auto r = a;
  r.geometry = GeometryRef::resource(a.geometry.hash);
  OutlineStore outlines;
  PathStore kept;
  int read = 0;
  std::vector<uint8_t> bytes;
  {
    flatbuffers::FlatBufferBuilder b;
    std::vector<uint8_t> verbs;
    std::vector<double> points;
    for (auto v : a.geometry.path->verbs) verbs.push_back(v);
    for (auto p : a.geometry.path->points) points.push_back(p[0]), points.push_back(p[1]);
    b.Finish(schema::CreatePathDataDirect(b, &verbs, &points));
    bytes.assign(b.GetBufferPointer(), b.GetBufferPointer()+b.GetSize());
  }
  const CpuResources lookup = [&](const ir::Hash&) { ++read; return std::span<const uint8_t>(bytes); };
  for (int i = 0; i < 2; ++i) ASSERT_TRUE(build(*frame({r}), 0, 64, 64, outlines, lookup, .05f, &kept));
  EXPECT_EQ(read, 1);
}

TEST(Bin, RefuseUnboundedGeometryAndOversizeP6GridBeforeNarrowing) {
  OutlineStore store;
  auto a = box();
  a.geometry = GeometryRef::generated(make_path32({0,2}, {{-4,0},{0,8},{4,0}}));
  EXPECT_EQ(build(*frame({a}), 0, 64,64, store, {}, 0x1p-24f).refusal, "P2 curve subdivision");
  a.geometry = GeometryRef::generated(make_path32({0,1}, {{-0x1p22f,0},{0x1p22f,0}}));
  EXPECT_EQ(build(*frame({a}), 0, 64,64, store).refusal, "P2 clip range");
  // 256 x 256 tiles is one past Vulkan's portable X dispatch limit.
  EXPECT_EQ(build(*frame({box()}), 0, 4096,4096, store).refusal, "P6 groups");
  // The rank total would wrap before reaching the scan if added in 32 bits.
  a = box();
  a.transform[0] = a.transform[3] = 4;
  EXPECT_EQ(build(*frame(std::vector<Draw2>(512,a)), 0, 3840,2160, store).refusal, "P4 rank pairs");
}

TEST(Bin, RefusalNamesTheUnsafePassNotAClearDraw) {
  auto a = box();
  OutlineStore store;
  EXPECT_EQ(build(*frame(std::vector<Draw2>(513,a)), 0, 64,64, store).refusal, "P6 entries");
  EXPECT_EQ(build(*frame({}), 0, 16384,16384, store).refusal, "P4 scan");
  a.opacity = 0;
  auto empty = build(*frame(std::vector<Draw2>(513,a)), 0, 64,64, store);
  ASSERT_TRUE(empty) << empty.refusal;
  EXPECT_TRUE(empty.paths.empty());
  EXPECT_EQ(empty.bounds.verbs, 0u);
  EXPECT_GE(empty.bounds.work_words, 17u);
}
}  // namespace
}  // namespace palladion::render::coverage2d::bin
