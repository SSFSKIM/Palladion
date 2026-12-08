// palladiond's render-side K9 jobs in process, on this host's device: what a render leaves when
// it stops part way, the sheet's size bounds against an output's aspect, an output size the
// device cannot allocate, and a package with Tier-1 content rendered and picked.
#include <gtest/gtest.h>

#include <array>
#include <cstdlib>
#include <fstream>
#include <map>
#include <set>

#include <flatbuffers/flatbuffers.h>

#include "jobs_fixture.h"
#include "palladion/rhi/rhi.h"
#include "tier1_package.h"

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

// K9.b's Tier-1 elements through the daemon's own jobs: the render job renders them under each
// evaluator's preset, and the pick job maps known pixels to their nodes and source lines (the
// surface, the in-world card's text, the screen label, a glyph of the screen equation).
TEST(JobsGpu, ATier1PackageRendersAndKnownPixelsPickTheirNodes) {
  if (!have_device()) GTEST_SKIP();
  namespace dt = palladion::render::delegate::test;
  Daemon daemon;
  const fs::path pkg = daemon.dir / "tier1.pldn";
  const std::string hash = write_package(pkg, dt::tier1_package());
  constexpr std::uint32_t w = 320, h = 180;
  for (const char* preset : {"preview", "master-1080p"}) {
    SCOPED_TRACE(preset);
    const fs::path out = daemon.dir / preset;
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreateRenderRequestDirect(b, schema_id(), pkg.c_str(), W::CreateRenderSettingsDirect(b, preset, w, h),
                                          out.c_str(), nullptr, true, false, hash.c_str()));
    const auto* r = daemon.call<W::RenderReply>("render", b);
    ASSERT_TRUE(r->outcome()->ok()) << diagnostics(r->outcome());
    EXPECT_EQ(r->frames(), 2u);
    EXPECT_EQ(r->rendered(), 1u) << "the hold renders once";
    EXPECT_TRUE(fs::equivalent(out / "frames" / "000000.rgba", out / "frames" / "000001.rgba"))
        << "the held frame is a second name of the frame it repeats, not a copy";
    EXPECT_EQ(r->typeset_calls(), 0u) << "rendering makes no typesetting call (FD3)";
    EXPECT_EQ(r->backend_errors(), 0u);
  }
  auto px = [&](std::array<double, 2> at) {
    return std::array<std::uint32_t, 2>{std::uint32_t(at[0] * w), std::uint32_t(at[1] * h)};
  };
  // The surface's centre first.
  const auto centre = px(dt::kSurfaceCentre);
  std::vector<std::uint32_t> flat = {centre[0], centre[1]};
  // A sweep of each text element's box, so a glyph's stem is hit whatever the face's metrics.
  const std::pair<std::array<double, 4>, const char*> boxes[] = {
      {dt::kCardTextBox, dt::kCardText.key}, {dt::kLabelBox, dt::kLabel.key}, {dt::kEquationBox, dt::kEquation.key}};
  for (const auto& [box, key] : boxes)
    for (std::uint32_t y = std::uint32_t(box[1] * h); y < std::uint32_t(box[3] * h); y += 2)
      for (std::uint32_t x = std::uint32_t(box[0] * w); x < std::uint32_t(box[2] * w); x += 2) flat.insert(flat.end(), {x, y});
  flatbuffers::FlatBufferBuilder b;
  b.Finish(W::CreatePickRequestDirect(b, schema_id(), pkg.c_str(), W::CreateRenderSettingsDirect(b, "preview", w, h), 0,
                                      &flat, hash.c_str()));
  const auto* r = daemon.call<W::PickReply>("pick", b);
  ASSERT_TRUE(r->outcome()->ok()) << diagnostics(r->outcome());
  EXPECT_EQ(r->backend_errors(), 0u);
  std::map<std::string, std::uint32_t> hits;  // key -> pixels picked
  std::set<std::int32_t> glyph_items;
  for (const W::Picked* p : *r->picked()) {
    if (p->entity() == 0) continue;
    const std::string key = p->key() ? p->key()->str() : "";
    const std::string type = p->type() ? p->type()->str() : "";
    if (type == "Glyph") {
      // A glyph names its item and the equation's source line.
      EXPECT_GE(p->sub_element(), 0);
      EXPECT_EQ(p->line(), dt::kEquation.line);
      glyph_items.insert(p->sub_element());
      ++hits[dt::kEquation.key];
      continue;
    }
    ++hits[key];
    EXPECT_EQ(p->sub_element(), -1) << key;
    for (const auto* id : {&dt::kSurface, &dt::kCardText, &dt::kLabel})
      if (key == id->key) EXPECT_EQ(p->line(), id->line) << key;
  }
  EXPECT_GE(hits[dt::kSurface.key], 1u);
  EXPECT_GT(hits[dt::kCardText.key], 5u);
  EXPECT_GT(hits[dt::kLabel.key], 5u);
  EXPECT_GT(hits[dt::kEquation.key], 5u);
  EXPECT_EQ(hits.size(), 4u) << "nothing else was picked in the elements' boxes";
  EXPECT_GE(glyph_items.size(), 3u) << "several glyphs, each its item";
  // The surface's centre pixel.
  EXPECT_EQ(r->picked()->Get(0)->key()->str(), dt::kSurface.key);
  EXPECT_EQ(r->picked()->Get(0)->line(), dt::kSurface.line);
}

}  // namespace
