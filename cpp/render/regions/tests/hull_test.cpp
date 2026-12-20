#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <iostream>

#include "cubic_lift.h"
#include "w_math.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/resolve.h"
#include "palladion/scene/bridge.h"

namespace palladion::render::regions {
namespace {
using Description = std::shared_ptr<const scene::FrameDescription>;
constexpr auto standard = OverlaySource::Tier0Standard64;

schema::PresetSettingsT preset(U w, U h, U steps) {
  schema::PresetSettingsT s;
  s.output_width = w;
  s.output_height = h;
  s.shutter_steps = steps;
  s.samples_3d = 4;
  s.tier0_mode = schema::Tier0Mode::Hybrid64;
  return s;
}

Description blink(const schema::PresetSettingsT& s, scene::Draw2 ink) {
  scene::DescriptionBuilder b;
  scene::View v;
  v.frame_size = {float(s.output_width), float(s.output_height)};
  v.steps.push_back({{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}});
  b.view(v);
  ink.transform = {1, 0, 0, -1, -.5f * s.output_width, .5f * s.output_height};
  b.overlay_step({});
  b.overlay_step({ink});
  b.overlay_step({});
  return b.finish();
}

// Replay independently from the serialized description. Compare the eight
// float channels before half packing. Picks come exclusively from opening.
void check_pixels(const FrameContext& plan, const tier0::OverlayLists& lists, U& changing,
                  U visible = UINT32_MAX, const perf::pdl::File* file = nullptr, U first = 0) {
  tier0::ThreadPool pool(1);
  tier0::StripBuilder builder(pool);
  tier0::StripBuffer strips;
  tier0::Overlay opening, later;
  const U cols = (plan.width() + 7) / 8;
  const U count = cols * ((plan.height() + 7) / 8);
  if (plan.local()) {
    ASSERT_EQ(plan.tiles().size(), count + plan.active());
    U ordinal = 0;
    for (U i = 0; i < count; ++i) {
      if (plan.tiles()[i] == 0) continue;
      ASSERT_LT(ordinal, plan.active());
      ASSERT_EQ(plan.tiles()[count + ordinal], i);
      ++ordinal;
      ASSERT_EQ(plan.tiles()[i], ordinal);
    }
    ASSERT_EQ(ordinal, plan.active());
  }
  std::vector<bool> dirty(count);
  for (U k = 0; k < plan.steps(); ++k) {
    builder.build(lists.steps[k], {}, strips);
    ASSERT_EQ(strips.stats.gap_violations, 0u);
    if (file) {
      tier0::StripBuffer replay;
      builder.build(perf::pdl::frame(*file, first + k, 1.f), {}, replay);
      ASSERT_TRUE(strips.same_content(replay)) << "PDL replay at " << first + k;
    }
    tier0::resolve(strips, pool, k ? later : opening);
    if (!k) continue;
    if (visible != UINT32_MAX && k == 1) {
      ASSERT_EQ(opening.entity.at(visible), 0u);
      ASSERT_NE(later.entity.at(visible), 0u);
    }
    for (U p = 0; p < plan.width() * plan.height(); ++p) {
      if (!std::memcmp(&opening.rgba[4*p], &later.rgba[4*p], 4*sizeof(float)) &&
          !std::memcmp(&opening.alpha_at[4*p], &later.alpha_at[4*p], 4*sizeof(float))) continue;
      const U tile = (p / plan.width() / 8) * cols + p % plan.width() / 8;
      if (plan.local() && !plan.tiles()[tile]) FAIL() << "outside at pixel " << p << " step " << k;
      dirty[tile] = true;
    }
  }
  changing = U(std::count(dirty.begin(), dirty.end(), true));
}

void check_exterior(const FrameContext& plan, U& changing, U visible = UINT32_MAX,
                    const perf::pdl::File* file = nullptr, U first = 0) {
  const auto& d = *plan.description;
  const auto diag = scene::validate_description(d, plan.steps());
  for (const auto& item : diag.items()) ADD_FAILURE() << item.message;
  ASSERT_FALSE(diag.has_errors());
  const auto snapshot = scene::to_snapshot(d);
  tier0::OverlayLists lists;
  tier0::overlay_lists(*flatbuffers::GetRoot<schema::FrameSnapshot>(snapshot.data()), int(plan.width()),
                       int(plan.height()), {}, tier0::kFlattenTolerance, lists);
  ASSERT_EQ(lists.steps.size(), plan.steps());
  ASSERT_TRUE(plan.local());
  ASSERT_NO_FATAL_FAILURE(check_pixels(plan, lists, changing, visible, file, first));
}

using pq::MathPackage;

TEST_F(MathPackage, FirstExposure) {
  ASSERT_NO_FATAL_FAILURE(describe(0));
  const auto s = preset(width, height, steps);
  ASSERT_FALSE(FrameContext(description, s, {}, {}, {}, true, standard).local());
  const FrameContext plan(description, s, {}, {}, {}, true, standard, bounds.get());
  tier0::OverlayLists fresh;
  ASSERT_NO_FATAL_FAILURE(oracle(0, fresh));
  U changing = 0;
  ASSERT_NO_FATAL_FAILURE(check_pixels(plan, fresh, changing));
  std::cout << "frame=0 shutter=8 first=" << opened->evaluator().step_times(0, steps).front()
            << " last=" << opened->evaluator().step_times(0, steps).back()
            << " opening_fills=" << description->overlay.front()->draws.size()
            << " closing_fills=" << description->overlay.back()->draws.size()
            << " unique_paths=" << fresh.paths.size() << " changed_tiles=" << changing
            << " local=" << plan.local() << " state=" << plan.run_bytes() << '\n';
  ASSERT_EQ(fresh.paths.size(), 2337u);
  ASSERT_GT(changing, 0u);
  ASSERT_TRUE(plan.local()) << "resource exposure fell back to dense state";
  ASSERT_GE(plan.active(), changing);
  ASSERT_LT(plan.run_bytes() + plan.tiles().size_bytes(), CompositeFrame(*description, s).run_bytes());
}

TEST_F(MathPackage, TransientShearedResourceAndMissingKey) {
  ASSERT_NO_FATAL_FAILURE(describe(0));
  auto ink = *description->overlay.back()->draws.front();
  ink.opacity = 1;
  const auto* local = bounds->find(ink.geometry.hash);
  ASSERT_TRUE(local);
  // Opposite-signed coefficients: using just (lo,lo) and (hi,hi)
  // would compress a visible circle to a few columns around its centre.
  const float cx = (local->lo[0] + local->hi[0]) * .5f;
  const float cy = (local->lo[1] + local->hi[1]) * .5f;
  ink.transform = {1000, -900, -1000, -950, 1000*(cy-cx), 900*cx + 950*cy};
  const auto s = preset(512, 384, 3);
  auto flash = [&](const scene::Draw2& d) {
    scene::DescriptionBuilder b;
    scene::View view;
    view.frame_size = {512,384};
    view.steps.push_back({{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}});
    b.view(view);
    b.overlay_step({});
    b.overlay_step({d});
    b.overlay_step({});
    return FrameContext(b.finish(), s, {}, {}, {}, true, standard, bounds.get());
  };
  const auto plan = flash(ink);
  ASSERT_TRUE(plan.local());
  const auto bytes = scene::to_snapshot(*plan.description);
  tier0::OverlayLists lists;
  tier0::overlay_lists(*flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data()), 512, 384,
                       paths(opened), tier0::kFlattenTolerance, lists);
  ASSERT_EQ(lists.steps.size(), 3u);
  U changing = 0;
  ASSERT_NO_FATAL_FAILURE(check_pixels(plan, lists, changing, 192*512 + 256 + 67));
  EXPECT_GT(changing, 0u);
  auto wrong = ink;
  wrong.geometry.hash.bytes.back() ^= 1;
  EXPECT_FALSE(flash(wrong).local());  // same prefix, entity and placement
  ink.stroke.emplace().width = 1;
  EXPECT_FALSE(flash(ink).local());
}

constexpr auto aligned = OverlaySource::Tier0WidthNeutral;

TEST_F(MathPackage, InsertAndRemoveBetweenChangingDraws) {
  ASSERT_NO_FATAL_FAILURE(describe(0));
  auto base = *description->overlay.back()->draws.front();
  const auto* local = bounds->find(base.geometry.hash);
  ASSERT_TRUE(local);
  const float cx = (local->lo[0] + local->hi[0]) * .5f;
  const float cy = (local->lo[1] + local->hi[1]) * .5f;
  auto place = [&](float x, float alpha) {
    auto d = base;
    d.transform = {64,0,0,64,x-320-64*cx,-64*cy};
    d.opacity = alpha;
    return d;
  };
  auto held = place(320,1);
  held.stroke.emplace().width = 1;
  const std::vector<scene::Draw2> short_list{place(48,.5f),held,place(592,.75f)};
  const std::vector<scene::Draw2> long_list{place(48,1),place(208,1),held,place(592,1)};
  for (bool remove : {false,true}) {
    scene::DescriptionBuilder b;
    scene::View view;
    view.frame_size = {640,80};
    view.steps.push_back({{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}});
    b.view(view);
    b.overlay_step(remove ? long_list : short_list);
    b.overlay_step(remove ? short_list : long_list);
    b.overlay_step(remove ? long_list : short_list);
    const FrameContext plan(b.finish(), preset(640,80,3), {}, {}, {}, true, aligned, bounds.get());
    ASSERT_TRUE(plan.local()) << "unchanged stroke between edits";
    ASSERT_EQ(plan.active(), 12u);  // three small fills, two rows by two columns each
    ASSERT_EQ(plan.tiles()[5*80+40], 0u);
    const auto bytes = scene::to_snapshot(*plan.description);
    tier0::OverlayLists lists;
    tier0::overlay_lists(*flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data()), 640, 80,
                         paths(opened), tier0::kFlattenTolerance, lists);
    ASSERT_EQ(lists.steps.size(), 3u);
    U dirty = 0;
    ASSERT_NO_FATAL_FAILURE(check_pixels(plan, lists, dirty));
    EXPECT_EQ(dirty, 12u);
  }
}

TEST_F(MathPackage, ResolveLessThanTheFullGlyphBand) {
  ASSERT_NO_FATAL_FAILURE(describe(1));
  const auto s = preset(width, height, steps);
  const FrameContext coarse(description, s, {}, {}, {}, true, standard, bounds.get());
  const FrameContext fine(description, s, {}, {}, {}, true, aligned, bounds.get());
  ASSERT_TRUE(coarse.local() && fine.local());
  EXPECT_LT(fine.active(), coarse.active());
}

// The M4 verdict block (batch.sh) samples the first ten seconds of
// this 47-second package. This is incidence, not a seeded timing row.
// Full pre-half checks cover [0,15) and each later group insertion.
TEST_F(MathPackage, SequentialWindow) {
  const auto s = preset(width, height, steps);
  std::uint64_t dense_bytes = 0, rows_bytes = 0, xy_bytes = 0, active = 0, draws = 0;
  std::uint64_t fine_bytes = 0, fine_active = 0;
  U fine_peak = 0;
  U different_lengths = 0, peak = 0, reads = 0;
  const ResourceFn lookup = [&](const ir::Hash& h) {
    ++reads;
    return opened->evaluator().resource(h).value();
  };
  for (U frame = 0; frame < 600; ++frame) {
    SCOPED_TRACE(frame);
    ASSERT_NO_FATAL_FAILURE(describe(frame));
    bool length_changed = false;
    for (const auto& step : description->overlay) {
      draws += step->draws.size();
      length_changed |= step->draws.size() != description->overlay.front()->draws.size();
    }
    different_lengths += length_changed;
    const CompositeFrame dense(*description, s);
    const FrameContext unknown(description, s, lookup, {}, {}, true, OverlaySource::Unknown, bounds.get());
    ASSERT_FALSE(unknown.local());
    const FrameContext rows(description, s, lookup, {}, {}, true, OverlaySource::Tier0, bounds.get());
    const FrameContext xy(description, s, lookup, {}, {}, true, standard, bounds.get());
    const FrameContext fine(description, s, lookup, {}, {}, true, aligned, bounds.get());
    ASSERT_EQ(reads, 0u) << "planning must not fetch path bytes on a potential product hit";
    ASSERT_TRUE(rows.local() && xy.local() && fine.local());
    // Six glyph baselines cover at most 19 bands, starting beyond the
    // first six 64-wide columns (2026-12-20-cubic-shutter.md).
    ASSERT_LE(rows.active(), 19u * 240);
    ASSERT_LE(xy.active(), 19u * 192);
    ASSERT_LE(xy.active(), rows.active());
    constexpr U count = (width / 8) * (height / 8);
    ASSERT_EQ(fine.tiles().size(), count + fine.active());
    ASSERT_EQ(xy.tiles().size(), count + xy.active());
    ASSERT_EQ(rows.tiles().size(), count + rows.active());
    for (U t = 0; t < count; ++t) {
      if (fine.tiles()[t] && !xy.tiles()[t]) FAIL() << "fine outside XY at tile " << t;
      if (xy.tiles()[t] && !rows.tiles()[t]) FAIL() << "XY outside Y at tile " << t;
    }
    fine_active += fine.active();
    fine_peak = std::max(fine_peak, fine.active());
    fine_bytes += fine.run_bytes() + fine.tiles().size_bytes();
    dense_bytes += dense.run_bytes() + sizeof(U);
    rows_bytes += rows.run_bytes() + rows.tiles().size_bytes();
    xy_bytes += xy.run_bytes() + xy.tiles().size_bytes();
    active += xy.active();
    peak = std::max(peak, xy.active());
    if (frame < 15 || (frame % 60 == 0)) {
      tier0::OverlayLists fresh;
      ASSERT_NO_FATAL_FAILURE(oracle(frame, fresh));
      U dirty = 0;
      ASSERT_NO_FATAL_FAILURE(check_pixels(fine, fresh, dirty));
      std::cout << "frame=" << frame << " active=" << fine.active() << " changed=" << dirty << '\n';
    }
  }
  EXPECT_GT(different_lengths, 0u);
  EXPECT_LT(fine_bytes, xy_bytes);
  std::cout << "aligned active=" << fine_active << " peak=" << fine_peak << " bytes_sum=" << fine_bytes << '\n';
  EXPECT_LT(xy_bytes, rows_bytes);
  EXPECT_LT(rows_bytes, dense_bytes);
  std::cout << "w_math 0:600 s8 draws=" << draws << " frames_with_length_change=" << different_lengths
            << " active=" << active << " peak=" << peak << " state_plus_maps_sum dense=" << dense_bytes
            << " rows=" << rows_bytes << " xy=" << xy_bytes << '\n';
}

TEST(Hull, CapturedCubicsBlinkAcrossAWideBoundary) {
  auto s = preset(1920, 1080, 3);
  // Expanded fills, nodes 2296 and 1090 of 5197ba019 W-math. The
  // second right edge is within a pixel of a new 64-column band.
  for (bool cross : {false, true}) {
    scene::Draw2 d;
    d.entity = cross ? 1091 : 2297;
    d.opacity = 1;
    d.color = {187.f/255, 187.f/255, 187.f/255, 1};
    const float l = cross ? 1213.0445556640625f : 634.1617431640625f;
    const float r = cross ? 1215.7445068359375f : 636.8616943359375f;
    const float a = cross ? 888.8397827148438f : 888.828125f;
    const float b = cross ? 886.68359375f : 886.6522827148438f;
    const float c = cross ? 884.5233764648438f : 884.4805297851562f;
    d.geometry = scene::GeometryRef::generated(scene::make_path32(
        {0,3,1,3,4}, {{l,891},{l,a},{l,b},{l,c},{r,c},{r,b},{r,a},{r,891}}));
    const auto desc = blink(s, d);
    const FrameContext rows(desc, s, {}, {}, {}, true, OverlaySource::Tier0);
    EXPECT_EQ(rows.active(), 480u);
    const FrameContext plan(desc, s, {}, {}, {}, true, standard);
    ASSERT_TRUE(plan.local());
    EXPECT_EQ(plan.active(), cross ? 32u : 16u);
    EXPECT_EQ(plan.run_bytes() + plan.tiles().size_bytes(), cross ? 260800u : 195200u);
    for (U y = 0; y < 135; ++y)
      for (U x = 0; x < 240; ++x) {
        const bool inside = (y == 110 || y == 111) && (cross ? x >= 144 && x < 160 : x >= 72 && x < 80);
        ASSERT_EQ(plan.tiles()[y * 240 + x] != 0, inside);
      }
    U changing = 0;
    ASSERT_NO_FATAL_FAILURE(check_exterior(plan, changing, 886 * 1920 + (cross ? 1214 : 635)));
    EXPECT_GT(changing, 0u);
  }
}

TEST(Hull, AllControlsImplicitCloseOffLeftAndPaddedBottom) {
  auto s = preset(193, 61, 3);
  scene::Draw2 d;
  d.opacity = 1;
  d.color = {1,1,1,1};
  d.entity = 1;
  auto check = [&](std::vector<std::uint8_t> verbs, std::vector<scene::Vec2> points,
                   U expected, U visible = UINT32_MAX) {
    d.geometry = scene::GeometryRef::generated(scene::make_path32(std::move(verbs), std::move(points)));
    const auto desc = blink(s, d);
    const FrameContext plan(desc, s, {}, {}, {}, true, standard);
    ASSERT_TRUE(plan.local());
    EXPECT_EQ(plan.active(), expected);
    U changing = 0;
    ASSERT_NO_FATAL_FAILURE(check_exterior(plan, changing, visible));
    if (!expected) EXPECT_EQ(changing, 0u);
    s.tier0_mode = schema::Tier0Mode::Analytic;
    const FrameContext analytic(desc, s, {}, {}, {}, true, standard);
    EXPECT_EQ(analytic.active(), FrameContext(desc, s, {}, {}, {}, true, OverlaySource::Tier0).active());
    s.tier0_mode = schema::Tier0Mode::Hybrid64;
  };
  // Endpoints alone see a vertical line at 20, but the curve reaches x=95.
  check({0,2}, {{20,1},{170,9},{20,15}}, 48, 85 + 7*193);
  d.fill_rule = schema::FillRule::EvenOdd;
  check({0,1,1,1,4}, {{-40,3},{-3,3},{-3,13},{-40,13}}, 0);
  check({0,1,1,1}, {{-40,3},{75,3},{75,13},{-40,13}}, 32, 1 + 7*193);
  check({0,1,1,1}, {{200,62},{202,62},{202,63},{200,63}}, 1);
  check({0,1,1,1}, {{-5000,3},{75,3},{75,13},{-5000,13}}, 50, 1 + 7*193);
}

TEST(Hull, LastColumnOfAFullMaskWord) {
  const auto s = preset(4096, 16, 3);
  scene::Draw2 d;
  d.opacity = 1;
  d.color = {1,1,1,1};
  d.entity = 1;
  d.geometry = scene::GeometryRef::generated(scene::make_path32(
      {0,3,1,4}, {{4050,1},{4050,6},{4096,6},{4096,1},{4050,1}}));
  const FrameContext plan(blink(s, d), s, {}, {}, {}, true, standard);
  ASSERT_TRUE(plan.local());
  EXPECT_EQ(plan.active(), 8u);
  EXPECT_NE(plan.tiles()[511], 0u);
  U changing = 0;
  ASSERT_NO_FATAL_FAILURE(check_exterior(plan, changing, 4073 + 2 * 4096));
}

// Two different opening middles split by an unsupported but unchanged
// stroke. A bounding interval across both would incorrectly go dense.
TEST(Hull, DisjointOpeningIntervalsRetainTheCommonGap) {
  auto s = preset(256, 32, 3);
  scene::Draw2 a;
  a.transform = {1,0,0,-1,-128,16};
  a.opacity = 1;
  a.color = {1,1,1,1};
  a.geometry = scene::GeometryRef::generated(scene::make_path32({0,1,1,4}, {{2,1},{9,1},{9,6}}));
  auto b = a;
  b.transform[4] += 192;
  auto gap = a;
  gap.transform[4] += 64;
  gap.stroke.emplace().width = 1;
  scene::DescriptionBuilder builder;
  scene::View v;
  v.frame_size = {256,32};
  v.steps.push_back({{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}});
  builder.view(v);
  builder.overlay_step({a,gap,b});
  builder.overlay_step({gap,b});
  builder.overlay_step({a,gap});
  const FrameContext plan(builder.finish(), s, {}, {}, {}, true, standard);
  ASSERT_TRUE(plan.local());
  EXPECT_EQ(plan.active(), 16u);
  U changing = 0;
  ASSERT_NO_FATAL_FAILURE(check_exterior(plan, changing));
  EXPECT_GT(changing, 0u);
}

// Supply 5197ba019:spikes/s1/data/W-math.pdl. Consecutive positions,
// not the shutter of the original movie.
TEST(Hull, ArchivedMathGroups) {
  const auto* input = std::getenv("PLD_CUBIC_PDL");
  if (!input) GTEST_SKIP() << "set PLD_CUBIC_PDL for archived playback";
  const auto file = perf::pdl::read(input);
  auto s = preset(1920, 1080, 8);
  constexpr U active[] = {2984,3240,3232,3368,3856,4048,4664,5280,5280,5704,5760,6088,6504,6552,6880};
  U total = 0, changed = 0;
  for (U group = 0; group < std::size(active); ++group) {
    const auto first = group * 8;
    SCOPED_TRACE(first);
    const auto d = pq::math_group(file, first);
    const FrameContext rows(d, s, {}, {}, {}, true, OverlaySource::Tier0);
    EXPECT_EQ(rows.active(), 20640u);
    const FrameContext plan(d, s, {}, {}, {}, true, standard);
    ASSERT_EQ(plan.active(), active[group]);
    U changing = 0;
    ASSERT_NO_FATAL_FAILURE(check_exterior(plan, changing, UINT32_MAX, &file, first));
    EXPECT_GT(changing, 0u);
    total += plan.active();
    changed += changing;
    std::cout << "first=" << first << " active=" << plan.active() << " changed=" << changing
              << " bytes=" << plan.run_bytes() + plan.tiles().size_bytes() << '\n';
  }
  std::cout << "archive: active=" << total << " changed=" << changed << " of 486000 tiles\n";
}

}  // namespace
}  // namespace palladion::render::regions
