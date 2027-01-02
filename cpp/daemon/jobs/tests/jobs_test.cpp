// palladiond's K9 jobs driven in process (register_jobs), on requests the daemon must refuse
// before it opens a device: a package file that no longer holds the package the request names,
// a package whose scene has no frame, a blob table the build path would refuse, a sheet too
// large to allocate, a frame descriptor that names no frame of the scene (keys and frame), an
// output of another aspect than the frame.
#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <thread>
#include <utility>
#include <vector>

#include <flatbuffers/flatbuffers.h>

#include "chunk_path.h"
#include "frame_files.h"
#include "frame_keys.h"
#include "jobs_fixture.h"
#include "mixed.h"
#include "opened_packages.h"
#include "palladion/daemon/jobs/build.h"
#include "palladion/graph/key.h"
#include "palladion/ir/keys.h"
#include "palladion/scene/frame_program.h"
#include "squeeze.h"

namespace {

using namespace palladion::daemon::jobs::test;
using palladion::daemon::Bytes;
using palladion::daemon::JobRegistry;
using palladion::daemon::Lane;
using palladion::daemon::Patient;
using palladion::daemon::jobs::register_jobs;
using palladion::daemon::jobs::detail::mixed_key;
using palladion::daemon::jobs::detail::scene_name;

// The names a run of a script gives the package of its first picture and the scene's (python/palladion/runner/first.py).
TEST(Jobs, APackagesSceneKeepsItsNameThroughEdits) {
  EXPECT_EQ(scene_name("/a/scene.out/scene.pldn"), "/a/scene.out/scene.pldn");
  EXPECT_EQ(scene_name("/a/scene.out/.scene.4711.frame.pldn"), "/a/scene.out/scene.pldn");
  EXPECT_EQ(scene_name("/a/film.out/.film.intro.12.frame.pldn"), "/a/film.out/film.intro.pldn");
  for (const char* other : {"/a/.frame.pldn", "/a/.12.frame.pldn", "/a/..12.frame.pldn", "/a/.scene.x1.frame.pldn", "/a/scene.12.frame.pldn"})
    EXPECT_EQ(scene_name(other), other);
}

TEST(Jobs, AMasterShortOfOthersMemorySaysSoNowAndThenAndOnceWhenItIsOver) {
  using palladion::daemon::jobs::detail::Squeeze;
  constexpr std::uint64_t kGb = 1000000000, kLimit = 12 * kGb;
  const Squeeze::Time t{};
  const auto s = [&](int k) { return t + std::chrono::seconds(k); };
  Squeeze q;
  EXPECT_FALSE(q.look(kLimit, 11 * kGb, 11 * kGb, s(0)));  // full, and by its own frames
  EXPECT_FALSE(q.look(kLimit, 2 * kGb, kGb, s(5)));        // little, and enough for it
  EXPECT_FALSE(q.look(kLimit, 2 * kGb, 2 * kGb, s(6)));    // for a moment
  EXPECT_FALSE(q.look(kLimit, 2 * kGb, kGb, s(7)));
  EXPECT_FALSE(q.look(kLimit, 2 * kGb, kGb, s(8)));
  EXPECT_FALSE(q.look(kLimit, 2 * kGb, 2 * kGb, s(8)));
  EXPECT_FALSE(q.look(kLimit, 2 * kGb, 2 * kGb, s(9)));
  const auto told = q.look(kLimit, 2 * kGb, 2 * kGb, s(10));
  ASSERT_TRUE(told);
  EXPECT_NE(told->find("share 2.0 GB, not 12.0"), std::string::npos) << *told;
  EXPECT_FALSE(q.look(kLimit, 2 * kGb, 2 * kGb, s(20)));
  EXPECT_FALSE(q.look(kLimit, 2 * kGb, 2 * kGb, s(609)));
  const auto still = q.look(kLimit, 2 * kGb, 2 * kGb, s(610));
  ASSERT_TRUE(still);
  EXPECT_TRUE(still->starts_with("still waits for memory")) << *still;
  EXPECT_FALSE(q.look(kLimit, 13 * kGb / 2, 2 * kGb, s(611)));  // it wavers about half
  const auto over = q.look(kLimit, 9 * kGb, 2 * kGb, s(612));
  ASSERT_TRUE(over);
  EXPECT_NE(over->find("goes on: its frames have 9.0 GB"), std::string::npos) << *over;
  EXPECT_FALSE(q.look(kLimit, 9 * kGb, 2 * kGb, s(613)));
}

// One frame at a time, each of 0.7 of what there is or of more than that, with nothing held between two of them.
TEST(Jobs, AMasterThatDrawsOneFrameAtATimeForWantOfMemorySaysSo) {
  using palladion::daemon::jobs::detail::Squeeze;
  constexpr std::uint64_t kMb = 1000000, kLimit = 12000 * kMb;
  for (const std::uint64_t bound : {5800 * kMb, 1800 * kMb}) {
    Squeeze q;
    int told = 0;
    for (int ms = 0; ms < 5000; ms += 5)
      told += q.look(kLimit, bound, ms % 500 < 20 ? 0 : 4160 * kMb, Squeeze::Time{} + std::chrono::milliseconds(ms)).has_value();
    EXPECT_EQ(told, 1) << bound;
  }
}

TEST(Jobs, AJobThatFindsNoRoomBesideOthersSaysForWhatItWaitsAndWhoHoldsIt) {
  using namespace std::chrono_literals;
  using palladion::daemon::jobs::detail::Crowded;
  Crowded c;
  const Crowded::Time t{};
  const Crowded::Wait wait{2'100'000'000, 22'300'000'000, 24'200'000'000, std::chrono::seconds(600)};
  int asked = 0;
  const auto who = [&] { return ++asked, std::string("python3 (pid 41) 19.0 GB"); };
  EXPECT_FALSE(c.look({}, who, t));
  EXPECT_EQ(c.gave_up(), "");
  const auto told = c.look(wait, who, t + 1s);
  ASSERT_TRUE(told);
  EXPECT_EQ(*told, "waits for memory: a frame needs 2.1 GB of the GPU's, and other programs hold 22.3 of its 24.2 GB (python3 (pid 41) 19.0 GB); "
                   "it gives up 600 s after it began to wait");
  EXPECT_FALSE(c.look(wait, who, t + 60s));
  EXPECT_EQ(asked, 1);
  const auto still = c.look(wait, who, t + 61s);
  ASSERT_TRUE(still);
  EXPECT_TRUE(still->starts_with("still waits for memory")) << *still;
  EXPECT_EQ(c.gave_up(), "a frame needs 2.1 GB of the GPU's memory, and for 600 s other programs held 22.3 of its 24.2 GB (python3 (pid 41) 19.0 GB)");
  EXPECT_TRUE(c.look({}, who, t + 62s));
  EXPECT_FALSE(c.look({}, who, t + 63s));
}

TEST(Jobs, AChangedPackageIsRefusedAndNothingIsWritten) {
  Daemon daemon;
  const fs::path pkg = daemon.dir / "scene.pldn";
  const std::string old_hash = write_package(pkg, sliding_square(6));
  const std::string new_hash = write_package(pkg, sliding_square(8));
  ASSERT_NE(old_hash, new_hash);

  const fs::path out = daemon.dir / "render";
  flatbuffers::FlatBufferBuilder b;
  b.Finish(W::CreateRenderRequestDirect(b, schema_id(), pkg.c_str(), 0, out.c_str(), nullptr, true, false,
                                        old_hash.c_str()));
  const auto* r = daemon.call<W::RenderReply>("render", b);
  EXPECT_FALSE(r->outcome()->ok());
  EXPECT_TRUE(has_code(r->outcome(), "PACKAGE_CHANGED"));
  EXPECT_NE(diagnostics(r->outcome()).find(new_hash), std::string::npos) << "the message names the file's hash";
  EXPECT_FALSE(fs::exists(out)) << "a refused render wrote something";

  // The same for every job that names a package, and for a request that names no hash.
  for (const std::string& hash : {old_hash, std::string()}) {
    flatbuffers::FlatBufferBuilder l;
    l.Finish(W::CreateLintRequestDirect(l, schema_id(), pkg.c_str(), hash.c_str()));
    EXPECT_TRUE(has_code(daemon.call<W::LintReply>("lint", l)->outcome(), "PACKAGE_CHANGED")) << hash;
    flatbuffers::FlatBufferBuilder k;
    k.Finish(W::CreateBlobsRequestDirect(k, schema_id(), pkg.c_str(), hash.c_str()));
    EXPECT_TRUE(has_code(daemon.call<W::BlobsReply>("blobs", k)->outcome(), "PACKAGE_CHANGED")) << hash;
  }
  flatbuffers::FlatBufferBuilder ok;
  ok.Finish(W::CreateLintRequestDirect(ok, schema_id(), pkg.c_str(), new_hash.c_str()));
  EXPECT_TRUE(daemon.call<W::LintReply>("lint", ok)->outcome()->ok());
}

// Samples of 10 bits are the loop's hardware sink's alone: asked of another by name, refused before a device is opened.
TEST(Jobs, TenBitVideoIsRefusedWhereNothingWritesIt) {
  Daemon daemon;
  const fs::path pkg = daemon.dir / "scene.pldn";
  const std::string hash = write_package(pkg, sliding_square(6));
  const auto plan = [&](const char* sink, std::uint8_t bits, const char* renderer) {
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreateChunkPlanRequestDirect(b, schema_id(), pkg.c_str(), hash.c_str(), 0, sink, renderer, false, 0, 0, bits));
    daemon.call<W::ChunkPlanReply>("chunk_plan", b);
  };
  expect_refused([&] { plan("hardware", 10, "present"); }, "the present renderer draws samples of 8 bits");
  expect_refused([&] { plan("readback", 10, "loop"); }, "only the hardware sink");
  expect_refused([&] { plan("hardware", 12, ""); }, "8 or 10 bits, not 12");
}

// The x264 sink is the frame loop's, of 8 bits, on macOS: asked for otherwise it is refused before a device is opened.
TEST(Jobs, AnX264VideoIsRefusedWhereNothingWritesIt) {
  Daemon daemon;
  const fs::path pkg = daemon.dir / "scene.pldn";
  const std::string hash = write_package(pkg, sliding_square(6));
  const auto plan = [&](std::uint8_t bits, const char* renderer) {
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreateChunkPlanRequestDirect(b, schema_id(), pkg.c_str(), hash.c_str(), 0, "x264", renderer, false, 0, 0, bits));
    daemon.call<W::ChunkPlanReply>("chunk_plan", b);
  };
#ifdef __APPLE__
  expect_refused([&] { plan(10, "loop"); }, "only the hardware sink");
  expect_refused([&] { plan(0, "present"); }, "the x264 sink takes the frame loop's pictures alone");
#else
  expect_refused([&] { plan(0, ""); }, "the x264 sink is for previews on macOS");
#endif
}

// Another output than sRGB is a finished video's, of 10 bits, by the frame loop: whatever else is asked for is refused by
// name before a device is opened, and nothing falls back to sRGB.
TEST(Jobs, AnotherOutputThanSrgbIsRefusedWhereNothingMakesIt) {
  Daemon daemon;
  const fs::path pkg = daemon.dir / "scene.pldn", out = daemon.dir / "render";
  const std::string hash = write_package(pkg, sliding_square(6));
  const auto settings = [](flatbuffers::FlatBufferBuilder& b, const char* output) {
    return W::CreateRenderSettingsDirect(b, "preview", 0, 0, nullptr, 0, 0, nullptr, output);
  };
  const auto plan = [&](const char* output, const char* sink, std::uint8_t bits, const char* renderer, bool cache_write = false) {
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreateChunkPlanRequestDirect(b, schema_id(), pkg.c_str(), hash.c_str(), settings(b, output), sink,
                                             renderer, cache_write, 0, 0, bits));
    daemon.call<W::ChunkPlanReply>("chunk_plan", b);
  };
  for (const std::string output : {"Rec.709", "Display P3", "PQ"}) {
    SCOPED_TRACE(output);
    const char* o = output.c_str();
    const std::string video = "FRAME_OUTPUT_TRANSFORM_UNAVAILABLE: a video in " + output + " ";
    expect_refused([&] { plan(o, "hardware", 8, ""); }, video + "has samples of 10 bits, not 8");
    expect_refused([&] { plan(o, "readback", 0, ""); }, video + "comes from the hardware sink");
    expect_refused([&] { plan(o, "hardware", 0, "present"); }, video + "is the frame loop's to draw");
    expect_refused([&] { plan(o, "hardware", 0, "", true); }, video + "fills no frame cache");
    const std::string other = "FRAME_OUTPUT_TRANSFORM_UNAVAILABLE: " + output + " is for a finished video";
    flatbuffers::FlatBufferBuilder r;
    r.Finish(W::CreateRenderRequestDirect(r, schema_id(), pkg.c_str(), settings(r, o), out.c_str(), nullptr, true, false, hash.c_str()));
    expect_refused([&] { daemon.call<W::RenderReply>("render", r); }, other);
    flatbuffers::FlatBufferBuilder s;
    s.Finish(W::CreateSheetRequestDirect(s, schema_id(), pkg.c_str(), settings(s, o), out.c_str(), 12, 4, 480, hash.c_str()));
    expect_refused([&] { daemon.call<W::SheetReply>("sheet", s); }, other);
    flatbuffers::FlatBufferBuilder f;
    f.Finish(W::CreateFrameRequestDirect(f, schema_id(), pkg.c_str(), hash.c_str(), settings(f, o), 0, out.c_str()));
    expect_refused([&] { daemon.call<W::FrameReply>("frame", f); }, other);
  }
  expect_refused([&] { plan("HLG", "hardware", 0, ""); }, "no output \"HLG\"");
  EXPECT_FALSE(fs::exists(out));
}

// The light of a picture is a word that there is, and the quick one leaves out what all the light is asked for to follow.
TEST(Jobs, ALightThatThereIsNoneOfIsRefused) {
  Daemon daemon;
  const fs::path pkg = daemon.dir / "scene.pldn", out = daemon.dir / "render";
  const std::string hash = write_package(pkg, sliding_square(6));
  for (const auto& [light, samples, why] : {std::tuple{"fast", 0u, "no light \"fast\": full, quick, plain"}, std::tuple{"all", 0u, "no light \"all\""},
                                            std::tuple{"quick", 16u, "light: \"quick\" leaves light out"}, std::tuple{"plain", 16u, "light: \"plain\" leaves light out"}}) {
    SCOPED_TRACE(why);
    const auto settings = [&](flatbuffers::FlatBufferBuilder& b) {
      return W::CreateRenderSettingsDirect(b, "preview", 0, 0, nullptr, 0, 0, nullptr, nullptr, nullptr, nullptr, samples, light);
    };
    flatbuffers::FlatBufferBuilder f, r, p;
    f.Finish(W::CreateFrameRequestDirect(f, schema_id(), pkg.c_str(), hash.c_str(), settings(f), 0, out.c_str()));
    expect_refused([&] { daemon.call<W::FrameReply>("frame", f); }, why);
    r.Finish(W::CreateRenderRequestDirect(r, schema_id(), pkg.c_str(), settings(r), out.c_str(), nullptr, true, false, hash.c_str()));
    expect_refused([&] { daemon.call<W::RenderReply>("render", r); }, why);
    p.Finish(W::CreateChunkPlanRequestDirect(p, schema_id(), pkg.c_str(), hash.c_str(), settings(p)));
    expect_refused([&] { daemon.call<W::ChunkPlanReply>("chunk_plan", p); }, why);
  }
  EXPECT_FALSE(fs::exists(out));
}

// Nor does the present renderer draw with a 2D function that only the loop has.
TEST(Jobs, ThePresentRendererRefusesAnother2DFunction) {
  Daemon daemon;
  const fs::path pkg = daemon.dir / "scene.pldn", out = daemon.dir / "render";
  const std::string hash = write_package(pkg, sliding_square(6));
  flatbuffers::FlatBufferBuilder b;
  b.Finish(W::CreateRenderRequestDirect(b, schema_id(), pkg.c_str(), W::CreateRenderSettingsDirect(b, "preview", 0, 0, "coverage2d"),
                                        out.c_str(), nullptr, true, false, hash.c_str()));
  expect_refused([&] { daemon.call<W::RenderReply>("render", b); }, "PALLADION_2D=coverage2d");
  EXPECT_FALSE(fs::exists(out / "frames.json"));
}

TEST(Jobs, AVideosRendererIsOneOfTheTwo) {
  Daemon daemon;
  const fs::path pkg = daemon.dir / "scene.pldn";
  const std::string hash = write_package(pkg, sliding_square(6));
  flatbuffers::FlatBufferBuilder b;
  b.Finish(W::CreateChunkPlanRequestDirect(b, schema_id(), pkg.c_str(), hash.c_str(),
                                           W::CreateRenderSettingsDirect(b, "preview"), "readback", "fast"));
  expect_refused([&] { daemon.call<W::ChunkPlanReply>("chunk_plan", b); }, "renderer fast is not");
}

// One build holds both renderers, and the epoch is the chunk store's directory: equal inputs still give two.
TEST(Jobs, TheTwoRenderersEpochsAreNeverEqual) {
  const ir::Hash one = ir::blake3(std::span<const std::uint8_t>());
  const ir::DeviceFingerprint device{S::Backend::Vulkan, "adapter", "driver"};
  EXPECT_NE(ir::render_epoch({one, one, one, device}),
            palladion::graph::render_epoch({one, one, one, ir::device_fingerprint_hash(device), one}));
}

TEST(Jobs, AFramelessPackageIsRefusedByEveryFrameJob) {
  Daemon daemon;
  const fs::path pkg = daemon.dir / "empty.pldn";
  const std::string hash = write_package(pkg, sliding_square(0));
  const fs::path out = daemon.dir / "out";
  flatbuffers::FlatBufferBuilder d;
  d.Finish(W::CreateDumpRequestDirect(d, schema_id(), pkg.c_str(), out.c_str(), nullptr, hash.c_str()));
  expect_refused([&] { daemon.call<W::DumpReply>("dump", d); }, "no frames");
  flatbuffers::FlatBufferBuilder s;
  s.Finish(W::CreateSheetRequestDirect(s, schema_id(), pkg.c_str(), 0, out.c_str(), 12, 4, 480, hash.c_str()));
  expect_refused([&] { daemon.call<W::SheetReply>("sheet", s); }, "no frames");
  flatbuffers::FlatBufferBuilder r;
  r.Finish(W::CreateRenderRequestDirect(r, schema_id(), pkg.c_str(), 0, out.c_str(), nullptr, true, false, hash.c_str()));
  expect_refused([&] { daemon.call<W::RenderReply>("render", r); }, "no frames");
  const std::vector<std::uint32_t> at = {0, 0};
  flatbuffers::FlatBufferBuilder p;
  p.Finish(W::CreatePickRequestDirect(p, schema_id(), pkg.c_str(), 0, 0, &at, hash.c_str()));
  expect_refused([&] { daemon.call<W::PickReply>("pick", p); }, "no frames");
  EXPECT_FALSE(fs::exists(out));
}

// Whether the outcome's diagnostics (JSON lines) carry `text` in a message.
bool says(const std::string& diagnostics, std::string text) {
  for (std::size_t i = 0; (i = text.find('"', i)) != std::string::npos; i += 2) text.insert(i, 1, '\\');
  return diagnostics.find(text) != std::string::npos;
}

// An unknown anchor or an index off the grid fails keys with FRAME_UNRESOLVED before the
// device is opened (this test has none), each refused descriptor named, nothing clamped.
TEST(Jobs, KeysRefusesADescriptorThatNamesNoFrame) {
  Daemon daemon;
  const fs::path pkg = daemon.dir / "clip.pldn";
  const std::string hash = write_package(pkg, square_with_clip());
  auto keys = [&](auto make) {
    flatbuffers::FlatBufferBuilder b;
    const std::vector<flatbuffers::Offset<W::FrameDescriptor>> frames = make(b);
    b.Finish(W::CreateKeysRequestDirect(b, schema_id(), pkg.c_str(), W::CreateRenderSettingsDirect(b, "preview", 64, 36),
                                        &frames, hash.c_str()));
    return daemon.call<W::KeysReply>("keys", b);
  };
  const auto* unknown = keys([](auto& b) {
    return std::vector{at_anchor(b, "shots/other", W::FrameEdge::Start, 0)};
  });
  EXPECT_FALSE(unknown->outcome()->ok());
  EXPECT_TRUE(has_code(unknown->outcome(), "FRAME_UNRESOLVED"));
  EXPECT_TRUE(says(diagnostics(unknown->outcome()), "anchor \"shots/other\" (start, offset 0): no generated clip of "
                                                    "the scene has this key; the scene has 30 frames"))
      << diagnostics(unknown->outcome());
  EXPECT_FALSE(unknown->frames());

  // Off the grid either way, through the anchor and the index form, each named; the good one
  // beside them does not let the job through.
  const auto* off = keys([](auto& b) {
    return std::vector{at_anchor(b, "shots/mid", W::FrameEdge::Start, -11), at_anchor(b, "shots/mid", W::FrameEdge::End, 10),
                       at_index(b, 30), at_index(b, 5)};
  });
  const std::string m = diagnostics(off->outcome());
  EXPECT_FALSE(off->outcome()->ok());
  EXPECT_TRUE(says(m, "anchor \"shots/mid\" (start, offset -11) reaches frame -1, outside the scene's 30 frames (0 to 29)"))
      << m;
  EXPECT_TRUE(says(m, "anchor \"shots/mid\" (end, offset 10) reaches frame 30, outside the scene's 30 frames")) << m;
  EXPECT_TRUE(says(m, "frame 30 is outside the scene's 30 frames")) << m;
}

// A descriptor that holds both forms, or an edge the schema does not name, names no frame
// unambiguously: refused, not read as one of them.
TEST(Jobs, KeysRefusesAnAmbiguousDescriptor) {
  Daemon daemon;
  const fs::path pkg = daemon.dir / "clip.pldn";
  const std::string hash = write_package(pkg, square_with_clip());
  auto keys = [&](flatbuffers::Offset<W::FrameDescriptor> (*make)(flatbuffers::FlatBufferBuilder&)) {
    flatbuffers::FlatBufferBuilder b;
    const std::vector<flatbuffers::Offset<W::FrameDescriptor>> frames{make(b)};
    b.Finish(W::CreateKeysRequestDirect(b, schema_id(), pkg.c_str(), W::CreateRenderSettingsDirect(b, "preview", 64, 36),
                                        &frames, hash.c_str()));
    daemon.call<W::KeysReply>("keys", b);
  };
  expect_refused([&] { keys([](auto& b) { return W::CreateFrameDescriptorDirect(b, 3, "shots/mid"); }); }, "both forms");
  expect_refused([&] { keys([](auto& b) { return W::CreateFrameDescriptorDirect(b, 0, "shots/mid", W::FrameEdge(7)); }); },
                 "an edge the jobs schema does not name");
  expect_refused([&] { keys([](auto& b) { return W::CreateFrameDescriptor(b, 3, 0, W::FrameEdge::End); }); },
                 "index form holds an edge or an offset");
}

// The frame job checks its index with the same resolver, before the device.
TEST(Jobs, FrameRefusesAnIndexOffTheGrid) {
  Daemon daemon;
  const fs::path pkg = daemon.dir / "clip.pldn";
  const std::string hash = write_package(pkg, square_with_clip());
  const fs::path out = daemon.dir / "f.png";
  for (std::int64_t f : {std::int64_t{30}, std::int64_t{-1}}) {
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreateFrameRequestDirect(b, schema_id(), pkg.c_str(), hash.c_str(),
                                         W::CreateRenderSettingsDirect(b, "preview", 64, 36), f, out.c_str()));
    const auto* r = daemon.call<W::FrameReply>("frame", b);
    EXPECT_FALSE(r->outcome()->ok());
    EXPECT_TRUE(has_code(r->outcome(), "FRAME_UNRESOLVED")) << diagnostics(r->outcome());
    EXPECT_NE(diagnostics(r->outcome()).find("frame " + std::to_string(f) + " is outside the scene's 30 frames"),
              std::string::npos);
  }
  EXPECT_FALSE(fs::exists(out));

  // A frameless scene: frame 0 is off its grid, for frame and keys alike.
  const fs::path empty = daemon.dir / "empty.pldn";
  const std::string empty_hash = write_package(empty, sliding_square(0));
  flatbuffers::FlatBufferBuilder b;
  b.Finish(W::CreateFrameRequestDirect(b, schema_id(), empty.c_str(), empty_hash.c_str(),
                                       W::CreateRenderSettingsDirect(b, "preview", 64, 36), 0, out.c_str()));
  const auto* r = daemon.call<W::FrameReply>("frame", b);
  EXPECT_TRUE(says(diagnostics(r->outcome()), "frame 0 is outside the scene's 0 frames: it plays and waits for no time at all, and `scene.wait(1)` holds it"))
      << diagnostics(r->outcome());
  flatbuffers::FlatBufferBuilder k;
  const std::vector<flatbuffers::Offset<W::FrameDescriptor>> frames{at_index(k, 0)};
  k.Finish(W::CreateKeysRequestDirect(k, schema_id(), empty.c_str(), W::CreateRenderSettingsDirect(k, "preview", 64, 36),
                                      &frames, empty_hash.c_str()));
  const auto* kr = daemon.call<W::KeysReply>("keys", k);
  EXPECT_TRUE(says(diagnostics(kr->outcome()), "frame 0 is outside the scene's 0 frames")) << diagnostics(kr->outcome());
}

// #360: an output of another aspect than the package's frame is refused from the request, before
// the device is opened (this test has none), a renderer is made or anything is written: an old
// manifest stays as it was. Every job that renders, and keys, whose render keys would name a
// render that is refused. The preset's own size is held to the frame as a given one is.
TEST(Jobs, AnOutputOfAnotherAspectThanTheFrameIsRefusedBeforeTheDevice) {
  Daemon daemon;
  const fs::path pkg = daemon.dir / "scene.pldn";
  const std::string hash = write_package(pkg, sliding_square(6));  // 16:9
  const fs::path out = daemon.dir / "render";
  fs::create_directories(out);
  { std::ofstream(out / "frames.json") << "the old manifest"; }
  auto settings = [](flatbuffers::FlatBufferBuilder& b) { return W::CreateRenderSettingsDirect(b, "preview", 64, 64); };
  auto refused = [&](auto&& call, const char* job) {
    try {
      call();
      ADD_FAILURE() << job << ": a 64x64 output of a 16:9 frame was not refused";
    } catch (const JobError& e) {
      const std::string m = e.what();
      EXPECT_NE(m.find("64x64 (aspect 1.0000)"), std::string::npos) << job << ": " << m;
      EXPECT_NE(m.find("frame's aspect 1.7778"), std::string::npos) << job << ": " << m;
    }
  };
  flatbuffers::FlatBufferBuilder r;
  r.Finish(W::CreateRenderRequestDirect(r, schema_id(), pkg.c_str(), settings(r), out.c_str(), nullptr, true, false,
                                        hash.c_str()));
  refused([&] { daemon.call<W::RenderReply>("render", r); }, "render");
  std::ifstream manifest(out / "frames.json");
  EXPECT_EQ(std::string(std::istreambuf_iterator<char>(manifest), {}), "the old manifest");
  EXPECT_FALSE(fs::exists(out / "frames"));

  const fs::path file = daemon.dir / "file";
  flatbuffers::FlatBufferBuilder s;
  s.Finish(W::CreateSheetRequestDirect(s, schema_id(), pkg.c_str(), settings(s), file.c_str(), 12, 4, 480, hash.c_str()));
  refused([&] { daemon.call<W::SheetReply>("sheet", s); }, "sheet");
  flatbuffers::FlatBufferBuilder e;
  e.Finish(W::CreateChunkPlanRequestDirect(e, schema_id(), pkg.c_str(), hash.c_str(), settings(e)));
  refused([&] { daemon.call<W::ChunkPlanReply>("chunk_plan", e); }, "chunk_plan");
  flatbuffers::FlatBufferBuilder f;
  f.Finish(W::CreateFrameRequestDirect(f, schema_id(), pkg.c_str(), hash.c_str(), settings(f), 0, file.c_str()));
  refused([&] { daemon.call<W::FrameReply>("frame", f); }, "frame");
  flatbuffers::FlatBufferBuilder p;
  const std::vector<std::uint32_t> points = {1, 1};
  p.Finish(W::CreatePickRequestDirect(p, schema_id(), pkg.c_str(), settings(p), 0, &points, hash.c_str()));
  refused([&] { daemon.call<W::PickReply>("pick", p); }, "pick");
  flatbuffers::FlatBufferBuilder k;
  k.Finish(W::CreateKeysRequestDirect(k, schema_id(), pkg.c_str(), settings(k), nullptr, hash.c_str()));
  refused([&] { daemon.call<W::KeysReply>("keys", k); }, "keys");
  EXPECT_FALSE(fs::exists(file));

  // No size in the request: the preset's (1920x1080) against a vertical frame.
  const fs::path tall = daemon.dir / "tall.pldn";
  const std::string tall_hash = write_package(tall, sliding_square(6, std::array<double, 2>{4.5, 8}));
  flatbuffers::FlatBufferBuilder t;
  t.Finish(W::CreateKeysRequestDirect(t, schema_id(), tall.c_str(), W::CreateRenderSettingsDirect(t, "master-1080p"),
                                      nullptr, tall_hash.c_str()));
  expect_refused([&] { daemon.call<W::KeysReply>("keys", t); }, "1920x1080 (aspect 1.7778) is not the frame's aspect 0.5625");
}

TEST(Jobs, BlobsValidatesAsTheBuildDoes) {
  Daemon daemon;
  const fs::path pkg = daemon.dir / "blobless.pldn";
  // A blob entry with no digest: the container verifies, the build path's checks do not.
  const std::string hash = write_package(pkg, with_blob_without_digest(sliding_square(4)));
  flatbuffers::FlatBufferBuilder b;
  b.Finish(W::CreateBlobsRequestDirect(b, schema_id(), pkg.c_str(), hash.c_str()));
  const auto* r = daemon.call<W::BlobsReply>("blobs", b);
  EXPECT_FALSE(r->outcome()->ok());
  EXPECT_FALSE(diagnostics(r->outcome()).empty());

  // A wire (unbuilt) container is refused as the other package readers refuse it.
  const fs::path wire = daemon.dir / "wire.pldn";
  et::Package p;
  p.t().root = p.frames(4, "hold");
  const std::string wire_hash = write_package(wire, p.wire());
  flatbuffers::FlatBufferBuilder w;
  w.Finish(W::CreateBlobsRequestDirect(w, schema_id(), wire.c_str(), wire_hash.c_str()));
  const auto* rw = daemon.call<W::BlobsReply>("blobs", w);
  EXPECT_FALSE(rw->outcome()->ok());
  EXPECT_TRUE(has_code(rw->outcome(), "PACKAGE_INVALID")) << diagnostics(rw->outcome());
  EXPECT_NE(diagnostics(rw->outcome()).find("build it first"), std::string::npos);
}

TEST(Jobs, AnOversizedSheetIsRefusedBeforeItIsAllocated) {
  Daemon daemon;
  const fs::path pkg = daemon.dir / "scene.pldn";
  const std::string hash = write_package(pkg, sliding_square(2000));
  const fs::path out = daemon.dir / "sheet.png";
  for (const auto& [cells, width] : {std::pair{0xFFFFFFFFu, 480u}, std::pair{12u, 0xFFFFFFFFu}, std::pair{4096u, 480u}}) {
    flatbuffers::FlatBufferBuilder s;
    s.Finish(W::CreateSheetRequestDirect(s, schema_id(), pkg.c_str(), 0, out.c_str(), cells, cells, width, hash.c_str()));
    expect_refused([&] { daemon.call<W::SheetReply>("sheet", s); }, "a sheet takes at most");
  }
  EXPECT_FALSE(fs::exists(out));
}

TEST(Jobs, ASheetOfARunTakesOnlyOneOfTheScene) {
  Daemon daemon;
  const fs::path pkg = daemon.dir / "scene.pldn";
  const std::string hash = write_package(pkg, sliding_square(20));
  for (const auto& [first, last] : {std::pair{5, 20}, std::pair{8, 7}, std::pair{-2, 4}, std::pair{20, -1}}) {
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreateSheetRequestDirect(b, schema_id(), pkg.c_str(), 0, (daemon.dir / "sheet.png").c_str(), 12, 4, 480,
                                         hash.c_str(), true, nullptr, true, 1, first, last));
    expect_refused([&] { daemon.call<W::SheetReply>("sheet", b); }, "are not a run of the scene's 20 frames");
  }
  EXPECT_FALSE(fs::exists(daemon.dir / "sheet.png"));
}

// What a sheet of parts is refused for before it draws: nothing here has a device.
TEST(Jobs, ASheetOfPartsThatCannotBeShownIsRefusedByName) {
  Daemon daemon;
  const fs::path pkg = daemon.dir / "scene.pldn", tall = daemon.dir / "tall.pldn", out = daemon.dir / "sheet.png";
  const std::string hash = write_package(pkg, sliding_square(20)), no_hash(64, '0');
  const std::string tall_hash = write_package(tall, sliding_square(20, std::array<double, 2>{4.5, 8}));
  { std::ofstream(out) << "the old sheet"; }
  using Frames = std::vector<std::int64_t>;
  struct Asked {
    std::string package = "scene.pldn", hash;
    Frames frames = {3};
    std::vector<std::string> labels = {};
  };
  struct Else {
    const char *package = nullptr, *hash = nullptr;
    std::uint32_t cells = 12;
    Frames frames = {};
    std::int64_t first = 0, last = -1;
  };
  auto sheet = [&](const std::vector<Asked>& asked, const Else& e = {}) {
    flatbuffers::FlatBufferBuilder b;
    std::vector<flatbuffers::Offset<W::SheetPart>> parts;
    for (const Asked& a : asked) {
      const auto labels = a.labels.empty() ? 0 : b.CreateVectorOfStrings(a.labels);
      const auto package = b.CreateString(a.package), its_hash = b.CreateString(a.hash);
      const auto frames = b.CreateVector(a.frames);
      parts.push_back(W::CreateSheetPart(b, package, its_hash, frames, labels));
    }
    b.Finish(W::CreateSheetRequestDirect(b, schema_id(), e.package, W::CreateRenderSettingsDirect(b, "preview", 160, 90),
                                         out.c_str(), e.cells, 4, 160, e.hash, true, e.frames.empty() ? nullptr : &e.frames,
                                         true, 1, e.first, e.last, &parts));
    return daemon.call<W::SheetReply>("sheet", b);
  };
  const Asked good{.hash = hash};
  // A field of a one-package request.
  expect_refused([&] { sheet({good}, {.package = "scene.pldn"}); }, "sets package too");
  expect_refused([&] { sheet({good}, {.hash = hash.c_str()}); }, "sets package_hash too");
  expect_refused([&] { sheet({good}, {.cells = 3}); }, "sets cells too");
  expect_refused([&] { sheet({good}, {.frames = {1}}); }, "sets frames too");
  expect_refused([&] { sheet({good}, {.first = 2}); }, "sets first_frame too");
  expect_refused([&] { sheet({good}, {.last = 5}); }, "sets last_frame too");
  // A part that is not whole, whichever it is: no package is opened for it.
  expect_refused([&] { sheet({good, {.package = "", .hash = hash}}); }, "part 2 of the sheet names no package");
  expect_refused([&] { sheet({good, {.hash = hash, .frames = {}}}); }, "part 2 of the sheet (scene.pldn) names no frames");
  expect_refused([&] { sheet({good, {.hash = hash, .frames = {1, 2}, .labels = {"one"}}}); }, "has 1 labels for 2 frames");
  // As many cells as a sheet takes, over all the parts.
  const Asked many{.hash = hash, .frames = Frames(600, 0)};
  expect_refused([&] { sheet({many, many}); }, "the request asks for 1200 of 160");
  // The first package.
  expect_refused([&] { sheet({{.hash = hash, .frames = {3, 20}}}); }, "scene.pldn: frame 20 is outside the scene's 20 frames");
  expect_refused([&] { sheet({{.package = "tall.pldn", .hash = tall_hash}}); }, "tall.pldn: preset preview: ");
  const auto* changed = sheet({{.hash = no_hash}});
  EXPECT_FALSE(changed->outcome()->ok());
  EXPECT_TRUE(has_code(changed->outcome(), "PACKAGE_CHANGED"));
  EXPECT_NE(diagnostics(changed->outcome()).find("scene.pldn: "), std::string::npos) << diagnostics(changed->outcome());
  const auto* absent = sheet({{.package = "absent.pldn", .hash = hash}});
  EXPECT_FALSE(absent->outcome()->ok());
  EXPECT_NE(diagnostics(absent->outcome()).find("absent.pldn"), std::string::npos);

  std::ifstream old(out);
  EXPECT_EQ(std::string(std::istreambuf_iterator<char>(old), {}), "the old sheet");
  EXPECT_FALSE(fs::exists(daemon.dir / "sheet.png.json"));
}

// Where no renderer is named. By time alone no shot of a film with a passage may go to the present renderer, since the
// passage beside it is then refused.
TEST(Jobs, TimeDecidesNothingInAFilmWithPassages) {
  using palladion::daemon::jobs::detail::the_loops;
  EXPECT_TRUE(the_loops({}));
  EXPECT_FALSE(the_loops({.sooner_by_present = true}));
  EXPECT_TRUE(the_loops({.sooner_by_present = true, .passages = true}));
  EXPECT_TRUE(the_loops({.needed = true, .cache_write = true, .sooner_by_present = true}));
  EXPECT_FALSE(the_loops({.cache_write = true, .passages = true})) << "asked for, and said as the reason";
}

// A film's passage, by the jobs that show one: what is wrong with the request is said before a device is opened. Film-check
// has them drawn.
TEST(Jobs, AFrameMadeOfTwoPicturesIsRefusedByWhatIsWrongWithIt) {
  Daemon daemon;
  const fs::path one = daemon.dir / "one.pldn", two = daemon.dir / "two.pldn", out = daemon.dir / "out.png";
  const std::string first = write_package(one, sliding_square(20)), second = write_package(two, sliding_square(9));
  const std::string no_hash(64, '0');
  using M = W::MixedFrame;
  const auto P = W::Over::Picture, C = W::Over::Color;
  const auto refs = [&](flatbuffers::FlatBufferBuilder& b, const std::string& its = {}) {
    return std::vector{W::CreatePackageRefDirect(b, one.c_str(), first.c_str()),
                       W::CreatePackageRefDirect(b, two.c_str(), its.empty() ? second.c_str() : its.c_str())};
  };
  const auto plan = [&](const std::vector<M>& mixed, const char* renderer = "", const char* package = nullptr, const std::string& its = {}) {
    flatbuffers::FlatBufferBuilder b;
    const auto packages = refs(b, its);
    b.Finish(W::CreateChunkPlanRequestDirect(b, schema_id(), package, nullptr, 0, "readback", renderer, false, 0, 0, 0, &packages, &mixed));
    return daemon.call<W::ChunkPlanReply>("chunk_plan", b);
  };
  const M good(19, 8, 1, 3, 0, 1, 0, P);
  expect_refused([&] { plan({good}, "present"); }, "only the frame loop");
  expect_refused([&] { plan({good}, "", one.c_str()); }, "it names one package");
  expect_refused([&] { plan({good, M(20, 0, 1, 1, 0, 0, 0, C)}); }, "frame 1 of the mixed ones: its package has no frame 20");
  expect_refused([&] { plan({M(0, 9, 1, 2, 0, 1, 0, P)}); }, "no frame 9");
  expect_refused([&] { plan({M(0, 0, 1, 2, 0, 2, 0, P)}); }, "names 2 packages, and it is of number 2");
  for (const auto& [num, den] : {std::pair(0, 3), {4, 3}, {1, 0}, {-1, -3}})
    expect_refused([&] { plan({M(0, 0, num, den, 0, 1, 0, P)}); }, "is not above 0 and at most 1");
  expect_refused([&] { plan({M(0, 0, 1, 1, 0, 0, 0x1000000, C)}); }, "0xRRGGBB");
  const auto* changed = plan({good}, "", nullptr, no_hash);
  EXPECT_TRUE(!changed->outcome()->ok() && has_code(changed->outcome(), "PACKAGE_CHANGED"));

  const auto frame = [&](const M& m, const char* renderer = "") {
    flatbuffers::FlatBufferBuilder b;
    const auto packages = refs(b);
    b.Finish(W::CreateFrameRequestDirect(b, schema_id(), nullptr, nullptr, 0, 0, out.c_str(), false, renderer, &packages, &m));
    daemon.call<W::FrameReply>("frame", b);
  };
  expect_refused([&] { frame(M(0, 9, 1, 2, 0, 1, 0, P)); }, "no frame 9");
  expect_refused([&] { frame(good, "present"); }, "only the frame loop");
  expect_refused([&] { frame(M(0, 0, 1, 2, 5, 0, 0, C)); }, "of number 5");
  const auto sheet = [&](const std::vector<M>& mixed, const std::vector<std::string>& labels, bool frames = false) {
    flatbuffers::FlatBufferBuilder b;
    const std::vector<std::int64_t> own = {3};
    std::vector<flatbuffers::Offset<flatbuffers::String>> says;
    for (const std::string& l : labels) says.push_back(b.CreateString(l));
    const auto packages = refs(b);
    const std::vector parts{W::CreateSheetPartDirect(b, one.c_str(), first.c_str(), &own),
                            W::CreateSheetPartDirect(b, nullptr, nullptr, frames ? &own : nullptr, &says, &packages, &mixed)};
    b.Finish(W::CreateSheetRequestDirect(b, schema_id(), nullptr, 0, out.c_str(), 12, 4, 160, nullptr, false, nullptr, true, 1, 0, -1, &parts));
    daemon.call<W::SheetReply>("sheet", b);
  };
  expect_refused([&] { sheet({good}, {"a", "b"}); }, "part 2 of the sheet has 2 labels for 1 frames");
  expect_refused([&] { sheet({good}, {"a"}, true); }, "and frames of one package");
  EXPECT_FALSE(fs::exists(out));
}

// A video's plan says which curves its frames draw unresolved, the second time too, when the daemon has the plan and the
// package's frames in mind and opens nothing; and a passage's says those of the frames it shows.
TEST(Jobs, APlanTheDaemonRemembersSaysTheCurvesItCouldNotResolve) {
  using namespace palladion::daemon::jobs::detail;
  Daemon daemon;
  et::Package s;
  const std::uint32_t iv = s.frames(8);
  s.t().root = iv;
  const auto t = s.b.param(0);
  s.curve(0, t, sin(t * 3294198.0 + s.b.time()), 0, 1);  // finer than any sampling, and another at every frame
  ir::Diagnostics said;
  const std::optional<ir::BuiltPackage> built = ir::build_package(s.wire(), said);
  ASSERT_TRUE(built) << et::messages(said);
  const fs::path path = daemon.dir / "noise.pldn";
  const PackageFile file{path, *ir::Hash::from_hex(write_package(path, built->file))};
  const palladion::render::source::Blur sharp;
  EXPECT_FALSE(planned(file.hash, sharp));
  for (const bool again : {false, true}) {
    ir::Diagnostics d;
    const PackagePlan plan = again ? planned(file.hash, sharp) : plan_of(file, sharp, d);
    ASSERT_TRUE(plan) << again;
    EXPECT_FALSE(plan->loose().empty());
    report_loose(file, plan->loose(), d, 2, 5);
    ASSERT_EQ(d.items().size(), 1u) << again;
    EXPECT_EQ(d.items()[0].code->code, "PLOT_APPROXIMATE");
    EXPECT_NE(d.items()[0].message.find("frames 2 to 4"), std::string::npos) << d.items()[0].message;
    report_loose(file, plan->loose(), d, 5, 5);  // no frame of it
    EXPECT_EQ(d.items().size(), 1u);
  }
}

TEST(Jobs, APassageShowsARunOfEachShotsFrames) {
  using palladion::daemon::jobs::detail::frames_shown;
  using M = W::MixedFrame;
  const std::vector<M> mixed = {M(17, 3, 1, 3, 0, 1, 0, W::Over::Picture), M(18, 4, 2, 3, 0, 1, 0, W::Over::Picture),
                                M(5, 9, 1, 2, 1, 0, 0, W::Over::Color)};
  EXPECT_EQ(frames_shown(0, mixed), std::pair(std::int64_t(17), std::int64_t(19)));
  EXPECT_EQ(frames_shown(1, mixed), std::pair(std::int64_t(3), std::int64_t(6)));
  EXPECT_EQ(frames_shown(2, mixed), std::pair(std::int64_t(0), std::int64_t(0)));
}

// A mix is named by its formula, its pictures' digests or the colour, and its weight as a fraction.
TEST(Jobs, AMixIsNamedByItsPicturesAndItsWeight) {
  using M = W::MixedFrame;
  const auto P = W::Over::Picture, C = W::Over::Color;
  const auto digest = [](std::uint8_t v) { return ir::blake3(std::span(&v, 1)); };
  const ir::Hash a = digest(1), b = digest(2), none;
  const ir::Hash key = mixed_key(M(3, 4, 1, 2, 0, 1, 0, P), a, b);
  EXPECT_EQ(key, mixed_key(M(7, 9, 8, 16, 5, 2, 0, P), a, b)) << "wherever they stand";
  const std::vector<ir::Hash> all = {key,
                                     mixed_key(M(3, 4, 1, 3, 0, 1, 0, P), a, b),
                                     mixed_key(M(3, 4, 1, 2, 0, 1, 0, P), b, a),
                                     mixed_key(M(3, 0, 1, 2, 0, 0, 0, C), a, none),
                                     mixed_key(M(3, 0, 1, 2, 0, 0, 1, C), a, none),
                                     mixed_key(M(3, 0, 1, 2, 0, 0, 0, C), b, none),
                                     a, b};
  EXPECT_EQ(std::set<ir::Hash>(all.begin(), all.end()).size(), all.size());
}

TEST(Jobs, TheStoryboardNamesTheFramesItsSheetsShow) {
  Daemon daemon;
  const fs::path pkg = daemon.dir / "scene.pldn";
  const std::string hash = write_package(pkg, sliding_square(90));
  const fs::path out = daemon.dir / "scene.storyboard.md";
  flatbuffers::FlatBufferBuilder b;
  b.Finish(W::CreateStoryboardRequestDirect(b, schema_id(), pkg.c_str(), out.c_str(), hash.c_str()));
  const auto* r = daemon.call<W::StoryboardReply>("storyboard", b);
  ASSERT_TRUE(r->outcome()->ok()) << diagnostics(r->outcome());
  ASSERT_GE(r->frames()->size(), 1u);
  EXPECT_EQ(r->frames()->Get(r->frames()->size() - 1), 89);
  std::ifstream f(out);
  const std::string text(std::istreambuf_iterator<char>(f), {});
  EXPECT_NE(text.find("| " + std::to_string(r->frames()->size()) + " | 89 |"), std::string::npos) << text;

  // A sheet of named frames takes only the scene's.
  const std::vector<std::int64_t> frames = {0, 90};
  flatbuffers::FlatBufferBuilder s;
  s.Finish(W::CreateSheetRequestDirect(s, schema_id(), pkg.c_str(), 0, (daemon.dir / "sheet.png").c_str(), 12, 4, 480,
                                       hash.c_str(), true, &frames, true, 1));
  expect_refused([&] { daemon.call<W::SheetReply>("sheet", s); }, "90");
  EXPECT_FALSE(fs::exists(daemon.dir / "sheet.png"));
}

std::string contents(const fs::path& path) {
  std::ifstream f(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), {}};
}

// What opens no device runs beside what does, and nothing that opens one is said not to. What an author waits to see goes
// beside a video of the loop's; what may be a video itself takes turns with it. A simulation is waited for, and makes room by itself.
TEST(Jobs, TheLaneOfEachJob) {
  JobRegistry registry;
  register_jobs(registry);
  using Names = std::vector<std::string>;
  std::map<Lane, Names> of;
  for (const std::string& name : registry.names()) {
    of[registry.find(name)->lane].push_back(name);
    EXPECT_EQ(registry.find(name)->patient != Patient::No, registry.find(name)->lane == Lane::Device && name != "bake") << name;
  }
  EXPECT_EQ(of[Lane::Processor], (Names{"blobs", "build", "dump", "lint", "motion", "storyboard"}));
  EXPECT_EQ(of[Lane::Picture], (Names{"frame", "keys", "meter", "pick", "sheet"}));
  EXPECT_EQ(of[Lane::Device], (Names{"bake", "chunk_encode", "chunk_plan", "render"}));
}

/// A slide with an equation and a label over it, as the builder sends it. `line`: both painted, the label at that line of the
/// script, so that lint finds the one on the other and says where.
Bytes captioned_square(std::int64_t frames, const std::string& equation, std::uint32_t line = 0) {
  et::Package p;
  const std::uint32_t sq = p.path(0, et::unit_square());
  p.base(sq, S::PropertyId::FillColor, et::constant({0.2, 0.6, 1.0}));
  p.base(sq, S::PropertyId::FillOpacity, et::constant({1.0}));
  S::TextStyleT style;
  style.font_size = 0.5;
  style.weight = 400;
  S::NodeKindUnion math, text;
  S::EquationT e;
  e.source = equation;
  e.style = std::make_unique<S::TextStyleT>(style);
  math.Set(std::move(e));
  S::TextT t;
  t.source = "about " + equation;
  t.style = std::make_unique<S::TextStyleT>(style);
  text.Set(std::move(t));
  const std::uint32_t formula = p.add(std::move(math), 0, "MathTex"), caption = p.add(std::move(text), 0, "Text");
  if (line) {
    for (const std::uint32_t n : {formula, caption}) p.base(n, S::PropertyId::FillOpacity, et::constant({1.0}));
    p.pkg->composition->nodes[caption]->provenance = et::at_line(line);
  }
  const std::uint32_t slide = p.frames(frames, "slide");
  p.t().root = slide;
  p.tween(sq, S::PropertyId::Translation, slide, et::constant({-3, 0, 0}), et::constant({3, 0, 0}));
  return p.wire();
}

/// One edit's jobs that need no device, in `daemon`'s directory: what each of them answered or wrote.
std::map<std::string, std::string> edit(Daemon& daemon, const Bytes& wire) {
  std::map<std::string, std::string> out;
  const fs::path pkg = daemon.dir / "scene.pldn", dump = daemon.dir / "scene.json", board = daemon.dir / "board.md";
  flatbuffers::FlatBufferBuilder b;
  b.Finish(W::CreateBuildRequestDirect(b, schema_id(), pkg.c_str(), 2));
  const auto* built = daemon.call<W::BuildReply>("build", b, {wire});
  if (!built->outcome()->ok()) throw std::runtime_error(diagnostics(built->outcome()));
  const std::string hash = built->package_hash()->str();
  out["build"] = hash + " " + std::to_string(built->frames()) + " " + std::to_string(built->typeset_calls());
  out["package"] = contents(pkg);
  flatbuffers::FlatBufferBuilder l;
  l.Finish(W::CreateLintRequestDirect(l, schema_id(), pkg.c_str(), hash.c_str()));
  const auto* lint = daemon.call<W::LintReply>("lint", l);
  out["lint"] = std::to_string(lint->errors()) + " " + std::to_string(lint->warnings()) + diagnostics(lint->outcome());
  flatbuffers::FlatBufferBuilder d;
  d.Finish(W::CreateDumpRequestDirect(d, schema_id(), pkg.c_str(), dump.c_str(), nullptr, hash.c_str()));
  daemon.call<W::DumpReply>("dump", d);
  out["dump"] = contents(dump);
  flatbuffers::FlatBufferBuilder s;
  s.Finish(W::CreateStoryboardRequestDirect(s, schema_id(), pkg.c_str(), board.c_str(), hash.c_str()));
  daemon.call<W::StoryboardReply>("storyboard", s);
  out["storyboard"] = contents(board);
  flatbuffers::FlatBufferBuilder k;
  k.Finish(W::CreateBlobsRequestDirect(k, schema_id(), pkg.c_str(), hash.c_str()));
  out["blobs"] = diagnostics(daemon.call<W::BlobsReply>("blobs", k)->outcome());
  daemon.replies.clear();
  return out;
}

// Several of them at once answer and write what each does alone.
TEST(Jobs, WhatNeedsNoDeviceRunsSideBySide) {
  const std::vector<Bytes> wires = {captioned_square(12, "e^{i\\pi} + 1 = 0"), captioned_square(40, "\\frac{a}{b}"),
                                    captioned_square(25, "\\sqrt{x^2 + y^2}")};
  std::vector<std::map<std::string, std::string>> alone;
  for (const Bytes& wire : wires) {
    Daemon daemon;
    alone.push_back(edit(daemon, wire));
    for (const auto& [job, answer] : alone.back()) EXPECT_TRUE(job == "blobs" || !answer.empty()) << job;
  }
  std::vector<std::thread> threads;
  for (std::size_t t = 0; t < 6; ++t)
    threads.emplace_back([&, t] {
      Daemon daemon;
      for (std::size_t round = 0; round < 6; ++round) {
        const std::size_t which = (t + round) % wires.size();
        const auto now = edit(daemon, wires[which]);
        for (const auto& [job, answer] : alone[which]) EXPECT_TRUE(now.at(job) == answer) << job << " of " << which;
      }
    });
  for (std::thread& t : threads) t.join();
}

// A package's hash is that of what it shows, without the lines of the script; what lint finds names them.
TEST(Jobs, FindingsOfOnePictureNameTheLinesOfTheScriptThatAsks) {
  Daemon daemon;
  std::map<std::string, std::string> first = edit(daemon, captioned_square(180, "x^2", 11)),
                                     moved = edit(daemon, captioned_square(180, "x^2", 23));
  EXPECT_EQ(first["build"], moved["build"]);
  EXPECT_NE(first["lint"].find("TEXT_OVERLAP"), std::string::npos) << first["lint"];
  EXPECT_NE(first["storyboard"].find(":11: "), std::string::npos) << first["storyboard"];
  EXPECT_NE(moved["storyboard"].find(":23: "), std::string::npos) << moved["storyboard"];
  EXPECT_EQ(moved["storyboard"].find(":11: "), std::string::npos);
}

// Two requests that name one path: whichever ends first, the later one's file stays, as it did when jobs ran one after
// another. Each is answered for its own.
TEST(Jobs, TheLatestRequestsFileStays) {
  Daemon daemon;
  const fs::path out = daemon.dir / "scene.pldn";
  const auto build = [&](std::uint64_t arrival, std::int64_t frames) {
    daemon.arrival = arrival;
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreateBuildRequestDirect(b, schema_id(), out.c_str(), 1));
    const auto* r = daemon.call<W::BuildReply>("build", b, {captioned_square(frames, "x")});
    EXPECT_TRUE(r->outcome()->ok()) << diagnostics(r->outcome());
    EXPECT_EQ(r->frames(), frames);
    return r->package_hash()->str();
  };
  const auto held = [&] {
    ir::Diagnostics d;
    const std::string bytes = contents(out);
    return ir::parse_container(std::span(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()),
                               ir::Verify::Full, d)->package_hash.hex();
  };
  const std::string second = build(1002, 20);
  EXPECT_EQ(held(), second);
  EXPECT_NE(build(1001, 10), second);
  EXPECT_EQ(held(), second) << "the earlier request ended later";
  const std::string third = build(1003, 30);
  EXPECT_EQ(held(), third);
  // What a build has just put there is known without reading it, and another's file isn't taken for it.
  auto& opened = palladion::daemon::jobs::detail::opened_packages();
  ir::Diagnostics d;
  const auto before = opened.counts();
  EXPECT_EQ(opened.open(out, d)->container().package_hash.hex(), third);
  EXPECT_EQ(opened.counts().known, before.known + 1);
  EXPECT_EQ(opened.counts().compared, before.compared);
  fs::copy_file(out, daemon.dir / "same.pldn");
  fs::rename(daemon.dir / "same.pldn", out);
  EXPECT_EQ(opened.open(out, d)->container().package_hash.hex(), third);
  EXPECT_EQ(opened.counts().compared, before.compared + 1);
}

// A reused frame is another name of the frame it repeats; a frame listed twice is already that
// file; and where no link can be made, the frame's own bytes are written in its place.
TEST(Jobs, AReusedFrameIsALinkOrItsOwnBytes) {
  Daemon daemon;
  namespace detail = palladion::daemon::jobs::detail;
  auto read = [](const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(f), {});
  };
  const std::vector<std::uint8_t> bytes = {1, 2, 3, 4, 5, 6, 7, 8};
  const fs::path first = daemon.dir / "000000.rgba";
  std::ofstream(first, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()),
                                               static_cast<std::streamsize>(bytes.size()));

  detail::link_frame(first, daemon.dir / "000001.rgba", bytes);
  EXPECT_TRUE(fs::equivalent(first, daemon.dir / "000001.rgba"));

  detail::link_frame(first, first, bytes);  // `--frames 0,0`
  EXPECT_EQ(read(first), bytes);
  EXPECT_FALSE(fs::exists(daemon.dir / "000000.rgba.link.tmp")) << "a frame listed twice left its temporary name";

  // A link that cannot be made (here: its target is gone) falls back to the frame's bytes.
  detail::link_frame(daemon.dir / "missing.rgba", daemon.dir / "000002.rgba", bytes);
  EXPECT_EQ(read(daemon.dir / "000002.rgba"), bytes);
  EXPECT_FALSE(fs::equivalent(first, daemon.dir / "000002.rgba"));
  EXPECT_FALSE(fs::exists(daemon.dir / "000002.rgba.link.tmp"));
}

// The text that is compiled round an author's (ShaderBuild.generator) is in the key of what it draws, and in no other's.
TEST(Keys, WhoWroteTheKernelsIsInTheKeysOfWhatTheyDraw) {
  const auto keyed = [](int wears) {
    et::Package s;
    const std::uint32_t mesh = s.mesh(0);
    s.light(0, S::LightKind::Directional);
    s.camera();
    s.t().root = s.frames(2);
    if (wears == 2) {
      const std::uint32_t grade = s.shader(S::ShaderPoint::FrameEffect, "Plain", "import palladion.shader;\nstruct Plain : IFrameEffect { struct Params { float x; }; static float4 eval(Params p, FramePoint at, float4 c, uint seed) { return c * p.x; } };");
      s.shader_value(grade, "x", {0.5});
      s.pkg->composition->effects = {grade};
    } else if (wears == 1) {
      const std::uint32_t stone = s.shader(S::ShaderPoint::SurfaceMaterial, "Stone", "import palladion.shader;\nstruct Stone : ISurfaceMaterial { struct Params { float x; }; static const uint reads = 0u; static Material eval(Params p, MaterialPoint at) { return metalRough(float3(p.x), 0.0, 0.5); } };");
      s.shader_value(stone, "x", {0.5});
      s.pkg->composition->nodes[mesh]->kind.AsSurface()->shader = stone;
    }
    ir::Diagnostics d;
    auto built = palladion::daemon::jobs::build_package(s.wire(), d);
    if (!built) return ADD_FAILURE() << et::messages(d), false;
    const auto scene = palladion::scene::OpenedScene::open(std::move(built->file), d);
    if (!scene) return ADD_FAILURE() << et::messages(d), false;
    palladion::scene::Worker worker(scene);
    const auto frame = worker.describe(0, {}, d);
    if (!frame) return ADD_FAILURE() << et::messages(d), false;
    return palladion::daemon::jobs::detail::shown_by(*scene, *frame, {}).key != palladion::scene::sections_digest(*frame);
  };
  EXPECT_FALSE(keyed(0));
  EXPECT_TRUE(keyed(1));
  EXPECT_TRUE(keyed(2));
}

// What sends a package to the frame loop for its `render` and `keys` too: each kind of thing that it alone
// draws, by the node that holds it. Nothing where there is none, or every scene's keys would change.
TEST(LoopOnly, NamesWhatThePresentRendererDoesNotDraw) {
  const auto what = [](const std::function<void(et::Package&, std::uint32_t)>& change) {
    et::Package p;
    const std::uint32_t square = p.path(0, et::unit_square());
    p.pkg->composition->nodes[square]->key = "it";
    change(p, square);
    flatbuffers::FlatBufferBuilder b;
    b.Finish(S::ScenePackage::Pack(b, p.pkg.get()));
    return palladion::daemon::jobs::detail::loop_only(*flatbuffers::GetRoot<S::ScenePackage>(b.GetBufferPointer()));
  };
  const auto node = [](et::Package& p, std::uint32_t i) -> S::NodeT& { return *p.pkg->composition->nodes[i]; };
  EXPECT_EQ(what([](et::Package&, std::uint32_t) {}), "");
  EXPECT_NE(what([&](et::Package& p, std::uint32_t i) { node(p, i).blend = S::BlendMode::Multiply; }).find("('it') blends by Multiply"),
            std::string::npos);
  EXPECT_NE(what([&](et::Package& p, std::uint32_t i) { node(p, i).part = S::Part::Clip; }), "");
  EXPECT_NE(what([&](et::Package& p, std::uint32_t i) { node(p, i).isolate = true; }), "");
  EXPECT_NE(what([](et::Package& p, std::uint32_t i) { p.base(i, S::PropertyId::LayerOpacity, et::constant({0.5})); }), "");
  EXPECT_EQ(what([](et::Package& p, std::uint32_t i) { p.base(i, S::PropertyId::LayerOpacity, et::constant({1})); }), "");
  EXPECT_NE(what([](et::Package& p, std::uint32_t i) { p.base(i, S::PropertyId::Brightness, et::constant({0.5})); }).find("has a brightness"), std::string::npos);
  EXPECT_NE(what([&](et::Package& p, std::uint32_t i) { node(p, i).world.push_back(std::make_unique<S::WorldLayerT>()); }), "");
  EXPECT_NE(what([](et::Package& p, std::uint32_t i) { p.paint_with(i, false, 0); }).find("is painted by"), std::string::npos);
  EXPECT_EQ(what([](et::Package& p, std::uint32_t) { p.mesh(0); }), "");
  EXPECT_NE(what([&](et::Package& p, std::uint32_t) { node(p, p.mesh(0)).kind.AsSurface()->shader = 0; }).find("wears a shader"),
            std::string::npos);
  EXPECT_NE(what([&](et::Package& p, std::uint32_t i) { node(p, i).kind.Set(S::CopiesT{}); }).find("('it') draws copies"), std::string::npos);
  EXPECT_NE(what([&](et::Package& p, std::uint32_t i) { node(p, i).kind.Set(S::LinesT{}); }).find("('it') is lines in space"), std::string::npos);
  EXPECT_NE(what([](et::Package& p, std::uint32_t) { p.light(0, S::LightKind::Rectangle); }).find("is a rectangle that shines"), std::string::npos);
  EXPECT_NE(what([&](et::Package& p, std::uint32_t) {
              node(p, p.mesh(0)).kind.AsSurface()->lines = std::make_unique<S::SurfaceLinesT>();
            }).find("has lines drawn on it"), std::string::npos);
  EXPECT_NE(what([&](et::Package& p, std::uint32_t) {
              auto by = std::make_unique<S::ColorByT>();
              by->value = S::SurfaceValue::Vertex;
              node(p, p.mesh(0)).kind.AsSurface()->color_by = std::move(by);
            }).find("a number of its own"), std::string::npos);
}

// What a device that doesn't follow light through clear solids says it leaves out (tell_looks): a thin one has nothing to leave.
TEST(LoopOnly, NamesTheFirstSolidThatBendsLight) {
  const auto of = [](std::vector<bool> thin) {
    et::Package p;
    p.path(0, et::unit_square());
    for (const bool sheet : thin) {
      auto& n = *p.pkg->composition->nodes[p.mesh(0)];
      n.key = sheet ? "pane" : "ball", n.kind.AsSurface()->clear = std::make_unique<S::ClearBodyT>(), n.kind.AsSurface()->clear->thin = sheet;
    }
    flatbuffers::FlatBufferBuilder b;
    b.Finish(S::ScenePackage::Pack(b, p.pkg.get()));
    return palladion::daemon::jobs::detail::bends_light(*flatbuffers::GetRoot<S::ScenePackage>(b.GetBufferPointer()));
  };
  EXPECT_EQ(of({}), "");
  EXPECT_EQ(of({true}), "");
  EXPECT_NE(of({true, false}).find("('ball') is a clear solid"), std::string::npos);
}

// Shadows are the loop's where its device traces rays, and nobody's elsewhere: a Mac draws the scene as it did.
TEST(LoopOnly, ALampThatCastsIsTheLoopsWhereItsDeviceTracesRays) {
  using namespace palladion::daemon::jobs::detail;
  const auto facts = [](const std::function<void(et::Package&, S::LightT&)>& change, bool surface = true) {
    et::Package p;
    const std::uint32_t sun = p.light(0, S::LightKind::Directional);
    p.pkg->composition->nodes[sun]->key = "sun";
    if (surface) p.mesh(0);
    change(p, *p.pkg->composition->nodes[sun]->kind.AsLight());
    flatbuffers::FlatBufferBuilder b;
    b.Finish(S::ScenePackage::Pack(b, p.pkg.get()));
    const auto& scene = *flatbuffers::GetRoot<S::ScenePackage>(b.GetBufferPointer());
    PackageFacts f;
    f.loop_only = loop_only(scene), f.casts = lamp_that_casts(scene);
    return f;
  };
  const auto as_it_is = [](et::Package&, S::LightT&) {};
  int asked = 0;
  const auto device = [&](bool rays) { return [&asked, rays] { return ++asked, rays; }; };
  EXPECT_NE(the_loops_alone(facts(as_it_is), device(true)).find("('sun') is a lamp that casts shadows, which only the frame loop draws"), std::string::npos);
  EXPECT_EQ(the_loops_alone(facts(as_it_is), device(false)), "");
  EXPECT_EQ(asked, 2);
  // No device is opened for a package that has none.
  EXPECT_EQ(the_loops_alone(facts([](et::Package&, S::LightT& l) { l.casts_shadows = false; }), device(true)), "");
  EXPECT_EQ(the_loops_alone(facts(as_it_is, false), device(true)), "");
  // Nor where nothing casts, or all of it is ink, by itself or by what holds it.
  EXPECT_EQ(the_loops_alone(facts([](et::Package& p, S::LightT&) { p.pkg->composition->nodes.back()->kind.AsSurface()->casts_shadows = false; }), device(true)), "");
  EXPECT_EQ(the_loops_alone(facts([](et::Package& p, S::LightT&) { p.pkg->composition->nodes.back()->domain = S::RadiometricDomain::DisplayReferred; }), device(true)), "");
  EXPECT_EQ(the_loops_alone(facts([](et::Package& p, S::LightT&) { p.pkg->composition->nodes[0]->domain = S::RadiometricDomain::DisplayReferred; }), device(true)), "");
  EXPECT_EQ(asked, 2);
  const auto wide = [](et::Package&, S::LightT& l) { l.casts_shadows = false, l.angular_size = .1; };
  EXPECT_NE(the_loops_alone(facts(wide), device(true)).find("a sun of a stated width"), std::string::npos);
  // Light from all round, whether the lamp beside it casts or not.
  for (const auto kind : {S::LightKind::Sky, S::LightKind::Environment, S::LightKind::Fill}) {
    const auto round = [&](et::Package& p, S::LightT& l) { l.casts_shadows = false, p.light(0, kind); };
    EXPECT_NE(the_loops_alone(facts(round), device(true)).find("is light from all round"), std::string::npos);
    EXPECT_EQ(the_loops_alone(facts(round), device(false)), "");
    if (kind == S::LightKind::Fill) continue;
    // Which nothing darkens where it casts no shadows, but beside a fill.
    for (const bool filled : {false, true}) {
      const auto open = [&](et::Package& p, S::LightT& l) {
        l.casts_shadows = false, p.pkg->composition->nodes[p.light(0, kind)]->kind.AsLight()->casts_shadows = false;
        if (filled) p.light(0, S::LightKind::Fill);
      };
      EXPECT_EQ(the_loops_alone(facts(open), device(true)).empty(), !filled);
    }
  }
  // What the loop alone draws anywhere stays its.
  const auto blends = [](et::Package& p, S::LightT&) { p.pkg->composition->nodes.back()->blend = S::BlendMode::Multiply; };
  EXPECT_NE(the_loops_alone(facts(blends), device(false)), "");
}

// What a Mac's choice of the renderer that takes less time counts (sooner_by_present): the 3D that shows through, whoever
// makes it so, against the surfaces that are given as formulas.
TEST(Layers3D, CountsWhatShowsThroughAndWhatIsAFormula) {
  using P = S::PropertyId;
  const auto count = [](const std::function<void(et::Package&)>& fill) {
    et::Package p;
    fill(p);
    p.pkg->composition->expr = palladion::eval::to_schema(p.b.graph);
    flatbuffers::FlatBufferBuilder b;
    b.Finish(S::ScenePackage::Pack(b, p.pkg.get()));
    const auto n = palladion::daemon::jobs::detail::layers_3d(*flatbuffers::GetRoot<S::ScenePackage>(b.GetBufferPointer()));
    return std::pair(n.see_through, n.formulas);
  };
  const auto formula = [](et::Package& p) { return p.surface(0, p.b.param(0), p.b.param(1), p.b.param(0)); };
  const auto fades = [&](std::optional<double> from, double to) {
    return count([&](et::Package& p) {
      p.tween(p.mesh(0), P::Opacity, 0, from ? et::constant({*from}) : et::from_current(), et::constant({to}));
    }).first;
  };
  using Two = std::pair<std::size_t, std::size_t>;
  EXPECT_EQ(count([](et::Package&) {}), Two(0, 0));
  EXPECT_EQ(count([&](et::Package& p) { p.mesh(0), formula(p), p.path(0, et::unit_square()); }), Two(0, 1)) << "solid, and flat";
  EXPECT_EQ(count([&](et::Package& p) { p.base(p.mesh(0), P::Opacity, et::constant({1})); }), Two(0, 0));
  EXPECT_EQ(count([&](et::Package& p) { p.base(formula(p), P::Opacity, et::constant({0.4})); }), Two(1, 1));
  EXPECT_EQ(count([&](et::Package& p) {
              const std::uint32_t outer = p.group();
              p.base(outer, P::Opacity, et::constant({0.4}));
              const std::uint32_t inner = p.group(outer);
              p.mesh(inner), p.mesh(inner), p.path(inner, et::unit_square());
            }), Two(2, 0)) << "what an ancestor makes see-through; a path that isn't on a card is not in 3D";
  EXPECT_EQ(count([&](et::Package& p) {
              const std::uint32_t card = p.group(0, S::Embedding::PlanarInWorld);
              p.path(p.group(card), et::unit_square()), p.path(card, et::unit_square());
            }), Two(2, 0)) << "what a card shows, and not the card";
  EXPECT_EQ(fades(0, 1), 0u);
  EXPECT_EQ(fades({}, 0), 0u);
  EXPECT_EQ(fades({}, 0.4), 1u) << "it stays at 0.4";
  EXPECT_EQ(fades(0.4, 1), 1u);
  EXPECT_EQ(count([&](et::Package& p) { p.expr_clip(p.mesh(0), P::Opacity, 0, {p.b.param(0).id}); }), Two(1, 0)) << "a formula's opacity may be anything";
}

}  // namespace

