// A frame's surfaces that asked for triangles by the picture, given them (chooser.h).
#include <gtest/gtest.h>

#include <algorithm>
#include <map>
#include <random>
#include <thread>

#include "palladion/eval/expr_graph.h"
#include "palladion/eval/tables.h"
#include "palladion/render/patches/chooser.h"
#include "palladion/scene/hashes.h"
#include "world.h"

namespace palladion::render::patches::testing {
namespace {

// Frames of the trial's surfaces, seen by its cameras.
struct Scenes {
  std::map<ir::Hash, std::vector<std::uint8_t>> resources;
  Resources find = [this](const ir::Hash& h) {
    const auto it = resources.find(h);
    return it == resources.end() ? std::span<const std::uint8_t>() : std::span<const std::uint8_t>(it->second);
  };

  scene::Draw3 draw(const Shape& s, double time, bool asks = true) {
    std::vector<std::uint32_t> renumbered;
    const eval::Graph kernel = eval::part_of(s.graph.graph, s.outputs, renumbered, [](eval::ExprNode&) {});
    std::vector<std::uint8_t> bytes = eval::serialize(kernel);
    scene::Draw3 d;
    d.kind = scene::Draw3::Kind::Kernel;
    d.kernel.kernel = ir::blake3(bytes);
    resources.emplace(d.kernel.kernel, std::move(bytes));
    d.kernel.outputs = renumbered;
    d.kernel.leaf_count = std::uint32_t(std::ranges::count(kernel.nodes, eval::ExprOp::Time, &eval::ExprNode::op));
    d.kernel.params.assign(d.kernel.leaf_count, float(time));
    d.kernel.u_samples = s.stated_u + 1, d.kernel.v_samples = s.stated_v + 1;
    d.kernel.domain = {float(s.u0), float(s.u1), float(s.v0), float(s.v1)};
    if (asks) d.kernel.bases = {s.bases_u, s.bases_v};
    scene::Mat4 m{};
    m[0] = m[5] = m[10] = m[15] = 1;
    d.model = {scene::Pose(m)};
    d.material.base_color = {1, 1, 1, 1};
    d.domain = schema::RadiometricDomain::SceneReferred;
    return d;
  }
  std::shared_ptr<const scene::FrameDescription> frame(std::vector<scene::Draw3> draws, const eval::testing::Look& look) const {
    auto view = std::make_shared<scene::View>();
    view->frame_size = {16, 9};
    scene::CameraStep c;
    c.vertical_fov = float(look.fov * 3.14159265358979 / 180), c.near = .01f, c.far = 1e4f;
    // It looks along -z: across is ahead x up.
    std::array<double, 3> ahead{}, up{0, 0, 1}, across{}, over{};
    for (std::size_t k = 0; k < 3; ++k) ahead[k] = look.at[k] - look.eye[k];
    const auto unit = [](std::array<double, 3>& a) {
      const double n = std::hypot(a[0], a[1], a[2]);
      for (double& x : a) x /= n;
    };
    const auto cross = [](const auto& a, const auto& b) { return std::array{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; };
    unit(ahead), across = cross(ahead, up), unit(across), over = cross(across, ahead);
    for (std::size_t k = 0; k < 3; ++k) {
      c.view_from_world[4 * k] = float(across[k]), c.view_from_world[4 * k + 1] = float(over[k]), c.view_from_world[4 * k + 2] = float(-ahead[k]);
      c.view_from_world[12] -= float(across[k] * look.eye[k]), c.view_from_world[13] -= float(over[k] * look.eye[k]), c.view_from_world[14] += float(ahead[k] * look.eye[k]);
    }
    c.view_from_world[15] = 1;
    view->steps = {c};
    auto world = std::make_shared<scene::Scene3>();
    world->add(scene::make_run3({draws.begin(), draws.end()}, {}, nullptr, 7));
    world->hash = scene::scene3_hash(*world);
    auto out = std::make_shared<scene::FrameDescription>();
    out->view = view, out->scene3 = world, out->overlay = {scene::make_overlay_step({}, {}, {})};
    scene::seal(*out);
    return out;
  }
};
Shape shape(std::string_view name) {
  const auto all = eval::testing::shapes();
  return *std::ranges::find(all, name, &Shape::name);
}

TEST(Chooser, OnlyWhatAskedIsGivenTriangles) {
  Scenes all;
  const Shape sphere = shape("sphere"), torus = shape("torus");
  const auto look = sphere.flight(0);
  const auto frame = all.frame({all.draw(torus, 0, false), all.draw(sphere, 0)}, look), stated = all.frame({all.draw(torus, 0, false)}, look);
  EXPECT_EQ(by_the_picture(stated, all.find, {1080}), stated);
  EXPECT_EQ(by_the_picture(frame, all.find, {0}), frame);

  const auto made = by_the_picture(frame, all.find, {1080});
  ASSERT_EQ(made->scene3->draw_count, 2u);
  const scene::Draw3 &kept = made->scene3->draw(0), &given = made->scene3->draw(1);
  EXPECT_EQ(kept.kernel.u_samples, torus.stated_u + 1);
  EXPECT_FALSE(kept.kernel.patches);
  ASSERT_TRUE(given.kernel.patches);
  EXPECT_EQ(given.kernel.u_samples, 17u);
  EXPECT_EQ(given.kernel.v_samples, 17 * given.kernel.patches->count);
  EXPECT_NE(made->digest, frame->digest);
  EXPECT_NE(made->scene3->hash, frame->scene3->hash);
  const auto &before = *frame->scene3->runs[0].run, &after = *made->scene3->runs[0].run;
  EXPECT_NE(after.hash, before.hash);
  EXPECT_EQ(after.leaves.leaves[0], before.leaves.leaves[0]);
  EXPECT_NE(after.leaves.leaves[1], before.leaves.leaves[1]);
  EXPECT_EQ(after.serial, 0u);  // it is the frame's own
  EXPECT_EQ(by_the_picture(made, all.find, {2160}), made);  // it has them

  // The camera is read as it stands: as many as the grid itself has from there.
  const Made own(sphere);
  EXPECT_NEAR(given.kernel.patches->count, own.grid(0, eye_of(look, 1080)).patches.size(), 3);
  EXPECT_GT(by_the_picture(frame, all.find, {4320})->scene3->draw(1).kernel.patches->count, given.kernel.patches->count);
  EXPECT_LT(by_the_picture(frame, all.find, {1080, 40})->scene3->draw(1).kernel.patches->count, given.kernel.patches->count);
}

// A ray asks an image that lets light through by the numbers of an even grid (rays/let_by.slang).
TEST(Chooser, WhatLetsLightThroughByAnImageKeepsItsGrid) {
  Scenes all;
  const Shape sphere = shape("sphere");
  const auto given = [&](schema::SurfaceMapKind kind, bool alpha, bool translucent) {
    scene::Draw3 d = all.draw(sphere, 0);
    scene::SurfaceMap m;
    m.kind = kind, m.alpha = alpha;
    d.maps = {m}, d.translucent = translucent;
    return bool(by_the_picture(all.frame({d}, sphere.flight(0)), all.find, {1080})->scene3->draw(0).kernel.patches);
  };
  EXPECT_FALSE(given(schema::SurfaceMapKind::Cut, false, false));
  EXPECT_FALSE(given(schema::SurfaceMapKind::Color, true, true));
  EXPECT_TRUE(given(schema::SurfaceMapKind::Color, true, false));
  EXPECT_TRUE(given(schema::SurfaceMapKind::Color, false, true));
  EXPECT_TRUE(given(schema::SurfaceMapKind::Normal, false, false));
}

// The faces of a cut are made of the even grid (render/cuts), and no bound is known of a field that a formula reads.
TEST(Chooser, WhatIsCutOrReadsAFieldKeepsItsGrid) {
  Scenes all;
  const Shape sphere = shape("sphere");
  scene::Draw3 cut = all.draw(sphere, 0), reads = cut;
  cut.cut_by = {0}, reads.kernel.texture_count = 4, reads.kernel.textures.resize(4);
  EXPECT_FALSE(asks(*all.frame({cut, reads}, sphere.flight(0))->scene3));
  EXPECT_TRUE(asks(*all.frame({cut, all.draw(sphere, 0)}, sphere.flight(0))->scene3));
}

// A colour scale asks whether its number is one, which it is, and may take it by its ratio to the ends: then it is the small ones
// that need short edges.
TEST(Chooser, TheNumberOfAScale) {
  Scenes all;
  Shape plane = shape("plane");
  eval::Builder& b = plane.graph;
  const eval::Builder::E number = b.param(0) + b.constant(.001 - plane.u0);
  const auto told = b.op(eval::ExprOp::Select, b.op(eval::ExprOp::Eq, number, number), b.op(eval::ExprOp::Min, b.op(eval::ExprOp::Max, number, b.constant(-1e30)), b.constant(1e30)), b.constant(3e38));
  const auto patches = [&](std::optional<std::uint32_t> of, bool ratio) {
    Shape s = plane;
    if (of) s.outputs.push_back(*of);
    scene::Draw3 d = all.draw(s, 0);
    if (of) {
      scene::ValueColor by;
      by.value = schema::SurfaceValue::Formula, by.low = .001f, by.high = float(plane.u1 - plane.u0), by.share = 1, by.output = d.kernel.outputs[3];
      if (ratio) by.scale = scene::ValueColor::Scale{.ratio = true};
      d.color_by = by, d.kernel.outputs.resize(3);
    }
    return by_the_picture(all.frame({d}, s.flight(0)), all.find, {1080})->scene3->draw(0).kernel.patches->count;
  };
  EXPECT_EQ(patches(number.id, false), patches({}, false));
  EXPECT_EQ(patches(told.id, false), patches({}, false));
  EXPECT_GT(patches(told.id, true), patches({}, false));
  EXPECT_EQ(patches(told.id, true), patches(number.id, true));
}

// A long formula is lit by its triangles' corners where it is interpreted, so its cells aren't coarser there.
TEST(Chooser, ALongFormulaHasTheFinestCells) {
  Scenes all;
  const auto patches = [&](const char* name, double smallest) {
    const Shape s = shape(name);
    return by_the_picture(all.frame({all.draw(s, 0)}, s.flight(0)), all.find, {540, smallest})->scene3->draw(0).kernel.patches->count;
  };
  EXPECT_EQ(patches("storm", 8), patches("storm", 4));
  EXPECT_LT(patches("crease", 8), patches("crease", 4));
}

// An author who asked for the faster form gets the preview's cells in a master, and a preview as it is.
TEST(Chooser, WideCellsAreThePreviews) {
  Scenes all;
  const auto patches = [&](const char* name, bool wide, double smallest) {
    const Shape s = shape(name);
    scene::Draw3 d = all.draw(s, 0);
    d.kernel.wide_cells = wide;
    return by_the_picture(all.frame({d}, s.flight(0)), all.find, {540, smallest})->scene3->draw(0).kernel.patches->count;
  };
  for (const char* const name : {"storm", "crease"}) {
    EXPECT_LT(patches(name, true, 4), patches(name, false, 4)) << name;
    EXPECT_EQ(patches(name, true, 8), patches(name, false, 8)) << name;
  }
  EXPECT_EQ(patches("crease", true, 4), patches("crease", false, 8));
}

// A bend may lay flat what is rough at rest, and its shader look at that place: the cells are as fine as either asks.
TEST(Chooser, WhatAShaderIsToldOfThePlaceAtRestIsAsNearAsTheSurface) {
  Scenes all;
  Shape rough = shape("crease");
  const eval::Builder::E flat = rough.graph.constant(0);
  rough.outputs.push_back(flat.id);
  scene::Draw3 d = all.draw(rough, 0);
  const std::vector<std::uint32_t> at = d.kernel.outputs;
  const auto patches = [&](std::vector<std::uint32_t> outputs, std::vector<std::uint32_t> rest) {
    d.kernel.outputs = std::move(outputs), d.kernel.rest = std::move(rest);
    return by_the_picture(all.frame({d}, rough.flight(0)), all.find, {540})->scene3->draw(0).kernel.patches->count;
  };
  const std::vector<std::uint32_t> own(at.begin(), at.begin() + 3), laid{at[0], at[1], at[3]};
  EXPECT_LT(4 * patches(laid, {}), patches(own, {}));
  EXPECT_GT(4 * patches(laid, own), 3 * patches(own, {}));
  EXPECT_EQ(patches(own, laid), patches(own, {}));
}

// A model that is ten times as large and ten times as far off is the same picture.
TEST(Chooser, AModelStandsWhereItsDrawPutsIt) {
  Scenes all;
  const Shape torus = shape("torus");
  auto look = torus.flight(0);
  scene::Draw3 d = all.draw(torus, 0);
  const auto one = by_the_picture(all.frame({d}, look), all.find, {1080});
  scene::Mat4 m{};
  m[0] = m[5] = m[10] = 10, m[15] = 1, m[12] = 7, m[14] = -20;
  d.model = {scene::Pose(m)};
  for (std::size_t k = 0; k < 3; ++k) look.eye[k] = 10 * look.eye[k] + (k == 0 ? 7 : k == 2 ? -20 : 0), look.at[k] = 10 * look.at[k] + (k == 0 ? 7 : k == 2 ? -20 : 0);
  const auto ten = by_the_picture(all.frame({d}, look), all.find, {1080});
  EXPECT_NEAR(ten->scene3->draw(0).kernel.patches->count, one->scene3->draw(0).kernel.patches->count, 2);
}

// The same frame has the same triangles whoever asks, and whatever was asked before, from several threads at once.
TEST(Chooser, AFramesTrianglesFollowFromItAlone) {
  Scenes all;
  const Shape storm = shape("storm"), sheet = shape("sheet");
  std::vector<std::shared_ptr<const scene::FrameDescription>> frames;
  for (int f = 0; f < 30; ++f) frames.push_back(all.frame({all.draw(storm, 3 + f / 24.), all.draw(sheet, f / 29.)}, storm.flight(f / 29.)));
  // At first from the threads, so that what frames share is made while others ask for it.
  std::vector<ir::Hash> forward;
  for (int round = 0; round < 3; ++round) {
    std::vector<int> order(frames.size());
    std::iota(order.begin(), order.end(), 0);
    std::shuffle(order.begin(), order.end(), std::mt19937(unsigned(round)));
    std::vector<std::thread> threads;
    std::vector<ir::Hash> again(frames.size());
    for (int t = 0; t < 4; ++t)
      threads.emplace_back([&, t] {
        for (std::size_t i = std::size_t(t); i < order.size(); i += 4) again[std::size_t(order[i])] = by_the_picture(frames[std::size_t(order[i])], all.find, {270})->digest;
      });
    for (auto& t : threads) t.join();
    if (!round)
      for (const auto& f : frames) forward.push_back(by_the_picture(f, all.find, {270})->digest);
    EXPECT_EQ(again, forward);
  }
  EXPECT_NE(forward[0], forward[1]);
}

// A cut for the draw's own place would be too coarse for a copy that stands nearer to the camera.
TEST(Chooser, WhatIsCopiedKeepsItsGrid) {
  Scenes all;
  const Shape sphere = shape("sphere");
  scene::Draw3 d = all.draw(sphere, 0);
  const auto grid = std::array{d.kernel.u_samples, d.kernel.v_samples};
  auto copied = std::make_shared<scene::Copied>();
  copied->places = std::make_shared<const eval::RowWork>();
  d.copied = copied;
  const auto made = by_the_picture(all.frame({d, all.draw(sphere, 0)}, sphere.flight(0)), all.find, {1080});
  EXPECT_FALSE(made->scene3->draw(0).kernel.patches);
  EXPECT_EQ((std::array{made->scene3->draw(0).kernel.u_samples, made->scene3->draw(0).kernel.v_samples}), grid);
  EXPECT_TRUE(made->scene3->draw(1).kernel.patches);
}

// A fold lies on a line of the grid, whose corners have a normal for each side of it. The light on it comes from those.
TEST(Chooser, WhatIsFoldedKeepsItsGrid) {
  Scenes all;
  const Shape crease = shape("crease");
  scene::Draw3 folded = all.draw(crease, 0);
  folded.kernel.folds = 1;
  const auto made = by_the_picture(all.frame({folded, all.draw(crease, 0)}, crease.flight(0)), all.find, {1080});
  EXPECT_FALSE(made->scene3->draw(0).kernel.patches);
  EXPECT_EQ(made->scene3->draw(0).kernel.folds, 1u);
  EXPECT_TRUE(made->scene3->draw(1).kernel.patches);
}

// What light from all round is worked out from shows the surface as finely, and once for all the frames that share it.
TEST(Chooser, KeyViewsAreGivenThemToo) {
  Scenes all;
  const Shape sphere = shape("sphere");
  const auto key = all.frame({all.draw(sphere, 0)}, sphere.flight(1));
  auto frame = std::make_shared<scene::FrameDescription>(*all.frame({all.draw(sphere, 0)}, sphere.flight(0)));
  auto around = std::make_shared<scene::Around>();
  around->keys = {{key, {}}}, around->still = {1};
  around->hash = scene::around_hash(*around);
  frame->around = around;
  scene::seal(*frame);
  const auto made = by_the_picture(frame, all.find, {1080}), again = by_the_picture(frame, all.find, {1080});
  ASSERT_TRUE(made->around->keys[0].seen->scene3->draw(0).kernel.patches);
  EXPECT_EQ(made->around->keys[0].seen, again->around->keys[0].seen);
  EXPECT_GT(by_the_picture(frame, all.find, {4320})->around->keys[0].seen->scene3->draw(0).kernel.patches->count, made->around->keys[0].seen->scene3->draw(0).kernel.patches->count);
  EXPECT_NE(made->around->hash, around->hash);
  EXPECT_NE(made->digest, frame->digest);
  EXPECT_NE(made->scene3->draw(0).kernel.patches->hash, made->around->keys[0].seen->scene3->draw(0).kernel.patches->hash);  // by its own camera
}

}  // namespace
}  // namespace palladion::render::patches::testing
