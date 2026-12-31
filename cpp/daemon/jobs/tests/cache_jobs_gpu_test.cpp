// The daemon's frame cache, chunk and frame jobs in process, on this host's device (K9.c): what
// a render-side job serves from <cache root>/frames/ and what it reports for it, the readback
// stream against the raw frames bit for bit, the hardware stream on the zero-copy path, and the
// frame job's render key on a hit and a miss; and through the test seam of the present renderer's
// chunks (encode_seam.h), a sink that fails mid-stream or cannot be made.
#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <fstream>
#include <map>
#include <ranges>
#include <set>
#include <stdexcept>
#include <thread>

#include <flatbuffers/flatbuffers.h>

#include "encode_seam.h"
#include "jobs_fixture.h"
#include "skeleton_package.h"
#include "palladion/media/process.h"
#include "palladion/rhi/rhi.h"

namespace {

using namespace palladion::daemon::jobs::test;
namespace rhi = palladion::rhi;
namespace media = palladion::media;

bool have_device() {
#ifdef __APPLE__
  const rhi::Backend b = rhi::Backend::Metal;
#else
  const rhi::Backend b = rhi::Backend::Vulkan;
#endif
  if (rhi::createDevice(b, {})) return true;
  const char* v = std::getenv("PALLADION_REQUIRE_GPU");
  if (v && std::string(v) == "1") ADD_FAILURE() << "no " << rhi::backendName(b) << " device";
  return false;
}

constexpr std::uint32_t kW = 64, kH = 36;

// A square that slides for `frames` frames (each frame its own key), or another package.
struct Scene {
  Daemon daemon;
  fs::path pkg;
  std::string hash;
  std::uint32_t w = kW, h = kH;  // of what the methods below ask for
  explicit Scene(std::int64_t frames = 8) : Scene(sliding_square(frames)) {}
  explicit Scene(const std::vector<std::uint8_t>& package) {
    daemon.roots.cache = daemon.dir / "cache";
    pkg = daemon.dir / "scene.pldn";
    hash = write_package(pkg, package);
  }
  const W::RenderReply* render(const fs::path& out, bool cache = true, bool reuse = true,
                               const std::vector<std::int64_t>* frames = nullptr, bool entity = false) {
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreateRenderRequestDirect(b, schema_id(), pkg.c_str(), W::CreateRenderSettingsDirect(b, "preview", w, h),
                                          out.c_str(), frames, reuse, entity, hash.c_str(), cache));
    return daemon.call<W::RenderReply>("render", b);
  }
  const W::FrameReply* frame(std::int64_t f, const fs::path& out, bool cache = true, const char* renderer = "present",
                             const char* preset = "preview", const char* overlay = nullptr) {
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreateFrameRequestDirect(b, schema_id(), pkg.c_str(), hash.c_str(),
                                         W::CreateRenderSettingsDirect(b, preset, w, h, overlay), f, out.c_str(), cache, renderer));
    return daemon.call<W::FrameReply>("frame", b);
  }
  const W::SheetReply* sheet(const fs::path& out, const char* renderer) {
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreateSheetRequestDirect(b, schema_id(), pkg.c_str(), W::CreateRenderSettingsDirect(b, "preview", w, h),
                                         out.c_str(), 4, 2, 32, hash.c_str(), true, nullptr, false, 1, 0, -1, nullptr, renderer));
    return daemon.call<W::SheetReply>("sheet", b);
  }
  const W::ChunkPlanReply* chunk_plan(const char* renderer, const char* preset = "preview", const char* sink = "readback") {
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreateChunkPlanRequestDirect(b, schema_id(), pkg.c_str(), hash.c_str(),
                                             W::CreateRenderSettingsDirect(b, preset, w, h), sink, renderer));
    return daemon.call<W::ChunkPlanReply>("chunk_plan", b);
  }
  // All of a plan's chunks, under `out`.
  const W::ChunkEncodeReply* chunk_encode(const W::ChunkPlanReply& plan, const fs::path& out, const char* renderer,
                                          const char* sink = "readback", bool cache = false, bool cache_write = false) {
    fs::create_directories(out);
    flatbuffers::FlatBufferBuilder b;
    std::vector<flatbuffers::Offset<W::ChunkSpec>> v;
    for (const auto* c : *plan.chunks()) v.push_back(W::CreateChunkSpecDirect(b, c->first(), c->count(), c->key()->c_str()));
    b.Finish(W::CreateChunkEncodeRequestDirect(b, schema_id(), pkg.c_str(), hash.c_str(),
                                               W::CreateRenderSettingsDirect(b, "preview", w, h), sink,
                                               plan.render_epoch()->c_str(), &v, out.c_str(), nullptr, cache, cache_write, renderer));
    return daemon.call<W::ChunkEncodeReply>("chunk_encode", b);
  }
  const W::KeysReply* keys(std::vector<std::int64_t> frames, const char* renderer = nullptr) {
    return keys_of([&](flatbuffers::FlatBufferBuilder& b) {
      std::vector<flatbuffers::Offset<W::FrameDescriptor>> d;
      for (std::int64_t f : frames) d.push_back(at_index(b, f));
      return d;
    }, renderer);
  }
  // `make` gives the request's descriptors, made in the request's builder.
  template <class F>
  const W::KeysReply* keys_of(F make, const char* renderer = nullptr) {
    flatbuffers::FlatBufferBuilder b;
    const std::vector<flatbuffers::Offset<W::FrameDescriptor>> frames = make(b);
    b.Finish(W::CreateKeysRequestDirect(b, schema_id(), pkg.c_str(), W::CreateRenderSettingsDirect(b, "preview", w, h),
                                        &frames, hash.c_str(), renderer));
    return daemon.call<W::KeysReply>("keys", b);
  }
  std::size_t entries() const {
    std::size_t n = 0;
    if (fs::exists(daemon.roots.cache))
      for (const auto& f : fs::recursive_directory_iterator(daemon.roots.cache))
        if (f.is_regular_file()) ++n;
    return n;
  }
};

std::vector<std::uint8_t> bytes_of(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}
std::string text_of(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}

TEST(CacheJobsGpu, ASecondRenderServesEveryFrameFromTheCache) {
  if (!have_device()) GTEST_SKIP();
  Scene s;
  const auto* plain = s.render(s.daemon.dir / "plain", false, false);
  ASSERT_TRUE(plain->outcome()->ok()) << diagnostics(plain->outcome());
  EXPECT_EQ(s.entries(), 0u) << "--no-cache wrote to the cache";
  const auto* cold = s.render(s.daemon.dir / "cold");
  ASSERT_TRUE(cold->outcome()->ok()) << diagnostics(cold->outcome());
  EXPECT_EQ(cold->rendered(), 8u);
  EXPECT_EQ(cold->cache_stored(), 8u);
  EXPECT_EQ(s.entries(), 8u);
  const auto* warm = s.render(s.daemon.dir / "warm");
  ASSERT_TRUE(warm->outcome()->ok());
  EXPECT_EQ(warm->rendered(), 0u);
  EXPECT_EQ(warm->cached(), 8u);
  EXPECT_EQ(warm->backend_errors(), 0u);
  for (int f = 0; f < 8; ++f) {
    char name[16];
    std::snprintf(name, sizeof name, "%06d.rgba", f);
    EXPECT_EQ(bytes_of(s.daemon.dir / "warm" / "frames" / name), bytes_of(s.daemon.dir / "plain" / "frames" / name))
        << "frame " << f;
  }
  // The render job is replayable: its manifest is fixed by the request, whether its frames were
  // rendered or served from the cache.
  const std::string a = text_of(s.daemon.dir / "cold" / "frames.json");
  EXPECT_EQ(a, text_of(s.daemon.dir / "warm" / "frames.json"));
  EXPECT_EQ(a.find("cached"), std::string::npos);
  // The manifests name the same render keys, which keys gives too.
  const auto* k = s.keys({0, 7});
  ASSERT_TRUE(k->outcome()->ok());
  EXPECT_NE(a.find(k->render_keys()->Get(0)->str()), std::string::npos);
  EXPECT_NE(a.find(k->render_keys()->Get(1)->str()), std::string::npos);
}

// The skeleton's hold (frames 6 to 12) asked for out of order: 8 repeats 7 with 1 between them.
TEST(CacheJobsGpu, AFrameKeySeenEarlierInARenderIsALinkToItsFirstFile) {
  if (!have_device()) GTEST_SKIP();
  Scene s(palladion::render::delegate::test::skeleton_package());
  const std::vector<std::int64_t> frames = {0, 7, 1, 8};
  for (bool cache : {false, true}) {
    const fs::path dir = s.daemon.dir / (cache ? "c" : "n");
    const auto* r = s.render(dir, cache, true, &frames);
    ASSERT_TRUE(r->outcome()->ok()) << diagnostics(r->outcome());
    EXPECT_EQ(r->rendered(), 3u);
    EXPECT_EQ(r->reused(), 1u);
    const fs::path f = dir / "frames";
    EXPECT_TRUE(fs::equivalent(f / "000007.rgba", f / "000008.rgba"));
    EXPECT_FALSE(fs::equivalent(f / "000007.rgba", f / "000001.rgba"));
    const std::string m = text_of(dir / "frames.json");
    EXPECT_NE(m.find("\"same_as\": 7"), std::string::npos);
  }
  // With reuse off every frame renders.
  const auto* every = s.render(s.daemon.dir / "e", false, false, &frames);
  EXPECT_EQ(every->rendered(), 4u);
}

TEST(CacheJobsGpu, TheFrameJobReportsTheRequestsRenderKeyOnAHitAndAMiss) {
  if (!have_device()) GTEST_SKIP();
  Scene s;
  const auto* k = s.keys({3});
  ASSERT_TRUE(k->outcome()->ok());
  const std::string key = k->render_keys()->Get(0)->str();
  const auto* miss = s.frame(3, s.daemon.dir / "a.png");
  ASSERT_TRUE(miss->outcome()->ok()) << diagnostics(miss->outcome());
  EXPECT_EQ(miss->source()->str(), "rendered");
  EXPECT_EQ(miss->render_key()->str(), key);
  const auto* hit = s.frame(3, s.daemon.dir / "b.png");
  ASSERT_TRUE(hit->outcome()->ok());
  EXPECT_EQ(hit->source()->str(), "cached");
  EXPECT_EQ(hit->render_key()->str(), key);
  EXPECT_EQ(bytes_of(s.daemon.dir / "a.png"), bytes_of(s.daemon.dir / "b.png"));
  const auto* none = s.frame(3, s.daemon.dir / "c.png", false);
  EXPECT_EQ(none->source()->str(), "rendered");
  EXPECT_EQ(bytes_of(s.daemon.dir / "a.png"), bytes_of(s.daemon.dir / "c.png"));
  const auto* off = s.frame(8, s.daemon.dir / "d.png");
  EXPECT_TRUE(has_code(off->outcome(), "FRAME_UNRESOLVED")) << diagnostics(off->outcome());
  EXPECT_FALSE(fs::exists(s.daemon.dir / "d.png"));
}

// An author waits for the picture and not for the cache's entry: the job answers with the picture written, and leaves the
// entry for after its reply.
TEST(CacheJobsGpu, TheFrameJobAnswersBeforeItStoresTheCachesEntry) {
  if (!have_device()) GTEST_SKIP();
  Scene s;
  s.daemon.hold_after = true;
  const fs::path first = s.daemon.dir / "0.png";
  const auto* f = s.frame(0, first);
  ASSERT_TRUE(f->outcome()->ok()) << diagnostics(f->outcome());
  EXPECT_EQ(f->source()->str(), "rendered");
  EXPECT_TRUE(fs::exists(first));
  EXPECT_EQ(s.entries(), 0u);
  ASSERT_TRUE(s.daemon.replies.back().after);
  s.daemon.replies.back().after();
  EXPECT_EQ(s.entries(), 1u);
  const auto* again = s.frame(0, s.daemon.dir / "again.png");
  ASSERT_TRUE(again->outcome()->ok()) << diagnostics(again->outcome());
  EXPECT_EQ(again->source()->str(), "cached");
  EXPECT_FALSE(s.daemon.replies.back().after) << "a frame from the cache is stored again";
  EXPECT_EQ(bytes_of(s.daemon.dir / "again.png"), bytes_of(first));
  ASSERT_TRUE(s.frame(1, s.daemon.dir / "none.png", false)->outcome()->ok());
  EXPECT_FALSE(s.daemon.replies.back().after) << "--no-cache stores an entry";
}

// Shown with a file where the entry's directory goes.
TEST(CacheJobsGpu, AnEntryTheFrameJobCannotStoreIsSaidInTheLogByItsKey) {
  if (!have_device()) GTEST_SKIP();
  Scene s;
  s.daemon.hold_after = true;
  const auto* f = s.frame(2, s.daemon.dir / "2.png");
  ASSERT_TRUE(f->outcome()->ok()) << diagnostics(f->outcome());
  const std::string key = f->render_key()->str(), epoch = f->render_epoch()->str();
  const fs::path dir = s.daemon.roots.cache / "frames" / epoch.substr(0, 16);
  fs::create_directories(dir);
  std::ofstream(dir / key.substr(0, 2)) << "in the way";
  ::testing::internal::CaptureStderr();
  s.daemon.replies.back().after();
  const std::string log = ::testing::internal::GetCapturedStderr();
  EXPECT_NE(log.find("frame 2's cache entry " + key + " could not be written"), std::string::npos) << log;
}

// Each keys row carries the index its descriptor resolved to and the generated clips whose solved
// span holds it, for a frame before, at each edge of, inside and after the clip [10, 20); an
// anchor and the index it reaches have one render key, which the frame job reports too.
TEST(CacheJobsGpu, KeysRowsCarryTheIndexAndTheClipsTheFrameIsWithin) {
  if (!have_device()) GTEST_SKIP();
  Scene s(square_with_clip());
  using E = W::FrameEdge;
  const auto* k = s.keys_of([](flatbuffers::FlatBufferBuilder& b) {
    return std::vector{at_anchor(b, "shots/mid", E::Start, -1), at_anchor(b, "shots/mid", E::Start, 0),
                       at_anchor(b, "shots/mid", E::End, -1), at_anchor(b, "shots/mid", E::End, 0),
                       at_index(b, 15), at_index(b, 10)};
  });
  ASSERT_TRUE(k->outcome()->ok()) << diagnostics(k->outcome());
  const std::vector<std::int64_t> index(k->frames()->begin(), k->frames()->end());
  EXPECT_EQ(index, (std::vector<std::int64_t>{9, 10, 19, 20, 15, 10}));
  ASSERT_EQ(k->within()->size(), 6u);
  const std::vector<bool> inside = {false, true, true, false, true, true};
  for (std::uint32_t i = 0; i < 6; ++i) {
    const auto* keys = k->within()->Get(i)->keys();
    if (inside[i]) {
      ASSERT_TRUE(keys && keys->size() == 1) << i;
      EXPECT_EQ(keys->Get(0)->str(), "shots/mid") << i;
    } else {
      EXPECT_TRUE(!keys || keys->size() == 0) << i;
    }
  }
  EXPECT_EQ(k->render_keys()->Get(1)->str(), k->render_keys()->Get(5)->str());  // (start, 0) is frame 10
  EXPECT_NE(k->render_keys()->Get(0)->str(), k->render_keys()->Get(1)->str());
  const std::string at10 = k->render_keys()->Get(1)->str();
  const auto* f = s.frame(10, s.daemon.dir / "f.png");
  ASSERT_TRUE(f->outcome()->ok()) << diagnostics(f->outcome());
  EXPECT_EQ(f->render_key()->str(), at10);
}

// The present renderer's readback stream decodes to the raw frames bit for bit, from rendered and cached frames alike.
TEST(CacheJobsGpu, TheReadbackStreamIsTheRawFramesBitForBit) {
  if (!have_device()) GTEST_SKIP();
  Scene s;
  const auto* raw = s.render(s.daemon.dir / "raw", false, false);
  ASSERT_TRUE(raw->outcome()->ok());
  std::vector<std::uint8_t> want;
  for (int f = 0; f < 8; ++f) {
    char name[16];
    std::snprintf(name, sizeof name, "%06d.rgba", f);
    const auto b = bytes_of(s.daemon.dir / "raw" / "frames" / name);
    want.insert(want.end(), b.begin(), b.end());
  }
  const auto* plan = s.chunk_plan("present");
  ASSERT_TRUE(plan->outcome()->ok()) << diagnostics(plan->outcome());
  ASSERT_EQ(plan->chunks()->size(), 1u);
  int pass = 0;
  // No cache; the cache read but not written (a video's default: nothing stored); cold,
  // writing on request; warm, every frame uploaded.
  const std::pair<bool, bool> passes[] = {{false, false}, {true, false}, {true, true}, {true, false}};
  for (const auto& [cache, write] : passes) {
    SCOPED_TRACE("pass " + std::to_string(pass + 1));
    ++pass;
    const std::size_t before = s.entries();
    const fs::path dir = s.daemon.dir / ("video" + std::to_string(pass));  // a chunk that is there is not made again
    const auto* e = s.chunk_encode(*plan, dir, "present", "readback", cache, write);
    ASSERT_TRUE(e->outcome()->ok()) << diagnostics(e->outcome());
    EXPECT_EQ(e->frames(), 8u);
    EXPECT_EQ(e->backend_errors(), 0u);
    if (pass <= 2) EXPECT_EQ(s.entries(), before) << "a video without --cache-write wrote the cache";
    if (pass == 3) {
      EXPECT_EQ(s.entries(), before + 8);
    }
    if (pass == 4) EXPECT_EQ(e->rendered(), 0u);
    // Only the cold, writing pass reads frames back for entries; the readback sink's own copy is
    // not counted here.
    if (pass == 3) {
      EXPECT_EQ(e->cache_readback_bytes(), std::uint64_t(e->rendered()) * kW * kH * 4);
      EXPECT_GT(e->cache_readback_bytes(), 0u);
      EXPECT_EQ(e->readbacks(), e->rendered());
    } else {
      EXPECT_EQ(e->cache_readback_bytes(), 0u);
      EXPECT_EQ(e->readbacks(), 0u);
    }
    const fs::path out = dir / plan->chunks()->Get(0)->key()->str() / "stream.mkv";
    ASSERT_TRUE(fs::exists(out));
    const fs::path dec = s.daemon.dir / "decoded.rgba";
    const media::RunResult r = media::run(media::pinnedTool("ffmpeg"), {"-v", "error", "-y", "-i", out.string(),
                                                                         "-fps_mode", "passthrough", "-f", "rawvideo",
                                                                         "-pix_fmt", "rgba", dec.string()});
    ASSERT_EQ(r.status, 0) << r.err;
    EXPECT_TRUE(bytes_of(dec) == want) << "the lossless stream is not the raw frames";
  }
}

// The present renderer's hardware stream: on the zero-copy path (no cache) no frame byte is read on the CPU; with a
// warm cache every frame reaches the encoder through an upload. Both have every frame.
TEST(CacheJobsGpu, TheHardwareStreamOnTheZeroCopyPathAndFromTheCache) {
  if (!have_device()) GTEST_SKIP();
  Scene s(24);
  s.w = 320, s.h = 180;  // NVENC takes no 64x36
  const auto* plan = s.chunk_plan("present", "preview", "hardware");
  ASSERT_TRUE(plan->outcome()->ok()) << diagnostics(plan->outcome());
  ASSERT_EQ(plan->chunks()->size(), 1u);
  const auto stream = [&](const char* dir) { return s.daemon.dir / dir / plan->chunks()->Get(0)->key()->str() / "stream.hevc"; };
  const W::ChunkEncodeReply* e = nullptr;
  try {
    e = s.chunk_encode(*plan, s.daemon.dir / "cold", "present", "hardware");
  } catch (const JobError& x) {
    if (std::string(x.what()).find("no hardware sink") != std::string::npos && !std::getenv("PALLADION_REQUIRE_HARDWARE_ENCODER"))
      GTEST_SKIP() << x.what();
    throw;
  }
  ASSERT_TRUE(e->outcome()->ok()) << diagnostics(e->outcome());
  EXPECT_EQ(e->frames(), 24u);
  EXPECT_EQ(e->rendered(), 24u);
  EXPECT_EQ(e->frame_bytes_read_on_cpu(), 0u);
  EXPECT_EQ(e->cache_readback_bytes(), 0u);
  EXPECT_EQ(e->readbacks(), 0u);
  EXPECT_EQ(e->host_barriers(), 0u);
  EXPECT_GT(e->bitstream_bytes(), 0u);
  EXPECT_EQ(s.entries(), 0u);
  auto count = [&](const fs::path& f) {
    const media::RunResult r = media::run(media::pinnedTool("ffprobe"), {"-v", "error", "-select_streams", "v:0",
                                                                          "-count_frames", "-show_entries",
                                                                          "stream=nb_read_frames", "-of", "csv=p=0",
                                                                          f.string()});
    EXPECT_EQ(r.status, 0) << r.err;
    return std::atoi(r.out.c_str());
  };
  EXPECT_EQ(count(stream("cold")), 24);
  ASSERT_TRUE(s.render(s.daemon.dir / "r")->outcome()->ok());  // warms the cache
  const auto* w = s.chunk_encode(*plan, s.daemon.dir / "warm", "present", "hardware", true);
  ASSERT_TRUE(w->outcome()->ok()) << diagnostics(w->outcome());
  EXPECT_EQ(w->rendered(), 0u);
  EXPECT_EQ(w->cached(), 24u);
  EXPECT_EQ(count(stream("warm")), 24);
  EXPECT_EQ(w->backend_errors(), 0u);
}

// A sink that passes its first `pass` frames to the real one, then throws from record(), as the
// readback sink does when an allocation fails: the device's encoder is open at the throw.
class RecordThrows final : public media::FrameSink {
 public:
  RecordThrows(std::unique_ptr<media::FrameSink> inner, int pass) : inner_(std::move(inner)), pass_(pass) {}
  const media::VideoFormat& format() const override { return inner_->format(); }
  bool record(rhi::CommandEncoder& enc, rhi::Texture& target) override {
    if (pass_-- <= 0) throw std::runtime_error("test: record threw");
    return inner_->record(enc, target);
  }
  void submitted(rhi::SubmitSerial s) override { inner_->submitted(s); }
  bool finish() override { return inner_->finish(); }
  media::SinkStats stats() const override { return inner_->stats(); }
  std::string error() const override { return inner_->error(); }

 private:
  std::unique_ptr<media::FrameSink> inner_;
  int pass_;
};

// Sets the seam of the present renderer's chunks for one scope, cleared however the scope ends.
struct SinkSeam {
  explicit SinkSeam(palladion::daemon::jobs::detail::EncodeSinkWrapper w) {
    palladion::daemon::jobs::detail::encode_sink_wrapper() = std::move(w);
  }
  ~SinkSeam() { palladion::daemon::jobs::detail::encode_sink_wrapper() = nullptr; }
};

// Two squares after one another, 50 and 60 frames at 24 fps: beats further apart than the window (48), so two chunks.
std::vector<std::uint8_t> two_beats() {
  et::Package p(24);
  std::vector<std::uint32_t> beats;
  for (int i = 0; i < 2; ++i) {
    const std::uint32_t sq = p.path(0, et::unit_square());
    p.base(sq, S::PropertyId::FillColor, et::constant({0.2, 0.6, 1.0}));
    p.base(sq, S::PropertyId::FillOpacity, et::constant({1.0}));
    beats.push_back(p.frames(50 + 10 * i, i ? "second" : "first"));
    p.tween(sq, S::PropertyId::Translation, beats.back(), et::constant({-3, 0, 0}), et::constant({3, 0, 0}));
  }
  p.t().root = p.seq(beats);
  ir::Diagnostics d;
  std::optional<ir::BuiltPackage> built = ir::build_package(p.wire(), d);
  if (!built) throw std::runtime_error("the test package does not build: " + et::messages(d));
  return std::move(built->file);
}

// A request's look reaches the preset of either renderer, and with it every key: one asked for goes over the package's, so
// none asked for is a key of its own, and a name that is none is refused.
TEST(CacheJobsGpu, TheLookAskedForIsInThePresetKey) {
  if (!have_device()) GTEST_SKIP();
  Scene s;
  const auto plan = [&](const char* renderer, const char* look) {
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreateChunkPlanRequestDirect(b, schema_id(), s.pkg.c_str(), s.hash.c_str(),
                                             W::CreateRenderSettingsDirect(b, "preview", kW, kH, nullptr, 0, 0, look),
                                             "readback", renderer));
    return s.daemon.call<W::ChunkPlanReply>("chunk_plan", b);
  };
  for (const char* renderer : {"present", "loop"}) {
    SCOPED_TRACE(renderer);
    std::map<std::string, std::string> keys;
    for (const char* look : {"", "film", "vivid", "soft"}) {
      const auto* r = plan(renderer, look);
      ASSERT_TRUE(r->outcome()->ok()) << look << ": " << diagnostics(r->outcome());
      keys[look] = r->preset_key()->str();
    }
    std::set<std::string> apart;
    for (const auto& [look, key] : keys) apart.insert(key);
    EXPECT_EQ(apart.size(), 4u);
    expect_refused([&] { plan(renderer, "nope"); }, "no look \"nope\"");
  }
}

// A package's second plan is the first's, and reads no file: an unchanged shot costs a film nothing.
TEST(CacheJobsGpu, APlanMadeBeforeOpensNoPackage) {
  if (!have_device()) GTEST_SKIP();
  Scene s(two_beats());
  const auto plan = [&](const std::string& hash, std::uint32_t shutter_angle = 0) {
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreateChunkPlanRequestDirect(b, schema_id(), s.pkg.c_str(), hash.c_str(),
                                             W::CreateRenderSettingsDirect(b, "preview", kW, kH, nullptr, shutter_angle),
                                             "readback", "loop"));
    const auto* r = s.daemon.call<W::ChunkPlanReply>("chunk_plan", b);
    std::vector<std::string> chunks;
    if (r->outcome()->ok())
      for (const auto* c : *r->chunks()) chunks.push_back(std::to_string(c->first()) + " " + c->key()->str());
    else
      EXPECT_TRUE(has_code(r->outcome(), "PACKAGE_INVALID")) << diagnostics(r->outcome());
    return chunks;
  };
  const auto first = plan(s.hash);
  EXPECT_EQ(first.size(), 2u);  // cut at the beat
  fs::remove(s.pkg);
  EXPECT_EQ(plan(s.hash), first);
  EXPECT_TRUE(plan("").empty());           // without the hash the file has to say what it is
  EXPECT_TRUE(plan(s.hash, 180).empty());  // and another shutter's frames are described from it
}

// The chunk jobs (C7): a chunk made before the sink failed is kept, here and in the store, and the next request makes
// only the rest; a request that is not of this daemon's plan is refused and publishes nothing. By the present renderer,
// whose sink the seam wraps. A record() that throws leaves the device's encoder open unless the job submits it, and both
// backends refuse the next beginCommands while one is open, so that next request is also what shows that it did.
TEST(CacheJobsGpu, AFailedChunkLeavesTheOnesBeforeIt) {
  if (!have_device()) GTEST_SKIP();
  Scene s(two_beats());
  flatbuffers::FlatBufferBuilder pb;
  pb.Finish(W::CreateChunkPlanRequestDirect(pb, schema_id(), s.pkg.c_str(), s.hash.c_str(),
                                            W::CreateRenderSettingsDirect(pb, "preview", kW, kH), "readback", "present"));
  const auto* plan = s.daemon.call<W::ChunkPlanReply>("chunk_plan", pb);
  ASSERT_TRUE(plan->outcome()->ok()) << diagnostics(plan->outcome());
  EXPECT_EQ(plan->renderer()->str(), "present");
  ASSERT_EQ(plan->frame_keys()->size(), 110u * 32);
  ASSERT_EQ(plan->chunks()->size(), 2u);
  struct Spec {
    std::int64_t first, count;
    std::string key;
  };
  std::vector<Spec> specs;
  for (const auto* c : *plan->chunks()) specs.push_back({c->first(), c->count(), c->key()->str()});
  EXPECT_EQ(specs[1].first, 50);
  const std::string epoch = plan->render_epoch()->str();
  const fs::path out = s.daemon.dir / "work", store = s.daemon.dir / "cache" / "chunks";
  expect_refused([&] {
    flatbuffers::FlatBufferBuilder b;
    std::vector<flatbuffers::Offset<W::ChunkSpec>> v = {
        W::CreateChunkSpecDirect(b, specs[0].first, specs[0].count, specs[0].key.c_str())};
    b.Finish(W::CreateChunkEncodeRequestDirect(b, schema_id(), s.pkg.c_str(), s.hash.c_str(),
                                               W::CreateRenderSettingsDirect(b, "preview", kW, kH), "readback",
                                               epoch.c_str(), &v, out.c_str(), nullptr, false, false, "present"));
    s.daemon.call<W::ChunkEncodeReply>("chunk_encode", b);
  }, "cannot create");  // a directory that is gone is not made again
  fs::create_directories(out);
  const auto encode = [&](const std::vector<Spec>& chunks, const std::string& under) {
    flatbuffers::FlatBufferBuilder b;
    std::vector<flatbuffers::Offset<W::ChunkSpec>> v;
    for (const Spec& c : chunks) v.push_back(W::CreateChunkSpecDirect(b, c.first, c.count, c.key.c_str()));
    b.Finish(W::CreateChunkEncodeRequestDirect(b, schema_id(), s.pkg.c_str(), s.hash.c_str(),
                                               W::CreateRenderSettingsDirect(b, "preview", kW, kH), "readback",
                                               under.c_str(), &v, out.c_str(), store.c_str(), false, false, "present"));
    return s.daemon.call<W::ChunkEncodeReply>("chunk_encode", b);
  };
  const auto count = [](const fs::path& dir) {
    std::error_code ec;
    std::size_t n = 0;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) ++n;
    return n;
  };
  expect_refused([&] { encode(specs, std::string(64, '0')); }, "render epoch");
  expect_refused([&] { encode({{0, 111, specs[0].key}}, epoch); }, "not of its package's plan");
  expect_refused([&] { encode({{0, 50, specs[1].key}}, epoch); }, "are not those of chunk");
  EXPECT_EQ(count(out), 0u);
  EXPECT_FALSE(fs::exists(store));
  {
    int sinks = 0;  // one for each chunk: the second fails at its third frame
    SinkSeam seam([&](std::unique_ptr<media::FrameSink> inner) -> std::unique_ptr<media::FrameSink> {
      return std::make_unique<RecordThrows>(std::move(inner), sinks++ == 0 ? 1000 : 2);
    });
    expect_refused([&] { encode(specs, epoch); }, "test: record threw");
  }
  EXPECT_EQ(count(out), 1u);
  EXPECT_EQ(count(store / epoch.substr(0, 16)), 1u);
  fs::remove_all(out);
  fs::create_directories(out);  // another run's directory, the same store
  const auto* r = encode(specs, epoch);
  ASSERT_TRUE(r->outcome()->ok()) << diagnostics(r->outcome());
  ASSERT_EQ(r->done()->size(), 2u);
  EXPECT_TRUE(r->done()->Get(0)->found());
  EXPECT_FALSE(r->done()->Get(1)->found());
  EXPECT_EQ(r->done()->Get(1)->sources()->size(), 60u);
  EXPECT_EQ(r->frames(), 60u);
  EXPECT_EQ(r->backend_errors(), 0u);
  EXPECT_EQ(count(out), 2u);
  EXPECT_EQ(count(store / epoch.substr(0, 16)), 2u);
}

// Who draws a picture that somebody asks an idle daemon for: whom the request names, and else the loop, but the present
// renderer for what the loop refuses. The keys are those of who drew it.
TEST(CacheJobsGpu, APicturesRendererIsTheOneItNamesOrTheLoop) {
  if (!have_device()) GTEST_SKIP();
  Scene s;
  const fs::path out = s.daemon.dir / "a.png";
  for (const std::string by : {"", "present", "loop"}) {
    const auto* p = s.frame(3, out, true, by.c_str());
    ASSERT_TRUE(p->outcome()->ok()) << diagnostics(p->outcome());
    const std::string who = p->renderer()->str();
    EXPECT_EQ(who, by.empty() ? "loop" : by);
    EXPECT_EQ(p->render_key()->str(), s.keys({3}, who.c_str())->render_keys()->Get(0)->str());
    const auto* sheet = s.sheet(s.daemon.dir / "sheet.png", by.c_str());
    ASSERT_TRUE(sheet->outcome()->ok()) << diagnostics(sheet->outcome());
    EXPECT_EQ(sheet->renderer()->str(), who);
    EXPECT_EQ(sheet->rendered() + sheet->cached(), 4u);
  }
  const auto* refused = s.frame(3, out, true, "", "shared");  // the loop has no 3D view for this preset
  ASSERT_TRUE(refused->outcome()->ok()) << diagnostics(refused->outcome());
  EXPECT_EQ(refused->renderer()->str(), "present");
  EXPECT_THROW(s.frame(3, out, true, "loop", "shared"), std::exception);
  try {  // the present renderer has no such 2D function: the loop's reason stays
    s.frame(3, out, true, "", "shared", "coverage2d");
    ADD_FAILURE() << "drawn";
  } catch (const std::exception& e) {
    EXPECT_NE(std::string(e.what()).find("preset shared"), std::string::npos) << e.what();
  }
  EXPECT_THROW(s.frame(3, out, true, "another"), std::exception);
}

// What only the loop draws goes to it wherever nobody names a renderer: pictures, a video, and `render` with
// `keys`, which have to agree. The present renderer, asked for by name, still says what its frames' keys are (an author's
// first picture, drawn without the gradient, is compared by them) and refuses the frame that shows the gradient.
TEST(CacheJobsGpu, APackageThatOnlyTheLoopDrawsIsTheLoops) {
  if (!have_device()) GTEST_SKIP();
  Scene s(sliding_square(8, {}, true));
  const fs::path out = s.daemon.dir / "a.png";
  const auto* p = s.frame(3, out, true, "");
  ASSERT_TRUE(p->outcome()->ok()) << diagnostics(p->outcome());
  EXPECT_EQ(p->renderer()->str(), "loop");
  const std::string key = p->render_key()->str();
  EXPECT_EQ(s.keys({3})->render_keys()->Get(0)->str(), key);
  const auto* sheet = s.sheet(s.daemon.dir / "sheet.png", "");
  ASSERT_TRUE(sheet->outcome()->ok()) << diagnostics(sheet->outcome());
  EXPECT_EQ(sheet->renderer()->str(), "loop");
  const auto* all = s.render(s.daemon.dir / "all");
  ASSERT_TRUE(all->outcome()->ok()) << diagnostics(all->outcome());
  EXPECT_EQ(all->render_epoch()->str(), p->render_epoch()->str());
  const auto* plan = s.chunk_plan("");
  ASSERT_TRUE(plan->outcome()->ok()) << diagnostics(plan->outcome());
  EXPECT_EQ(plan->renderer()->str(), "loop");
  const auto* made = s.chunk_encode(*plan, s.daemon.dir / "chunks", "");
  ASSERT_TRUE(made->outcome()->ok()) << diagnostics(made->outcome());
  EXPECT_EQ(made->rendered(), 8u);
  const auto* named = s.keys({3}, "present");
  ASSERT_TRUE(named->outcome()->ok()) << diagnostics(named->outcome());
  EXPECT_NE(named->render_keys()->Get(0)->str(), key);
  try {
    const auto* drawn = s.frame(3, out);
    EXPECT_FALSE(drawn->outcome()->ok());
    EXPECT_NE(diagnostics(drawn->outcome()).find("painted by a gradient"), std::string::npos) << diagnostics(drawn->outcome());
  } catch (const std::exception& e) {
    EXPECT_NE(std::string(e.what()).find("painted by a gradient"), std::string::npos) << e.what();
  }
  // Where the loop refuses it, nobody draws it, and the author reads both reasons.
  try {
    const auto* drawn = s.frame(3, out, true, "", "shared");
    EXPECT_FALSE(drawn->outcome()->ok());
  } catch (const std::exception& e) {
    for (const char* why : {"painted by a gradient", "which only the frame loop draws", "preset shared"})
      EXPECT_NE(std::string(e.what()).find(why), std::string::npos) << why << ": " << e.what();
  }
  try {  // nor the files of a video
    EXPECT_FALSE(s.chunk_plan("", "shared")->outcome()->ok());
  } catch (const std::exception& e) {
    for (const char* why : {"painted by a gradient", "which only the frame loop draws", "preset shared"})
      EXPECT_NE(std::string(e.what()).find(why), std::string::npos) << why << ": " << e.what();
  }
}

// Surfaces of one function have one kernel, whatever each reads (SceneEvaluator::surface_inputs): two of them in a frame are
// each what it is alone, on both renderers.
TEST(CacheJobsGpu, TwoSurfacesOfOneFunctionAreEachWhatItReads) {
  if (!have_device()) GTEST_SKIP();
  using P = S::PropertyId;
  // The left half's surface by the first tracker, which grows, and the right half's by the second, which stands.
  const auto package = [](bool left, bool right, double stands = 1) {
    et::Package p;
    p.base(p.camera(), P::Translation, et::constant({0, 0, 6}));
    p.base(p.light(), P::Illuminance, et::constant({5}));
    const std::uint32_t all = p.frames(30);
    p.t().root = all;
    const auto time = p.b.time();
    for (const bool second : {false, true}) {
      if (!(second ? right : left)) continue;
      S::NodeKindUnion tracker;
      tracker.Set(S::TrackerT{});
      auto r = std::make_unique<S::ReadT>();
      r->node = p.add(std::move(tracker), 0, "Tracker");
      r->channel = S::ReadChannel::Property;
      r->property = P::Value;
      p.base(r->node, P::Value, et::constant({second ? stands : 0.2, 0}));
      if (!second) p.tween(r->node, P::Value, all, et::constant({0.2, 0}), et::constant({0.6, 0}));
      p.pkg->composition->reads.push_back(std::move(r));
      const auto size = p.b.read(std::uint32_t(p.pkg->composition->reads.size()) - 1);
      const auto u = p.b.param(0), v = p.b.param(1);
      const std::uint32_t n = p.surface(0, u * 1.5, (v - 1.0) * (size + 0.5), size * sin(u * 6.0 + time), 24);
      p.base(n, P::Translation, et::constant({second ? 1.0 : -2.5, 0, 0}));
      p.base(n, P::BaseColor, et::constant({0.8, 0.4, 0.2}));
      p.base(n, P::Roughness, et::constant({0.6}));
      p.pkg->composition->nodes[n]->kind.AsSurface()->double_sided = true;
    }
    return std::move(et::build(p)->file);
  };
  const auto pixels = [](const std::vector<std::uint8_t>& file, const char* renderer, const char* preset) {
    Scene s(file);
    const fs::path png = s.daemon.dir / "a.png", raw = s.daemon.dir / "a.rgb";
    const auto* f = s.frame(20, png, false, renderer, preset);
    EXPECT_TRUE(f->outcome()->ok()) << diagnostics(f->outcome());
    EXPECT_EQ(f->renderer()->str(), renderer);
    EXPECT_EQ(f->backend_errors(), 0u);
    const media::RunResult r = media::run(media::pinnedTool("ffmpeg"), {"-v", "error", "-y", "-i", png.string(), "-f", "rawvideo",
                                                                       "-pix_fmt", "rgb24", raw.string()});
    EXPECT_EQ(r.status, 0) << r.err;
    std::vector<std::uint8_t> out = bytes_of(raw);
    EXPECT_EQ(out.size(), std::size_t(kW) * kH * 3);
    out.resize(std::size_t(kW) * kH * 3);
    return out;
  };
  for (const char* renderer : {"present", "loop"})
    for (const char* preset : {"preview", "master-1080p"}) {
      SCOPED_TRACE(std::string(renderer) + ", " + preset);
      const auto left = pixels(package(true, false), renderer, preset), right = pixels(package(false, true), renderer, preset),
                 both = pixels(package(true, true), renderer, preset);
      std::size_t seen[2] = {}, wrong = 0;
      for (std::size_t i = 0; i < both.size(); ++i) {
        const bool second = i / 3 % kW >= kW / 2;
        seen[second] += (second ? right : left)[i] != 0;
        wrong += both[i] != (second ? right : left)[i];
        EXPECT_EQ(int((second ? left : right)[i]), 0) << "a surface reaches over the middle";
      }
      EXPECT_EQ(wrong, 0u);
      EXPECT_GT(seen[0], 200u);
      EXPECT_GT(seen[1], 200u);
      EXPECT_NE(pixels(package(false, true, 0.2), renderer, preset), right) << "what it reads doesn't show";
    }
}

// The frames of a chunk's file, each as its hash.
std::string frames_of(const fs::path& file, const fs::path& scratch) {
  const fs::path out = scratch / "frames.md5";
  const media::RunResult r = media::run(media::pinnedTool("ffmpeg"), {"-v", "error", "-y", "-i", file.string(), "-f", "framemd5", out.string()});
  EXPECT_EQ(r.status, 0) << r.err;
  return text_of(out);
}

// While the frame loop makes a video, it draws the pictures asked for beside it too, and neither changes the other: what a
// picture shows, and every frame of the video.
TEST(CacheJobsGpu, PicturesBesideTheLoopsVideoAreTheLoops) {
  if (!have_device()) GTEST_SKIP();
  Scene film(sliding_square(1500)), edit(two_beats());
  const auto* plan = film.chunk_plan("loop");
  ASSERT_TRUE(plan->outcome()->ok()) << diagnostics(plan->outcome());
  const fs::path beside = film.daemon.dir / "beside", alone = film.daemon.dir / "alone";
  fs::create_directories(beside);
  std::atomic<bool> over{false};
  const W::ChunkEncodeReply* made = nullptr;
  std::string failed;
  std::thread video([&] {
    try {
      made = film.chunk_encode(*plan, beside, "loop");
    } catch (const std::exception& e) {
      failed = e.what();
    }
    over = true;
  });
  while (!over && fs::is_empty(beside)) std::this_thread::yield();  // it makes its first chunk's file once it is in the loop
  std::map<std::int64_t, std::vector<std::uint8_t>> pictures;
  int during = 0;
  for (std::int64_t f = 0; !over || f < 3; f = (f + 1) % 100) {
    const fs::path out = edit.daemon.dir / "picture.png";
    const auto* p = edit.frame(f, out, true, "");
    EXPECT_TRUE(p->outcome()->ok()) << diagnostics(p->outcome());
    if (!p->outcome()->ok()) break;
    EXPECT_EQ(p->source()->str(), "rendered");
    EXPECT_EQ(p->render_epoch()->str(), plan->render_epoch()->str()) << "today's renderer drew it";
    EXPECT_EQ(p->renderer()->str(), "loop");
    EXPECT_EQ(p->backend_errors(), 0u);
    if (!over) ++during;
    if (const auto [at, fresh] = pictures.emplace(f, bytes_of(out)); !fresh) {
      EXPECT_EQ(bytes_of(out), at->second) << "frame " << f;
    }
  }
  video.join();
  ASSERT_EQ(failed, "");
  ASSERT_TRUE(made->outcome()->ok()) << diagnostics(made->outcome());
  EXPECT_GT(during, 1);
  std::printf("%d pictures beside %u frames\n", during, unsigned(made->rendered()));
  // A picture is compared by the keys of who drew it (`palladion preview`), also once the video is over. The rest of the
  // daemon's work stays today's renderer's, whose frames and keys are asked for apart.
  const auto* last = edit.frame(2, edit.daemon.dir / "picture.png", true, "");
  ASSERT_EQ(last->renderer()->str(), "loop") << "just after the video";
  EXPECT_EQ(edit.keys({2}, "loop")->render_keys()->Get(0)->str(), last->render_key()->str());
  const auto* range = edit.render(edit.daemon.dir / "range", false, true);
  ASSERT_TRUE(range->outcome()->ok()) << diagnostics(range->outcome());
  EXPECT_NE(range->render_epoch()->str(), plan->render_epoch()->str());
  EXPECT_EQ(edit.keys({2})->render_epoch()->str(), range->render_epoch()->str());
  EXPECT_THROW(edit.keys({2}, "another"), std::exception);
  film.chunk_encode(*plan, alone, "loop");
  // A Matroska file has an id of its own.
  const auto shown = [&](const fs::path& file) { return frames_of(file, film.daemon.dir); };
  std::size_t files = 0;
  for (const auto& e : fs::recursive_directory_iterator(alone))
    if (e.is_regular_file() && e.path().extension() == ".mkv") {
      ++files;
      EXPECT_EQ(shown(beside / fs::relative(e.path(), alone)), shown(e.path())) << e.path();
    }
  EXPECT_EQ(files, plan->chunks()->size());
}

// A film that is planned while it is drawn, left for another job after each chunk: the same request goes on from there, and
// at the end the keys, the chunks and every chunk's bytes are those of a film nobody interrupted. No chunk is made twice.
// x264's chunks have the same pictures, but not the same bytes: a key picture says which of two it is, in turn, and the count
// begins anew with each request.
void film_left_for_another_job(const std::string& kind) {
  Scene film(sliding_square(1500));
  const auto ask = [&](const fs::path& out) {
    flatbuffers::FlatBufferBuilder b;
    const std::vector refs{W::CreatePackageRefDirect(b, film.pkg.c_str(), film.hash.c_str())};
    const std::vector parts{W::CreateChunkPartDirect(b, 0), W::CreateChunkPartDirect(b, 0, 100, 700)};
    const auto set = W::CreateRenderSettingsDirect(b, "preview", 320, 180);
    const auto id = b.CreateString(schema_id()), sink = b.CreateString(kind), to = b.CreateString(out.string()), by = b.CreateString("loop");
    const auto rv = b.CreateVector(refs);
    const auto pv = b.CreateVector(parts);
    W::ChunkEncodeRequestBuilder q(b);
    q.add_jobs_schema(id), q.add_settings(set), q.add_sink(sink), q.add_out(to), q.add_renderer(by), q.add_packages(rv), q.add_parts(pv);
    b.Finish(q.Finish());
    fs::create_directories(out);
    return film.daemon.call<W::ChunkEncodeReply>("chunk_encode", b);
  };
  const auto files = [](const fs::path& in) {
    std::map<std::string, std::vector<std::uint8_t>> all;
    for (const auto& e : fs::recursive_directory_iterator(in))
      if (e.is_regular_file() && e.path().stem() == "stream") all[fs::relative(e.path(), in).string()] = bytes_of(e.path());
    return all;
  };
  const W::ChunkEncodeReply* whole = nullptr;
  try {
    whole = ask(film.daemon.dir / "alone");
  } catch (const JobError& x) {
    if (std::string(x.what()).find("no hardware sink") != std::string::npos && !std::getenv("PALLADION_REQUIRE_HARDWARE_ENCODER"))
      GTEST_SKIP() << x.what();
    throw;
  }
  ASSERT_TRUE(whole->outcome()->ok()) << diagnostics(whole->outcome());
  if (whole->by_plans() && !std::getenv("PALLADION_REQUIRE_HARDWARE_ENCODER")) GTEST_SKIP() << "no hardware sink";
  ASSERT_FALSE(whole->unfinished());
  EXPECT_EQ(whole->frame_bytes_read_on_cpu() == 0, kind == "hardware");
  film.daemon.waiting = [] { return palladion::daemon::Waiting::Edit; };
  std::set<std::string> made;
  const W::ChunkEncodeReply* last = nullptr;
  int requests = 0;
  do {
    last = ask(film.daemon.dir / "left");
    ASSERT_TRUE(last->outcome()->ok()) << diagnostics(last->outcome());
    ASSERT_FALSE(last->by_plans());
    for (const auto* c : *last->done()) EXPECT_TRUE(made.insert(c->key()->str()).second) << "made twice";
  } while (last->unfinished() && ++requests < 100);
  EXPECT_GT(requests, 0) << "it left for nobody";
  EXPECT_FALSE(last->unfinished());
  EXPECT_EQ(made.size(), whole->done()->size());
  ASSERT_EQ(last->parts()->size(), 2u);
  for (std::uint32_t i = 0; i < 2; ++i) {
    const auto *a = whole->parts()->Get(i), *b = last->parts()->Get(i);
    EXPECT_TRUE(std::ranges::equal(*a->frame_keys(), *b->frame_keys())) << i;
    ASSERT_EQ(a->chunks()->size(), b->chunks()->size()) << i;
    for (std::uint32_t k = 0; k < a->chunks()->size(); ++k) {
      EXPECT_EQ(a->chunks()->Get(k)->key()->str(), b->chunks()->Get(k)->key()->str());
      EXPECT_EQ(a->chunks()->Get(k)->first(), b->chunks()->Get(k)->first());
    }
  }
  const auto alone = files(film.daemon.dir / "alone");
  EXPECT_EQ(alone.size(), made.size());
  const auto left = files(film.daemon.dir / "left");
  if (kind == "hardware") EXPECT_TRUE(alone == left) << "a chunk has other bytes";
  if (kind == "x264") {
    EXPECT_TRUE(std::ranges::equal(std::views::keys(alone), std::views::keys(left)));
    for (const auto& [name, _] : alone)
      EXPECT_EQ(frames_of(film.daemon.dir / "alone" / name, film.daemon.dir), frames_of(film.daemon.dir / "left" / name, film.daemon.dir)) << name;
  }
}
TEST(CacheJobsGpu, AFilmLeftForAnotherJobIsFinishedByTheRequestsAfterIt) {
  if (!have_device()) GTEST_SKIP();
  film_left_for_another_job("hardware");
}
#ifdef __APPLE__
TEST(CacheJobsGpu, AnX264FilmLeftForAnotherJobIsFinishedByTheRequestsAfterIt) {
  if (!have_device()) GTEST_SKIP();
  film_left_for_another_job("x264");
}
#endif

// A sink that cannot be made fails the job, by either kind's name, and leaves nothing of a chunk behind.
TEST(CacheJobsGpu, ASinkThatCannotBeMadeLeavesNothing) {
  if (!have_device()) GTEST_SKIP();
  Scene s;
  for (const char* sink : {"hardware", "readback"}) {
    SCOPED_TRACE(sink);
    const auto* plan = s.chunk_plan("present", "preview", sink);
    ASSERT_TRUE(plan->outcome()->ok()) << diagnostics(plan->outcome());
    const fs::path out = s.daemon.dir / sink;
    SinkSeam seam([](std::unique_ptr<media::FrameSink>) { return std::unique_ptr<media::FrameSink>(); });
    expect_refused([&] { s.chunk_encode(*plan, out, "present", sink); }, std::string("no ") + sink + " sink");
    EXPECT_TRUE(fs::is_empty(out));
  }
}

}  // namespace
