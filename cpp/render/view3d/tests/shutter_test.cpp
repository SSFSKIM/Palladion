// Which frames engine.shutter draws, on the trace device, and what it is given: each draw's motion and the margin.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <set>

#include "palladion/scene/moments.h"
#include "../../../gpu/tests/builder.h"
#include "palladion/shaders/pld_shutter_shaders.h"
#include "palladion/render/coverage2d/layer.h"
#include "palladion/render/view3d/copies.h"
#include "shutter_frames.h"
#include "stepped_cards.h"

namespace palladion::render::view3d::raster_test {
namespace {

std::multiset<std::string> ran(const Shutter& s, U steps, bool two_views = true, bool ids = false) {
  const auto d = gpu::trace::TraceDevice::running(gpu::DeviceClass::VulkanCore);
  const Meshes meshes;
  TestStore store(*d);
  const auto reg = registry(false);
  std::string why;
  const auto pl = Pipelines::warm(*reg, *d, nullptr, &why);
  EXPECT_TRUE(pl) << why;
  Frame f;
  const auto desc = shutter_frame(meshes, s, 320, 180);
  instantiate_frame(*d, reg, pl, desc, meshes, store,
                    {.width = 320, .height = 180, .steps = steps, .ids = ids, .two_views = two_views && shutter_draws(*desc, 320, 180)}, f);
  return ::testing::Test::HasFailure() ? std::multiset<std::string>{} : f.ran();
}

TEST(Shutter, EachStepReadsItsOwnSharpPictures) {
  const Meshes meshes;
  for (const auto cls : kClasses) {
    const auto d = gpu::trace::TraceDevice::running(cls);
    TestStore store(*d);
    const auto reg = registry(false);
    std::string why;
    const auto pl = Pipelines::warm(*reg, *d, nullptr, &why);
    ASSERT_TRUE(pl) << why;
    Frame all;
    ASSERT_NO_FATAL_FAILURE(instantiate_frame(*d, reg, pl, stepped_card(meshes), meshes, store, {.width = 160, .height = 96, .steps = 8, .cards = Ask::Cards::Pictures}, all));
    EXPECT_EQ(record_refusals(*all.inst.instance, *d), std::vector<std::string>{});
    const auto& nodes = all.built.graph->nodes();
    U seen = 0, made = 0;
    for (const auto& node : nodes) {
      if (node.kind->id == coverage2d::kCardsKind) ++made;
      if (node.kind->id != "engine.view3d") continue;
      ++seen;
      const U step = node.params[2].u;
      const auto still = card_pictures(*stepped_card(meshes, int(step)), 160, 96, {}, std::make_shared<coverage2d::LayerCells>());
      ASSERT_TRUE(still);
      const auto want = still->drawn ? still->drawn->params() : std::vector<Params>{};
      ASSERT_EQ(node.inputs[1].size(), want.size()) << step;
      for (std::size_t i = 0; i < want.size(); ++i) EXPECT_EQ(nodes[node.inputs[1][i].node.index].params, want[i]) << step;
    }
    EXPECT_EQ(seen, 8u);
    EXPECT_EQ(made, 6u) << "one hidden, one repeated";
    if (cls != kClasses[0] || !std::getenv("PLD_TIME_CARDS")) continue;
    for (U count : {1u, 8u}) {
      const auto desc = stepped_card(meshes, count == 1 ? 0 : -1, true);
      const auto cells = std::make_shared<coverage2d::LayerCells>();
      std::vector<double> frames, cards;
      using Clock = std::chrono::steady_clock;
      using Ms = std::chrono::duration<double, std::milli>;
      for (int i = 0; i < 31; ++i) {
        Frame f;
        const auto start = Clock::now();
        ASSERT_NO_FATAL_FAILURE(build_frame(*d, reg, desc, meshes, store, {.width = 1920, .height = 1080, .steps = count, .cards = Ask::Cards::Pictures}, f));
        const auto split = Clock::now();
        const auto sets = card_frames(*desc, 1920, 1080, {}, cells, {}, {}, true, Views::Each, &store);
        const auto end = Clock::now();
        ASSERT_EQ(sets.steps.size(), count);
        frames.push_back(Ms(split - start).count()), cards.push_back(Ms(end - split).count());
      }
      std::ranges::sort(frames), std::ranges::sort(cards);
      std::printf("[painted] 1080p %u steps: describe %.3f ms, card_frames alone %.3f ms (medians)\n", count, frames[15], cards[15]);
    }
  }
}

TEST(Shutter, TakesTheFramesItDrawsAndLeavesTheOthersTheirSteps) {
  const std::string lookup = "shutter.lookup.opaque", glass = "shutter.lookup";
  EXPECT_TRUE(ran({}, 8).contains(lookup));
  EXPECT_FALSE(ran({}, 8, false).contains(lookup)) << "no caller asked for it";
  EXPECT_TRUE(ran({.steps = 4}, 4).contains(lookup));
  EXPECT_FALSE(ran({.steps = 6}, 6).contains(lookup)) << "it takes four or a multiple";
  EXPECT_TRUE(ran({.steps = 2}, 8).contains(lookup)) << "a frame described at its views' instants";
  for (U overlays : {1u, 2u, 4u, 8u}) EXPECT_TRUE(ran({.steps = 2, .overlays = overlays, .moving_overlay = true}, 8).contains(lookup)) << overlays;
  EXPECT_TRUE(ran({.overlay = true}, 8).contains(lookup));
  EXPECT_TRUE(ran({.moving_overlay = true}, 8).contains(lookup));
  for (const Shutter& s : {Shutter{.glass = true}, {.cards = true}, {.shapes = true}}) {
    EXPECT_TRUE(ran(s, 8).contains(glass));
    EXPECT_FALSE(ran(s, 8).contains(lookup)) << "a transparent surface or a card has another member";
  }
  EXPECT_EQ(ran({.haze = true}, 8).count("abuf_px_cs.opaque.air"), 8u) << "what lies in the air is asked at every step";
  EXPECT_FALSE(ran({.way = 0}, 8).contains(lookup)) << "nothing moves";
  EXPECT_FALSE(ran({}, 8, true, true).contains(lookup)) << "ids are of a step";
  EXPECT_EQ(ran({.way = 0, .dims = true}, 8), ran({.way = 0}, 8)) << "the light's mean is one view";
  EXPECT_NE(ran({.way = 0, .dims = true}, 8, false), ran({.way = 0}, 8));
}

// One block serves the picture's kernels, and each pass fills in what its own read: the shader tool finds out what that is,
// and the layer refuses a null pointer there and nowhere else. What they read under a flag alone may be missing.
TEST(Shutter, ANullPointerIsRefusedToTheKernelsThatReadItAlone) {
  using Block = regions::shaders::push::shutter::g;
  const auto d = gpu::trace::TraceDevice::running(gpu::DeviceClass::VulkanCore);
  gpu::testing::Builder b;
  b.compute({{b.scratch(), gpu::Access::Write, gpu::kStageCompute}});
  const gpu::PassGraph graph = b.build();
  const std::pair kinds{"kinds", Block::offset::kinds}, lists{"lists", Block::offset::lists}, counts{"counts", Block::offset::counts}, varied{"varied", Block::offset::varied};
  for (const auto& [entry, field, reads] :
       {std::tuple{"csCards", kinds, true}, {"csGeneral", kinds, true}, {"csPlain", kinds, true}, {"csCovered", kinds, false}, {"csAlong", lists, true},
        {"csStill", lists, false}, {"csHidden", counts, true}, {"csGeneral", counts, false}, {"csOver", counts, false}, {"csOver", varied, true}, {"csGeneral", varied, false}}) {
    SCOPED_TRACE(std::string(entry) + ", " + field.first);
    const auto pipeline = d->computePipeline({regions::shaders::shutter(), entry, entry});
    ASSERT_TRUE(pipeline);
    for (const bool null : {false, true}) {
      std::array<std::byte, Block::size> push;
      push.fill(std::byte{1});
      if (null) std::memset(push.data() + field.second, 0, 8);
      const auto frame = testing::serial_admit(*d, gpu::needOf(graph, gpu::DeviceClass::VulkanCore)).frame;
      ASSERT_TRUE(frame);
      const auto recording = d->record(frame, graph);
      auto* e = recording->list(0)->compute(0);
      ASSERT_TRUE(e) << recording->refusal();
      e->dispatch(pipeline.get(), push.data(), Block::size, 1);
      EXPECT_EQ(recording->refusal(), null && reads ? "dispatch: pass 0: pipeline '" + std::string(entry) + "' is pushed a null pointer in " + field.first +
                                                          ", at byte " + std::to_string(field.second) + ", which its entry reads"
                                                    : "");
      recording->drop();
      frame->release();
      d->reclaim();
    }
  }
}

// Of a frame described at its views' instants, a quarter and three quarters into the shutter.
TEST(Shutter, WhatTurnsGoesOnTurningBetweenTheTwoMomentsAndPastThem) {
  const Meshes meshes;
  // Three quarters of a turn a shutter in the picture's plane, growing and going right, while the camera goes up. 100 px
  // show 10 units.
  const auto model = [](double t) {
    const double a = 4.7 * t, size = 1 + .4 * t, x = std::cos(a) * size, y = std::sin(a) * size;
    return scene::Mat4{float(x), float(y), 0, 0, float(-y), float(x), 0, 0, 0, 0, float(size), 0, float(2.5 * t - 1), .2f, 0, 1};
  };
  scene::DescriptionBuilder b;
  scene::View v;
  v.frame_size = {10, 10};
  for (const float t : {.25f, .75f}) v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, -t, -10, 1}, schema::Projection::Orthographic, 0, 10, .1f, 100.f});
  b.view(v);
  scene::Draw3 d;
  d.mesh = meshes.cube;
  d.model = {model(.25), model(.75)};
  d.material = {{1, 1, 1, 1}, 0, .5f, {}};
  b.draw3(d);
  const auto frame = b.finish();
  const auto pixel = [&](double t, float x, float y) {
    const auto m = model(t);
    return std::array{50 + 10 * double(m[0] * x + m[4] * y + m[12]), 50 - 10 * (double(m[1] * x + m[5] * y + m[13]) - t)};
  };
  const auto motions = prepare_motions(*frame, 100, 100, std::array{ViewPart{0, 0, 1}, ViewPart{1, 0, 1}});
  for (const U view : {0u, 1u}) {
    const auto& motion = motions[view];
    ASSERT_EQ(motion.size(), 1u);
    for (const auto& [x, y] : {std::array{1.f, 1.f}, {-1.f, .4f}, {0.f, 0.f}}) {
      const auto at = pixel(view / 2. + .25, x, y);
      const double px[4] = {at[0], at[1], (100. - 10) / 99.9, 1};
      for (int e = 0; e < 2; ++e) {
        const auto end = pixel(view / 2. + e / 2., x, y);
        for (int row = 0; row < 2; ++row) {
          double moved = 0;
          for (int c = 0; c < 4; ++c) moved += motion[0].end[e][row][c] * px[c];
          EXPECT_NEAR(moved, end[std::size_t(row)] - at[std::size_t(row)], .001) << view << ' ' << e << ' ' << row;
        }
      }
    }
  }
}

TEST(Shutter, TheMiddlesPosesSayWhereEachPointIsThroughTheShutter) {
  const Meshes meshes;
  // In perspective: a third of a turn about the vertical while the camera draws near.
  const auto model = [](double t) {
    const double a = 2.1 * t, c = std::cos(a), n = std::sin(a);
    return scene::Mat4{float(c), 0, float(-n), 0, 0, 1, 0, 0, float(n), 0, float(c), 0, float(t), .3f, 0, 1};
  };
  scene::DescriptionBuilder b;
  scene::View v;
  v.frame_size = {10, 10};
  for (const float t : {.25f, .75f}) v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -10 + t, 1}, schema::Projection::Perspective, .8f, 0, .5f, 50.f});
  b.view(v);
  scene::Draw3 d;
  d.mesh = meshes.cube;
  d.model = {model(.25), model(.75)};
  d.material = {{1, 1, 1, 1}, 0, .5f, {}};
  b.draw3(d);
  // Beside it one that only goes straight on, and one that holds still.
  scene::Draw3 slides = d, still = d;
  slides.model[1].at = {0, 1, 0}, slides.model[1].turn = slides.model[0].turn;
  still.model.pop_back();
  b.draw3(slides), b.draw3(still);
  const auto poses = prepare_poses(*b.finish(), 100, 100);
  ASSERT_EQ(poses.draws.size(), 3u);
  EXPECT_EQ(poses.draws[0].count, 29u);  // 120 degrees
  EXPECT_EQ(poses.draws[1].count, 2u);
  EXPECT_EQ(poses.draws[2].count, 2u);
  const auto seen = [&](double t, const std::array<double, 3>& p) {  // x px, y px, depth
    const auto m = model(t);
    double q[3];
    for (std::size_t r = 0; r < 3; ++r) q[r] = m[r] * p[0] + m[4 + r] * p[1] + m[8 + r] * p[2] + m[12 + r];
    const double ahead = 10 - t - q[2], lens = 1 / std::tan(.4);
    return std::array{50 + 50 * lens * q[0] / ahead, 50 - 50 * lens * q[1] / ahead, .5 / 49.5 * (50 / ahead - 1)};
  };
  for (const auto& p : {std::array{1., 1., 1.}, {-1., .4, .2}, {0., 0., 0.}}) {
    const auto now = seen(.5, p);
    const double at[4] = {now[0], now[1], now[2], 1};
    const auto [first, count] = poses.draws[0];
    for (std::uint32_t k = 0; k < count; ++k) {
      const auto there = seen(k / (count - 1.), p);
      const PoseRows& rows = poses.rows[first + k];
      const auto by = [&](const float (&row)[4]) { return row[0] * at[0] + row[1] * at[1] + row[2] * at[2] + row[3] * at[3]; };
      const double w = 1 + by(rows.w);
      EXPECT_NEAR((at[0] + by(rows.x)) / w, there[0], .002) << k;
      EXPECT_NEAR((at[1] + by(rows.y)) / w, there[1], .002) << k;
      EXPECT_NEAR((at[2] + by(rows.depth)) / w, there[2], 1e-5) << k;
      if (k == count / 2) EXPECT_NEAR(by(rows.x), 0, 1e-3);
    }
  }
}

// Sliding the origin of a half-space over its plane moves no material. Translating the body
// along that same plane does, even when the cutter is still and a different mesh caps each step.
TEST(Shutter, APlanarSectionsPaintMovesWithTheBodyAlongThePlane) {
  const Meshes meshes;
  for (const bool body_moves : {false, true}) {
    scene::DescriptionBuilder b;
    scene::View v;
    v.frame_size = {10, 10};
    v.steps = {{{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -10, 1}, schema::Projection::Orthographic, 0, 10, .1f, 100.f}};
    b.view(v);
    scene::Draw3 body, cap;
    body.mesh = cap.mesh = meshes.cube;
    body.body = true, body.cut_by = {0}, cap.cap_on = scene::Draw3::Cap{0, 0};
    scene::Cutter cutter;
    for (float x : {0.f, .5f, 1.f, 1.5f}) {
      const scene::Mat4 moved{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, 0, 0, 1};
      if (body_moves || x == 0) body.model.emplace_back(moved);
      if (!body_moves || x == 0) cutter.place.emplace_back(moved);
      cap.model.emplace_back(x == .5f ? moved : scene::Mat4{});
    }
    b.cutters({std::move(cutter)});
    b.draw3(body), b.draw3(cap);
    const auto motion = prepare_motions(*b.finish(), 100, 100, std::array{ViewPart{1, 0, 2}}).front();
    ASSERT_EQ(motion.size(), 2u);
    EXPECT_NEAR(motion[1].end[1][0][3] - motion[1].end[0][0][3], body_moves ? 10 : 0, 1e-4);
  }
}

TEST(Shutter, AFlatObjectsMotionIsThatOfItsPlane) {
  const Meshes meshes;
  // A cube pressed flat along a direction that is not an axis of its own, moving by one unit in x.
  scene::DescriptionBuilder b;
  scene::View v;
  v.frame_size = {8, 8};
  v.steps = {{{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -10, 1}, schema::Projection::Orthographic, 0, 10, .1f, 100.f}};
  b.view(v);
  scene::Draw3 d;
  d.mesh = meshes.cube;
  const float c = std::sqrt(.5f);
  // The projection of space onto the plane x + y = 0, z free, then shifted.
  for (float x : {0.f, .5f, 1.f}) d.model.push_back(scene::Mat4{.5f, -.5f, 0, 0, -.5f, .5f, 0, 0, 0, 0, 1, 0, x, 0, 0, 1});
  d.material = {{c, c, c, 1}, 0, .5f, {}};
  b.draw3(d);
  const auto motion = prepare_motions(*b.finish(), 100, 100, std::array{ViewPart{1, 0, 2}}).front();
  ASSERT_EQ(motion.size(), 1u);
  // 100 px show 10 units. The plane as step 1 shows it: x - .5 = -y, at any z.
  for (const auto& [x, y, z] : {std::array{.7f, -.2f, .3f}, {.1f, .4f, -.6f}, {.5f, 0.f, 0.f}}) {
    const float px[4] = {50 + 10 * x, 50 - 10 * y, (100.f - (10 - z)) / 99.9f, 1};
    for (int e = 0; e < 2; ++e) {
      const auto dot = [&](int row) {
        float sum = 0;
        for (int k = 0; k < 4; ++k) sum += motion[0].end[e][row][k] * px[k];
        return sum;
      };
      EXPECT_NEAR(dot(0), e ? 5 : -5, 1e-3);
      EXPECT_NEAR(dot(1), 0, 1e-3);
      EXPECT_NEAR(dot(2), 0, 1e-5);
    }
  }
}

TEST(Shutter, WhatHasNoSizeAtAnEndGoesOnAsItWentWhereItHasOne) {
  const Meshes meshes;
  // By its sizes at eight steps and where it stands, where a view at step 5 has a corner of it at steps 4 and 7.
  struct Case {
    const char* what;
    std::array<scene::Vec3, 8> sizes;
    float x[8];
    scene::Vec3 from, to;  // the corner {1, 1, 1}, there
  };
  const scene::Vec3 none{}, one{1, 1, 1};
  const Case cases[] = {
      {"comes, and grows along x alone", {none, none, none, none, none, {.5f, 1, 1}, {.8f, 1, 1}, one}, {}, {.2f, 1, 1}, {1, 1, 1}},
      {"comes, and along x it was nothing just before", {none, none, none, none, none, {.2f, 1, 1}, {.6f, 1, 1}, one}, {}, {0, 1, 1}, {1, 1, 1}},
      {"comes as it is, on its way", {none, none, none, none, none, one, one, one}, {0, 0, 0, 0, 0, 2, 2.5f, 3}, {2.5f, 1, 1}, {4, 1, 1}},
      {"goes after the view", {one, one, one, one, one, one, none, none}, {0, 0, 0, 0, 1, 2, 9, 9}, {2, 1, 1}, {5, 1, 1}},
      {"is there at the view alone", {none, none, none, none, none, one, none, none}, {0, 0, 0, 0, 0, 2, 0, 0}, {3, 1, 1}, {3, 1, 1}},
      {"a flat one comes", {none, none, none, none, none, {.5f, 1, 0}, {.8f, 1, 0}, {1, 1, 0}}, {}, {.2f, 1, 0}, {1, 1, 0}},
      {"shrinks to nothing", {one, one, one, one, {.6f, .6f, .6f}, {.4f, .4f, .4f}, {.2f, .2f, .2f}, none}, {}, {.6f, .6f, .6f}, {}},
      {"shrinks to nothing before the end", {one, one, one, one, {.6f, .6f, .6f}, {.3f, .3f, .3f}, none, none}, {}, {.6f, .6f, .6f}, {}},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.what);
    scene::DescriptionBuilder b;
    scene::View v;
    v.frame_size = {10, 10};
    v.steps = {{{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -10, 1}, schema::Projection::Orthographic, 0, 10, .1f, 100.f}};
    b.view(v);
    scene::Draw3 d;
    d.mesh = meshes.cube;
    for (std::size_t k = 0; k < 8; ++k) d.model.push_back(scene::Mat4{c.sizes[k][0], 0, 0, 0, 0, c.sizes[k][1], 0, 0, 0, 0, c.sizes[k][2], 0, c.x[k], 0, 0, 1});
    d.material = {{1, 1, 1, 1}, 0, .5f, {}};
    b.draw3(d);
    const auto frame = b.finish();
    const auto motion = prepare_motions(*frame, 100, 100, std::array{ViewPart{5, 4, 7}}).front();
    const auto ends = prepare_ends(*frame, 100, 100, std::array{0u}, ViewPart{5, 4, 7});
    ASSERT_EQ(motion.size(), 1u);
    const scene::Vec3 now = c.sizes[5];
    const float px[4] = {50 + 10 * (now[0] + c.x[5]), 50 - 10 * now[1], (100.f - (10 - now[2])) / 99.9f, 1};
    for (int e = 0; e < 2; ++e) {
      const scene::Vec3 want = e ? c.to : c.from;
      for (int row = 0; row < 2; ++row) {
        double moved = 0;
        for (int k = 0; k < 4; ++k) moved += double(motion[0].end[e][row][k]) * px[k];
        const double there = row ? 50 - 10 * want[1] : 50 + 10 * want[0];
        EXPECT_NEAR(px[row] + moved, there, 2e-3) << e << ' ' << row;
        double corner = 0;
        for (int k = 0; k < 4; ++k) corner += double(ends[0].end[e][row][k]);
        EXPECT_NEAR(corner, there, 2e-3) << "its corners', " << e << ' ' << row;
      }
    }
  }
}

TEST(Shutter, TheSecondHalfOfATurnIsAdmittedPastTheFirstTangent) {
  const Meshes meshes;
  const auto d = gpu::trace::TraceDevice::running(gpu::DeviceClass::VulkanCore);
  TestStore store(*d);
  scene::DescriptionBuilder b;
  scene::View v;
  v.frame_size = {12, 12};
  v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -9, 1}, schema::Projection::Orthographic, 0, 12, .1f, 100.f});
  b.view(v);
  scene::Draw3 blade;
  blade.mesh = meshes.cube;
  blade.material = {{1, 1, 1, 1}, 0, 1, {}};
  for (float angle : {-.262f, .262f}) {
    const float c = std::cos(angle), s = std::sin(angle);
    blade.model.push_back(scene::Mat4{4 * c, 4 * s, 0, 0, -.1f * s, .1f * c, 0, 0, 0, 0, .1f, 0, 0, 0, 0, 1});
  }
  b.draw3(blade);
  schema::PresetSettingsT s;
  s.output_width = 1200, s.output_height = 1200, s.shutter_steps = 8, s.samples_3d = 4;
  const ResourceFn resources = [&meshes](const ir::Hash& h) { return meshes(h); };
  const auto frame = std::make_shared<const FrameData>(b.finish(), s, resources, store);
  for (bool wide : {false, true}) {
    const ShutterData data(frame, wide);
    const auto covered = [&](U x, U y) {
      const U tile = ((y + data.margin) / 16) * ((1200 + 2 * data.margin + 15) / 16) + (x + data.margin) / 16;
      return tile / 32 < data.swept.size() && (data.swept[tile / 32] & (1u << (tile % 32))) != 0;
    };
    EXPECT_TRUE(covered(960, 400));
    EXPECT_TRUE(covered(960, 800));
    EXPECT_FALSE(covered(600, 40)) << "a small turn does not open a whole view";
  }
}

TEST(Shutter, TheMarginHoldsWhatComesIn) {
  const Meshes meshes;
  const auto d = gpu::trace::TraceDevice::running(gpu::DeviceClass::VulkanCore);
  TestStore store(*d);
  const auto margin = [&](float way) {
    schema::PresetSettingsT s;
    s.output_width = 1920, s.output_height = 1080, s.shutter_steps = 8, s.samples_3d = 4;
    const auto desc = shutter_frame(meshes, {.way = way}, 1920, 1080);
    const ResourceFn resources = [&meshes](const ir::Hash& h) { return meshes(h); };
    return ShutterData(std::make_shared<const FrameData>(desc, s, resources, store)).margin;
  };
  // The fastest thing moves 1.8 units in a shutter, at 9 units' distance: 1080 / (2 * 9 * tan(.45)) px a unit, and its
  // near side a little more. A view needs 5/16 of that: it is that far from its half's farther end.
  const float px = 1.8f * 1080 / (2 * 9 * std::tan(.45f)) * 5 / 16;
  EXPECT_GE(margin(1), px);
  EXPECT_LE(margin(1), 1.5f * px + 16);
  EXPECT_EQ(margin(.01f), 16u);
  EXPECT_EQ(margin(12), 128u) << "never more than the widest";
}

// Many things that stand still are asked by boxes round them, and the margin is that of the one that needs the most by itself.
TEST(Shutter, TheMarginOfManyIsThatOfTheOneThatNeedsTheMost) {
  const Meshes meshes;
  const auto d = gpu::trace::TraceDevice::running(gpu::DeviceClass::VulkanCore);
  TestStore store(*d);
  std::mt19937 any(7);
  const auto within = [&](float lo, float hi) { return lo + (hi - lo) * float(any() % 1024) / 1023; };
  std::set<U> margins;
  for (const float turn : {.001f, .01f, .03f, .05f, .1f, .4f})
    for (int round = 0; round < 4; ++round) {
      std::vector<scene::Mat4> places;
      for (int i = 0; i < 300; ++i) {
        const float a = within(0, 6), size = within(.02f, .4f), c = std::cos(a) * size, n = std::sin(a) * size;
        places.push_back({c, 0, -n, 0, 0, size, 0, 0, n, 0, c, 0, within(-9, 9), within(-5, 5), within(-30, round ? 4.f : 9.f), 1});
      }
      const auto margin = [&](std::span<const scene::Mat4> of) {
        scene::DescriptionBuilder b;
        scene::View v;
        v.frame_size = {16, 9};
        for (const float t : {.25f, .75f}) {
          const float s = std::sin(turn * t), k = std::cos(turn * t);
          v.steps.push_back({{k, 0, s, 0, 0, 1, 0, 0, -s, 0, k, 0, 2 * turn * t, 0, -9, 1}, schema::Projection::Perspective, .8f, 0, .1f, 100.f});
        }
        b.view(v);
        for (const scene::Mat4& at : of) {
          scene::Draw3 draw;
          draw.mesh = meshes.cube, draw.model = {at}, draw.material = {{1, 1, 1, 1}, 0, .5f, {}};
          b.draw3(draw);
        }
        schema::PresetSettingsT s;
        s.output_width = 1920, s.output_height = 1080, s.shutter_steps = 8, s.samples_3d = 4;
        const ResourceFn resources = [&meshes](const ir::Hash& h) { return meshes(h); };
        return ShutterData(std::make_shared<const FrameData>(b.finish(), s, resources, store)).margin;
      };
      U most = 0;
      for (const scene::Mat4& at : places) most = std::max(most, margin({&at, 1}));
      EXPECT_EQ(margin(places), most) << turn << ' ' << round;
      margins.insert(most);
    }
  EXPECT_GE(margins.size(), 4u) << "the cases differ";
}

TEST(Shutter, WhatAViewDoesNotShowNeedsNoMargin) {
  const Meshes meshes;
  const auto d = gpu::trace::TraceDevice::running(gpu::DeviceClass::VulkanCore);
  TestStore store(*d);
  // A camera that hardly moves, in perspective, and a cube that is there at some of the eight steps; the views see 2 and 5.
  const auto margin = [&](const std::array<float, 8>& sizes) {
    scene::DescriptionBuilder b;
    scene::View v;
    v.frame_size = {16, 9};
    for (int k = 0; k < 8; ++k) v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -.0005f * float(k), 0, 0, 1}, schema::Projection::Perspective, .9f, 0, .1f, 100.f});
    b.view(v);
    b.origin({0, 0, 9});  // the camera's place, as a described scene has it
    scene::Draw3 cube;
    cube.mesh = meshes.cube;
    for (const float s : sizes) cube.model.push_back(scene::Mat4{s, 0, 0, 0, 0, s, 0, 0, 0, 0, s, 0, 2, 1, 0, 1});
    cube.material = {{1, 1, 1, 1}, 0, .5f, {}};
    b.draw3(cube);
    schema::PresetSettingsT s;
    s.output_width = 1920, s.output_height = 1080, s.shutter_steps = 8, s.samples_3d = 4;
    const ResourceFn resources = [&meshes](const ir::Hash& h) { return meshes(h); };
    return ShutterData(std::make_shared<const FrameData>(b.finish(), s, resources, store)).margin;
  };
  EXPECT_EQ(margin({1, 1, 1, 1, 1, 1, 1, .999f}), 16u);
  EXPECT_EQ(margin({1, 1, 0, 0, 0, 0, 1, 1}), 16u) << "in neither view";
  EXPECT_EQ(margin({0, 0, 0, 1, 1, 0, 0, 0}), 16u) << "between the two";
  EXPECT_EQ(margin({1, 1, 1e-4f, 1, 1, 1e-4f, 1, 1}), 16u) << "hidden by a very small scale";
  EXPECT_EQ(margin({0, 0, 0, 0, 0, 1, 1, 1}), 16u) << "in the second view";
}

// Every pass of the shutter's members, and of the composite's, is recorded over the shapes that a frame gives them, and none
// of them asks for a slot that its pass doesn't name or that the frame has none of (RecordContext::use): such a pass fails
// a frame by the refusal, and would else have pushed a null pointer. Of the block that the shutter's sweep, sort and shading
// share this says nothing: it holds the slots that each pass names, whatever its kernel reads.
struct Fold final : Chooser {
  std::string member;
  U choose(std::string_view kind, std::string_view, std::span<const std::string> members) override {
    if (kind != "engine.composite") return 0;
    const auto it = std::ranges::find(members, member);
    return it == members.end() ? 0 : U(it - members.begin());  // one that doesn't take this shutter leaves the default
  }
};
struct Overlays {
  const char* name;
  bool still, moving, tiled;
};
constexpr Overlays kOverlayShapes[] = {{"no overlay", false, false, false},     {"a flat overlay", true, false, false},
                                       {"a tiled overlay", true, false, true},  {"an overlay a step, flat", false, true, false},
                                       {"an overlay a step, tiled", false, true, true}};

/// Instantiates the frame, asks every callback, and adds each pass that ran as "implementation: pass".
void ask_all(gpu::Device& d, const std::shared_ptr<const RegistrySnapshot>& reg, const std::shared_ptr<const Pipelines>& pl, const Meshes& meshes,
             TestStore& store, const Shutter& s, Ask ask, const char* fold, std::set<std::string>& passes) {
  Frame f;
  const auto desc = shutter_frame(meshes, s, ask.width, ask.height);
  ask.two_views = ask.two_views && shutter_draws(*desc, ask.width, ask.height);
  ASSERT_NO_FATAL_FAILURE(instantiate_frame(d, reg, pl, desc, meshes, store, ask, f));
  Fold chooser;
  if (fold) {
    chooser.member = fold;
    f.ctx.chooser = &chooser;
    f.inst = instantiate(f.ctx);
    ASSERT_TRUE(f.inst.instance) << f.inst.error;
  }
  EXPECT_EQ(record_refusals(*f.inst.instance, d), std::vector<std::string>{});
  for (const Unit& u : f.inst.instance->units)
    for (const PassSite& p : u.passes)
      if (p.kind == PassSite::Kind::Work) {
        const Work& w = f.inst.instance->works[p.work];
        passes.insert(w.implementation + ": " + w.fragment->passes[p.tmpl].name);
      }
}

// One that flies by the camera within the shutter is drawn from its paths; those behind it keep their places in the order.
TEST(Shutter, ACardThatFliesByTheCameraLeavesTheOthersUpright) {
  for (const std::size_t steps : {2, 8}) {
    scene::DescriptionBuilder b;
    scene::View v;
    v.frame_size = {16, 9};
    v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -9, 1}, schema::Projection::Perspective, .9f, 9, .1f, 100});
    b.view(v);
    scene::Draw2 d;
    d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}}));
    d.transform = {1, 0, 0, 1, 0, 0}, d.color = {1, 0, 0, 1}, d.opacity = 1;
    for (int i = 0; i < 2; ++i) b.card({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, float(i), 0, float(i), 1}}, schema::RadiometricDomain::DisplayReferred, {d}, i, true);
    std::vector<scene::Mat4> plane;
    for (std::size_t k = 0; k < steps; ++k) plane.push_back({.3f, 0, 0, 0, 0, .3f, 0, 0, 0, 0, 1, 0, .5f, .3f, 4 + 5.6f * (float(k) + .5f) / float(steps), 1});
    b.card(std::move(plane), schema::RadiometricDomain::DisplayReferred, {d}, 2, false);
    const auto cards = card_pictures(*b.finish(), 640, 360, {}, std::make_shared<coverage2d::LayerCells>(), {}, {}, true, true);
    ASSERT_TRUE(cards) << steps;
    EXPECT_FALSE(cards->has(2)) << steps;
    ASSERT_EQ(cards->cards.size(), 2u) << steps;
    for (const auto& c : cards->cards) EXPECT_FALSE(c.leans || c.drawn) << steps << " " << c.card;
  }
}

// What has no other form than a picture and comes from far beside the frame is drawn where it is seen.
TEST(Shutter, ACardThatComesFromAfarIsDrawnWhereItIsSeen) {
  for (const bool passes : {false, true}) {
    scene::DescriptionBuilder b;
    scene::View v;
    v.frame_size = {16, 9};
    v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -20, 1}, schema::Projection::Orthographic, 0, 9, .1f, 100});
    b.view(v);
    scene::Draw2 d;
    d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}}));
    d.transform = {1, 0, 0, 1, 0, 0}, d.color = {1, 0, 0, 1}, d.opacity = 1, d.blend = schema::BlendMode::Multiply;
    std::vector<scene::Mat4> plane;
    for (int k = 0; k < 8; ++k) plane.push_back({1, 0, .1f, 0, 0, 1, 0, 0, -.1f, 0, 1, 0, passes ? -168.f + 56.f * float(k) : k < 4 ? -48.f : 0.f, 0, 0, 1});
    b.card(std::move(plane), schema::RadiometricDomain::DisplayReferred, {d}, 1, false);
    const auto cards = card_pictures(*b.finish(), 640, 360, {}, std::make_shared<coverage2d::LayerCells>(), {}, {}, true, true);
    ASSERT_TRUE(cards) << passes;
    ASSERT_EQ(cards->cards.size(), 1u) << passes;
    EXPECT_FALSE(cards->cards[0].shown.empty()) << passes;
  }
}

// At the step at which one stands in the camera's own plane the others keep their order.
TEST(Shutter, ACardInTheCamerasPlaneLeavesTheOthersInOrder) {
  scene::DescriptionBuilder b;
  scene::View v;
  v.frame_size = {16, 9};
  v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -9, 1}, schema::Projection::Perspective, .9f, 9, .1f, 100});
  b.view(v);
  scene::Draw2 d;
  d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}}));
  d.transform = {1, 0, 0, 1, 0, 0}, d.color = {1, 0, 0, 1}, d.opacity = 1;
  U entity = 0;
  for (const float z : {2.f, 0.f, 9.f}) b.card({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, z, 1}}, schema::RadiometricDomain::DisplayReferred, {d}, entity++, true);
  const auto cards = card_pictures(*b.finish(), 640, 360, {}, std::make_shared<coverage2d::LayerCells>());
  ASSERT_TRUE(cards);
  ASSERT_EQ(cards->cards.size(), 2u);
  EXPECT_EQ(cards->cards[0].card, 0u);
  EXPECT_EQ(cards->cards[1].card, 1u);
  EXPECT_GT(cards->cards[0].depth, cards->cards[1].depth);
}

// Light on a card is asked for once in the shutter, and not at each of its moments, where the card, the lamps and all that may stand between the two rest,
// wherever the camera goes; and as many tiles then as its picture has, not as the frame has.
TEST(Shutter, LightThatRestsIsAskedOnce) {
  struct Case { const char* what; U moments; float card = 0, lamp = 0, power = 0; bool caster = false; float x = 0, z = 0, goes = 0, eye = .2f; };
  for (const Case& c : {Case{"the camera alone", 1}, Case{"the card", 8, .5f}, Case{"the lamp", 8, 0, .5f}, Case{"a lamp that comes on", 8, 0, 0, 1}, Case{"a lamp that grows a little brighter", 1, 0, 0, .02f},
                        Case{"what stands between the two", 8, 0, 0, 0, true, 0, 4}, Case{"what stands beside them", 1, 0, 0, 0, true, 9, 4}, Case{"what stands behind the card", 1, 0, 0, 0, true, 0, -4},
                        Case{"what is between the two at the shutter's start alone, before the first moment that is known", 8, 0, 0, 0, true, 1.7f, 4, 1.2f}, Case{"a camera that goes by fast", 8, 0, 0, 0, false, 0, 0, 0, 16}}) {
    scene::DescriptionBuilder b;
    scene::View v;
    v.frame_size = {960, 540};
    for (const float x : {-.5f * c.eye, .5f * c.eye}) v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, 0, -14, 1}, schema::Projection::Perspective, .8f, 1, .1f, 100});
    b.view(v);
    scene::Lamp lamp;
    lamp.kind = schema::LightKind::Rectangle, lamp.width = lamp.height = 1;
    std::vector<scene::LampValue> values(2);
    for (U k = 0; k < 2; ++k) values[k].place = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, c.lamp * float(k), 0, 8, 1}, values[k].color = {1, 1, 1}, values[k].strength = 1000 * (1 + c.power * float(k));
    lamp.value = scene::Within<scene::LampValue>::of(values);
    b.lamp(lamp);
    scene::Draw2 d;
    d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}}));
    d.transform = {1, 0, 0, 1, 0, 0}, d.color = {1, 0, 0, 1}, d.opacity = 1;
    std::vector<scene::Mat4> plane;
    for (const float x : {0.f, c.card}) plane.push_back({.9f, 0, .3f, 0, 0, 1, 0, 0, -.3f, 0, .9f, 0, x, 0, 0, 1});
    b.card(std::move(plane), schema::RadiometricDomain::SceneReferred, {d}, 1, false);
    const Meshes meshes;
    if (c.caster) {
      scene::Draw3 cube;
      cube.mesh = meshes.cube, cube.material = {{1, 1, 1, 1}, 0, .5f, {}}, cube.domain = schema::RadiometricDomain::SceneReferred, cube.casts_shadows = true;
      for (const float k : {0.f, 1.f}) cube.model.push_back(scene::Mat4{.3f, 0, 0, 0, 0, .3f, 0, 0, 0, 0, .3f, 0, c.x + k * c.goes, .2f * k, c.z, 1});
      b.draw3(cube);
    }
    const auto device = gpu::trace::TraceDevice::running(gpu::DeviceClass::VulkanCore);
    TestStore store(*device);
    const coverage2d::CpuResources resources = [&](const ir::Hash& h) { return meshes(h); };
    const auto cards = card_pictures(*b.finish(), 960, 540, resources, std::make_shared<coverage2d::LayerCells>(), {}, {}, true, true, &store, {}, 0, true);
    ASSERT_TRUE(cards && cards->swept.size() == 1) << c.what;
    const auto& s = cards->swept[0];
    EXPECT_EQ(s.moments, c.moments) << c.what;
    EXPECT_EQ(cards->thens.size(), s.moments) << c.what;
    if (c.eye < 1) EXPECT_LT(s.across() * s.down(), 960u * 540 / 64 / 4) << c.what;
  }
}

// Twenty sheets that each fill a picture of 3840 x 2160 while their lamp moves are more than one list of corners has. Those that show least are asked
// once, so that all of them keep their shadows.
TEST(Shutter, SheetsPastTheRoomAreAskedOnce) {
  scene::DescriptionBuilder b;
  scene::View v;
  v.frame_size = {3840, 2160};
  for (const float x : {-.1f, .1f}) v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, 0, -14, 1}, schema::Projection::Perspective, .8f, 1, .1f, 100});
  b.view(v);
  scene::Lamp lamp;
  lamp.kind = schema::LightKind::Rectangle, lamp.width = lamp.height = 1;
  std::vector<scene::LampValue> values(2);
  for (U k = 0; k < 2; ++k) values[k].place = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, float(k), 0, 18, 1}, values[k].color = {1, 1, 1}, values[k].strength = 1000;
  lamp.value = scene::Within<scene::LampValue>::of(values);
  b.lamp(lamp);
  scene::Draw2 d;
  d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}}));
  d.transform = {1, 0, 0, 1, 0, 0}, d.color = {1, 0, 0, 1}, d.opacity = 1;
  constexpr U kSmall = 5, kAll = 25;  // the first ones are small
  for (U c = 0; c < kAll; ++c) {
    const float size = c < kSmall ? 1 + .1f * float(c) : 20;
    b.card({{size, 0, 0, 0, 0, size, 0, 0, 0, 0, 1, 0, 0, 0, .01f * float(c), 1}}, schema::RadiometricDomain::SceneReferred, {d}, c, true);
  }
  const Meshes meshes;
  const coverage2d::CpuResources resources = [&](const ir::Hash& h) { return meshes(h); };
  const auto cards = card_pictures(*b.finish(), 3840, 2160, resources, std::make_shared<coverage2d::LayerCells>(), {}, {}, true, true, nullptr, {}, 0, true);
  ASSERT_TRUE(cards && cards->swept.size() == kAll);
  EXPECT_LE(cards->sheet_places, kMostAsked);
  U once = 0;
  for (std::size_t k = 0; k < kAll; ++k) {
    const auto& s = cards->swept[k];
    ASSERT_TRUE(s.size) << k;
    EXPECT_EQ(s.moments == 1, s.held != 0) << k;
    once += s.moments == 1;
    if (cards->cards[k].card < kSmall) EXPECT_EQ(s.moments, 1u) << "one that shows less than the others";
  }
  EXPECT_LE(once, kSmall + 6) << "no more than have to be";
}
// A card in the light that lies between two panes is a picture whatever its paints are: its paths take no shadow.
TEST(Shutter, ALitCardBetweenTwoPanesIsAPicture) {
  for (const bool lit : {false, true}) {
    scene::DescriptionBuilder b;
    scene::View v;
    v.frame_size = {960, 540};
    for (const float x : {-.1f, .1f}) v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, 0, -14, 1}, schema::Projection::Perspective, .8f, 1, .1f, 100});
    b.view(v);
    scene::Draw2 d;
    d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}}));
    d.transform = {1, 0, 0, 1, 0, 0}, d.color = {1, 0, 0, 1}, d.opacity = 1;
    b.card({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}}, lit ? schema::RadiometricDomain::SceneReferred : schema::RadiometricDomain::DisplayReferred, {d}, 1, true);
    const Meshes meshes;
    for (const float z : {-2.f, 2.f}) {
      scene::Draw3 pane;
      pane.mesh = meshes.cube, pane.material = {{1, 1, 1, .3f}, 0, .5f, {}}, pane.domain = schema::RadiometricDomain::SceneReferred, pane.translucent = true;
      pane.model.push_back(scene::Mat4{2, 0, 0, 0, 0, 2, 0, 0, 0, 0, .1f, 0, 0, 0, z, 1});
      b.draw3(pane);
    }
    const auto device = gpu::trace::TraceDevice::running(gpu::DeviceClass::VulkanCore);
    TestStore store(*device);
    const coverage2d::CpuResources resources = [&](const ir::Hash& h) { return meshes(h); };
    const auto cards = card_pictures(*b.finish(), 960, 540, resources, std::make_shared<coverage2d::LayerCells>(), {}, {}, true, true, &store, {}, 0, true);
    EXPECT_EQ(cards && cards->has(0), lit);
  }
}

// With more planes than bits, two can share one only if each is asked for everywhere its card may pass.
TEST(Shutter, SharedBitsReachPastTheTwoViews) {
  scene::DescriptionBuilder b;
  scene::View v;
  v.frame_size = {1920, 1080};
  v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -100, 1}, schema::Projection::Orthographic, 0, 1080, 1, 200});
  b.view(v);
  scene::Draw2 d;
  d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-4, -4}, {4, -4}, {4, 4}, {-4, 4}}));
  d.transform = {1, 0, 0, 1, 0, 0}, d.color = {1, 0, 0, 1}, d.opacity = 1;
  for (U i = 0; i < 33; ++i) {
    std::vector<scene::Mat4> plane;
    for (float x : {-100.f, 100.f}) plane.push_back({1, 0, .01f, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, 30 * float(i) - 480, float(i), 1});
    b.card(std::move(plane), schema::RadiometricDomain::DisplayReferred, {d}, i, false);
  }
  const Meshes meshes;
  scene::Draw3 cube;
  cube.mesh = meshes.cube, cube.material = {{1, 1, 1, 1}, 0, .5f, {}};
  for (float x : {-20.f, 20.f}) cube.model.push_back(scene::Mat4{2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 2, 0, x, 0, 40, 1});
  b.draw3(cube);
  const auto desc = b.finish();
  const auto cards = card_pictures(*desc, 1920, 1080, {}, std::make_shared<coverage2d::LayerCells>(), {}, {}, true, true);
  ASSERT_TRUE(cards);
  ASSERT_EQ(cards->planes.size(), 33u);
  for (const auto& plane : cards->planes) {
    EXPECT_LE(plane.box[0], 960 - 175);
    EXPECT_GE(plane.box[2], 960 + 175);
  }
  const auto device = gpu::trace::TraceDevice::running(gpu::DeviceClass::VulkanCore);
  TestStore store(*device);
  schema::PresetSettingsT s;
  s.output_width = 1920, s.output_height = 1080, s.shutter_steps = 8, s.samples_3d = 4;
  const ResourceFn resources = [&meshes](const ir::Hash& h) { return meshes(h); };
  const ShutterData shutter(std::make_shared<const FrameData>(desc, s, resources, store, std::vector<loop::ResidentRequest>{}, cards));
  const auto& planes = (shutter.shared_bits ? shutter.shared_bits : cards)->planes;
  ASSERT_EQ(planes.size(), 33u);
  for (const auto& plane : planes) {
    EXPECT_LE(plane.box[0], 960 - 200 - 60);
    EXPECT_GE(plane.box[2], 960 + 200 + 60);
  }
}

// On a tie with a copied triangle the draw number comes through the address table.
TEST(Slots, CardPassesReadWhatTheirAddressesPointTo) {
  const auto reg = registry(false);
  const auto* lit = reg->implementation(kLit, lit_implementation(gpu::DeviceClass::VulkanCore));
  ASSERT_TRUE(lit);
  NodeShape view;
  view.kind = kLit;
  for (const auto& forms : lit->forms.inputs) {
    auto& port = view.inputs.emplace_back();
    if (std::ranges::find(forms, kCopiesForm) != forms.end()) port.push_back({.form = kCopiesForm});
    else if (std::ranges::find(forms, coverage2d::kLayerForm) != forms.end() || view.inputs.size() == 2) port.push_back({.form = forms.front()});
  }
  const auto plan = lit->exec.plan({&view, 1}, {});
  const auto step = std::ranges::find(plan.slots, "step", &SlotTemplate::role);
  ASSERT_NE(step, plan.slots.end());
  for (const std::string name : {"sort cards", "join cards", "cards over"}) {
    const auto pass = std::ranges::find(plan.passes, name, &PassTemplate::name);
    ASSERT_NE(pass, plan.passes.end()) << name;
    const auto want = name == "sort cards" ? SlotRef::own(U(step - plan.slots.begin())) : SlotRef::input(0);
    EXPECT_TRUE(std::ranges::any_of(pass->uses, [&](const UseTemplate& u) { return u.slot == want && u.access == gpu::Access::Read && (u.stages & gpu::kStageCompute); })) << name;
  }
}

TEST(Slots, NoPassOfTheShutterAsksForOneThatItDoesNotNameOrHave) {
  const auto d = gpu::trace::TraceDevice::running(gpu::DeviceClass::VulkanCore);
  const Meshes meshes;
  std::set<std::string> passes;
  const std::pair<const char*, Shutter> scenes[] = {
      {"opaque", {}},           {"display-referred", {.display = true}}, {"valued", {.valued = true}},     {"glass", {.glass = true}}, {"display glass", {.display_glass = true}},
      {"cards", {.cards = true}}, {"shapes", {.shapes = true}},           {"a covered shape", {.covered_shape = true}}, {"shapes, glass and cards", {.glass = true, .cards = true, .shapes = true}}};
  for (const bool under : {true, false})
    for (const Overlays& o : kOverlayShapes) {
      if (o.moving && !under) continue;  // that one takes a single overlay
      const auto reg = registry(false, true, o.tiled, {.under = under}), coded = registry(true, false, o.tiled, {.under = under}, false, {}, true);
      std::string why;
      const auto pl = Pipelines::warm(*reg, *d, nullptr, &why), coded_pl = Pipelines::warm(*coded, *d, nullptr, &why);
      ASSERT_TRUE(pl && coded_pl) << why;
      for (const auto& [name, scene] : scenes)
        for (const auto& [steps, given] : {std::pair{4u, false}, {8u, false}, {16u, false}, {4u, true}, {8u, true}, {16u, true}}) {
          if (o.moving && steps > 8) continue;  // it takes eight at the most
          if (given && !under) continue;  // that one is engine.shutter's own
          SCOPED_TRACE(std::string(name) + ", " + o.name + ", " + std::to_string(steps) + " steps" + (under ? "" : ", no hidden layer") + (given ? ", given views" : ""));
          TestStore store(*d);
          Shutter s = scene;
          s.steps = steps, s.overlay = o.still, s.moving_overlay = o.moving;
          s.glass |= s.display_glass;
          const Ask ask{.width = 320, .height = 180, .steps = steps, .two_views = true, .wide = given, .lit = given};
          ASSERT_NO_FATAL_FAILURE(ask_all(*d, reg, pl, meshes, store, s, ask, nullptr, passes));
          for (const FusedOutput form : {FusedOutput::Linear, FusedOutput::Linear10}) {
            Ask samples = ask;
            samples.form = form;
            ASSERT_NO_FATAL_FAILURE(ask_all(*d, coded, coded_pl, meshes, store, s, samples, nullptr, passes));
          }
        }
    }
  for (const char* pass : {"shutter.lookup.opaque: shutter.overlays", "shutter.lookup: shutter.overlays", "shutter.given.rigid: shutter.overlays",
                           "shutter.given: shutter.overlays", "shutter.need.rigid: shutter.need0", "shutter.need: shutter.need0", "shutter.motion.rigid: shutter.open1",
                           "shutter.motion: shutter.open1", "shutter.glass: shutter.glass.layer", "shutter.lookup.codes8: shutter.codes", "shutter.lookup.opaque.codes10: shutter.codes",
                           "shutter.given.codes10: shutter.codes", "shutter.given.rigid.codes8: shutter.codes"})
    EXPECT_TRUE(passes.contains(pass)) << pass;
}

TEST(Slots, NoPassOfTheCompositeAsksForOneThatItDoesNotNameOrHave) {
  const Meshes meshes;
  for (const auto cls : kClasses) {
    const auto d = gpu::trace::TraceDevice::running(cls);
    std::set<std::string> passes;
    for (const Overlays& o : kOverlayShapes) {
      const auto reg = registry(false, true, o.tiled);
      std::string why;
      const auto pl = Pipelines::warm(*reg, *d, nullptr, &why);
      ASSERT_TRUE(pl) << why;
      for (const char* fold : {"motion.composite", "motion.composite.views8", "motion.composite.views4"})
        for (const bool moves : {true, false})
          for (const bool ids : {false, true})
            for (const U steps : {1u, 2u, 4u, 6u, 8u, 16u}) {
              SCOPED_TRACE(std::string(fold) + (moves ? ", a view a step, " : ", a still view, ") + o.name + ", " + std::to_string(steps) + " steps" + (ids ? ", ids" : ""));
              TestStore store(*d);
              ASSERT_NO_FATAL_FAILURE(ask_all(*d, reg, pl, meshes, store, {.steps = steps, .way = moves ? 1.f : 0.f, .overlay = o.still, .moving_overlay = o.moving},
                                              {.width = 320, .height = 180, .steps = steps, .fused = false, .ids = ids}, fold, passes));
            }
    }
    for (const char* pass : {"motion.composite: compose.0", "motion.composite: compose.15", "motion.composite.views8: steps.8", "motion.composite.views8: compose.8",
                             "motion.composite.views4: steps.12", "motion.composite.views4: compose.12"})
      EXPECT_TRUE(passes.contains(pass)) << pass;
  }
}

}  // namespace
}  // namespace palladion::render::view3d::raster_test
