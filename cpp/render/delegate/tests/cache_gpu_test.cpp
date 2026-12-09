// G6 through the delegate, on every backend this host has, under its validation: the frame
// cache by render key (frame_cache.h) as render_frames uses it.
//  - a frame served from the cache is bit-identical to the same frame rendered with no cache;
//  - a hold is rendered once, and a cold render writes one entry per frame it renders;
//  - the same beats shifted by whole frames render nothing from a warm cache;
//  - a hit reports the render key of the request's arithmetic, and an entry filed under another
//    key's name is not served for it;
//  - a frame key seen earlier in the call, not adjacent, is not rendered again (repeat);
//  - a call whose GPU reported an error publishes nothing;
//  - a frame with entity ids neither reads nor writes the cache.
#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <map>
#include <string>

#include "gpu_devices.h"
#include "palladion/render/delegate/delegate.h"
#include "skeleton_package.h"

namespace dl = palladion::render::delegate;
namespace rhi = palladion::rhi;
namespace ir = palladion::ir;
namespace fs = std::filesystem;

namespace {

using namespace palladion::render::delegate::test;

struct Pass {
  std::map<std::int64_t, std::vector<std::uint8_t>> pixels;
  std::map<std::int64_t, ir::Hash> render_keys;
  std::map<std::int64_t, dl::FrameSource> sources;
  std::vector<std::pair<std::int64_t, std::int64_t>> delivered;  // (frame, repeats) in delivery order
  dl::RenderStats stats;
};

class CacheGpu : public ::testing::Test {
 protected:
  void SetUp() override {
    root = fs::temp_directory_path() / ("pld-cache-gpu-" + std::to_string(::getpid()) + "-" +
                                        ::testing::UnitTest::GetInstance()->current_test_info()->name());
    fs::remove_all(root);
  }
  void TearDown() override { fs::remove_all(root); }

  // Every frame of `package` (or `order`), in a delegate of its own, through `cache` (null: none).
  Pass render(rhi::Device& dev, const std::vector<std::uint8_t>& package, const dl::FrameCache* cache,
             std::vector<std::int64_t> order = {}, dl::RenderOptions o = {}) {
    ir::Diagnostics d;
    auto pkg = dl::PackageFrames::open(std::vector<std::uint8_t>(package), d);
    EXPECT_NE(pkg, nullptr);
    std::string error;
    auto preset = dl::resolve_builtin("preview", dev.caps(), 160, 90, &error);
    EXPECT_TRUE(preset) << error;
    dl::RenderDelegate delegate(dev, std::move(*preset));
    if (order.empty())
      for (std::int64_t f = 0; f < pkg->frame_count(); ++f) order.push_back(f);
    o.epoch = epoch;
    o.cache = cache;
    Pass run;
    run.stats = dl::render_frames(delegate, *pkg, order, [&](const dl::FrameResult& r) {
      if (r.repeats < 0) run.pixels[r.frame] = r.pixels().rgba8;
      run.render_keys[r.frame] = r.render_key;
      run.sources[r.frame] = r.source;
      run.delivered.emplace_back(r.frame, r.repeats);
      if (r.source == dl::FrameSource::Cached) {
        EXPECT_EQ(r.output, nullptr);
        EXPECT_TRUE(r.digest);
        if (r.digest) EXPECT_EQ(*r.digest, ir::blake3(r.pixels().rgba8));
      }
      EXPECT_EQ(r.render_key, ir::render_key(r.frame_key, delegate.preset().key, epoch));
    }, o);
    return run;
  }

  std::size_t entries() const {
    std::size_t n = 0;
    if (fs::exists(root))
      for (const auto& f : fs::recursive_directory_iterator(root))
        if (f.is_regular_file()) ++n;
    return n;
  }

  // The entries a load can find: <key>.frame, not a staged temporary.
  std::size_t public_entries() const {
    std::size_t n = 0;
    if (fs::exists(root))
      for (const auto& f : fs::recursive_directory_iterator(root))
        if (f.is_regular_file() && f.path().extension() == ".frame" && f.path().filename().string()[0] != '.') ++n;
    return n;
  }

  fs::path root;
  ir::Hash epoch = ir::blake3(std::vector<std::uint8_t>{1, 2, 3});
};

#define FOR_EACH_DEVICE(dev)                                                       \
  for (rhi::Backend b : backends())                                                \
    if (auto dev = device(b); !dev) {                                              \
      if (required(b)) ADD_FAILURE() << "no " << rhi::backendName(b) << " device"; \
    } else

TEST_F(CacheGpu, CachedFramesEqualUncachedAndAHoldRendersOnce) {
  const auto package = skeleton_package();
  FOR_EACH_DEVICE(dev) {
    SCOPED_TRACE(rhi::backendName(dev->caps().backend));
    fs::remove_all(root);
    const dl::FrameCache cache(root / "frames", epoch);
    dl::RenderOptions every;
    every.reuse = false;
    const Pass plain = render(*dev, package, nullptr, {}, every);
    ASSERT_EQ(plain.pixels.size(), 16u);
    EXPECT_EQ(plain.stats.rendered, 16u);
    EXPECT_EQ(entries(), 0u) << "no cache: nothing written";

    const Pass cold = render(*dev, package, &cache);
    // The slide's six, the hold once (frames 6 to 12), the fade's three: one entry each.
    EXPECT_EQ(cold.stats.rendered, 10u);
    EXPECT_EQ(cold.stats.cached, 0u);
    EXPECT_EQ(cold.stats.stored, 10u);
    EXPECT_EQ(entries(), 10u);
    EXPECT_EQ(cold.pixels, plain.pixels);

    const Pass warm = render(*dev, package, &cache);
    EXPECT_EQ(warm.stats.rendered, 0u) << "a warm cache renders nothing";
    EXPECT_EQ(warm.stats.cached, 10u);
    EXPECT_EQ(warm.stats.reused, 6u);
    EXPECT_EQ(warm.stats.stored, 0u);
    EXPECT_EQ(warm.pixels, plain.pixels) << "a cached frame differs from the uncached render";
    EXPECT_EQ(warm.render_keys, cold.render_keys);

    // With reuse off, a warm cache serves every frame.
    const Pass warm_every = render(*dev, package, &cache, {}, every);
    EXPECT_EQ(warm_every.stats.cached, 16u);
    EXPECT_EQ(warm_every.pixels, plain.pixels);

    // Reading off: renders and rewrites; writing off: renders and writes nothing.
    dl::RenderOptions no_read;
    no_read.cache_read = false;
    EXPECT_EQ(render(*dev, package, &cache, {}, no_read).stats.rendered, 10u);
    fs::remove_all(root);
    dl::RenderOptions no_write;
    no_write.cache_write = false;
    EXPECT_EQ(render(*dev, package, &cache, {}, no_write).stats.stored, 0u);
    EXPECT_EQ(entries(), 0u);
    EXPECT_EQ(dev->errorCount(), 0u);
  }
}

TEST_F(CacheGpu, ABeatShiftedByWholeFramesRendersNothingFromAWarmCache) {
  const auto base = skeleton_package(), shifted = skeleton_package(5);
  FOR_EACH_DEVICE(dev) {
    SCOPED_TRACE(rhi::backendName(dev->caps().backend));
    fs::remove_all(root);
    const dl::FrameCache cache(root / "frames", epoch);
    const Pass first = render(*dev, base, &cache);
    ASSERT_EQ(first.stats.rendered, 10u);
    const Pass again = render(*dev, shifted, &cache);
    ASSERT_EQ(again.pixels.size(), 21u);
    EXPECT_EQ(again.stats.rendered, 0u) << "the shifted beats were rendered again";
    for (std::int64_t f = 0; f < 16; ++f) {
      EXPECT_EQ(again.render_keys.at(f + 5), first.render_keys.at(f)) << "frame " << f << "'s key moved";
      EXPECT_EQ(again.pixels.at(f + 5), first.pixels.at(f)) << "frame " << f;
    }
    // And the frames are the shifted scene's own, as rendered with no cache.
    dl::RenderOptions every;
    every.reuse = false;
    EXPECT_EQ(render(*dev, shifted, nullptr, {}, every).pixels, again.pixels);
    EXPECT_EQ(dev->errorCount(), 0u);
  }
}

TEST_F(CacheGpu, AnEntryFiledUnderAnotherKeyIsNotServed) {
  const auto package = skeleton_package();
  FOR_EACH_DEVICE(dev) {
    SCOPED_TRACE(rhi::backendName(dev->caps().backend));
    fs::remove_all(root);
    const dl::FrameCache cache(root / "frames", epoch);
    const Pass cold = render(*dev, package, &cache);
    // Frame 0's entry under frame 15's key.
    const fs::path wrong = cache.path_of(cold.render_keys.at(15));
    fs::remove(wrong);
    fs::copy_file(cache.path_of(cold.render_keys.at(0)), wrong);
    const Pass warm = render(*dev, package, &cache);
    EXPECT_EQ(warm.sources.at(15), dl::FrameSource::Rendered);
    EXPECT_EQ(warm.sources.at(0), dl::FrameSource::Cached);
    EXPECT_EQ(warm.render_keys.at(15), cold.render_keys.at(15));
    EXPECT_EQ(warm.pixels, cold.pixels);
    EXPECT_EQ(warm.stats.rendered, 1u);
    EXPECT_EQ(warm.stats.stored, 1u);  // and the entry is replaced
    EXPECT_EQ(render(*dev, package, &cache).stats.rendered, 0u);
    EXPECT_EQ(dev->errorCount(), 0u);
  }
}

TEST_F(CacheGpu, AKeySeenEarlierInTheCallIsNotRenderedAgain) {
  const auto package = skeleton_package();
  FOR_EACH_DEVICE(dev) {
    SCOPED_TRACE(rhi::backendName(dev->caps().backend));
    for (bool with_cache : {false, true}) {
      fs::remove_all(root);
      const dl::FrameCache cache(root / "frames", epoch);
      dl::RenderOptions o;
      o.repeat = true;
      const Pass r = render(*dev, package, with_cache ? &cache : nullptr, {0, 3, 0, 0, 3, 7, 8}, o);
      EXPECT_EQ(r.stats.rendered, 3u);  // 0, 3, and the hold's 7 (8 is adjacent and equal)
      EXPECT_EQ(r.sources.at(8), dl::FrameSource::Reused);
      const std::vector<std::pair<std::int64_t, std::int64_t>> want = {{0, -1}, {3, -1}, {0, 0}, {0, 0},
                                                                       {3, 3}, {7, -1}, {8, -1}};
      EXPECT_EQ(r.delivered, want);
      EXPECT_EQ(r.stats.frames, 7u);
      EXPECT_EQ(r.stats.reused, 4u);
    }
    EXPECT_EQ(dev->errorCount(), 0u);
  }
}

// RenderOptions::may_store false at frame N (a GPU error found there): the frames before N are
// published, in order, and nothing from N on; no temporary is left.
TEST_F(CacheGpu, PublicationStopsAtTheFirstFrameNotKnownGood) {
  const auto package = skeleton_package();
  FOR_EACH_DEVICE(dev) {
    SCOPED_TRACE(rhi::backendName(dev->caps().backend));
    // The skeleton renders frames 0 to 6 and 13 to 15 (7 to 12 hold frame 6).
    for (std::int64_t n : {std::int64_t(0), std::int64_t(4), std::int64_t(13), std::int64_t(16)}) {
      SCOPED_TRACE("first frame not known good: " + std::to_string(n));
      fs::remove_all(root);
      const dl::FrameCache cache(root / "frames", epoch);
      dl::RenderOptions o;
      o.may_store = [n](std::int64_t frame) { return frame < n; };
      const Pass r = render(*dev, package, &cache, {}, o);
      std::size_t want = 0;
      for (const auto& [frame, source] : r.sources)
        if (source == dl::FrameSource::Rendered) {
          const bool published = bool(cache.load(r.render_keys.at(frame), 160, 90));
          EXPECT_EQ(published, frame < n) << "frame " << frame;
          want += frame < n;
        }
      EXPECT_EQ(r.stats.stored, want);
      EXPECT_EQ(public_entries(), want);
      EXPECT_EQ(entries(), want) << "a staged temporary was left";
    }
    // A predicate that turns false once and stays false, as a backend error does: what is
    // published is a prefix of the frames before it, in frame order, and nothing after.
    {
      fs::remove_all(root);
      const dl::FrameCache cache(root / "frames", epoch);
      std::int64_t latest = -1;
      dl::RenderOptions o;
      bool failed = false;
      o.may_store = [&](std::int64_t frame) {
        latest = std::max(latest, frame);
        if (latest >= 4) failed = true;
        return !failed;
      };
      const Pass r = render(*dev, package, &cache, {}, o);
      bool gap = false;
      std::size_t published = 0;
      for (std::int64_t f = 0; f <= 6; ++f) {
        const bool hit = bool(cache.load(r.render_keys.at(f), 160, 90));
        if (f >= 4) EXPECT_FALSE(hit) << "frame " << f;
        if (hit) EXPECT_FALSE(gap) << "frame " << f << " published after an unpublished one";
        gap = gap || !hit;
        published += hit;
      }
      for (std::int64_t f = 13; f <= 15; ++f) EXPECT_FALSE(cache.load(r.render_keys.at(f), 160, 90));
      EXPECT_EQ(r.stats.stored, published);
      EXPECT_EQ(entries(), published);
    }
    // A delivery that throws: what was published stays (each was known good), the staged tail is
    // lost, and nothing of the frame that threw or after it is published.
    {
      fs::remove_all(root);
      const dl::FrameCache cache(root / "frames", epoch);
      ir::Diagnostics d;
      auto pkg = dl::PackageFrames::open(std::vector<std::uint8_t>(package), d);
      std::string error;
      auto preset = dl::resolve_builtin("preview", dev->caps(), 160, 90, &error);
      dl::RenderDelegate delegate(*dev, std::move(*preset));
      dl::RenderOptions t;
      t.epoch = epoch;
      t.cache = &cache;
      const std::int64_t frames[] = {0, 1, 2, 3, 4};
      std::map<std::int64_t, ir::Hash> keys;
      EXPECT_THROW(dl::render_frames(delegate, *pkg, frames, [&](const dl::FrameResult& f) {
        keys[f.frame] = f.render_key;
        if (f.frame == 3) throw std::runtime_error("the client went away");
      }, t), std::runtime_error);
      EXPECT_EQ(public_entries(), entries()) << "a staged temporary was left";
      EXPECT_FALSE(cache.load(keys.at(3), 160, 90));
      EXPECT_LE(public_entries(), 3u);
    }
    EXPECT_EQ(dev->errorCount(), 0u);
  }
}

TEST_F(CacheGpu, FramesWithEntityIdsDoNotUseTheCache) {
  const auto package = skeleton_package();
  FOR_EACH_DEVICE(dev) {
    SCOPED_TRACE(rhi::backendName(dev->caps().backend));
    fs::remove_all(root);
    const dl::FrameCache cache(root / "frames", epoch);
    render(*dev, package, &cache);
    ASSERT_EQ(entries(), 10u);
    dl::RenderOptions o;
    o.entity = true;
    const Pass r = render(*dev, package, &cache, {}, o);
    EXPECT_EQ(r.stats.cached, 0u);
    EXPECT_EQ(r.stats.rendered, 10u);
    EXPECT_EQ(dev->errorCount(), 0u);
  }
}

}  // namespace
