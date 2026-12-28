// The views of a frame (views.h), drawn through the loop as a film is: what a view shows is what stands there where the same
// things are laid out in the frame by themselves, wherever it is shown and whatever lies on it, and a view that fills the
// frame is its scene's own picture.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

#include "palladion/gpu/testkit.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/render/coverage2d/frame_data.h"
#include "palladion/render/loop/finish.h"
#include "palladion/render/loop/fused_outputs.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"
#include "palladion/render/view3d/shutter.h"
#include "palladion/scene/compose.h"
#include "palladion/scene/frame_program.h"
#include "../src/views.h"
#include "scene_build.h"
#include "views.h"

namespace palladion::render::source::test {
namespace {

using namespace std::chrono_literals;
using P = schema::PropertyId;
using U = std::uint32_t;
using eval::test::constant;
using Frame = std::shared_ptr<const scene::FrameDescription>;
using Picture = std::vector<std::uint8_t>;
using Workers = std::shared_ptr<SceneWorkers>;

constexpr U kWide = 320, kHigh = 180;
constexpr double kH = 8, kW = kH * 16 / 9;  // the frame of eval::test::Package

struct Size {
  U width = kWide, height = kHigh, steps = 1;
};

Workers opened(eval::test::Package& p) {
  for (auto& n : p.pkg->composition->nodes) {  // by id, and of two the one stated later
    auto& all = n->properties;
    std::ranges::stable_sort(all, {}, [](const auto& q) { return q->id; });
    for (std::size_t k = 0; k + 1 < all.size();) all[k]->id == all[k + 1]->id ? void(all.erase(all.begin() + std::ptrdiff_t(k))) : void(++k);
  }
  auto package = eval::test::build(p);
  if (!package) return nullptr;
  ir::Diagnostics diag;
  auto scene = scene::OpenedScene::open(std::move(package->file), diag);
  EXPECT_TRUE(scene) << eval::test::messages(diag);
  return scene ? std::make_shared<SceneWorkers>(scene) : nullptr;
}

U square(eval::test::Package& p, U parent, std::array<double, 2> at, std::array<double, 2> half, std::array<double, 3> colour) {
  const U n = p.path(parent, eval::test::unit_square());
  p.base(n, P::Translation, constant({at[0], at[1], 0}));
  p.base(n, P::Scale, constant({half[0], half[1], 1}));
  p.base(n, P::FillColor, constant({colour[0], colour[1], colour[2]}));
  p.base(n, P::FillOpacity, constant({1}));
  p.base(n, P::StrokeOpacity, constant({0}));
  return n;
}
// What a frame may hold: a ground to its edges, a turned square, a line round one, and something half clear.
void things(eval::test::Package& p, U parent) {
  square(p, parent, {0, 0}, {kW / 2, kH / 2}, {.1, .2, .35});
  const U turned = square(p, parent, {-3, 1}, {1.5, 1}, {.9, .6, .2});
  p.base(turned, P::Rotation, constant({0, 0, std::sin(.3), std::cos(.3)}));
  const U ring = square(p, parent, {3, -1}, {1.6, 1.6}, {0, 0, 0});
  p.base(ring, P::FillOpacity, constant({0}));
  p.base(ring, P::StrokeOpacity, constant({1}));
  p.base(ring, P::StrokeColor, constant({.4, .95, .5}));
  p.base(ring, P::StrokeWidth, constant({.12}));
  const U clear = square(p, parent, {1, .7}, {2, 1.2}, {.8, .1, .5});
  p.base(clear, P::FillOpacity, constant({.5}));
}
Workers alone() {
  eval::test::Package p;
  p.t().root = p.frames(2);
  things(p, 0);
  return opened(p);
}

struct Inset {
  std::array<double, 2> at{};
  double scale = 1;     // of the view's frame, as it is shown
  bool view = true;     // else the things themselves
  bool covered = false; // something lies on it
  double moves = 0;     // to the right, over the first frame
};
// A scene with a wall that a view is shown on, or the things there themselves.
Workers with_inset(const Inset& in) {
  eval::test::Package p;
  const U span = p.frames(1);
  p.t().root = p.seq({span, p.frames(1)});
  square(p, 0, {0, 0}, {kW, kH}, {.5, .5, .45});
  const U all = p.group(), group = p.group(all);
  if (in.moves != 0) p.tween(group, P::Translation, span, constant({in.at[0], in.at[1], 0}), constant({in.at[0] + in.moves, in.at[1], 0}));
  else p.base(group, P::Translation, constant({in.at[0], in.at[1], 0}));
  p.base(group, P::Scale, constant({in.scale, in.scale, 1}));
  p.base(group, P::StrokeScale, constant({in.scale}));
  if (in.view) square(p, group, {0, 0}, {kW / 2, kH / 2}, {1, 0, 1});
  else things(p, group);
  if (in.covered) {
    const U on = square(p, all, {in.at[0] + .5, in.at[1]}, {.8, .5}, {1, 1, .2});
    p.base(on, P::FillOpacity, constant({.7}));
  }
  return opened(p);
}

Frame described(const Workers& of, std::int64_t frame, const Blur& blur) {
  ir::Diagnostics diag;
  auto out = of->describe(frame, blur, diag);
  EXPECT_TRUE(out) << eval::test::messages(diag);
  return out;
}

// The frame with its wall painted by a view of `seen`, whose frame lies over the unit square; `tiled`: over its upper left quarter,
// and goes on past that, again to the right and mirrored downward.
// `turned`: a quarter round about its middle.
Frame shows(const Frame& frame, const Frame& seen, bool tiled = false, bool turned = false) {
  auto view = std::make_shared<scene::ViewUse>();
  view->frame = seen, view->size = seen->view->frame_size;
  auto use = std::make_shared<scene::PictureUse>();
  use->image = seen->digest, use->view = view;
  use->place = {2. / view->size[0], 0, 0, -2. / view->size[1], -1, 1};
  if (tiled) use->place[0] /= 2, use->place[3] /= 2, use->wrap_u = schema::Spread::Repeat, use->wrap_v = schema::Spread::Reflect;
  if (turned) use->place = scene::composed_affine({0, 1, -1, 0, 0, 0}, use->place);
  auto out = std::make_shared<scene::FrameDescription>(*frame);
  for (auto& step : out->overlay) {
    std::vector<const scene::Draw2*> draws;
    auto made = std::make_shared<std::vector<std::unique_ptr<scene::Draw2>>>();
    for (const scene::Draw2* d : step->draws) {
      if (d->color[0] == 1 && d->color[1] == 0 && d->color[2] == 1) {  // the wall
        made->push_back(std::make_unique<scene::Draw2>(*d));
        made->back()->paint = scene::PaintKind::Picture, made->back()->picture = use, made->back()->color = {0, 0, 0, d->color[3]};
        d = made->back().get();
      }
      draws.push_back(d);
    }
    EXPECT_FALSE(made->empty());
    auto next = scene::make_overlay_step(std::move(draws), {step, made}, step->header);
    if (!step->groups.empty()) next = scene::with_groups(std::move(next), step->groups);
    step = std::move(next);
  }
  scene::seal(*out);
  return out;
}

// By who draws the overlay: the front passes, or the CPU's records.
class Views : public ::testing::TestWithParam<const char*> {
 protected:
  static void SetUpTestSuite() {
    gpu::DeviceOptions o = gpu::testkit::options();
    o.rays = gpu::testkit::executor() == "metal";  // as the daemon has it: there only what draws the lamps' shadows draws mist
    device = gpu::testkit::open(o).release();
  }
  static void TearDownTestSuite() { delete std::exchange(device, nullptr); }
  void SetUp() override {
    if (!device) GTEST_SKIP() << "no device";
  }

  struct Given final : loop::JobSource {
    std::shared_ptr<const FrameMaker> maker;
    std::vector<Frame> frames;
    std::vector<Workers> of;
    Brought brought;
    std::shared_ptr<const loop::Described> describe(U, U pos) override {
      return maker->make("frame " + std::to_string(pos), [&](ir::Diagnostics&, std::span<const ir::Hash>) { return frames[pos]; },
                         {[of = of](const ir::Hash& id) {
                           for (const Workers& w : of)
                             if (const auto bytes = w->scene->evaluator().resource(id)) return *bytes;
                           return std::span<const std::uint8_t>{};
                         }}, brought);
    }
  };

  /// The frames that `of` gives under the blur that they are drawn with. `of`: whose resources they name.
  static void draw(const std::vector<Workers>& of, const Size& size, const std::function<std::vector<Frame>(const Blur&)>& frames, std::vector<Picture>& out) {
    for (const Workers& w : of) ASSERT_TRUE(w);
    Parts parts;
    parts.rays = device->facts().rays.enabled;
    parts.overlay = GetParam(), parts.layers = true;
    parts.outputs = [](graph::Registry& r) { loop::register_output_kinds(r), loop::register_fused_outputs(r), loop::register_finish(r); };
    const auto registry = add_world(*make_registry(device->deviceClass(), parts));
    const auto preset = make_preset("preview", *registry, *device, [&](schema::PresetT& p) {
      p.settings->output_width = size.width, p.settings->output_height = size.height, p.settings->shutter_steps = size.steps, p.settings->shutter_angle = 360;
    });
    ASSERT_EQ(preset->group("engine.overlay2d"), coverage2d::kGroup);
    const std::uint64_t errors = device->errorCount();
    loop::Engine engine(*device, {});
    auto source = std::make_shared<Given>();
    source->maker = std::make_shared<const FrameMaker>(registry, preset, engine.residents(), graph::TodayRoots{{graph::OutputKind::Rgba8}, false, false});
    source->of = of;
    std::vector<Brought> all;
    for (const Workers& w : of) all.push_back(w->brought);
    source->brought = join(all);
    source->frames = frames(source->maker->blur());
    loop::EngineJob job;
    job.registry = registry, job.preset = preset;
    // Only what these frames ask for: the whole registry's take minutes on a new device.
    std::string why;
    job.pipelines = graph::Pipelines::begin(*registry, *device, nullptr, &why, 0, &*preset);
    ASSERT_TRUE(job.pipelines) << why;
    job.renderEpoch = render_epoch({}, *registry, *device);
    job.spec.id = 1;
    job.spec.streams.push_back({U(source->frames.size()), 0});
    job.source = source;
    media::LoopRawSinkOptions raw;
    raw.format = {size.width, size.height, {30, 1}};
    out.clear();
    raw.deliver = [&](U, std::span<const std::uint8_t> bytes) { return out.emplace_back(bytes.begin(), bytes.end()), true; };
    job.sinks.push_back(media::createLoopRawSink(raw, &why));
    ASSERT_TRUE(job.sinks.back()) << why;
    engine.add(std::move(job));
    ASSERT_TRUE(engine.wait(1, 1200s) && engine.settle(60s)) << "the job did not end";
    for (const gpu::Incident& i : device->errors(errors).incidents) ADD_FAILURE() << i.codeName << ": " << i.text;
    ASSERT_EQ(engine.failure(1), loop::Failure::None) << engine.failureText(1);
    if (const char* to = std::getenv("PLD_VIEWS_OUT"))
      for (std::size_t k = 0; k < out.size(); ++k) {
        static int n = 0;
        std::string name = ::testing::UnitTest::GetInstance()->current_test_info()->name();
        std::ranges::replace(name, '/', '-');
        name = std::string(to) + "/" + name + "-" + std::to_string(n++) + ".ppm";
        std::FILE* f = std::fopen(name.c_str(), "wb");
        std::fprintf(f, "P6 %u %u 255\n", size.width, size.height);
        for (std::size_t i = 0; i < out[k].size(); i += 4) std::fwrite(&out[k][i], 1, 3, f);
        std::fclose(f);
      }
  }

  static inline gpu::Device* device = nullptr;
};

std::string apart(const Picture& a, const Picture& b, int within, std::size_t most_past = 0) {
  if (a.size() != b.size()) return "of other sizes";
  int most = 0;
  std::size_t past = 0, at = 0;
  for (std::size_t k = 0; k < a.size(); ++k) {
    const int off = std::abs(int(a[k]) - int(b[k]));
    if (off > most) most = off, at = k / 4;
    past += off > within;
  }
  return past <= most_past ? "" : std::to_string(past) + " channels past " + std::to_string(within) + ", the most " + std::to_string(most) + " at pixel " + std::to_string(at % kWide) + ", " + std::to_string(at / kWide);
}

// Of one that goes past the frame's sides as much is drawn as is read there: two pixels more on each where a place lies between its pixels.
TEST(ViewsPlaced, WhatTheFilterReadsPastTheFrameIsDrawnToo) {
  const Workers inner = alone(), outer = with_inset({{0, 0}, 2.3});
  ASSERT_TRUE(inner && outer);
  const auto drawn = [&](bool turned) {
    MeshSpreads meshes;
    const regions::ResourceFn none = [](const ir::Hash&) { return std::span<const std::uint8_t>{}; };
    const PlacedViews all = place_views(shows(described(outer, 0, {}), described(inner, 0, {}), false, turned), kWide, kHigh, {none, meshes, {}});
    EXPECT_EQ(all.shown.size(), 1u);
    return std::array{all.shown.at(0).width, all.shown.at(0).height};
  };
  EXPECT_EQ(drawn(false), (std::array{kWide, kHigh}));
  const auto [wide, high] = drawn(true);
  EXPECT_TRUE(wide >= kWide + 4 && wide <= kWide + 6) << wide;
  EXPECT_TRUE(high >= kHigh + 4 && high <= kHigh + 6) << high;
}

TEST_P(Views, OneThatFillsTheFrameIsItsScenesOwnPicture) {
  std::vector<Picture> own, shown;
  const Workers inner = alone();
  const Workers outer = with_inset({});
  ASSERT_NO_FATAL_FAILURE(draw({inner}, {}, [&](const Blur& b) { return std::vector{described(inner, 0, b)}; }, own));
  ASSERT_NO_FATAL_FAILURE(draw({outer, inner}, {}, [&](const Blur& b) { return std::vector{shows(described(outer, 0, b), described(inner, 0, b))}; }, shown));
  EXPECT_EQ(apart(own.at(0), shown.at(0), 0), "");
}

TEST_P(Views, PastItsSidesItGoesOnAsItsSpreadSays) {
  std::vector<Picture> own, shown;
  const Workers inner = alone(), outer = with_inset({});
  ASSERT_NO_FATAL_FAILURE(draw({inner}, {kWide / 2, kHigh / 2}, [&](const Blur& b) { return std::vector{described(inner, 0, b)}; }, own));
  ASSERT_NO_FATAL_FAILURE(draw({outer, inner}, {}, [&](const Blur& b) { return std::vector{shows(described(outer, 0, b), described(inner, 0, b), true)}; }, shown));
  Picture tiles;
  for (U y = 0; y < kHigh; ++y)
    for (int k = 0; k < 2; ++k) {
      const auto row = own.at(0).begin() + std::ptrdiff_t((y < kHigh / 2 ? y : kHigh - 1 - y) * (kWide / 2)) * 4;
      tiles.insert(tiles.end(), row, row + kWide / 2 * 4);
    }
  EXPECT_EQ(apart(tiles, shown.at(0), 0), "");
}

TEST_P(Views, WhereverItIsShownItIsWhatWouldStandThere) {
  const Workers inner = alone();
  for (const Inset& in : {Inset{{1, .5}, .5}, {{-1.234, .777}, .3217}, {{2.1, -1.3}, .61, true, true}, {{5, 3}, .8}, {{-1, 2}, 2.3}}) {
    std::vector<Picture> themselves, shown;
    Inset other = in;
    other.view = false;
    const Workers outer = with_inset(in), reference = with_inset(other);
    const std::string where = std::to_string(in.at[0]) + ", " + std::to_string(in.at[1]) + ", " + std::to_string(in.scale);
    ASSERT_NO_FATAL_FAILURE(draw({reference}, {}, [&](const Blur& b) { return std::vector{described(reference, 0, b)}; }, themselves));
    ASSERT_NO_FATAL_FAILURE(draw({outer, inner}, {}, [&](const Blur& b) { return std::vector{shows(described(outer, 0, b), described(inner, 0, b))}; }, shown));
    EXPECT_EQ(apart(themselves.at(0), shown.at(0), 1), "") << where;
  }
}

TEST_P(Views, OneThatMovesInTheShutterIsBlurredAsWhatItShows) {
  const Workers inner = alone();
  std::vector<Picture> themselves, shown;
  const Inset in{{-1, .5}, .45, true, false, 1.7};
  Inset other = in;
  other.view = false;
  const Workers outer = with_inset(in), reference = with_inset(other);
  const Size size{.steps = 8};
  ASSERT_NO_FATAL_FAILURE(draw({reference}, size, [&](const Blur& b) { return std::vector{described(reference, 0, b)}; }, themselves));
  ASSERT_NO_FATAL_FAILURE(draw({outer, inner}, size, [&](const Blur& b) { return std::vector{shows(described(outer, 0, b), described(inner, 0, b))}; }, shown));
  // Read between its pixels at each step but the middle one, so a thin line is a little softer: 21 codes at most at the ring's.
  EXPECT_EQ(apart(themselves.at(0), shown.at(0), 24), "");
  EXPECT_EQ(apart(themselves.at(0), shown.at(0), 3, themselves[0].size() / 100), "");
}

TEST_P(Views, AViewMayShowAView) {
  const Workers inner = alone();
  std::vector<Picture> themselves, shown;
  const Workers middle = with_inset({{1, .5}, .5}), outer = with_inset({{-1, 0}, .7});
  // The same by one step: the things at the place that the two maps give.
  ASSERT_NO_FATAL_FAILURE(draw({outer, inner}, {}, [&](const Blur& b) {
    return std::vector{shows(described(outer, 0, b), shows(described(middle, 0, b), described(inner, 0, b)))};
  }, shown));
  eval::test::Package p;
  p.t().root = p.frames(2);
  square(p, 0, {0, 0}, {kW, kH}, {.5, .5, .45});
  const U a = p.group();
  p.base(a, P::Translation, constant({-1, 0, 0}));
  p.base(a, P::Scale, constant({.7, .7, 1}));
  p.base(a, P::StrokeScale, constant({.7}));
  square(p, a, {0, 0}, {kW / 2, kH / 2}, {.5, .5, .45});
  const U c = p.group(a);
  p.base(c, P::Translation, constant({1, .5, 0}));
  p.base(c, P::Scale, constant({.5, .5, 1}));
  p.base(c, P::StrokeScale, constant({.5}));
  things(p, c);
  const Workers reference = opened(p);
  ASSERT_NO_FATAL_FAILURE(draw({reference}, {}, [&](const Blur& b) { return std::vector{described(reference, 0, b)}; }, themselves));
  EXPECT_EQ(apart(themselves.at(0), shown.at(0), 1), "");
}

// A lit scene in 3D with mist in it and a flat thing over it; or flat things, some of which stand in the world.
Workers deep(bool world) {
  eval::test::Package p;
  p.t().root = p.frames(2);
  const U camera = p.camera();
  p.base(camera, P::Translation, constant({0, 0, 7}));
  if (world) {
    const U group = p.group(), far = p.group(group);
    p.pkg->composition->view_group = group;
    things(p, far);
    auto entry = std::make_unique<schema::WorldLayerT>();
    entry->laid_out_at = std::make_unique<schema::TimeAnchor>(schema::TimeAnchorKind::SceneStart, 0);
    p.pkg->composition->nodes[far]->world.push_back(std::move(entry));
    p.base(far, P::Distance, constant({12}));
    p.base(far, P::WorldChoice, constant({1}));
    square(p, group, {-1, -1}, {1, 1}, {.9, .9, .2});
    return opened(p);
  }
  p.base(camera, P::VerticalFov, constant({1.5}));  // wide, so that the way through the mist is longer at the sides
  const U lamp = p.light();
  p.base(lamp, P::Rotation, constant({std::sin(0.3), 0.1, 0, std::cos(0.3)}));
  const auto u = p.b.param(0), v = p.b.param(1);
  const U hills = p.surface(0, u * 7.0 - 3.5, v * 2.4 - 2.4, eval::sin(u * 9.0) * eval::sin(v * 5.0) * 0.5, 60);
  p.base(hills, P::BaseColor, constant({.8, .5, .3}));
  const U mist = p.density(schema::DensityKind::Haze, true);
  p.base(mist, P::Strength, constant({.12}));
  p.base(mist, P::LightColor, constant({.3, .5, .9}));
  square(p, 0, {1, 1.5}, {1.5, .4}, {.2, .9, .4});
  return opened(p);
}

// Whole, a view of such a scene is its own picture; moved so that a part is off the frame, that part of its picture.
TEST_P(Views, AViewWithDepthIsItsPictureAlsoWhereAPartOfItIsShown) {
  const double pixel = kW / kWide;
  const Workers outer = with_inset({});
  const Workers aside = with_inset({{60 * pixel, -20 * pixel}, 1});
  for (const bool world : {false, true}) {
    const Workers inner = deep(world);
    const Frame seen = described(inner, 0, {});
    ASSERT_TRUE(world ? !seen->world.empty() : seen->scene3 && !seen->scene3->densities.empty());
    std::vector<Picture> own, whole, part;
    ASSERT_NO_FATAL_FAILURE(draw({inner}, {}, [&](const Blur& b) { return std::vector{described(inner, 0, b)}; }, own));
    ASSERT_NO_FATAL_FAILURE(draw({outer, inner}, {}, [&](const Blur& b) { return std::vector{shows(described(outer, 0, b), described(inner, 0, b))}; }, whole));
    ASSERT_NO_FATAL_FAILURE(draw({aside, inner}, {}, [&](const Blur& b) { return std::vector{shows(described(aside, 0, b), described(inner, 0, b))}; }, part));
    EXPECT_EQ(apart(own.at(0), whole.at(0), 1), "") << world;
    int most = 0;
    std::size_t past = 0;
    for (U y = 20; y < kHigh; ++y)
      for (U x = 60; x < kWide; ++x)
        for (U c = 0; c < 3; ++c) {
          const int off = std::abs(int(part[0][4 * (y * kWide + x) + c]) - int(own[0][4 * ((y - 20) * kWide + x - 60) + c]));
          most = std::max(most, off), past += off > 2;
        }
    EXPECT_LE(past, 40u) << most << ", " << world;
    EXPECT_GT(*std::ranges::max_element(own[0]) - int(own[0][0]), 60);
  }
}

// One that is larger than the frame and slides over it is of one size all the while, and shows another part of the same: what
// was kept of its still drawings is of where they were.
TEST_P(Views, ALargeOneThatSlidesShowsAnotherPart) {
  const Workers inner = deep(false), outer = with_inset({{0, 0}, 1.5, true, false, 1.3});
  const auto at = [&](std::vector<std::int64_t> frames) {
    return [&, frames](const Blur& b) {
      std::vector<Frame> out;
      for (const std::int64_t f : frames) out.push_back(shows(described(outer, f, b), described(inner, 0, b)));
      return out;
    };
  };
  std::vector<Picture> after, alone;
  ASSERT_NO_FATAL_FAILURE(draw({outer, inner}, {}, at({0, 0, 0, 0, 1}), after));
  ASSERT_NO_FATAL_FAILURE(draw({outer, inner}, {}, at({1}), alone));
  EXPECT_EQ(apart(after.at(4), alone.at(0), 0), "");
  EXPECT_NE(apart(after.at(0), after.at(4), 0), "");
}

// One held in the frame lies over the scene's finish, which does nothing to it.
TEST_P(Views, OneThatLiesOverTheFinishIsShown) {
  eval::test::Package p;
  p.t().root = p.frames(2);
  const U group = p.group();
  p.pkg->composition->view_group = group;
  const U wall = square(p, group, {0, 0}, {kW, kH}, {.8, .3, .1});
  schema::ViewT v;
  v.sees = std::make_unique<schema::ThingsT>();
  v.sees->only = {wall};
  const U inset = square(p, 0, {2, 1}, {2, 1.125}, {0, 0, 0});
  p.paint_with(inset, true, p.video_paint(p.view(std::move(v))), schema::PaintUnit::Box);
  p.base(p.picture_finish({inset}), P::Saturation, constant({0}));
  const Workers of = opened(p);
  std::vector<Picture> out;
  ASSERT_NO_FATAL_FAILURE(draw({of}, {}, [&](const Blur& b) { return std::vector{described(of, 0, b)}; }, out));
  const auto pixel = [&](U x, U y) { return std::array<int, 3>{out[0][4 * (y * kWide + x)], out[0][4 * (y * kWide + x) + 1], out[0][4 * (y * kWide + x) + 2]}; };
  const auto [r, g, b] = pixel(kWide / 2 + 45, kHigh / 2 - 22);
  EXPECT_LE(std::abs(r - 204) + std::abs(g - 77) + std::abs(b - 26), 3) << r << " " << g << " " << b;
  const auto grey = pixel(20, 20);
  EXPECT_LE(std::abs(grey[0] - grey[2]), 1) << grey[0] << " " << grey[2];
}

// A scene that shows itself through a frame of its own in an inset (package.fbs View): the inset holds what the camera's group
// holds, seen through that frame, over the background, without the caption and without itself.
// A film's shot, or a memory: another scene's package in this one's, with its finish and its ground.
TEST_P(Views, AnotherScenesPackageIsShownAsItsOwnFilmShowsIt) {
  const auto other = [] {
    eval::test::Package p;
    p.t().root = p.frames(2);
    p.pkg->composition->background = std::make_unique<schema::Vec3>(.3, .05, .1);
    things(p, 0);
    const U finish = p.picture_finish();
    p.base(finish, P::Contrast, constant({1.4}));
    p.base(finish, P::Saturation, constant({.3}));
    return opened(p);
  };
  const Workers own = other();
  const auto bytes = own->scene->container().file;
  const auto around = [&](double scale) {
    eval::test::Package p;
    p.t().root = p.frames(2);
    schema::ViewT v;
    v.shot = std::make_unique<schema::ResourceRef>(p.ref({bytes.begin(), bytes.end()}));
    v.size = std::make_unique<schema::Vec2>(kW, kH);
    const U view = p.view(std::move(v));
    p.base(view, P::SampleTime, constant({0}));
    const U wall = square(p, 0, {0, 0}, {scale * kW / 2, scale * kH / 2}, {1, 1, 1});
    p.paint_with(wall, true, p.video_paint(view), schema::PaintUnit::Box);
    return opened(p);
  };
  std::vector<Picture> itself, shown, half, small;
  ASSERT_NO_FATAL_FAILURE(draw({own}, {}, [&](const Blur& b) { return std::vector{described(own, 0, b)}; }, itself));
  const Workers full = around(1), part = around(.5);
  ASSERT_NO_FATAL_FAILURE(draw({full}, {}, [&](const Blur& b) { return std::vector{described(full, 0, b)}; }, shown));
  EXPECT_EQ(apart(itself.at(0), shown.at(0), 1), "");  // it is rounded once more on its way
  ASSERT_NO_FATAL_FAILURE(draw({own}, {kWide / 2, kHigh / 2}, [&](const Blur& b) { return std::vector{described(own, 0, b)}; }, half));
  ASSERT_NO_FATAL_FAILURE(draw({part}, {}, [&](const Blur& b) { return std::vector{described(part, 0, b)}; }, small));
  Picture middle;
  for (U y = kHigh / 4; y < 3 * kHigh / 4; ++y) {
    const auto row = small.at(0).begin() + std::ptrdiff_t(y * kWide + kWide / 4) * 4;
    middle.insert(middle.end(), row, row + kWide / 2 * 4);
  }
  EXPECT_EQ(apart(half.at(0), middle, 1), "");
}

// The frame's drawing as a layer in the world, which `seen` takes to the frame, one map or three over the shutter.
Frame standing(const Frame& flat, std::vector<scene::Affine2d> seen, float blur) {
  auto out = std::make_shared<scene::FrameDescription>(*flat);
  scene::SeenLayer l;
  l.content = scene::own_overlay_step([&] {
    std::vector<scene::Draw2> draws;
    for (const scene::Draw2* d : flat->overlay.at(0)->draws) {
      EXPECT_EQ(d->place, scene::Place::Direct);
      draws.push_back(*d);
    }
    return draws;
  }(), flat->overlay[0]->groups);
  for (const auto& m : seen) l.seen.push_back({m, std::sqrt(std::fabs(m[0] * m[3] - m[1] * m[2]))});
  l.z = 20, l.blur = blur;
  out->world = {scene::make_seen_layer(std::move(l))};
  out->overlay = {scene::own_overlay_step({})};
  scene::seal(*out);
  return out;
}

// In a layer that stands in the world it is what would stand there: far off and turned, as the camera moves on in the shutter, and
// through the lens.
TEST_P(Views, InALayerInTheWorldItIsWhatWouldStandThere) {
  const Workers inner = alone(), outer = with_inset({{1, .5}, .6}), reference = with_inset({{1, .5}, .6, false});
  using Maps = std::vector<scene::Affine2d>;
  const Maps still{{1, 0, 0, 1, 0, 0}}, far{{.7, .1, -.1, .7, .3, -.2}}, near{{2.4, 0, 0, 2.4, -2, -1}}, on{{1, 0, 0, 1, -.3, 0}, {1.03, 0, 0, 1.03, 0, 0}, {1.06, 0, 0, 1.06, .3, 0}};
  for (const auto& [seen, blur, within] : {std::tuple<Maps, float, int>{still, 0.f, 1}, {far, 0.f, 24}, {near, 0.f, 1}, {on, 0.f, 24}, {still, .4f, 3}, {on, .4f, 3}}) {
    std::vector<Picture> themselves, shown;
    ASSERT_NO_FATAL_FAILURE(draw({reference}, {}, [&](const Blur& b) { return std::vector{standing(described(reference, 0, b), seen, blur)}; }, themselves));
    ASSERT_NO_FATAL_FAILURE(draw({outer, inner}, {}, [&](const Blur& b) { return std::vector{standing(shows(described(outer, 0, b), described(inner, 0, b)), seen, blur)}; }, shown));
    const std::string where = std::to_string(seen[0][0]) + ", " + std::to_string(seen.size()) + ", " + std::to_string(blur);
    // Where it is read between its pixels a thin line's corners are a little softer.
    EXPECT_EQ(apart(themselves.at(0), shown.at(0), within, within > 3 ? themselves[0].size() / 1000 : 0), "") << where;
    EXPECT_EQ(apart(themselves.at(0), shown.at(0), 3, themselves[0].size() / 50), "") << where;
  }
}

// On a surface whose colours are the screen's own, seen straight on: across the whole frame its scene's own picture, and smaller what that is as
// a picture of the size.
TEST_P(Views, OnASurfaceItIsItsPicture) {
  const Workers own = alone();
  const auto bytes = own->scene->container().file;
  const auto wall = [&](double scale) {
    eval::test::Package p;
    p.t().root = p.frames(2);
    p.pkg->composition->background = std::make_unique<schema::Vec3>(0, 0, 0);
    const U camera = p.camera();
    constexpr double kAway = 7, kFov = .8;
    p.base(camera, P::Translation, constant({0, 0, kAway}));
    p.base(camera, P::VerticalFov, constant({kFov}));
    schema::ViewT v;
    v.shot = std::make_unique<schema::ResourceRef>(p.ref({bytes.begin(), bytes.end()}));
    v.size = std::make_unique<schema::Vec2>(kW, kH);
    const U view = p.view(std::move(v));
    p.base(view, P::SampleTime, constant({0}));
    const double y = scale * kAway * std::tan(kFov / 2), x = y * kW / kH;
    flatbuffers::FlatBufferBuilder fb;
    const std::vector<double> places{-x, -y, 0, x, -y, 0, x, y, 0, -x, y, 0}, normals{0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1}, uvs{0, 0, 1, 0, 1, 1, 0, 1};
    const std::vector<std::uint32_t> at{0, 1, 2, 0, 2, 3};
    fb.Finish(schema::CreateMeshDataDirect(fb, &places, &normals, &uvs, &at));
    schema::MeshResourceT m;
    m.data = std::make_unique<schema::ResourceRef>(p.ref({fb.GetBufferPointer(), fb.GetBufferPointer() + fb.GetSize()}));
    const U n = p.mesh(0);
    schema::SurfaceT& surface = *p.pkg->composition->nodes[n]->kind.AsSurface();
    surface.source.Set(std::move(m));
    p.pkg->composition->nodes[n]->domain = schema::RadiometricDomain::DisplayReferred;
    p.base(n, P::BaseColor, constant({1, 1, 1}));
    auto map = std::make_unique<schema::SurfaceMapT>();
    map->kind = schema::SurfaceMapKind::Color;
    map->paint = std::make_unique<schema::PaintUseT>();
    map->paint->node = p.video_paint(view);
    surface.maps.push_back(std::move(map));
    return opened(p);
  };
  const Workers full = wall(1), part = wall(.5);
  ASSERT_TRUE(full && part);  // whose resources aren't the other scene's
  std::vector<Picture> itself, shown, half, small;
  ASSERT_NO_FATAL_FAILURE(draw({own}, {}, [&](const Blur& b) { return std::vector{described(own, 0, b)}; }, itself));
  ASSERT_NO_FATAL_FAILURE(draw({full, own}, {}, [&](const Blur& b) { return std::vector{described(full, 0, b)}; }, shown));
  EXPECT_EQ(apart(itself.at(0), shown.at(0), 3), "");
  ASSERT_NO_FATAL_FAILURE(draw({own}, {kWide / 2, kHigh / 2}, [&](const Blur& b) { return std::vector{described(own, 0, b)}; }, half));
  ASSERT_NO_FATAL_FAILURE(draw({part, own}, {}, [&](const Blur& b) { return std::vector{described(part, 0, b)}; }, small));
  Picture middle;
  for (U y = kHigh / 4; y < 3 * kHigh / 4; ++y) {
    const auto row = small.at(0).begin() + std::ptrdiff_t(y * kWide + kWide / 4) * 4;
    middle.insert(middle.end(), row, row + kWide / 2 * 4);
  }
  EXPECT_EQ(apart(half.at(0), middle, 3), "");
}

TEST_P(Views, APackagesInsetShowsItsSceneThroughAFrameOfItsOwn) {
  constexpr std::array<double, 2> kAt{4, -2}, kHalf{2.4, 1.35};
  const auto scene = [&](bool view) {
    eval::test::Package p;
    const U span = p.frames(4);
    p.t().root = p.seq({span, p.frames(1)});
    p.pkg->composition->background = std::make_unique<schema::Vec3>(.05, .1, .15);
    const U group = p.group();
    p.pkg->composition->view_group = group;
    p.tween(group, P::Translation, span, constant({0, 0, 0}), constant({1.2, .4, 0}));
    square(p, group, {-3, 1}, {1.5, 1}, {.9, .6, .2});
    const U ring = square(p, group, {2, .5}, {1, 1}, {0, 0, 0});
    p.base(ring, P::FillOpacity, constant({0}));
    p.base(ring, P::StrokeOpacity, constant({1}));
    p.base(ring, P::StrokeColor, constant({.4, .95, .5}));
    p.base(ring, P::StrokeWidth, constant({.12}));
    square(p, 0, {0, 3.4}, {4, .3}, {1, 1, 1});  // a caption
    // The frame's own: twice as large, about a place of the scene's.
    const auto frame = [&](U g) {
      p.base(g, P::Translation, constant({3, -.8, 0}));
      p.base(g, P::Scale, constant({2, 2, 1}));
      p.base(g, P::StrokeScale, constant({2}));
    };
    if (view) {
      const U own = p.group();
      frame(own);
      schema::ViewT v;
      v.frame = own;
      v.size = std::make_unique<schema::Vec2>(8, 4.5);
      const U inset = square(p, 0, kAt, kHalf, {0, 0, 0});
      p.paint_with(inset, true, p.video_paint(p.view(std::move(v))), schema::PaintUnit::Box);
    } else {
      const U cut = p.group();
      const U edge = square(p, cut, kAt, kHalf, {0, 0, 0});
      p.pkg->composition->nodes[edge]->part = schema::Part::Clip;
      square(p, cut, kAt, kHalf, {.05, .1, .15});
      const U shown = p.group(cut);
      p.base(shown, P::Translation, constant({kAt[0], kAt[1], 0}));
      p.base(shown, P::Scale, constant({kHalf[0] / 4, kHalf[0] / 4, 1}));
      p.base(shown, P::StrokeScale, constant({kHalf[0] / 4}));
      const U in = p.group(shown);
      frame(in);
      square(p, in, {-3, 1}, {1.5, 1}, {.9, .6, .2});
      const U other = square(p, in, {2, .5}, {1, 1}, {0, 0, 0});
      p.base(other, P::FillOpacity, constant({0}));
      p.base(other, P::StrokeOpacity, constant({1}));
      p.base(other, P::StrokeColor, constant({.4, .95, .5}));
      p.base(other, P::StrokeWidth, constant({.12}));
    }
    return opened(p);
  };
  const Workers with = scene(true), laid = scene(false);
  ASSERT_TRUE(with && laid);
  for (const U steps : {1u, 8u}) {
    std::vector<Picture> themselves, shown;
    const Size size{.steps = steps};
    ASSERT_NO_FATAL_FAILURE(draw({laid}, size, [&](const Blur& b) { return std::vector{described(laid, 0, b), described(laid, 3, b), described(laid, 4, b)}; }, themselves));
    ASSERT_NO_FATAL_FAILURE(draw({with}, size, [&](const Blur& b) { return std::vector{described(with, 0, b), described(with, 3, b), described(with, 4, b)}; }, shown));
    for (std::size_t k = 0; k < 3; ++k) EXPECT_EQ(apart(themselves.at(k), shown.at(k), 1), "") << steps << " steps, picture " << k;
  }
}

// The same solids from another place, in a corner of the picture: what a scene with that camera alone draws at that size, under a
// lamp and then with light from all round and something that both are kept from, whose nodes have data of their own.
TEST_P(Views, APackagesInsetShowsItsSolidsThroughAnotherCamera) {
  const auto scene = [&](int which, bool all_round) {  // 0: from the front, with the view; 1: from the side alone
    eval::test::Package p;
    const U span = p.frames(2);
    p.t().root = span;
    const auto from = [&](U camera, double turn) {
      p.base(camera, P::Translation, constant({7 * std::sin(turn), 0, 7 * std::cos(turn)}));
      p.base(camera, P::Rotation, constant({0, std::sin(turn / 2), 0, std::cos(turn / 2)}));
    };
    const U first = p.camera();
    from(first, which == 0 ? 0 : .6);
    const U lamp = p.light();
    p.base(lamp, P::Rotation, constant({std::sin(0.3), 0.1, 0, std::cos(0.3)}));
    const auto u = p.b.param(0), v = p.b.param(1);
    const U hills = p.surface(0, u * 7.0 - 3.5, v * 2.4 - 1.2, eval::sin(u * 9.0) * eval::sin(v * 5.0) * 0.5, 60);
    p.base(hills, P::BaseColor, constant({.8, .5, .3}));
    if (all_round) {
      p.light(0, schema::LightKind::Sky);
      p.base(p.surface(0, u * 1.2 - 1.6, v * 1.2 - .4, 0. * u + 1.2, 8), P::BaseColor, constant({.3, .6, .8}));
    }
    if (which == 0) {
      square(p, 0, {0, 3.4}, {4, .3}, {1, 1, 1});  // a caption of the first camera's
      const U second = p.camera();
      from(second, .6);
      schema::ViewT seen;
      seen.camera = second;
      const U inset = square(p, 0, {kW / 4, -kH / 4}, {kW / 4, kH / 4}, {0, 0, 0});
      p.paint_with(inset, true, p.video_paint(p.view(std::move(seen))), schema::PaintUnit::Box);
    }
    return opened(p);
  };
  for (const bool all_round : {false, true}) {
    const Workers with = scene(0, all_round), side = scene(1, all_round);
    ASSERT_TRUE(with && side);
    std::vector<Picture> own, shown, alone;
    ASSERT_NO_FATAL_FAILURE(draw({side}, {kWide / 2, kHigh / 2}, [&](const Blur& b) { return std::vector{described(side, 0, b)}; }, own));
    ASSERT_NO_FATAL_FAILURE(draw({with}, {}, [&](const Blur& b) { return std::vector{described(with, 0, b)}; }, shown));
    // And what the view shows as a frame by itself.
    ASSERT_NO_FATAL_FAILURE(draw({with}, {kWide / 2, kHigh / 2}, [&](const Blur& b) {
      const Frame whole = described(with, 0, b);
      for (const scene::Draw2* d : whole->overlay[0]->draws)
        if (d->picture && d->picture->view) return std::vector<Frame>{d->picture->view->frame};
      return std::vector<Frame>{whole};
    }, alone));
    const auto most = [&](const Picture& other) {
      int out = 0;
      for (U y = 0; y < kHigh / 2; ++y)
        for (U x = 0; x < kWide / 2; ++x)
          for (U c = 0; c < 3; ++c) out = std::max(out, std::abs(int(shown[0][4 * ((y + kHigh / 2) * kWide + x + kWide / 2) + c]) - int(other[4 * (y * kWide / 2 + x) + c])));
      return out;
    };
    EXPECT_LE(most(alone[0]), 1) << all_round;
    // The light that surfaces send on is measured where a scene's own camera looks (eval/src/sent_light.cpp), and through no view's. So where
    // there is some, the scene that has the other camera for its own has it measured at other places.
    EXPECT_LE(most(own[0]), all_round ? 5 : 1) << all_round;
    EXPECT_GT(*std::ranges::max_element(own[0]) - int(own[0][0]), 60);
  }
}

// How much of a view is drawn follows from where it stands on the screen; what its camera sees where does not, and a maker of
// rows that asks is told by the whole one's (rows::drawing_of).
TEST(PlacedViews, EveryPartOfAViewKeepsTheWholeOne) {
  const Workers inner = alone();
  const Frame seen = described(inner, 0, {});
  MeshSpreads meshes;
  const regions::ResourceFn none = [](const ir::Hash&) { return std::span<const std::uint8_t>{}; };
  std::size_t parts = 0;
  for (const double x : {0., 1.013, 6., 9.}) {  // on whole pixels, between them, half off the screen, nearly gone
    const Frame frame = shows(described(with_inset({{x, x / 3}, .5}), 0, {}), seen);
    const PlacedViews placed = place_views(frame, 640, 360, {none, meshes, {}});
    ASSERT_EQ(placed.shown.size(), 1u) << x;
    const auto& drawn = placed.shown[0].seen->view;
    if (drawn->hash == seen->view->hash) continue;
    ++parts;
    ASSERT_TRUE(drawn->whole) << x;
    EXPECT_EQ(drawn->whole->hash, seen->view->hash) << x;
    const auto again = part_of(*placed.shown[0].seen, {drawn->middle[0], drawn->middle[1]}, {drawn->frame_size[0] / 2, drawn->frame_size[1] / 2});
    EXPECT_EQ(again->view->whole->hash, seen->view->hash) << "a part of a part";
  }
  EXPECT_GE(parts, 3u);
}

INSTANTIATE_TEST_SUITE_P(Overlay, Views, ::testing::Values("coverage2d.front", "coverage2d.records"),
                         [](const auto& p) { return std::string(p.param).substr(11); });

}  // namespace
}  // namespace palladion::render::source::test
