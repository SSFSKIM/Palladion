// palladiond's render-side K9 jobs in process, on this host's device: what a render leaves when
// it stops part way, the sheet's size bounds against an output's aspect, and an output size the
// device cannot allocate.
#include <gtest/gtest.h>

#include <cstdlib>
#include <fstream>

#include <flatbuffers/flatbuffers.h>

#include "jobs_fixture.h"
#include "palladion/rhi/rhi.h"

namespace {

using namespace palladion::daemon::jobs::test;
namespace rhi = palladion::rhi;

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

flatbuffers::Offset<W::RenderSettings> size(flatbuffers::FlatBufferBuilder& b, std::uint32_t w, std::uint32_t h) {
  return W::CreateRenderSettingsDirect(b, "preview", w, h);
}

TEST(JobsGpu, AnInterruptedRenderLeavesNoManifest) {
  if (!have_device()) GTEST_SKIP();
  Daemon daemon;
  const fs::path pkg = daemon.dir / "scene.pldn";
  const std::string hash = write_package(pkg, sliding_square(6));
  const fs::path out = daemon.dir / "render";
  auto render = [&] {
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreateRenderRequestDirect(b, schema_id(), pkg.c_str(), size(b, 64, 36), out.c_str(), nullptr, true,
                                          false, hash.c_str()));
    return daemon.call<W::RenderReply>("render", b);
  };
  const auto* first = render();
  ASSERT_TRUE(first->outcome()->ok()) << diagnostics(first->outcome());
  EXPECT_EQ(first->backend_errors(), 0u);
  ASSERT_TRUE(fs::exists(out / "frames.json"));

  // Frame 3 cannot be written again: the second render stops there, after overwriting 0 to 2.
  fs::remove(out / "frames" / "000003.rgba");
  fs::create_directories(out / "frames" / "000003.rgba" / "blocked");
  expect_refused(render, "000003.rgba");
  EXPECT_FALSE(fs::exists(out / "frames.json")) << "the old manifest outlived the frames it named";

  fs::remove_all(out / "frames" / "000003.rgba");
  ASSERT_TRUE(render()->outcome()->ok());
  EXPECT_TRUE(fs::exists(out / "frames.json"));
}

TEST(JobsGpu, ASheetOfANarrowPortraitIsRefused) {
  if (!have_device()) GTEST_SKIP();
  Daemon daemon;
  const fs::path pkg = daemon.dir / "scene.pldn";
  const std::string hash = write_package(pkg, sliding_square(6));
  const fs::path out = daemon.dir / "sheet.png";
  flatbuffers::FlatBufferBuilder tall;
  tall.Finish(W::CreateSheetRequestDirect(tall, schema_id(), pkg.c_str(), size(tall, 16, 4096), out.c_str(), 12, 4,
                                          480, hash.c_str()));
  expect_refused([&] { daemon.call<W::SheetReply>("sheet", tall); }, "the sheet would be larger");
  EXPECT_FALSE(fs::exists(out));

  flatbuffers::FlatBufferBuilder normal;
  normal.Finish(W::CreateSheetRequestDirect(normal, schema_id(), pkg.c_str(), size(normal, 160, 90), out.c_str(), 12,
                                            4, 480, hash.c_str()));
  const auto* r = daemon.call<W::SheetReply>("sheet", normal);
  EXPECT_TRUE(r->outcome()->ok()) << diagnostics(r->outcome());
  EXPECT_TRUE(fs::exists(out));
}

TEST(JobsGpu, AnOutputLargerThanTheDeviceAllowsIsAJobError) {
  if (!have_device()) GTEST_SKIP();
  Daemon daemon;
  const fs::path pkg = daemon.dir / "scene.pldn";
  const std::string hash = write_package(pkg, sliding_square(6));
  const fs::path out = daemon.dir / "render";
  for (const auto& [w, h] : {std::pair{0xFFFFFFFFu, 36u}, std::pair{64u, 1u << 20}}) {
    flatbuffers::FlatBufferBuilder r;
    r.Finish(W::CreateRenderRequestDirect(r, schema_id(), pkg.c_str(), size(r, w, h), out.c_str(), nullptr, true,
                                          false, hash.c_str()));
    expect_refused([&] { daemon.call<W::RenderReply>("render", r); }, "2D texture limit");
    flatbuffers::FlatBufferBuilder s;
    s.Finish(W::CreateSheetRequestDirect(s, schema_id(), pkg.c_str(), size(s, w, h), out.c_str(), 12, 4, 480,
                                         hash.c_str()));
    expect_refused([&] { daemon.call<W::SheetReply>("sheet", s); }, "2D texture limit");
  }
  EXPECT_FALSE(fs::exists(out));
  // The daemon is still there: a size it can allocate renders.
  flatbuffers::FlatBufferBuilder ok;
  ok.Finish(W::CreateRenderRequestDirect(ok, schema_id(), pkg.c_str(), size(ok, 64, 36), out.c_str(), nullptr, true,
                                         false, hash.c_str()));
  EXPECT_TRUE(daemon.call<W::RenderReply>("render", ok)->outcome()->ok());
}

}  // namespace
