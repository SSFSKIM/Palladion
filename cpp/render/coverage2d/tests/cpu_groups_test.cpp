// Groups in the CPU executor against the reference: keys, records and pixels.
#include <gtest/gtest.h>

#include "groups_fixture.h"
#include "palladion/render/coverage2d/cpu.h"
#include "palladion/render/coverage2d/outline.h"
#include "palladion/render/coverage2d/rows.h"
#include "streams_check.h"

namespace palladion::render::coverage2d {
namespace {
using testing::frame_of, testing::Scene;

// The reference on the maps that the executor takes from the description.
Output reference(Scene& s, const scene::FrameDescription& f) {
  std::vector<LastMap> maps;
  for (const auto* d : f.overlay.at(0)->draws) maps.push_back(fill_map(*d, std::nullopt, 1, s.width, s.height));
  Output out;
  t0::ThreadPool pool(1);
  Paints p = s.painted();
  p.base = {};
  Model(pool).render(s.list, out, {}, .05f, maps, &p);
  return out;
}

struct Counted {
  size_t borders = 0, clipped = 0, taken = 0, sampled = 0, vanished = 0, levels = 0;
};

void same(const CpuStep& step, const Output& ref, Counted* n = nullptr) {
  const auto v = step.view();
  const size_t draws = step.paints().groups ? step.paints().groups->of_draw.size() : step.paints().size();
  ASSERT_EQ(v.index.size(), ref.index.size());
  for (size_t t = 0; t < v.index.size(); ++t) {
    ASSERT_EQ(v.index[t].key, ref.index[t].key) << t;
    ASSERT_EQ(canonical(v.tile(t)), canonical(ref.view().tile(t))) << t;
    const Record r = v.tile(t);
    if (!n) continue;
    if (r.empty()) {
      ++n->vanished;
      continue;
    }
    const auto entries = r.subspan(r[1] & kHasComplex ? 10 : 2, r[0]);
    uint32_t held = 1, levels = 1;
    std::vector<uint32_t> below;
    for (const uint32_t e : entries) {
      if (e < kBorder) continue;
      const uint32_t kind = (e & ~kBorder) >> kBorderShift;
      if (kind == 0) below.push_back(held);
      if (kind < 2) levels = std::max(levels, ++held);
      else held = below.back(), below.pop_back();
    }
    EXPECT_EQ(step.counts()[t].levels, levels);
    const bool taken = std::ranges::any_of(entries, [&](uint32_t e) { return e < kBorder && (e & kIndexMask) >= draws; });
    n->borders += levels > 1, n->taken += taken, n->sampled += (r[1] & kSampled) != 0;
    n->clipped += step.counts()[t].grouped && levels == 1 && !taken;
  }
  const auto a = step.finish();
  ASSERT_EQ(a.pixels, ref.pixels);
  ASSERT_EQ(a.entity, ref.entity);
}

TEST(CoverageCpuGroups, RandomScenes) {
  CpuExecutor one(1), two(2);
  Counted n;
  for (uint32_t seed = 0; seed < 1500; ++seed) {
    SCOPED_TRACE(seed);
    Scene s = testing::random_scene(seed);
    const auto f = frame_of(s);
    const Output ref = reference(s, *f);
    CpuFrame frame(f, s.width, s.height);
    CpuProfile profile;  // replays every key
    const CpuStep& step = frame.sizes(0, seed % 2 ? one : two, &profile);
    same(step, ref, &n);
    ASSERT_NO_THROW(n.levels += testing::check_streams(step).levels);
    if (HasFatalFailure() || HasFailure()) break;
  }
  EXPECT_GT(n.borders, 500u);
  EXPECT_GT(n.clipped, 60u);
  EXPECT_GT(n.taken, 200u);
  EXPECT_GT(n.sampled, 500u);
  EXPECT_GT(n.vanished, 20u);
  EXPECT_GT(n.levels, 500u);
}

// A scene that holds, one that changes a colour, a group's opacity, a clip or
// a shape, and the first again: what is taken over is what would be drawn.
// A clip without a point, as a shape that has shrunk to nothing, lets nothing through.
TEST(CoverageCpuGroups, AnEmptyClipHidesItsGroup) {
  Scene s(40, 40), without(40, 40);
  for (Scene* to : {&s, &without}) to->draw(testing::poly({{3, 4}, {36, 9}, {20, 37}}), {.9f, .5f, .3f, 1});
  s.open({.clipped = true, .opacity = .5f});
  s.draw(testing::box(-9, -9, 60, 60), {.2f, .4f, .9f, 1});
  s.draw(testing::box(5, 5, 20, 20), {.2f, .9f, .4f, 1});
  s.close();
  CpuExecutor worker(1);
  const auto f = frame_of(s), g = frame_of(without);
  CpuFrame frame(f, s.width, s.height), plain(g, s.width, s.height);
  const CpuStep& step = frame.sizes(0, worker);
  same(step, reference(s, *f));
  EXPECT_EQ(step.finish().pixels, plain.sizes(0, worker).finish().pixels);
}

// Many edges in a row of pixels, some of which begin where the clip has let nothing through.
TEST(CoverageCpuGroups, ALongRowUnderAClipKeepsItsEdges) {
  CpuExecutor worker(1);
  for (uint32_t seed = 0; seed < 60; ++seed) {
    SCOPED_TRACE(seed);
    std::mt19937 rng(seed);
    const auto f = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng); };
    const auto comb = [&] {
      std::vector<curve::Point> p;
      for (int k = 0; k < 60; ++k) p.push_back({f(-4, 44), 4 + .15f * float(k) + f(-1, 1)});
      return testing::poly(p);
    };
    const auto wedge = [&] { return testing::poly({{f(4, 30), f(-8, 4)}, {f(40, 60), f(-8, 50)}, {f(4, 30), f(36, 50)}}); };
    Scene s(40, 40);
    s.open({.clipped = true}, seed % 2 ? comb() : wedge());
    s.draw(seed % 2 ? wedge() : comb(), {.9f, .5f, .3f, .5f});
    if (seed % 4 > 1) s.draw(wedge(), {.2f, .5f, .9f, 1});
    s.close();
    const auto d = frame_of(s);
    CpuFrame frame(d, s.width, s.height);
    same(frame.sizes(0, worker), reference(s, *d));
    if (HasFatalFailure()) return;
  }
}

// A group of one draw leaves the same record at every opacity: at 1 with the draw's own paint, and under it with another.
TEST(CoverageCpuGroups, AFadeReusesTilesFromBothSidesOfItsEnds) {
  for (const auto mode : {CpuReuse::Mode::Copy, CpuReuse::Mode::Check}) {
    CpuExecutor worker(1);
    const auto reuse = std::make_shared<CpuReuse>(mode);
    Scene s(40, 40);
    s.draw(testing::box(-9, -9, 60, 60), {.2f, .4f, .9f, 1});
    s.open({});
    s.draw(testing::poly({{3, 4}, {36, 9}, {20, 37}}), {.9f, .5f, .3f, .5f});
    s.close();
    for (const float opacity : {1.f, 1.f, 1.f, .5f, .25f, 1.f, 1.f, 1.f, .5f, 1.f}) {
      SCOPED_TRACE(opacity);
      s.groups[0].opacity = opacity;
      const auto f = frame_of(s);
      const Output ref = reference(s, *f);
      CpuFrame frame(f, s.width, s.height, {}, .05f, Keys::Write, reuse);
      const CpuStep& step = frame.sizes(0, worker);
      same(step, ref);
      bool grouped = false;
      for (size_t t = 0; t < step.view().index.size(); ++t) grouped |= step.view().index[t].length && step.counts()[t].grouped;
      EXPECT_EQ(grouped, opacity < 1);
    }
  }
}

TEST(CoverageCpuGroups, ReuseGivesTheSame) {
  CpuExecutor worker(1);
  size_t reused = 0, grouped = 0;
  for (uint32_t seed = 0; seed < 400; ++seed) {
    SCOPED_TRACE(seed);
    std::mt19937 rng(seed + 5000);
    const auto reuse = std::make_shared<CpuReuse>(seed % 2 ? CpuReuse::Mode::Check : CpuReuse::Mode::Copy);
    Scene s = testing::random_scene(seed);
    for (int k = 0; k < 8; ++k) {
      if (k == 2 && !s.groups.empty()) s.groups[rng() % s.groups.size()].opacity = float(rng() % 5) / 4;
      if (k == 3) {
        const size_t i = rng() % s.paints.size();
        s.colours[i] = {.5f, .25f, .75f, float(1 + rng() % 4) / 4};
        const auto& c = s.colours[i];
        s.paints[i].color = {c[0] * c[3], c[1] * c[3], c[2] * c[3], c[3]}, s.list.draws[i].color = s.paints[i].color;
      }
      if (k == 5) {  // a shape moves: a clip as well as a draw
        const size_t i = rng() % s.paints.size();
        auto& moved = s.paths.emplace_back();
        size_t at = 0;
        const auto from = s.list.draws[i].path;
        for (const auto verb : from->verbs()) {
          const curve::Point p = at < from->points().size() ? from->points()[at] : curve::Point{};
          if (verb == curve::Verb::Move) moved.move_to({p.x + 1.25f, p.y}), ++at;
          else if (verb == curve::Verb::Line) moved.line_to({p.x + 1.25f, p.y}), ++at;
          else moved.close();
        }
        s.list.draws[i].path = &moved;
      }
      if (k == 6 && !s.groups.empty()) {
        Group& g = s.groups[rng() % s.groups.size()];
        if (g.mask != MaskKind::None) g.mask = MaskKind(3 - uint32_t(g.mask));
        else g.isolate = !g.isolate;
      }
      const auto f = frame_of(s);
      const Output ref = reference(s, *f);
      CpuFrame frame(f, s.width, s.height, {}, .05f, Keys::Write, reuse);
      const CpuStep& step = frame.sizes(0, worker);
      same(step, ref);
      if (HasFatalFailure()) return;
      reused += step.reused();
      if (k == 1) {
        for (size_t t = 0; t < step.view().index.size(); ++t)
          grouped += step.view().index[t].length && step.counts()[t].grouped;
        size_t busy = 0;
        for (const auto& ix : step.view().index) busy += ix.length != 0;
        ASSERT_EQ(step.reused(), busy);
      }
    }
  }
  EXPECT_GT(grouped, 300u);
  EXPECT_GT(reused, 5000u);
}

// Both forms of a row's hash: where the picture differs, so do they.
TEST(CoverageCpuGroups, RowsWhoseGroupsChangeHaveOtherHashes) {
  CpuExecutor worker(1);
  size_t changed = 0, held = 0;
  for (uint32_t seed = 0; seed < 300; ++seed) {
    SCOPED_TRACE(seed);
    std::mt19937 rng(seed + 9000);
    Scene s = testing::random_scene(seed);
    if (s.groups.empty()) continue;
    std::vector<std::vector<std::array<uint64_t, 2>>> drawn, told;
    std::vector<std::vector<Y5>> pixels;
    for (int k = 0; k < 7; ++k) {
      Group& g = s.groups[rng() % s.groups.size()];
      if (k == 1 || k == 2) g.opacity = float(rng() % 4) / 4;
      if (k == 3) g.blend = 1 + rng() % 7;
      if (k == 4 && g.mask != MaskKind::None) g.mask = MaskKind(3 - uint32_t(g.mask));
      if (k == 5) g.isolate = !g.isolate;
      if (k == 6 && g.last - g.first > 1u + g.clipped && g.mask == MaskKind::None) {  // its last draw leaves, if it can
        bool alone = true;
        for (const Group& o : s.groups) alone &= &o == &g || o.last != g.last;
        if (alone) --g.last;
      }
      const auto f = frame_of(s);
      CpuFrame frame(f, s.width, s.height);
      const CpuStep& step = frame.sizes(0, worker);
      drawn.push_back(row_hashes(tile_lists(step), step, {}));
      told.push_back(row_hashes(*f, 0, s.width, s.height, {}, {}));
      pixels.push_back(step.finish().pixels);
    }
    for (size_t a = 0; a < drawn.size(); ++a)
      for (size_t b = 0; b < a; ++b)
        for (size_t r = 0; r < drawn[a].size(); ++r) {
          const size_t first = r * 16 * size_t(s.width), last = std::min(first + 16 * size_t(s.width), pixels[a].size());
          const bool same = std::equal(pixels[a].begin() + ptrdiff_t(first), pixels[a].begin() + ptrdiff_t(last), pixels[b].begin() + ptrdiff_t(first));
          if (!same) {
            ASSERT_NE(drawn[a][r], drawn[b][r]) << a << ' ' << b << ' ' << r;
            ASSERT_NE(told[a][r], told[b][r]) << a << ' ' << b << ' ' << r;
          }
          changed += !same, held += same && drawn[a][r] == drawn[b][r];
        }
  }
  EXPECT_GT(changed, 1000u);
  EXPECT_GT(held, 1000u);
}

// A tile that a clip covers under an edge, then lies beside: the same draw, not the same coverage.
TEST(CoverageCpuGroups, ADrawThatLeavesItsClipIsDrawnAgain) {
  const auto scene = [](bool clipped) {
    Scene s(16, 16);
    s.draw(testing::poly({{1, 1}, {14, 3}, {5, 13}}), {1, .5f, .25f, .75f});
    if (clipped) s.open({.clipped = true}, testing::poly({{1, 9}, {14, 3}, {5, 16}}));
    s.draw(testing::poly({{2, 1}, {14, 9}, {5, 13}}), {1, .5f, .25f, .75f});
    if (clipped) s.close();
    return s;
  };
  for (const bool first : {false, true}) {
    CpuExecutor worker(1);
    const auto reuse = std::make_shared<CpuReuse>();
    for (const bool clipped : {first, first, first, !first}) {
      Scene s = scene(clipped);
      const auto f = frame_of(s);
      CpuFrame frame(f, 16, 16, {}, .05f, Keys::Write, reuse);
      same(frame.sizes(0, worker), reference(s, *f));
    }
  }
}

TEST(CoverageCpuGroups, WhatCannotBeAGroupIsRefused) {
  Scene s(16, 16);
  s.draw(testing::box(1, 1, 5, 5), {1, 1, 1, 1}), s.draw(testing::box(1, 1, 5, 5), {1, 1, 1, 1});
  CpuExecutor worker(1);
  const auto of = [&](std::vector<Group> groups) {
    s.groups = std::move(groups);
    CpuFrame frame(frame_of(s), 16, 16);
    frame.sizes(0, worker);
  };
  EXPECT_NO_THROW(of({{.first = 0, .last = 2, .opacity = .5f}}));
  EXPECT_THROW(of({{.first = 0, .last = 3}}), std::invalid_argument);
  EXPECT_THROW(of({{.first = 2, .last = 2, .clipped = true}}), std::invalid_argument);
  EXPECT_THROW(of({{.first = 0, .last = 1}, {.first = 0, .last = 2}}), std::invalid_argument);
}

}  // namespace
}  // namespace palladion::render::coverage2d
