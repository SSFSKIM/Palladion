// The delegate on every backend this host has, under its validation (FD2: zero backend errors).
// Same-host identity rows of FD15 for the path a built package takes: a second process-local
// delegate over a fresh PackageFrames (replay), frames rendered in a shuffled order, derived
// synchronisation against oracle mode, 1, 2 and 3 frames in flight, and the reuse of a run of
// equal frame keys, each against every frame rendered.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <map>
#include <random>

#include "gpu_devices.h"
#include "palladion/render/delegate/delegate.h"
#include "skeleton_package.h"

namespace dl = palladion::render::delegate;
namespace rhi = palladion::rhi;
namespace ir = palladion::ir;
namespace fr = palladion::render::frame;

namespace {

using namespace palladion::render::delegate::test;

using Frames = std::map<std::int64_t, std::vector<std::uint8_t>>;

struct Rendered {
  Frames frames;
  dl::RenderStats stats;
};

Rendered render(rhi::Device& dev, const std::vector<std::uint8_t>& package, std::vector<std::int64_t> order,
           std::uint32_t slots, bool reuse, bool entity = true) {
  ir::Diagnostics d;
  auto pkg = dl::PackageFrames::open(std::vector<std::uint8_t>(package), d);
  EXPECT_NE(pkg, nullptr);
  std::string error;
  auto preset = dl::resolve_builtin("preview", dev.caps(), 160, 90, &error);
  EXPECT_TRUE(preset) << error;
  fr::FrameOptions o;
  o.slots = slots;
  o.worker_threads = 2;
  dl::RenderDelegate delegate(dev, std::move(*preset), o);
  if (order.empty())
    for (std::int64_t f = 0; f < pkg->frame_count(); ++f) order.push_back(f);
  Rendered run;
  run.stats = dl::render_frames(delegate, *pkg, order, [&](const dl::FrameResult& r) {
    run.frames[r.frame] = r.pixels().rgba8;
  }, entity, reuse);
  return run;
}

TEST(DelegateGpu, SameHostIdentity) {
  const std::vector<std::uint8_t> package = dl::test::skeleton_package();
  for (rhi::Backend b : backends()) {
    SCOPED_TRACE(rhi::backendName(b));
    auto dev = device(b);
    if (!dev) {
      if (required(b)) ADD_FAILURE() << "no " << rhi::backendName(b) << " device";
      continue;
    }
    const Rendered first = render(*dev, package, {}, 0, true);
    ASSERT_EQ(first.frames.size(), 16u);
    // The hold (frames 6-11, and 12, where the fade starts from the held opacity) is rendered
    // once; the slide and the rest of the fade change every frame.
    EXPECT_EQ(first.stats.rendered, 6u + 1u + 3u);
    EXPECT_EQ(first.stats.reused, 6u);
    // Something is drawn, and it moves.
    EXPECT_NE(first.frames.at(0), first.frames.at(5));
    EXPECT_EQ(first.frames.at(6), first.frames.at(11));

    EXPECT_EQ(render(*dev, package, {}, 0, false).frames, first.frames) << "reuse changed a pixel";
    EXPECT_EQ(render(*dev, package, {}, 0, true).frames, first.frames) << "replay differs";
    std::vector<std::int64_t> shuffled;
    for (std::int64_t f = 0; f < 16; ++f) shuffled.push_back(f);
    std::shuffle(shuffled.begin(), shuffled.end(), std::mt19937(7));
    EXPECT_EQ(render(*dev, package, shuffled, 0, false).frames, first.frames) << "frame order";
    for (std::uint32_t slots : {1u, 2u, 3u})
      EXPECT_EQ(render(*dev, package, {}, slots, false).frames, first.frames) << slots << " frames in flight";
    auto oracle = device(b, rhi::SyncMode::Oracle);
    ASSERT_NE(oracle, nullptr);
    EXPECT_EQ(render(*oracle, package, {}, 1, false).frames, first.frames) << "derived against oracle mode";
    // The daemon's normal path renders without the entity buffer, on both backends.
    EXPECT_EQ(render(*dev, package, {}, 0, true, false).frames, first.frames) << "without the entity buffer";
    EXPECT_EQ(dev->errorCount(), 0u);
    EXPECT_EQ(oracle->errorCount(), 0u);
  }
}

// Two equal squares at one place: the first shows for two frames, then the second for two. The
// frames' colours, and so their frame keys, are equal; their entity buffers are not.
std::vector<std::uint8_t> swapped_package() {
  namespace S = palladion::schema;
  namespace et = palladion::eval::test;
  et::Package p;
  std::uint32_t sq[2];
  for (std::uint32_t& n : sq) {
    n = p.path(0, et::unit_square());
    p.base(n, S::PropertyId::FillColor, et::constant({0.2, 0.6, 1.0}));
    p.base(n, S::PropertyId::FillOpacity, et::constant({1.0}));
  }
  p.base(sq[1], S::PropertyId::Visible, et::constant({0}));
  const std::uint32_t first = p.frames(2, "first"), second = p.frames(2, "second");
  p.t().root = p.seq({first, second});
  p.tween(sq[0], S::PropertyId::Visible, second, et::constant({0}), et::constant({0}));
  p.tween(sq[1], S::PropertyId::Visible, second, et::constant({1}), et::constant({1}));
  ir::Diagnostics d;
  std::optional<ir::BuiltPackage> built = ir::build_package(p.wire(), d);
  if (!built) throw std::runtime_error("the swapped package does not build: " + et::messages(d));
  return std::move(built->file);
}

TEST(DelegateGpu, EntityOutputIsNotReusedAcrossEntities) {
  ir::Diagnostics d;
  auto pkg = dl::PackageFrames::open(swapped_package(), d);
  ASSERT_NE(pkg, nullptr) << d.items().size();
  ASSERT_EQ(pkg->frame_count(), 4);
  for (rhi::Backend b : backends()) {
    SCOPED_TRACE(rhi::backendName(b));
    auto dev = device(b);
    if (!dev) {
      if (required(b)) ADD_FAILURE() << "no " << rhi::backendName(b) << " device";
      continue;
    }
    std::string error;
    auto preset = dl::resolve_builtin("preview", dev->caps(), 160, 90, &error);
    ASSERT_TRUE(preset) << error;
    dl::RenderDelegate delegate(*dev, std::move(*preset));
    auto run = [&](bool reuse) {
      std::map<std::int64_t, std::pair<ir::Hash, std::vector<std::uint32_t>>> out;
      const std::int64_t frames[] = {0, 1, 2, 3};
      const dl::RenderStats s = dl::render_frames(delegate, *pkg, frames, [&](const dl::FrameResult& r) {
        out[r.frame] = {r.frame_key, r.pixels().entity};
      }, true, reuse);
      return std::make_pair(out, s);
    };
    const auto [every, all_rendered] = run(false);
    ASSERT_EQ(every.at(1).first, every.at(2).first) << "the two squares' frames differ in colour";
    ASSERT_NE(every.at(1).second, every.at(2).second) << "the two squares share an entity";
    const auto [reused, stats] = run(true);
    EXPECT_EQ(stats.reused, 2u);  // frames 1 and 3, not 2
    for (std::int64_t f = 0; f < 4; ++f) EXPECT_EQ(reused.at(f).second, every.at(f).second) << "frame " << f;
    EXPECT_EQ(dev->errorCount(), 0u);
  }
}

// A delivery that throws leaves no frame in flight: the same delegate renders the next job.
TEST(DelegateGpu, AFailedJobLeavesTheDelegateUsable) {
  const std::vector<std::uint8_t> package = dl::test::skeleton_package();
  ir::Diagnostics d;
  auto pkg = dl::PackageFrames::open(std::vector<std::uint8_t>(package), d);
  ASSERT_NE(pkg, nullptr);
  for (rhi::Backend b : backends()) {
    SCOPED_TRACE(rhi::backendName(b));
    auto dev = device(b);
    if (!dev) {
      if (required(b)) ADD_FAILURE() << "no " << rhi::backendName(b) << " device";
      continue;
    }
    std::string error;
    auto preset = dl::resolve_builtin("preview", dev->caps(), 160, 90, &error);
    ASSERT_TRUE(preset) << error;
    fr::FrameOptions o;
    o.slots = 3;
    dl::RenderDelegate delegate(*dev, std::move(*preset), o);
    std::vector<std::int64_t> frames;
    for (std::int64_t f = 0; f < pkg->frame_count(); ++f) frames.push_back(f);
    EXPECT_THROW(dl::render_frames(delegate, *pkg, frames, [](const dl::FrameResult&) {
      throw std::runtime_error("the sink failed");
    }, true, false), std::runtime_error);
    std::size_t delivered = 0;
    EXPECT_NO_THROW(dl::render_frames(delegate, *pkg, frames, [&](const dl::FrameResult&) { ++delivered; }, true, false));
    EXPECT_EQ(delivered, frames.size());
    EXPECT_EQ(dev->errorCount(), 0u);
  }
}

// #360: an output of another aspect than the package's frame is refused, by name, before any
// frame is rendered or delivered; the same delegate then renders a package of its aspect.
TEST(DelegateGpu, AnOutputOfAnotherAspectThanTheFrameIsRefused) {
  ir::Diagnostics d;
  auto wide = dl::PackageFrames::open(dl::test::skeleton_package(), d);  // 16:9
  auto four_three = dl::PackageFrames::open(dl::test::skeleton_package(0, std::array<double, 2>{32.0 / 3, 8}), d);
  ASSERT_NE(wide, nullptr);
  ASSERT_NE(four_three, nullptr);
  bool ran = false;
  for (rhi::Backend b : backends()) {
    SCOPED_TRACE(rhi::backendName(b));
    auto dev = device(b);
    if (!dev) {
      if (required(b)) ADD_FAILURE() << "no " << rhi::backendName(b) << " device";
      continue;
    }
    ran = true;
    std::string error;
    auto preset = dl::resolve_builtin("preview", dev->caps(), 160, 120, &error);
    ASSERT_TRUE(preset) << error;
    dl::RenderDelegate delegate(*dev, std::move(*preset));
    const std::vector<std::int64_t> frames = {0, 1};
    std::size_t delivered = 0;
    try {
      dl::render_frames(delegate, *wide, frames, [&](const dl::FrameResult&) { ++delivered; });
      ADD_FAILURE() << "a 160x120 output of a 16:9 frame rendered";
    } catch (const std::runtime_error& e) {
      EXPECT_NE(std::string(e.what()).find("aspect"), std::string::npos) << e.what();
    }
    EXPECT_EQ(delivered, 0u);
    // The refusal leaves the delegate as it was.
    dl::render_frames(delegate, *four_three, frames, [&](const dl::FrameResult& r) {
      ++delivered;
      EXPECT_EQ(r.pixels().width, 160u);
      EXPECT_EQ(r.pixels().height, 120u);
    });
    EXPECT_EQ(delivered, frames.size());
    EXPECT_EQ(dev->errorCount(), 0u);
  }
  if (!ran) GTEST_SKIP() << "no device ran the refusal";
}

}  // namespace
