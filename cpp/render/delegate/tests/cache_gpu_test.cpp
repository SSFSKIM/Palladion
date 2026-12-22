// G6 through the delegate, on every backend this host has, under its validation: the frame
// cache by render key (frame_cache.h) as render_frames uses it.
//  - a frame served from the cache is bit-identical to the same frame rendered with no cache;
//  - a hold is rendered once, and a cold render writes one entry per frame it renders;
//  - the same beats shifted by whole frames render nothing from a warm cache;
//  - a hit reports the render key of the request's arithmetic, and an entry filed under another
//    key's name is not served for it;
//  - a frame key seen earlier in the call, not adjacent, is not rendered again (repeat);
//  - a call whose GPU reported an error publishes nothing;
//  - a frame with entity ids neither reads nor writes the cache;
//  - an entry's copy is not waited for before the next frame is submitted, and the asynchronous
//    and synchronous store routes write the same entries' bytes.
#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>

#include "gpu_devices.h"
#include "palladion/render/delegate/delegate.h"
#include "palladion/rhi/testing.h"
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
  // `read_pixels` false: the consumer never asks for a frame's pixels (as the encoders do).
  Pass render(rhi::Device& dev, const std::vector<std::uint8_t>& package, const dl::FrameCache* cache,
             std::vector<std::int64_t> order = {}, dl::RenderOptions o = {}, bool read_pixels = true,
             std::uint32_t width = 160, std::uint32_t height = 90) {
    ir::Diagnostics d;
    auto pkg = dl::PackageFrames::open(std::vector<std::uint8_t>(package), d);
    EXPECT_NE(pkg, nullptr);
    std::string error;
    auto preset = dl::resolve_builtin("preview", dev.caps(), width, height, &error);
    EXPECT_TRUE(preset) << error;
    dl::RenderDelegate delegate(dev, std::move(*preset));
    if (order.empty())
      for (std::int64_t f = 0; f < pkg->frame_count(); ++f) order.push_back(f);
    o.epoch = epoch;
    o.cache = cache;
    Pass run;
    run.stats = dl::render_frames(delegate, *pkg, order, [&](const dl::FrameResult& r) {
      if (r.repeats < 0 && read_pixels) run.pixels[r.frame] = r.pixels().rgba8;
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
    // With the consumer reading each frame's pixels, and without (each entry's copy then in flight
    // when the frame not known good is reached).
    for (bool read_pixels : {true, false})
    for (std::int64_t n : {std::int64_t(0), std::int64_t(4), std::int64_t(13), std::int64_t(16)}) {
      SCOPED_TRACE("first frame not known good: " + std::to_string(n) + (read_pixels ? "" : ", pixels unread"));
      fs::remove_all(root);
      const dl::FrameCache cache(root / "frames", epoch);
      dl::RenderOptions o;
      o.may_store = [n](std::int64_t frame) { return frame < n; };
      const Pass r = render(*dev, package, &cache, {}, o, read_pixels);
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

// A device that forwards everything to a real one and logs, in order, its submissions (marking
// those whose encoder copied into a readback buffer) and the calls that wait for a submission or
// read what one wrote, so a test can see what the recording thread waited for and when.
class WatchedDevice final : public rhi::Device {
 public:
  struct Event {
    enum Kind { Submit, Wait, Map, Done } kind;
    rhi::SubmitSerial serial = 0;  // Submit: its serial; Wait: the latest serial waited through;
                                   // Done: completed() answered true for it
    bool copy = false;             // Submit: it copied into a readback buffer
    const rhi::Buffer* buffer = nullptr;  // Submit of a copy: the buffer; Map: the buffer
  };
  std::vector<Event> log;

  explicit WatchedDevice(rhi::Device& d) : d_(d) {}
  const rhi::Caps& caps() const override { return d_.caps(); }
  rhi::Texture* createTexture(const rhi::TextureDesc& x) override { return d_.createTexture(x); }
  rhi::Texture* createTextureView(rhi::Texture* t, const rhi::TextureViewDesc& x) override { return d_.createTextureView(t, x); }
  rhi::Texture* importTexture(const rhi::TextureDesc& x, const rhi::ExternalImage& e) override { return d_.importTexture(x, e); }
  // The renderer's asynchronous read buffers alive, and the most alive at once since `peak` was reset.
  std::set<const rhi::Buffer*> async_reads;
  std::size_t peak = 0;
  rhi::Buffer* createBuffer(const rhi::BufferDesc& x) override {
    rhi::Buffer* b = d_.createBuffer(x);
    if (b && x.label && std::string(x.label) == "frame.read.async") {
      async_reads.insert(b);
      peak = std::max(peak, async_reads.size());
    }
    return b;
  }
  rhi::ExportedMemory exportMemory(rhi::Buffer* b) override { return d_.exportMemory(b); }
  int exportTimeline() override { return d_.exportTimeline(); }
  rhi::Sampler* createSampler(const rhi::SamplerDesc& x) override { return d_.createSampler(x); }
  rhi::BindGroupLayout* createBindGroupLayout(const rhi::BindGroupLayoutDesc& x) override { return d_.createBindGroupLayout(x); }
  rhi::BindGroup* createBindGroup(const rhi::BindGroupDesc& x) override { return d_.createBindGroup(x); }
  rhi::ShaderModule* createShaderModule(const rhi::ShaderModuleDesc& x) override { return d_.createShaderModule(x); }
  rhi::RenderPipeline* createRenderPipeline(const rhi::RenderPipelineDesc& x) override { return d_.createRenderPipeline(x); }
  rhi::ComputePipeline* createComputePipeline(const rhi::ComputePipelineDesc& x) override { return d_.createComputePipeline(x); }
  void destroy(rhi::Texture* x) override { d_.destroy(x); }
  void destroy(rhi::Buffer* x) override {
    async_reads.erase(x);
    d_.destroy(x);
  }
  void destroy(rhi::Sampler* x) override { d_.destroy(x); }
  void destroy(rhi::BindGroupLayout* x) override { d_.destroy(x); }
  void destroy(rhi::BindGroup* x) override { d_.destroy(x); }
  void destroy(rhi::ShaderModule* x) override { d_.destroy(x); }
  void destroy(rhi::RenderPipeline* x) override { d_.destroy(x); }
  void destroy(rhi::ComputePipeline* x) override { d_.destroy(x); }
  void writeBuffer(rhi::Buffer* b, uint64_t offset, const void* data, uint64_t size) override { d_.writeBuffer(b, offset, data, size); }
  void writeTexture(rhi::Texture* t, const void* data, uint32_t bytesPerRow) override { d_.writeTexture(t, data, bytesPerRow); }
  rhi::CommandEncoder* beginCommands(rhi::Queue q) override {
    rhi::CommandEncoder* e = d_.beginCommands(q);
    return e ? new Encoder(e) : nullptr;
  }
  int fail_copy = -1;  // this copy into a readback buffer (0: the first) fails as if on the GPU
  rhi::SubmitSerial submit(rhi::CommandEncoder* e) override {
    std::unique_ptr<Encoder> w(static_cast<Encoder*>(e));
    if (w->copy_to && copies_++ == fail_copy) rhi::testing::failSubmission(d_, d_.lastSubmitted() + 1);
    const rhi::SubmitSerial s = d_.submit(w->inner);
    log.push_back({Event::Submit, s, w->copy_to != nullptr, w->copy_to});
    return s;
  }
  bool completed(rhi::SubmitSerial s) override {
    const bool done = d_.completed(s);
    if (done) log.push_back({Event::Done, s});
    return done;
  }
  void wait(rhi::SubmitSerial s) override {
    log.push_back({Event::Wait, s});
    d_.wait(s);
  }
  void settle(rhi::SubmitSerial s) override {
    log.push_back({Event::Wait, s});
    d_.settle(s);
  }
  bool failedBetween(rhi::SubmitSerial a, rhi::SubmitSerial b) override {
    log.push_back({Event::Wait, b});
    return d_.failedBetween(a, b);
  }
  rhi::SubmitSerial lastSubmitted() const override { return d_.lastSubmitted(); }
  void notifyCompleted(rhi::SubmitSerial s, std::function<void(rhi::SubmitOutcome)> fn) override { d_.notifyCompleted(s, std::move(fn)); }
  const void* mapRead(rhi::Buffer* b) override {
    log.push_back({Event::Map, 0, false, b});
    return d_.mapRead(b);
  }
  bool readTimestamps(rhi::SubmitSerial s, std::span<uint64_t> ns) override { return d_.readTimestamps(s, ns); }
  uint32_t errorCount() override { return d_.errorCount(); }
  rhi::SyncCounters syncCounters() const override { return d_.syncCounters(); }
  rhi::PipelineCacheStats pipelineCacheStats() const override { return d_.pipelineCacheStats(); }

  // For each copy into a readback buffer, in order: how many submissions without a copy (frames)
  // the recording thread made after it and before it first waited for the copy (a wait, settle or
  // failure check through its serial or later, or a map of its buffer); kNeverWaited when it saw
  // the copy completed first (completed() true for it or a later serial), so did not wait for it.
  static constexpr std::size_t kNeverWaited = ~std::size_t(0);
  std::vector<std::size_t> submissions_before_waiting() const {
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < log.size(); ++i) {
      if (log[i].kind != Event::Submit || !log[i].copy) continue;
      std::size_t frames = 0;
      for (std::size_t j = i + 1; j < log.size(); ++j) {
        const Event& e = log[j];
        if (e.kind == Event::Done && e.serial >= log[i].serial) {
          frames = kNeverWaited;
          break;
        }
        if ((e.kind == Event::Wait && e.serial >= log[i].serial) || (e.kind == Event::Map && e.buffer == log[i].buffer))
          break;
        frames += e.kind == Event::Submit && !e.copy;
      }
      out.push_back(frames);
    }
    return out;
  }

 private:
  struct Encoder final : rhi::CommandEncoder {
    explicit Encoder(rhi::CommandEncoder* e) : inner(e) {}
    rhi::CommandEncoder* inner;
    const rhi::Buffer* copy_to = nullptr;
    rhi::RenderPass* beginRenderPass(const rhi::RenderPassDesc& d) override { return inner->beginRenderPass(d); }
    rhi::ComputePass* beginComputePass(const rhi::ComputePassDesc& d) override { return inner->beginComputePass(d); }
    void copyTextureToBuffer(rhi::Texture* src, rhi::Buffer* dst, uint64_t off, uint32_t row) override {
      if (dst->desc.usage & rhi::kBufReadback) copy_to = dst;
      inner->copyTextureToBuffer(src, dst, off, row);
    }
    void copyBufferToBuffer(rhi::Buffer* src, uint64_t so, rhi::Buffer* dst, uint64_t dof, uint64_t n) override {
      inner->copyBufferToBuffer(src, so, dst, dof, n);
    }
    void clearBuffer(rhi::Buffer* b, uint64_t off, uint64_t n) override { inner->clearBuffer(b, off, n); }
    uint32_t writeTimestamp() override { return inner->writeTimestamp(); }
    rhi::NativePass* beginNativePass(const rhi::NativePassDesc& d) override { return inner->beginNativePass(d); }
    void handOff(rhi::Texture* t) override { inner->handOff(t); }
    void handOff(rhi::Buffer* b) override { inner->handOff(b); }
    void takeBack(rhi::Texture* t) override { inner->takeBack(t); }
    void takeBack(rhi::Buffer* b) override { inner->takeBack(b); }
  };
  rhi::Device& d_;
  int copies_ = 0;
};

std::vector<std::uint8_t> file_bytes(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

TEST_F(CacheGpu, StoresDoNotWaitForTheirCopiesAndWriteWhatTheSynchronousRouteWrites) {
  const auto package = skeleton_package();
  FOR_EACH_DEVICE(dev) {
    SCOPED_TRACE(rhi::backendName(dev->caps().backend));
    // 160 x 90: rows of 640 bytes, copied 768 apart (the writers drop the padding); 64 x 36: none.
    for (const auto& [w, h] : {std::pair<std::uint32_t, std::uint32_t>{160, 90}, {64, 36}}) {
      SCOPED_TRACE(std::to_string(w) + "x" + std::to_string(h));
      fs::remove_all(root);
      dl::RenderOptions every;
      every.reuse = false;
      const Pass plain = render(*dev, package, nullptr, {}, every, true, w, h);
      struct Route {
        const char* name;
        bool sync, read_pixels;
        unsigned writers;
      };
      // The consumer reads no pixels (each entry is copied for the cache), on both routes, with one
      // writer (a ring of 3 read buffers: the 10 entries go round it) and four; and a consumer that
      // reads every frame's pixels, whose entries take those pixels without a copy of their own.
      const Route routes[] = {{"sync", true, false, 1},  {"async-1", false, false, 1},
                              {"async-4", false, false, 4}, {"async-read", false, true, 1}};
      std::map<ir::Hash, std::vector<std::uint8_t>> first;
      for (const Route& route : routes) {
        SCOPED_TRACE(route.name);
        const fs::path dir = root / route.name / "frames";
        const dl::FrameCache cache(dir, epoch);
        WatchedDevice watched(*dev);
        dl::RenderOptions o;
        o.cache_store_sync = route.sync;
        o.cache_writers = route.writers;
        const Pass r = render(watched, package, &cache, {}, o, route.read_pixels, w, h);
        EXPECT_EQ(r.stats.rendered, 10u);
        EXPECT_EQ(r.stats.stored, 10u);
        EXPECT_EQ(r.stats.cache_async_copies, route.sync || route.read_pixels ? 0u : 10u);
        if (route.sync) EXPECT_EQ(r.stats.cache_ring_waits, 0u);
        const std::vector<std::size_t> before = watched.submissions_before_waiting();
        if (route.sync) {
          // Today's route: each frame's read is waited for as soon as it is submitted.
          ASSERT_EQ(before.size(), 10u);
          for (std::size_t n : before) EXPECT_EQ(n, 0u);
        } else if (!route.read_pixels) {
          // No copy is waited for before a later frame is submitted, but for the last ones: the
          // preview preset's 3 frames in flight, delivered once nothing is left to render, and the
          // call drains their copies (or found them complete).
          ASSERT_EQ(before.size(), 10u);
          for (std::size_t i = 0; i + 3 < before.size(); ++i) EXPECT_GE(before[i], 1u) << "copy " << i;
        }
        // The entries, byte for byte, are the same on every route, and hold the frames rendered
        // with no cache.
        std::size_t n = 0;
        for (const auto& [frame, key] : r.render_keys) {
          if (r.sources.at(frame) != dl::FrameSource::Rendered) continue;
          ++n;
          const std::vector<std::uint8_t> bytes = file_bytes(cache.path_of(key));
          ASSERT_FALSE(bytes.empty()) << "frame " << frame;
          if (auto [it, fresh] = first.emplace(key, bytes); !fresh) EXPECT_EQ(it->second, bytes) << "frame " << frame;
          const auto hit = cache.load(key, w, h);
          ASSERT_TRUE(hit) << "frame " << frame;
          EXPECT_EQ(hit->rgba8, plain.pixels.at(frame)) << "frame " << frame;
        }
        EXPECT_EQ(n, 10u);
      }
    }
    EXPECT_EQ(dev->errorCount(), 0u);
  }
}

TEST_F(CacheGpu, AFailedCopyEndsPublicationAtItsFrame) {
  const auto package = skeleton_package();
  for (rhi::Backend b : backends()) {
    // Its own device: the failure is counted as a backend error, which the others' fail a test on.
    std::uint32_t reported = 0;
    rhi::DeviceOptions options;
    options.validation = true;
    options.onError = [&](const char*) { ++reported; };
    std::unique_ptr<rhi::Device> dev = rhi::createDevice(b, options);
    if (!dev) {
      if (required(b)) ADD_FAILURE() << "no " << rhi::backendName(b) << " device";
      continue;
    }
    SCOPED_TRACE(rhi::backendName(b));
    for (bool sync : {true, false}) {
      SCOPED_TRACE(sync ? "sync" : "async");
      fs::remove_all(root);
      const dl::FrameCache cache(root / "frames", epoch);
      WatchedDevice watched(*dev);
      watched.fail_copy = 3;  // frame 3's: the skeleton renders frames 0 to 6 first
      dl::RenderOptions o;
      o.cache_store_sync = sync;
      o.cache_writers = 1;
      std::map<std::int64_t, ir::Hash> keys;
      ir::Diagnostics d;
      auto pkg = dl::PackageFrames::open(std::vector<std::uint8_t>(package), d);
      std::string error;
      auto preset = dl::resolve_builtin("preview", dev->caps(), 160, 90, &error);
      ASSERT_TRUE(preset) << error;
      {
        dl::RenderDelegate delegate(watched, std::move(*preset));
        o.epoch = epoch;
        o.cache = &cache;
        std::vector<std::int64_t> frames;
        for (std::int64_t f = 0; f < pkg->frame_count(); ++f) frames.push_back(f);
        EXPECT_THROW(dl::render_frames(delegate, *pkg, frames, [&](const dl::FrameResult& f) {
          keys[f.frame] = f.render_key;
        }, o), palladion::render::frame::FrameFailed);
      }
      ASSERT_GE(keys.size(), 4u);
      // A prefix of frames 0 to 2, and nothing from frame 3 on; no temporary left.
      bool gap = false;
      for (const auto& [frame, key] : keys) {
        const bool hit = bool(cache.load(key, 160, 90));
        if (frame >= 3) EXPECT_FALSE(hit) << "frame " << frame;
        if (hit) EXPECT_FALSE(gap) << "frame " << frame << " published after an unpublished one";
        gap = gap || !hit;
      }
      EXPECT_EQ(public_entries(), entries()) << "a staged temporary was left";
    }
    EXPECT_GT(reported, 0u);
  }
}

TEST_F(CacheGpu, ACallKeepsToItsOwnNumberOfReadBuffers) {
  const auto package = skeleton_package();
  FOR_EACH_DEVICE(dev) {
    SCOPED_TRACE(rhi::backendName(dev->caps().backend));
    WatchedDevice watched(*dev);
    ir::Diagnostics d;
    auto pkg = dl::PackageFrames::open(std::vector<std::uint8_t>(package), d);
    std::string error;
    auto preset = dl::resolve_builtin("preview", dev->caps(), 160, 90, &error);
    ASSERT_TRUE(preset) << error;
    dl::RenderDelegate delegate(watched, std::move(*preset));
    std::vector<std::int64_t> frames;
    for (std::int64_t f = 0; f < pkg->frame_count(); ++f) frames.push_back(f);
    // The same delegate, four writers (up to 6 read buffers) and then one (up to 3): each call's own
    // limit holds, and none is kept between calls.
    for (unsigned writers : {4u, 1u}) {
      SCOPED_TRACE(std::to_string(writers) + " writer(s)");
      fs::remove_all(root);
      const dl::FrameCache cache(root / "frames", epoch);
      dl::RenderOptions o;
      o.epoch = epoch;
      o.cache = &cache;
      o.cache_writers = writers;
      watched.peak = 0;
      const dl::RenderStats stats = dl::render_frames(delegate, *pkg, frames, [](const dl::FrameResult&) {}, o);
      EXPECT_EQ(stats.cache_async_copies, 10u);
      EXPECT_EQ(stats.stored, 10u);
      EXPECT_GE(watched.peak, 1u);
      EXPECT_LE(watched.peak, writers + 2);
      EXPECT_TRUE(watched.async_reads.empty()) << "read buffers kept after the call";
    }
    EXPECT_EQ(dev->errorCount(), 0u);
  }
}

}  // namespace
