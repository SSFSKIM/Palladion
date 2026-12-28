#include "../src/paths.h"
#include "../src/tiles.h"
#include "palladion/render/coverage2d/bin.h"

#include "groups_fixture.h"

#include <flatbuffers/flatbuffers.h>
#include <gtest/gtest.h>

#include <atomic>
#include <barrier>
#include <bit>
#include <cstring>
#include <cmath>
#include <functional>
#include <map>
#include <random>
#include <set>
#include <thread>
#include <utility>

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
  scene::View v;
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
  auto u = build(*frame({hidden, clear, a, clear, a}), 0, 64, 64);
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
  EXPECT_GE(u.bounds.rank_pairs, 16u);
  EXPECT_GE(u.bounds.incidences, 64u);
  EXPECT_GE(u.bounds.max_tile_segments, 4u);
  clear.color[0] = -1;
  EXPECT_THROW(build(*frame({clear}), 0, 64, 64), std::invalid_argument);
}

TEST(Bin, StrokeSharesAnUnplacedOutlineAcrossTranslationsAndSteps) {
  auto a = box(), b = a;
  a.stroke = Stroke{3};
  auto c = a;
  c.transform[4] = 7;
  for (int i = 0; i < 2; ++i) {
    auto u = build(*frame({a,b,c}), 0, 64, 64);
    ASSERT_TRUE(u) << u.refusal;
    ASSERT_EQ(u.paths.size(), 2u);
    ASSERT_EQ(u.draws.size(), 3u);
    EXPECT_EQ(u.draws[0].path, u.draws[2].path);
    EXPECT_NE(u.draws[0].path, u.draws[1].path);
    EXPECT_NE(u.draws[0].map, u.draws[2].map);
    EXPECT_EQ(u.draws[0].path, u.paths[0].offset);
    EXPECT_EQ(u.draws[1].path, u.paths[1].offset);
    EXPECT_EQ(u.path_words, u.paths[0].words->words.size()+u.paths[1].words->words.size());
  }
}

TEST(Bin, KeptPathsGiveTheSameUploadAndAreSharedAcrossFrames) {
  auto a = box(), b = a, c = a;
  b.stroke = Stroke{3};
  c.geometry = GeometryRef::generated(make_path32({0,1,1,4}, {{-9,-9},{9,-9},{0,14}}));
  PathStore kept, small(size_t(9) << 10);  // a picture's new paths and no more in each of its tables
  const auto words = [](const Upload& u) {
    std::vector<uint32_t> w(u.path_words);
    write_paths(u, std::as_writable_bytes(std::span(w)));
    return w;
  };
  for (int i = 0; i < 7; ++i) {
    std::vector<Draw2> draws{a, b, a};
    if (i) draws.insert(draws.begin(), c);  // moves every offset
    for (int k = 3; k < i; ++k) {  // some only here, so that what stays moves from table to table
      draws.push_back(i % 2 ? a : b);
      draws.back().geometry = GeometryRef::generated(make_path32({0,2,4}, {{-9,float(k)},{9,float(i)},{0,14}}));
    }
    const auto f = frame(draws);
    const auto fresh = build(*f, 0, 64, 64);
    for (PathStore* store : {&kept, &small}) {
      const auto u = build(*f, 0, 64, 64, {}, kCurveTolerance, store);
      EXPECT_EQ(words(u), words(fresh));
      EXPECT_EQ(u.constants, fresh.constants);
      ASSERT_EQ(u.draws.size(), fresh.draws.size());
      for (size_t k = 0; k < u.draws.size(); ++k) EXPECT_EQ(u.draws[k].path, fresh.draws[k].path);
    }
    const auto again = build(*f, 0, 64, 64, {}, kCurveTolerance, &kept);
    EXPECT_EQ(again.paths.back().words, build(*f, 0, 64, 64, {}, kCurveTolerance, &kept).paths.back().words);
  }
  EXPECT_LE(small.bytes(), size_t(9) << 10);
  EXPECT_GT(small.bytes(), 0u);
}

TEST(Bin, ManyWorkersOnePathStore) {
  // Frames that share most of their paths, some of one frame only, from tables that keep giving way.
  std::vector<std::shared_ptr<const FrameDescription>> frames;
  std::vector<std::vector<uint32_t>> fresh;
  const auto words = [](const Upload& u) {
    std::vector<uint32_t> w(u.path_words);
    write_paths(u, std::as_writable_bytes(std::span(w)));
    return w;
  };
  for (int i = 0; i < 40; ++i) {
    std::vector<Draw2> draws;
    for (int k = 0; k < 60; ++k) {
      draws.push_back(box());
      const float at = float(k % 6 ? k+i/8 : 1000+60*i+k);
      draws.back().geometry = GeometryRef::generated(make_path32({0,2,1,4}, {{-9,at/64},{9,-9},{0,14},{at/128,3}}));
      if (k % 3 == 0) draws.back().stroke = Stroke{1};
    }
    frames.push_back(frame(draws));
    fresh.push_back(words(build(*frames.back(), 0, 64, 64)));
  }
  for (const size_t bytes : {size_t(1) << 26, size_t(60) << 10}) {
    PathStore store(bytes);
    std::vector<std::thread> team;
    std::atomic<int> wrong{0};
    for (int id = 0; id < 8; ++id)
      team.emplace_back([&, id] {
        for (int round = 0; round < 6; ++round)
          for (size_t i = size_t(id) % 5; i < frames.size(); ++i)
            wrong += words(build(*frames[i], 0, 64, 64, {}, kCurveTolerance, &store)) != fresh[i];
      });
    for (auto& t : team) t.join();
    EXPECT_EQ(wrong, 0);
    EXPECT_GT(store.bytes(), 0u);
    EXPECT_LE(store.bytes(), bytes);
  }
}

TEST(Bin, FramesMadeAtOnceOutlineEachStrokeOnce) {
  // As a video starts: many frames at once that draw the same strokes, here and there a fill among them.
  constexpr int kStrokes = 60, kWorkers = 8;
  const auto words = [](const Upload& u) {
    std::vector<uint32_t> w(u.path_words);
    write_paths(u, std::as_writable_bytes(std::span(w)));
    return w;
  };
  std::vector<std::vector<uint8_t>> resources;
  std::map<palladion::ir::Hash, size_t> places;
  for (const bool resource : {false, true}) {
    std::vector<std::shared_ptr<const FrameDescription>> frames;
    std::vector<std::vector<uint32_t>> fresh;
    const CpuResources read = [&](const palladion::ir::Hash& h) { return std::span<const uint8_t>(resources[places.at(h)]); };
    for (int f = 0; f < kWorkers; ++f) {
      std::vector<Draw2> draws;
      for (int k = 0; k < kStrokes; ++k) {
        const int at = (k + 7 * f) % kStrokes;  // in another order in each
        draws.push_back(box());
        const auto path = make_path32({0,2,3,1}, {{-9,float(at)/8},{9,-9},{0,14},{3,3},{8,float(at)/4},{-2,-4},{at/16.f,3}});
        draws.back().geometry = GeometryRef::generated(path);
        if (resource) {
          flatbuffers::FlatBufferBuilder b;
          const std::vector<uint8_t> verbs(path->verbs.begin(), path->verbs.end());
          std::vector<double> points;
          for (const auto& p : path->points) points.insert(points.end(), {double(p[0]), double(p[1])});
          b.Finish(schema::CreatePathDataDirect(b, &verbs, &points));
          if (places.try_emplace(path->hash, resources.size()).second) resources.emplace_back(b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize());
          draws.back().geometry = GeometryRef::resource(path->hash);
        }
        if (k % 9) draws.back().stroke = Stroke{1.5f};
      }
      frames.push_back(frame(draws));
      fresh.push_back(words(build(*frames.back(), 0, 64, 64, read)));
    }
    std::set<int> stroked;
    for (int f = 0; f < kWorkers; ++f)
      for (int k = 0; k < kStrokes; ++k)
        if (k % 9) stroked.insert((k + 7 * f) % kStrokes);
    for (int round = 0; round < 20; ++round) {
      PathStore store;
      std::barrier start(kWorkers);
      std::vector<std::thread> team;
      std::atomic<int> wrong{0};
      for (int f = 0; f < kWorkers; ++f)
        team.emplace_back([&, f] {
          start.arrive_and_wait();
          wrong += words(build(*frames[size_t(f)], 0, 64, 64, read, kCurveTolerance, &store)) != fresh[size_t(f)];
        });
      for (auto& t : team) t.join();
      EXPECT_EQ(wrong, 0);
      // A generated one is kept from the second time on that it is asked for: where nobody asked before its first maker was done.
      EXPECT_GE(store.outlined(), stroked.size());
      EXPECT_LE(store.outlined(), stroked.size() * (resource ? 1 : 2));
      const auto before = store.outlined();
      for (int again = 0; again < 2; ++again)
        for (int f = 0; f < kWorkers; ++f) EXPECT_EQ(words(build(*frames[size_t(f)], 0, 64, 64, read, kCurveTolerance, &store)), fresh[size_t(f)]);
      EXPECT_LE(store.outlined(), std::max<uint64_t>(before, 2 * stroked.size()));
    }
  }
}

TEST(Bin, AStrokeItsMakerLeavesIsMadeByTheOthers) {
  PathStore store;
  const std::vector<uint32_t> name(40, 7), other(40, 9);
  auto maker = std::make_unique<Outlining>(&store);
  ASSERT_TRUE(maker->mine({1, name}, 0));
  Outlining waits(&store);
  EXPECT_FALSE(waits.mine({1, name}, 3));
  EXPECT_TRUE(waits.mine({1, other}, 4)) << "of the same hash, and another";
  ASSERT_EQ(waits.others().size(), 1u);
  EXPECT_EQ(waits.others()[0].path, 3u);
  std::thread gives_up([&] { maker.reset(); });
  EXPECT_FALSE(waits.others()[0].take());
  gives_up.join();
  Outlining later(&store);
  EXPECT_TRUE(later.mine({1, name}, 0)) << "nobody has it now";
  EXPECT_FALSE(later.mine({1, other}, 1));
}

float real(uint32_t v) { return std::bit_cast<float>(v); }

curve::Contours contours_of(const Path32& path) {
  curve::Contours same;
  for (size_t i = 0, at = 0; i < path.verbs.size(); ++i) {
    if (path.verbs[i] == 4) same.ends.push_back(uint32_t(at));
    else for (uint8_t left = std::max<uint8_t>(path.verbs[i], 1); left; --left, ++at) {
      same.points.push_back({path.points[at][0], path.points[at][1]});
      same.controls.push_back(left > 1);
    }
  }
  return same;
}

TEST(Bin, AStrokeIsPackedAsItsOutlineIs) {
  // Two contours a ring, a ring that closes by its ends alone, one that stays open, and points a
  // Metal device would read as zero.
  const auto path = make_path32({0,1,1,4, 0,3,1,1, 0,1,1}, {{-9,-9},{9,-9},{0,14}, {20,0},{24,9},{31,9},{33,0},{26,-8},{20,0},
                                                            {0x1p-130f,0},{0,30},{4,30}});
  auto d = box();
  d.geometry = GeometryRef::generated(path);
  d.stroke = Stroke{0x1p-3f};
  const auto f = frame({d});
  const auto u = build(*f, 0, 64, 64);
  ASSERT_TRUE(u) << u.refusal;
  StrokePlan plan;
  plan_stroke(*f->overlay[0]->draws[0], f->overlay[0]->header, *path, 64/f->view->frame_size[0], 64, 64, kCurveTolerance, plan);
  ASSERT_EQ(plan.key.closed, std::vector<uint32_t>{2});  // the first has a Close of its own
  std::vector<uint32_t> name;
  append_name(plan.key, name);
  OutlineKey back;
  outline_key({name_hash(name), name}, back);
  EXPECT_EQ(back, plan.key);
  auto outline = build_sides(plan.key, *path);
  ASSERT_EQ(outline.sides.size(), 2*outline.curves.size());
  const float first_y = std::exchange(outline.path.points[0][1], -0x1p-140f);
  curve::Contours same = contours_of(outline.path);
  ASSERT_EQ(same.ends.size(), 5u);
  // Without its sides both forms are the same words.
  Chunks chunks;
  const PathWords &a = chunks.pack({1, name}, outline.path)->path, &b = chunks.pack({2, name}, same)->path;
  EXPECT_TRUE(std::ranges::equal(a.words, b.words));
  EXPECT_EQ(b.words[b.words[1]+1], 0x80000000u);
  EXPECT_EQ(a.sides, 0u);

  same.points[0].y = first_y;
  same.sides = outline.sides, same.curves = outline.curves, same.half = outline.half;
  const PathEntry* entry = chunks.pack({3, name}, same);
  const PathWords &c = entry->path, &made = *u.paths.at(0).words;
  EXPECT_EQ(made.words.size(), c.words.size());
  const size_t first = c.words[1], verbs = c.words[0];
  EXPECT_TRUE(std::ranges::equal(made.words.subspan(6), c.words.subspan(6)));
  EXPECT_TRUE(std::ranges::equal(made.words.first(2), c.words.first(2)));
  EXPECT_EQ(first, 6+3*verbs+2);
  EXPECT_EQ(c.words[first-2], 0u);  // so near the origin nothing is lost by rounding
  EXPECT_EQ(real(c.words[first-1]), outline.half);
  EXPECT_EQ(c.sides, outline.sides.size());
  const auto point = [&](size_t i) { return curve::Point{real(c.words[first+2*i]), real(c.words[first+2*i+1])}; };
  size_t side = 0;
  for (size_t i = 0; i < verbs; ++i) {
    const uint32_t* v = c.words.data()+6+3*i;
    if (!(v[0]&G2_SIDE)) continue;
    const auto& s = outline.sides.at(side++);
    const auto& cubic = outline.curves[s.curve];
    EXPECT_EQ(v[0], 2u|G2_SIDE|cubic.chords<<8);
    EXPECT_EQ(v[1]+1, s.end);
    EXPECT_EQ((v[2]&G2_SIDE_BACK) != 0, s.back);
    for (size_t k = 0; k < 4; ++k) {
      const auto p = point((v[2]&~G2_SIDE_BACK)+k);
      EXPECT_EQ(p, cubic.p[k]);
      EXPECT_LE(real(c.words[2]), p.x-outline.half);
      EXPECT_GE(real(c.words[5]), p.y+outline.half);
    }
    EXPECT_LE(cubic.chords, c.chords);
  }
  EXPECT_EQ(side, outline.sides.size());
  const PathWords& again = chunks.copy(*entry)->path;
  EXPECT_TRUE(std::ranges::equal(again.words, c.words));
  EXPECT_EQ(again.sides, c.sides);
  EXPECT_EQ(again.chords, c.chords);
  EXPECT_EQ(std::memcmp(again.groups.data(), c.groups.data(), c.groups.size_bytes()), 0);
}

TEST(Bin, AGroupHoldsEachOfItsCurves) {
  // Lines and curves of very different sizes, the last block not full.
  std::vector<uint8_t> verbs{0};
  std::vector<Vec2> points{{0,0}};
  for (int i = 0; i < 77; ++i) {
    const float size = i % 8 == i / 8 ? 40.f : .5f, s = i % 2 ? size : -size;
    const uint8_t v = i < 24 ? 1 : uint8_t(1+i%3);
    verbs.push_back(v);
    for (int k = 1; k <= v; ++k) points.push_back({float(i)+s*float(k), float(-i)+s*float(k*k)});
  }
  Chunks chunks;
  const std::vector<uint32_t> name(9);
  const PathWords& p = chunks.pack({1, name}, *make_path32(std::move(verbs), std::move(points)))->path;
  ASSERT_EQ(p.words[0], 78u);  // and the close
  for (uint32_t k = 0; k < p.blocks(); ++k) {
    const auto& g = p.groups[k/8];
    const uint32_t j = k%8, all = std::min(8u, p.words[0]-8*k);
    PathWords::Curves c;
    p.curves(k, c);
    EXPECT_EQ(g.count[j], float(all));
    float bent = 0;
    for (uint32_t i = 0; i < all; ++i) {
      float x0 = c.x[0][i], x1 = x0, y0 = c.y[0][i], y1 = y0;
      for (int q = 0; q < 4; ++q) {
        EXPECT_LE(std::abs(c.x[q][i]-g.x[j]), g.w[j]) << k << ' ' << i;
        EXPECT_LE(std::abs(c.y[q][i]-g.y[j]), g.h[j]) << k << ' ' << i;
        x0 = std::min(x0, c.x[q][i]), x1 = std::max(x1, c.x[q][i]), y0 = std::min(y0, c.y[q][i]), y1 = std::max(y1, c.y[q][i]);
      }
      EXPECT_LE(std::hypot(x1-x0, y1-y0), g.reach[j]*(1+0x1p-20f)) << k << ' ' << i;
      bent += !c.lines[i];
    }
    EXPECT_EQ(g.bent[j], bent);
  }
}

TEST(Bin, APathInUseStaysWhileOthersComeAndGo) {
  const auto a = box();
  auto r = a, once = a;
  r.geometry = GeometryRef::resource(a.geometry.hash);
  flatbuffers::FlatBufferBuilder b;
  const std::vector<uint8_t> verbs{0,1,1,4};
  const std::vector<double> points{-9,-9,9,-9,0,14};
  b.Finish(schema::CreatePathDataDirect(b, &verbs, &points));
  int read = 0;
  const CpuResources lookup = [&](const ir::Hash&) { ++read; return std::span<const uint8_t>(b.GetBufferPointer(), b.GetSize()); };
  PathStore small(size_t(17) << 10);  // two pictures' new paths in each table
  for (int i = 0; i < 40; ++i) {
    once.geometry = GeometryRef::generated(make_path32({0,1,1,4}, {{-9,-9},{9,float(i)},{0,14}}));
    ASSERT_TRUE(build(*frame({r, once}), 0, 64, 64, lookup, kCurveTolerance, &small));
    EXPECT_LE(small.bytes(), size_t(17) << 10);
  }
  EXPECT_EQ(read, 1);
}

TEST(Bin, ACurveOutOfViewIsOneChordInLanesToo) {
  // Beside the view the kernel takes a curve in one chord, which meets every row it passes. The rest of the shape is
  // short lines, so that nothing else does.
  for (const float side : {-1.f, 1.f}) for (const float bend : {5.f, 10.f}) {
    auto d = box();
    std::vector<uint8_t> verbs{0};
    std::vector<Vec2> points{{side*345, -225}};
    for (int k = 0; k < 3; ++k) {
      verbs.push_back(2);
      points.push_back({side*(345+bend), -150.f+150*k});
      points.push_back({side*345, -75.f+150*k});
    }
    const auto line = [&](float x, float y) { verbs.push_back(1), points.push_back({side*x, y}); };
    for (int k = 1; k < 5; ++k) line(345.f-10*k, 225);
    for (int k = 0; k < 90; ++k) line(305, 225.f-5*k);
    for (int k = 4; k >= 0; --k) line(345.f-10*k, -225);
    d.geometry = GeometryRef::generated(make_path32(std::move(verbs), std::move(points)));
    d.transform = {64/650., 0, 0, 64/650., 0, 0};  // the frame is 64 across
    const auto f = frame({d});
    const auto lanes = build(*f, 0, 650, 650), each = build(*f, 0, 650, 650, {}, kCurveTolerance, nullptr, false);
    ASSERT_TRUE(lanes && each);
    if (side < 0) EXPECT_GE(each.bounds.max_row_visits, 10u);  // right of the view no row is walked
    EXPECT_GE(lanes.bounds.max_row_visits, each.bounds.max_row_visits);
    EXPECT_GE(lanes.bounds.row_visits, each.bounds.row_visits);
  }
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
    const auto lanes = build(*f, 0, 650, 650), each = build(*f, 0, 650, 650, {}, kCurveTolerance, nullptr, false);
    EXPECT_EQ(lanes.refusal, each.refusal) << size;
    const auto &x = lanes.bounds, &y = each.bounds;
    EXPECT_EQ(x.verbs, y.verbs) << size;
    EXPECT_EQ(x.path_tiles, y.path_tiles) << size;
    for (const auto of : {&Bounds::chords, &Bounds::max_chords, &Bounds::steps, &Bounds::row_visits, &Bounds::incidences,
                          &Bounds::max_tile_segments, &Bounds::max_path_segments, &Bounds::work_words}) {
      EXPECT_GE(x.*of, y.*of) << size;
      EXPECT_LE(x.*of, 4*uint64_t(y.*of)) << size;
    }
    EXPECT_GE(x.max_row_visits, y.max_row_visits) << size;
    EXPECT_GE(x.max_incidences, y.max_incidences) << size;
    if (size < 1000) EXPECT_TRUE(each) << each.refusal;
  }
}

// Every chord of a side, its first and last end too, which were rounded before the zoom. And eight sides at once, and their
// groups, are bounded no closer than each by itself.
TEST(Bin, ASideLiesWithinItsBoundsFarIntoAZoom) {
  std::mt19937 random(29);
  const auto in = [&](double a, double b) { return a + (b-a)*double(random())/4294967296.; };
  constexpr float px = 10;  // a unit, in a frame of 640 px
  for (const double zoom : {1., 100., 1000., 10000., 30000.}) {
    SCOPED_TRACE(zoom);
    size_t sides = 0, rests = 0, out = 0;
    for (int i = 0; i < 150; ++i) {
      std::vector<Draw2> draws;
      for (int k = 0; k < 12; ++k) {
        // One in three is as large in its own space however far the zoom.
        const double size = std::exp2(in(1, 9))*(k%3 ? 1 : zoom), ox = in(-1000, 1000), oy = in(-1000, 1000);
        std::vector<uint8_t> verbs{0};
        std::vector<Vec2> points{{float(ox), float(oy)}};
        double x = ox, y = oy, heading = in(0, 6.28);
        for (int n = 1+int(in(0, 9)); n; --n) {
          verbs.push_back(uint8_t(2+(random()&1)));
          for (int j = 0; j < verbs.back(); ++j) {
            x += .4*size*std::cos(heading)/zoom, y += .4*size*std::sin(heading)/zoom, heading += in(-1.4, 1.4);
            points.push_back({float(x), float(y)});
          }
        }
        auto d = box();
        d.geometry = GeometryRef::generated(make_path32(std::move(verbs), std::move(points)));
        d.transform = {float(zoom/px), 0, 0, float(zoom/px), float(-zoom/px*ox+in(-30, 30)), float(-zoom/px*oy+in(-30, 30))};
        d.stroke = Stroke{float(std::exp2(in(0, 6))/zoom), schema::LineJoin(random()%3), schema::LineCap(random()%3)};
        draws.push_back(d);
      }
      const auto f = frame(draws);
      const auto lanes = build(*f, 0, 640, 640), each = build(*f, 0, 640, 640, {}, kCurveTolerance, nullptr, false);
      EXPECT_EQ(lanes.refusal, each.refusal);
      const auto &a = lanes.bounds, &b = each.bounds;
      for (const auto of : {&Bounds::chords, &Bounds::max_chords, &Bounds::steps, &Bounds::row_visits, &Bounds::incidences, &Bounds::max_row_visits,
                            &Bounds::max_incidences}) EXPECT_GE(a.*of, b.*of);  // of a tile's segments a side by itself may count two more in each quarter

      Chunks chunks;
      const auto view = view_of(640, 640, kCurveTolerance);
      for (const auto& d : draws) {
        StrokePlan plan;
        plan_stroke(d, f->overlay[0]->header, *d.geometry.path, px, 640, 640, kCurveTolerance, plan);
        std::vector<uint32_t> name;
        append_name(plan.key, name);
        const auto cut = build_sides(plan.key, *d.geometry.path);
        curve::Contours same = contours_of(cut.path);
        same.sides = cut.sides, same.curves = cut.curves, same.half = cut.half, same.rests = cut.rests;
        const PathWords& p = chunks.pack({name_hash(name), name}, same)->path;
        for (uint32_t v = 0; v < p.words[0]; ++v) {
          const uint32_t* w = p.words.data()+G2_HEADER+G2_VERB_WORDS*v;
          if (!(w[0]&G2_SIDE)) continue;
          const Side s = side_of(p, plan.to_px, w);
          Measured m;
          try { m = measure(s, view); }
          catch (const Refused&) { ++out; continue; }
          if (m.away) { ++out; continue; }
          ASSERT_EQ(m.chords, s.chords);
          const auto& group = p.groups[v/64];
          const float scale = sides::sides_scale(plan.to_px.a, plan.to_px.b), reach = group.reach[v/8%8]*scale+2*m.margin;
          const curve::Point box[] = {plan.to_px.apply({real(p.words[2]), real(p.words[3])}), plan.to_px.apply({real(p.words[4]), real(p.words[5])})};
          const float over = kCurveTolerance+m.margin+s.ends;
          curve::Point last = s.from;
          for (uint32_t j = 0; j <= s.chords; ++j) {
            const auto q = j == 0 ? s.from : j == s.chords ? s.to : sides::sides_end(s.curve, s.half, s.chords, j);
            ASSERT_TRUE(q.x >= m.x0-m.margin && q.x <= m.x1+m.margin && q.y >= m.y0-m.margin && q.y <= m.y1+m.margin) << j << " of " << s.chords;
            ASSERT_TRUE(q.x >= box[0].x-over && q.x <= box[1].x+over && q.y >= box[0].y-over && q.y <= box[1].y+over) << j << " of " << s.chords;
            if (!j) continue;
            const float dx = q.x-last.x, dy = q.y-last.y, slack = 2*m.margin, n = float(s.chords);
            ASSERT_TRUE(dx <= 3*m.dx1/n+slack && -dx <= -3*m.dx0/n+slack && dy <= 3*m.dy1/n+slack && -dy <= -3*m.dy0/n+slack) << j << " of " << n;
            ASSERT_LE(std::hypot(dx, dy), reach+2*kCurveTolerance) << j << " of " << n;
            last = q;
          }
          ++sides, rests += p.words[p.words[1]-2] != 0;
        }
      }
    }
    std::printf("zoom %g: %zu sides, %zu with what rounding left out; %zu out of view or refused\n", zoom, sides, rests, out);
    EXPECT_GT(sides, 1000u);
    if (zoom > 1) EXPECT_GT(rests, 1000u);
  }
}

TEST(Bin, AKeptResourceIsNotReadAgain) {
  const auto a = box();
  auto r = a;
  r.geometry = GeometryRef::resource(a.geometry.hash);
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
  for (int i = 0; i < 2; ++i) ASSERT_TRUE(build(*frame({r}), 0, 64, 64, lookup, kCurveTolerance, &kept));
  EXPECT_EQ(read, 1);
}

TEST(Bin, GroupsKeepWhatCanShow) {
  const auto laid = [](std::vector<Draw2> draws, std::vector<DrawGroup> groups) {
    scene::View v;
    v.frame_size = {64,64};
    DescriptionBuilder b;
    b.view(v);
    b.overlay_step(std::move(draws), std::nullopt, std::nullopt, std::move(groups));
    return build(*b.finish(), 0, 64, 64);
  };
  const auto kept = [](const Upload& u) {
    std::vector<uint32_t> out;
    for (const Draw& d : u.draws) out.push_back(d.original);
    return out;
  };
  const auto all = std::vector<uint32_t>{0,1,2,3};
  const auto a = box();
  auto clear = a, nothing = a;
  clear.color[3] = 0;
  nothing.geometry = GeometryRef::generated(make_path32({}, {}));
  // One that neither clips nor sets its draws apart is none.
  auto u = laid({a,a,a,a}, {{.first = 1, .last = 3}});
  ASSERT_TRUE(u) << u.refusal;
  EXPECT_FALSE(u.folds);
  EXPECT_EQ(u.bounds.cover_words, 0u);
  // Of opacity 0: nothing of it is laid out, nor of a group inside it.
  u = laid({a,a,a,a}, {{.first = 1, .last = 3, .opacity = 0}, {.first = 2, .last = 3, .opacity = .5f}});
  EXPECT_EQ(kept(u), (std::vector<uint32_t>{0,3}));
  EXPECT_TRUE(u.folds);  // as the CPU's records say, though nothing is left to fold
  // A clip without a point hides its draws; one in a clear colour is a clip like any other.
  u = laid({a,nothing,a,a}, {{.first = 1, .last = 3, .clipped = true}});
  EXPECT_EQ(kept(u), (std::vector<uint32_t>{0,3}));
  u = laid({a,clear,a,a}, {{.first = 1, .last = 3, .clipped = true}});
  EXPECT_EQ(kept(u), all);
  EXPECT_TRUE(u.folds);
  EXPECT_FALSE(u.draws[0].flags & G2_GROUPED);
  EXPECT_TRUE(u.draws[2].flags & G2_GROUPED);
  EXPECT_FALSE(u.draws[3].flags & G2_GROUPED);
  // Each draw has a row more for what a group can hand it.
  u = laid({a,a,a,a}, {{.first = 1, .last = 3, .opacity = .5f}});
  EXPECT_EQ(u.rows, 6u);
  EXPECT_GT(u.bounds.pixels, 0u);
  // Sixteen levels at once can be drawn, and not seventeen.
  for (const size_t deep : {15u,16u}) {
    u = laid({a,a,a,a}, std::vector<DrawGroup>(deep, {.first = 0, .last = 4, .opacity = .5f}));
    EXPECT_EQ(u.refusal, deep == 15 ? "" : "groups in one another");
  }
  auto line = a;
  line.stroke = Stroke{1};
  EXPECT_THROW(laid({line,a}, {{.first = 0, .last = 2, .clipped = true}}), std::invalid_argument);
}

// What seen.h leaves out of a tile is not in the record that the oracle folds there, and neither is a clip of what is.
TEST(Bin, WhatIsLeftOutFoldingCutsToo) {
  using testing::Scene;
  const auto wider = [](const Scene& of, float by) {
    Scene s(int(float(of.width)*by), int(float(of.height)*by));
    s.groups = of.groups;
    for (size_t i = 0; i < of.paints.size(); ++i) {
      std::vector<curve::Point> points;
      for (const auto p : of.list.draws[i].path->points()) points.push_back({p.x*by, p.y*by});
      s.draw(testing::poly(points), of.colours[i], of.paints[i].blend());
    }
    return s;
  };
  size_t boxes = 0, kept = 0, shown = 0;
  for (uint32_t seed = 0; seed < 600; ++seed) {
    Scene s = wider(testing::random_scene(seed), seed%3 ? 5.f : 1.f);
    const auto f = testing::frame_of(s);
    const auto plain = build(*f, 0, s.width, s.height, {}, kCurveTolerance, nullptr, true, nullptr, nullptr, nullptr, true, {}, false, See::Never);
    const auto u = build(*f, 0, s.width, s.height, {}, kCurveTolerance, nullptr, true, nullptr, nullptr, nullptr, true, {}, false, See::Always);
    ASSERT_TRUE(plain && u) << plain.refusal << u.refusal;
    boxes += plain.bounds.path_tiles, kept += u.bounds.path_tiles;
    EXPECT_LE(u.bounds.path_tiles, plain.bounds.path_tiles);
    EXPECT_LE(u.bounds.incidences, plain.bounds.incidences);
    const auto word = [&](uint32_t at) { return u.tables.at(at-u.draws.size()*G2_DRAW_WORDS); };
    const uint32_t across = u.constants[C_TX], runs = u.constants[C_RUN_COUNT];
    std::set<std::pair<uint32_t,uint32_t>> seen;  // tile, draw
    uint32_t next = 0;
    for (uint32_t i = 0; i < runs; ++i) {
      const uint32_t w = u.constants[C_RUNS]+G2_RUN_WORDS*i, x = word(w)&0xffff, end = word(w)>>16;
      EXPECT_EQ(word(w+1), next);
      ASSERT_LT(x, end);
      next += end-x;
      for (uint32_t c = x; c < end; ++c) EXPECT_TRUE(seen.insert({word(w+3)*across+c, u.draws.at(word(w+2)).original}).second);
    }
    EXPECT_EQ(next, u.bounds.path_tiles);
    const Output o = s.render();
    const auto draw_of = [&](uint32_t row) {
      if (row < s.paints.size() || s.table.paint.empty()) return row;
      uint32_t d = 0;
      while (d+1 < s.paints.size() && s.table.paint[d+1] <= row) ++d;
      return d;
    };
    for (uint32_t t = 0; t < o.index.size(); ++t) {
      const auto r = o.view().tile(t);
      for (uint32_t j = 0; !r.empty() && j < r[0]; ++j) {
        const uint32_t e = r[(r[1]&kHasComplex ? 10 : 2)+j];
        if ((e&kBorder) == kBorder) continue;
        const uint32_t d = draw_of(e&kIndexMask);
        ++shown;
        EXPECT_TRUE(seen.count({t,d})) << "scene " << seed << ", tile " << t << ", draw " << d;
        for (uint32_t g = s.table.group_of(d), from = d; g != kNoGroup; g = s.table.parent[g]) {
          if (s.table.groups[g].mask != MaskKind::None && from >= s.table.groups[g].mask_first) break;
          if (s.table.groups[g].clipped) EXPECT_TRUE(seen.count({t,s.table.groups[g].first})) << "scene " << seed << ", tile " << t << ", the clip " << s.table.groups[g].first << " of draw " << d;
          from = s.table.groups[g].first;
        }
      }
    }
  }
  // The walk is of use, and near what is shown.
  EXPECT_LT(kept, boxes*3/4);
  EXPECT_LT(kept, shown*5/2);  // the shapes are small, and an edge tile counts where the box of one can lie
  std::printf("path tiles of boxes %zu, of what is seen %zu, in the records %zu\n", boxes, kept, shown);
}

// A draw covers what lies below it only if nothing of its paint lets that through: not a gradient with one clear stop, and
// not one that blends.
TEST(Bin, WhatLetsSomethingThroughHidesNothing) {
  const auto under = [](const std::function<void(Draw2&)>& change) {
    auto below = box(), above = below;
    above.geometry = GeometryRef::generated(make_path32({0,1,1,1,4}, {{-40,-40},{40,-40},{40,40},{-40,40}}));
    above.opacity = 1;
    change(above);
    const auto u = build(*frame({below, above}), 0, 64, 64, {}, kCurveTolerance, nullptr, true, nullptr, nullptr, nullptr, true, {}, false, See::Always);
    EXPECT_TRUE(u) << u.refusal;
    return std::ranges::count(u.draws, 0u, &Draw::original) == 1;
  };
  const auto gradient = [](float last) {
    return [last](Draw2& d) {
      Gradient g;
      g.stops = make_stop_list({{0, {.2f,.4f,.6f,1}}, {.5f, {.9f,.1f,.1f,last}}, {1, {.3f,.3f,.3f,1}}}, schema::Interpolation::Encoded, false);
      g.from = {-16,0}, g.to = {16,0};
      d.paint = PaintKind::Linear, d.color = {0,0,0,1}, d.gradient = std::make_shared<Gradient>(g);
    };
  };
  EXPECT_FALSE(under([](Draw2&) {}));
  EXPECT_FALSE(under(gradient(1)));
  EXPECT_TRUE(under(gradient(.99f)));
  EXPECT_TRUE(under([](Draw2& d) { d.blend = schema::BlendMode::Multiply; }));
}

TEST(Bin, RefuseUnboundedGeometryAndOversizeP6GridBeforeNarrowing) {
  auto a = box();
  a.geometry = GeometryRef::generated(make_path32({0,2}, {{-4,0},{0,8},{4,0}}));
  EXPECT_EQ(build(*frame({a}), 0, 64,64, {}, 0x1p-24f).refusal, "P2 curve subdivision");
  a.geometry = GeometryRef::generated(make_path32({0,1}, {{-0x1p22f,0},{0x1p22f,0}}));
  EXPECT_EQ(build(*frame({a}), 0, 64,64).refusal, "P2 clip range");
  // 256 x 256 tiles is one past Vulkan's portable X dispatch limit.
  EXPECT_EQ(build(*frame({box()}), 0, 4096,4096).refusal, "P6 groups");
  // The rank total would wrap before reaching the scan if added in 32 bits.
  a = box();
  a.transform[0] = a.transform[3] = 4;
  EXPECT_EQ(build(*frame(std::vector<Draw2>(512,a)), 0, 3840,2160).refusal, "P0 groups");
}

TEST(Bin, RefusalNamesTheUnsafePassNotAClearDraw) {
  auto a = box();
  const auto many = [&](See look) { return build(*frame(std::vector<Draw2>(513,a)), 0, 64,64, {}, kCurveTolerance, nullptr, true, nullptr, nullptr, nullptr, false, {}, false, look); };
  EXPECT_EQ(many(See::Never).refusal, "P6 entries");
  EXPECT_EQ(many(See::Auto).refusal, "");  // laid out for tiles of any depth
  EXPECT_EQ(many(See::Auto).bounds.deep_tiles, 16u);
  EXPECT_EQ(build(*frame({}), 0, 16384,16384).refusal, "P4 scan");
  a.opacity = 0;
  auto empty = build(*frame(std::vector<Draw2>(513,a)), 0, 64,64);
  ASSERT_TRUE(empty) << empty.refusal;
  EXPECT_TRUE(empty.paths.empty());
  EXPECT_EQ(empty.bounds.verbs, 0u);
  EXPECT_GE(empty.bounds.work_words, 17u);
}
}  // namespace
}  // namespace palladion::render::coverage2d::bin
