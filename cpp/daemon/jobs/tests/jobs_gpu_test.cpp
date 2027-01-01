// palladiond's render-side K9 jobs in process, on this host's device: what a render leaves when
// it stops part way, the sheet's size bounds against an output's aspect, an output size the
// device cannot allocate, and a package with Tier-1 content rendered and picked.
#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <set>

#include <flatbuffers/flatbuffers.h>

#include "caption.h"
#include "jobs_fixture.h"
#include "loop_seam.h"
#include "palladion/gpu/gpu.h"
#include "palladion/media/process.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/rhi/rhi.h"
#include "render_job.h"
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

// The frame loop's, which the CPU's driver can be too, by name (PALLADION_GPU_ADAPTER=llvmpipe).
bool have_loop_device() {
  palladion::gpu::DeviceOptions o;
  if (const char* name = std::getenv("PALLADION_GPU_ADAPTER")) o.adapter = name;
  std::string why;
  if (palladion::gpu::Device::create(o, &why)) return true;
  const char* v = std::getenv("PALLADION_REQUIRE_GPU");
  if (v && std::string(v) == "1") ADD_FAILURE() << why;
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

// The frame loop's own daemon, whose code for a node throws while it prepares a frame: that request ends by name, and the
// same process draws the next one. Run alone, by pld_daemon_jobs_loop_fault_test.
TEST(JobsGpu, ANodeThatThrowsEndsItsRequestAlone) {
  namespace graph = palladion::graph;
  const char* path = std::getenv("PALLADION_FRAME_PATH");
  if (!path || std::string(path) != "loop") GTEST_SKIP();
  static std::atomic<bool> bad{false};
  palladion::daemon::jobs::detail::loop_parts_edit() = [](palladion::render::source::Parts& parts) {
    parts.outputs = [](graph::Registry& r) {
      namespace loop = palladion::render::loop;
      loop::register_output_forms(r);
      graph::Implementation out = loop::output_implementation_of(graph::OutputKind::Rgba8);
      out.id = "test.thrower";
      out.exec.plan = [inner = out.exec.plan](std::span<const graph::NodeShape> s, const graph::PlanContext& c) {
        graph::Fragment f = inner(s, c);
        f.cpu = true;
        return f;
      };
      out.exec.cpu = [](const graph::CpuContext&) {
        if (bad) throw std::runtime_error("the node gave up");
      };
      std::string why;
      if (!r.add_implementation(out, &why)) throw std::logic_error(why);
      for (const auto cls : out.classes)
        if (!r.prefer(out.kind, cls, {out.id}, &why)) throw std::logic_error(why);
    };
  };
  Daemon daemon;
  const fs::path pkg = daemon.dir / "scene.pldn";
  const std::string hash = write_package(pkg, sliding_square(6));
  const auto render = [&](const char* name) {
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreateRenderRequestDirect(b, schema_id(), pkg.c_str(), size(b, 64, 36), (daemon.dir / name).c_str(), nullptr,
                                          true, false, hash.c_str()));
    const auto* r = daemon.call<W::RenderReply>("render", b);
    EXPECT_TRUE(r->outcome()->ok()) << diagnostics(r->outcome());
    EXPECT_EQ(r->backend_errors(), 0u);
    std::ifstream f(daemon.dir / name / "frames" / "000003.rgba", std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), {});
  };
  std::string before;
  try {
    before = render("before");
  } catch (const palladion::daemon::jobs::detail::LoopRefusal& e) {  // the loop's device, which is not have_device()'s
    const char* v = std::getenv("PALLADION_REQUIRE_GPU");
    if (v && std::string(v) == "1") FAIL() << e.what();
    GTEST_SKIP() << e.what();
  }
  EXPECT_EQ(before.size(), 64u * 36 * 4);
  bad = true;
  expect_refused([&] {
    try {
      render("bad");
    } catch (const palladion::daemon::jobs::detail::LoopRefusal& e) {
      ADD_FAILURE() << "a fault, and not a refusal that the present renderer may draw over: " << e.what();
    }
  }, "the node gave up");
  EXPECT_FALSE(fs::exists(daemon.dir / "bad" / "frames.json"));
  bad = false;
  EXPECT_EQ(render("after"), before);
}

TEST(JobsGpu, ASheetOfANarrowPortraitIsRefused) {
  if (!have_device()) GTEST_SKIP();
  Daemon daemon;
  const fs::path pkg = daemon.dir / "scene.pldn";
  const std::string hash = write_package(pkg, sliding_square(6));
  // A frame of the output's aspect (#360: another aspect is refused before the sheet's bound).
  const fs::path narrow = daemon.dir / "narrow.pldn";
  const std::string narrow_hash = write_package(narrow, sliding_square(6, std::array<double, 2>{8.0 * 16 / 4096, 8}));
  const fs::path out = daemon.dir / "sheet.png";
  flatbuffers::FlatBufferBuilder tall;
  tall.Finish(W::CreateSheetRequestDirect(tall, schema_id(), narrow.c_str(), size(tall, 16, 4096), out.c_str(), 12, 4,
                                          480, narrow_hash.c_str()));
  expect_refused([&] { daemon.call<W::SheetReply>("sheet", tall); }, "the sheet would be larger");
  EXPECT_FALSE(fs::exists(out));

  flatbuffers::FlatBufferBuilder normal;
  normal.Finish(W::CreateSheetRequestDirect(normal, schema_id(), pkg.c_str(), size(normal, 160, 90), out.c_str(), 12,
                                            4, 480, hash.c_str()));
  const auto* r = daemon.call<W::SheetReply>("sheet", normal);
  EXPECT_TRUE(r->outcome()->ok()) << diagnostics(r->outcome());
  EXPECT_TRUE(fs::exists(out));
}

TEST(JobsGpu, ASheetOfNamedFramesHasThemInOrderEachOverItsCaption) {
  if (!have_device()) GTEST_SKIP();
  Daemon daemon;
  const fs::path pkg = daemon.dir / "scene.pldn";
  const std::string hash = write_package(pkg, sliding_square(6));
  auto side = [&](bool captions) {
    const fs::path out = daemon.dir / "sheet.png";
    const std::vector<std::int64_t> frames = {4, 1};
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreateSheetRequestDirect(b, schema_id(), pkg.c_str(), size(b, 160, 90), out.c_str(), 12, 4, 160,
                                         hash.c_str(), true, &frames, captions, 13));
    const auto* r = daemon.call<W::SheetReply>("sheet", b);
    EXPECT_TRUE(r->outcome()->ok()) << diagnostics(r->outcome());
    EXPECT_EQ((std::vector<std::int64_t>(r->frames()->begin(), r->frames()->end())), frames);
    std::ifstream f(out, std::ios::binary);
    const std::string png(std::istreambuf_iterator<char>(f), {});
    auto u32 = [&](std::size_t at) {
      std::uint32_t v = 0;
      for (std::size_t k = 0; k < 4; ++k) v = v << 8 | static_cast<unsigned char>(png.at(at + k));
      return v;
    };
    return std::pair{u32(16), u32(20)};  // IHDR's width and height
  };
  const auto plain = side(false), captioned = side(true);
  EXPECT_EQ(plain, (std::pair{4u + 2 * 164, 4u + 94}));
  EXPECT_EQ(captioned.first, plain.first);
  EXPECT_GT(captioned.second, plain.second);
}

TEST(JobsGpu, ASheetOfARunOfFramesHasBothItsEndsAndNoMoreCellsThanFrames) {
  if (!have_device()) GTEST_SKIP();
  Daemon daemon;
  const fs::path pkg = daemon.dir / "scene.pldn", out = daemon.dir / "strip.png";
  const std::string hash = write_package(pkg, sliding_square(20));
  using Frames = std::vector<std::int64_t>;
  for (const auto& [first, last, want] : {std::tuple{std::int64_t(3), std::int64_t(12), Frames{3, 6, 9, 12}},
                                          std::tuple{std::int64_t(7), std::int64_t(8), Frames{7, 8}},
                                          std::tuple{std::int64_t(10), std::int64_t(-1), Frames{10, 13, 16, 19}},
                                          std::tuple{std::int64_t(0), std::int64_t(0), Frames{0}}}) {
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreateSheetRequestDirect(b, schema_id(), pkg.c_str(), size(b, 160, 90), out.c_str(), 4, 4, 160,
                                         hash.c_str(), true, nullptr, true, 1, first, last));
    const auto* r = daemon.call<W::SheetReply>("sheet", b);
    EXPECT_TRUE(r->outcome()->ok()) << diagnostics(r->outcome());
    EXPECT_EQ(Frames(r->frames()->begin(), r->frames()->end()), want);
  }
  // Nor has one of a whole scene, a picture's or a short one's.
  for (const auto& [length, want] : {std::pair{1, Frames{0}}, std::pair{3, Frames{0, 1, 2}}}) {
    const std::string of = write_package(pkg, sliding_square(length));
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreateSheetRequestDirect(b, schema_id(), pkg.c_str(), size(b, 160, 90), out.c_str(), 12, 4, 160, of.c_str()));
    const auto* r = daemon.call<W::SheetReply>("sheet", b);
    EXPECT_TRUE(r->outcome()->ok()) << diagnostics(r->outcome());
    EXPECT_EQ(Frames(r->frames()->begin(), r->frames()->end()), want);
  }
}

std::string text_of(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), {}};
}

/// A PNG's pixels, RGB.
std::vector<std::uint8_t> pixels_of(const fs::path& png) {
  const fs::path raw = png.string() + ".rgb";
  const auto r = palladion::media::run(palladion::media::pinnedTool("ffmpeg"), {"-v", "error", "-y", "-i", png.string(), "-f",
                                                                                "rawvideo", "-pix_fmt", "rgb24", raw.string()});
  EXPECT_EQ(r.status, 0) << r.err;
  const std::string bytes = text_of(raw);
  return {bytes.begin(), bytes.end()};
}

// A sheet of 160 x 90 cells of several packages' frames.
struct Part {
  std::string package, hash;
  std::vector<std::int64_t> frames;
  std::vector<std::string> labels = {};
};
const W::SheetReply* sheet_of_parts(Daemon& daemon, const std::vector<Part>& asked, std::uint32_t columns) {
  flatbuffers::FlatBufferBuilder b;
  std::vector<flatbuffers::Offset<W::SheetPart>> parts;
  for (const Part& a : asked) {
    const auto labels = a.labels.empty() ? 0 : b.CreateVectorOfStrings(a.labels);
    const auto package = b.CreateString(a.package), hash = b.CreateString(a.hash);
    const auto frames = b.CreateVector(a.frames);
    parts.push_back(W::CreateSheetPart(b, package, hash, frames, labels));
  }
  b.Finish(W::CreateSheetRequestDirect(b, schema_id(), nullptr, size(b, 160, 90), "sheet.png", 12, columns, 160, nullptr,
                                       true, nullptr, true, 1, 0, -1, &parts));
  return daemon.call<W::SheetReply>("sheet", b);
}

// One shot that only the loop draws makes a film's sheet the loop's, with no renderer named.
TEST(JobsGpu, ASheetOfPartsIsTheLoopsWhereOneOfThemIs) {
  if (!have_device()) GTEST_SKIP();
  Daemon daemon;
  const std::string a = write_package(daemon.dir / "a.pldn", sliding_square(9)),
                    b = write_package(daemon.dir / "b.pldn", sliding_square(9, {}, true));
  const auto* r = sheet_of_parts(daemon, {{"a.pldn", a, {0}}, {"b.pldn", b, {8}}}, 2);
  ASSERT_TRUE(r->outcome()->ok()) << diagnostics(r->outcome());
  EXPECT_EQ(r->renderer()->str(), "loop");
}

TEST(JobsGpu, ASheetOfPartsHasTheCellsOfEachPackagesOwnSheet) {
  if (!have_device()) GTEST_SKIP();
  Daemon daemon;
  daemon.roots.cache = daemon.dir / "cache";
  // Two scenes: another length, and another frame of the same shape.
  const std::string a = write_package(daemon.dir / "a.pldn", sliding_square(20)),
                    b = write_package(daemon.dir / "b.pldn", sliding_square(9, std::array<double, 2>{16, 9}));
  const std::string cut = "a_name-longer-than-its-cell-is-wide";
  const std::vector<Part> parts = {{"a.pldn", a, {14, 3}, {"a 0:00.2", cut}}, {"b.pldn", b, {8, 0}}, {"a.pldn", a, {7}, {"a-2"}}};
  const auto* r = sheet_of_parts(daemon, parts, 2);
  ASSERT_TRUE(r->outcome()->ok()) << diagnostics(r->outcome());
  EXPECT_EQ(r->backend_errors(), 0u);
  EXPECT_EQ(r->rendered(), 5u);
  EXPECT_EQ((std::vector<std::int64_t>(r->frames()->begin(), r->frames()->end())), (std::vector<std::int64_t>{14, 3, 8, 0, 7}));
  const std::vector<std::uint8_t> got = pixels_of(daemon.dir / "sheet.png");
  EXPECT_EQ(text_of(daemon.dir / "sheet.png.json"),
            "{\n  \"format\": \"palladion.sheet/0\",\n  \"columns\": 2,\n  \"cells\": [\n"
            "    {\"cell\": 0, \"frame\": 14, \"seconds\": 0.2333, \"package\": \"a.pldn\", \"label\": \"a 0:00.2\"},\n"
            "    {\"cell\": 1, \"frame\": 3, \"seconds\": 0.0500, \"package\": \"a.pldn\", \"label\": \"" + cut + "\"},\n"
            "    {\"cell\": 2, \"frame\": 8, \"seconds\": 0.1333, \"package\": \"b.pldn\"},\n"
            "    {\"cell\": 3, \"frame\": 0, \"seconds\": 0.0000, \"package\": \"b.pldn\"},\n"
            "    {\"cell\": 4, \"frame\": 7, \"seconds\": 0.1167, \"package\": \"a.pldn\", \"label\": \"a-2\"}\n  ]\n}\n");

  // The same cells, each from a sheet of its package alone. A label takes its default caption's place.
  constexpr std::uint32_t w = 4 + 2 * 164, one = 4 + 164;
  const std::uint32_t ch = 90 + palladion::daemon::jobs::caption_height(), h = 4 + 3 * (ch + 4);
  std::vector<std::uint8_t> want(std::size_t(w) * h * 3, 48);
  std::uint32_t cell = 0;
  for (const Part& p : parts)
    for (std::size_t i = 0; i < p.frames.size(); ++i, ++cell) {
      const std::vector<std::int64_t> frame = {p.frames[i]};
      flatbuffers::FlatBufferBuilder f;
      f.Finish(W::CreateSheetRequestDirect(f, schema_id(), p.package.c_str(), size(f, 160, 90), "one.png", 12, 4, 160,
                                           p.hash.c_str(), false, &frame, p.labels.empty(), cell + 1));
      const auto* s = daemon.call<W::SheetReply>("sheet", f);
      ASSERT_TRUE(s->outcome()->ok()) << diagnostics(s->outcome());
      const std::vector<std::uint8_t> its = pixels_of(daemon.dir / "one.png");
      const std::uint32_t x0 = 4 + cell % 2 * 164, y0 = 4 + cell / 2 * (ch + 4), rows = p.labels.empty() ? ch : 90;
      ASSERT_EQ(its.size(), std::size_t(one) * (rows + 8) * 3);
      for (std::uint32_t y = 0; y < rows; ++y)
        std::copy_n(&its[(std::size_t(4 + y) * one + 4) * 3], 160 * 3, &want[(std::size_t(y0 + y) * w + x0) * 3]);
      if (!p.labels.empty()) palladion::daemon::jobs::draw_caption(p.labels[i], want, w, x0, y0 + 90, 160);
    }
  EXPECT_TRUE(got == want);
  EXPECT_EQ(text_of(daemon.dir / "one.png.json"), "{\n  \"format\": \"palladion.sheet/0\",\n  \"columns\": 1,\n  \"cells\": [\n"
                                                  "    {\"cell\": 0, \"frame\": 7, \"seconds\": 0.1167}\n  ]\n}\n");

  // Again: the present renderer has every frame in its cache, the loop keeps none.
  const bool loop = r->renderer()->str() == "loop";
  const auto* again = sheet_of_parts(daemon, parts, 2);
  EXPECT_EQ(again->cached(), loop ? 0u : 5u);
  EXPECT_EQ(again->rendered(), loop ? 5u : 0u);
  EXPECT_TRUE(pixels_of(daemon.dir / "sheet.png") == want);
}

// The first package's frames are drawn when the second is met.
TEST(JobsGpu, ASheetOfPartsWithALaterOneThatCannotBeShownLeavesTheOldSheet) {
  if (!have_device()) GTEST_SKIP();
  Daemon daemon;
  const std::string a = write_package(daemon.dir / "a.pldn", sliding_square(20)),
                    tall = write_package(daemon.dir / "tall.pldn", sliding_square(9, std::array<double, 2>{4.5, 8}));
  { std::ofstream(daemon.dir / "sheet.png") << "the old sheet"; }
  { std::ofstream(daemon.dir / "sheet.png.json") << "its cells"; }
  const Part first{"a.pldn", a, {2}};
  expect_refused([&] { sheet_of_parts(daemon, {first, {"a.pldn", a, {5, 20}}}, 2); },
                 "a.pldn: frame 20 is outside the scene's 20 frames");
  expect_refused([&] { sheet_of_parts(daemon, {first, {"tall.pldn", tall, {5}}}, 2); }, "tall.pldn: preset preview: ");
  const auto* r = sheet_of_parts(daemon, {first, {"tall.pldn", a, {5}}}, 2);
  EXPECT_FALSE(r->outcome()->ok());
  EXPECT_TRUE(has_code(r->outcome(), "PACKAGE_CHANGED")) << diagnostics(r->outcome());
  EXPECT_NE(diagnostics(r->outcome()).find("tall.pldn: "), std::string::npos);
  EXPECT_EQ(text_of(daemon.dir / "sheet.png"), "the old sheet");
  EXPECT_EQ(text_of(daemon.dir / "sheet.png.json"), "its cells");
}

TEST(JobsGpu, AnOutputLargerThanTheDeviceAllowsIsAJobError) {
  if (!have_device()) GTEST_SKIP();
  Daemon daemon;
  const fs::path pkg = daemon.dir / "scene.pldn";
  const std::string hash = write_package(pkg, sliding_square(6));
  const fs::path out = daemon.dir / "render";
  // Each of the 16:9 frame's aspect (#360: another aspect is refused before the device), and
  // beyond every device's 2D limit: 0xFFFFFFF0 x 0x8FFFFFF7 is exactly 16:9.
  for (const auto& [w, h] : {std::pair{0xFFFFFFF0u, 0x8FFFFFF7u}, std::pair{1u << 24, 9u << 20}}) {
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
  for (const char* renderer : {"loop", "present"}) {
    SCOPED_TRACE(renderer);
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreatePickRequestDirect(b, schema_id(), pkg.c_str(), W::CreateRenderSettingsDirect(b, "preview", w, h), 0,
                                        &flat, hash.c_str(), renderer));
    const auto* r = daemon.call<W::PickReply>("pick", b);
    ASSERT_TRUE(r->outcome()->ok()) << diagnostics(r->outcome());
    EXPECT_EQ(r->renderer()->str(), renderer);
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

    // Compare a small, out-of-order query to the sweep. The next daemon call replaces the reply.
    const auto other = r->picked()->size() - 1;
    const std::vector<std::uint32_t> expected = {r->picked()->Get(other)->entity(), r->picked()->Get(0)->entity(),
                                                 r->picked()->Get(other)->entity()};
    auto pick = [&](const std::vector<std::uint32_t>& points) {
      flatbuffers::FlatBufferBuilder q;
      q.Finish(W::CreatePickRequestDirect(q, schema_id(), pkg.c_str(), size(q, w, h), 0, &points, hash.c_str(), renderer));
      return daemon.call<W::PickReply>("pick", q);
    };
    const auto* few = pick({flat[2 * other], flat[2 * other + 1], centre[0], centre[1], flat[2 * other], flat[2 * other + 1]});
    ASSERT_TRUE(few->outcome()->ok()) << diagnostics(few->outcome());
    ASSERT_EQ(few->picked()->size(), expected.size());
    for (std::uint32_t i = 0; i < expected.size(); ++i) EXPECT_EQ(few->picked()->Get(i)->entity(), expected[i]);
    EXPECT_EQ(few->picked()->Get(1)->key()->str(), dt::kSurface.key);
    EXPECT_EQ(few->backend_errors(), 0u);
    expect_refused([&] { pick({0, 0, w, 0}); }, "outside the");
  }
}

// Two sheets that shine by themselves, .045 four metres away on the left and .72 eight away on the right, and a drawing over
// them. At an EV100 of -log2(1.2) their light is as they were given it.
TEST(JobsGpu, AMeterGivesTheExposureOfWhatIsNamedOrInFocus) {
  if (!have_loop_device()) GTEST_SKIP();
  using P = S::PropertyId;
  et::Package p;
  p.t().root = p.frames(4);
  const auto shine = [&](double x, double z, double size, double light) {
    const std::uint32_t m = p.mesh(0);
    p.base(m, P::Translation, et::constant({x, -size / 4, z}));
    p.base(m, P::Scale, et::constant({size, size, size}));
    p.base(m, P::BaseColor, et::constant({0, 0, 0}));
    p.base(m, P::Emission, et::constant({light, light, light}));
    return m;
  };
  const std::uint32_t near = shine(-1.6, -4, 2, .045), far = shine(.4, -8, 4, .72), behind = shine(0, 5, 2, 1);
  const std::uint32_t over = p.path(0, et::unit_square());
  p.base(over, P::FillOpacity, et::constant({1}));
  p.base(over, P::Translation, et::constant({-6, 3, 0}));
  const std::uint32_t camera = p.camera();
  p.base(camera, P::ExposureEv100, et::constant({-std::log2(1.2)}));
  p.base(camera, P::Aperture, et::constant({.2}));
  p.base(camera, P::FocusDistance, et::constant({4}));
  p.base(p.picture_finish(), P::Exposure, et::constant({-1.5}));
  ir::Diagnostics d;
  const auto built = ir::build_package(p.wire(), d);
  ASSERT_TRUE(built) << et::messages(d);
  Daemon daemon;
  const fs::path file = daemon.dir / "light.pldn";
  const std::string hash = write_package(file, built->file);
  const auto meter = [&](std::vector<std::uint32_t> nodes) {
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreateMeterRequestDirect(b, schema_id(), file.c_str(), hash.c_str(), W::CreateRenderSettingsDirect(b, "preview", 640, 360), 1, &nodes));
    const auto* r = daemon.call<W::MeterReply>("meter", b);
    EXPECT_TRUE(r->outcome()->ok()) << diagnostics(r->outcome());
    EXPECT_EQ(r->backend_errors(), 0u);
    return r;
  };
  const auto* r = meter({near});
  EXPECT_EQ(r->none(), W::Unmetered::No);
  EXPECT_EQ(r->of(), W::Metered::Named);
  EXPECT_NEAR(r->light(), .045, 1e-3);
  EXPECT_DOUBLE_EQ(r->exposure(), 2);
  EXPECT_NEAR(r->stated(), -1.5, 1e-3) << "beside the new one, which is the whole of it";
  EXPECT_NEAR(r->nearest(), 4, .03);
  EXPECT_NEAR(r->farthest(), 4, .03);
  EXPECT_GT(r->share(), .02);
  EXPECT_DOUBLE_EQ(meter({far})->exposure(), -2);
  EXPECT_EQ(meter({near, far})->of(), W::Metered::Named);
  r = meter({});
  EXPECT_EQ(r->of(), W::Metered::Focus);
  EXPECT_DOUBLE_EQ(r->exposure(), 2);
  EXPECT_EQ(meter({behind})->none(), W::Unmetered::Hidden);
  EXPECT_EQ(meter({over})->none(), W::Unmetered::Flat);
  expect_refused([&] { meter({1000}); }, "node 1000 is none");
}

// The square moves a unit a frame: under a whole frame's blur its picture covers more of the row than it does at any instant.
TEST(JobsGpu, APickIsOfTheFramesOpeningWhateverTheBlur) {
  if (!have_device()) GTEST_SKIP();
  Daemon daemon;
  const fs::path pkg = daemon.dir / "scene.pldn";
  const std::string hash = write_package(pkg, sliding_square(6));
  std::vector<std::uint32_t> row;
  for (std::uint32_t x = 0; x < 320; ++x) row.insert(row.end(), {x, 90});
  auto pick = [&](std::uint32_t angle, std::uint32_t steps, const char* renderer) {
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreatePickRequestDirect(
        b, schema_id(), pkg.c_str(), W::CreateRenderSettingsDirect(b, "preview", 320, 180, nullptr, angle, steps), 3, &row,
        hash.c_str(), renderer));
    const auto* r = daemon.call<W::PickReply>("pick", b);
    EXPECT_TRUE(r->outcome()->ok()) << diagnostics(r->outcome());
    std::vector<std::uint32_t> entities;
    if (r->picked())
      for (const W::Picked* p : *r->picked()) entities.push_back(p->entity());
    return entities;
  };
  for (const char* renderer : {"loop", "present"}) {
    SCOPED_TRACE(renderer);
    const auto sharp = pick(0, 0, renderer);
    ASSERT_EQ(sharp.size(), 320u);
    EXPECT_NE(std::count(sharp.begin(), sharp.end(), 0u), 320) << "the row crosses the square";
    EXPECT_EQ(pick(360, 4, renderer), sharp);
    EXPECT_EQ(pick(360, 0, renderer), sharp);  // which the loop draws of two views on Vulkan
  }
}

// A camera 20 units ahead of a frame 8 high goes 2 to the right over frames 0 to 4. A square at x = 4 stands 10 before it, and
// one of twice its size at x = 1 stands 40 before it: both are in the frame's middle at the end, the near one over the other.
std::vector<std::uint8_t> squares_in_the_world() {
  using P = S::PropertyId;
  et::Package p;
  const auto way = p.frames(4, "way");
  p.t().root = p.seq({way, p.frames(2, "after")});
  const auto camera = p.camera();
  p.base(camera, P::VerticalFov, et::constant({2 * std::atan(4.0 / 20)}));
  p.tween(camera, P::Translation, way, et::constant({0, 0, 20}), et::constant({2, 0, 20}));
  const auto view = p.group();
  p.pkg->composition->view_group = view;
  for (const auto& [distance, x, size] : {std::array{10., 4., 1.}, std::array{40., 1., 2.}}) {
    const auto layer = p.group(view), square = p.path(layer, et::unit_square());
    auto entry = std::make_unique<S::WorldLayerT>();
    entry->laid_out_at = std::make_unique<S::TimeAnchor>(S::TimeAnchorKind::SceneStart, 0);
    p.pkg->composition->nodes[layer]->world.push_back(std::move(entry));
    p.base(layer, P::WorldChoice, et::constant({1}));
    p.base(layer, P::Distance, et::constant({distance}));
    p.base(square, P::Translation, et::constant({x, 0, 0}));
    p.base(square, P::Scale, et::constant({size, size, 1}));
    p.base(square, P::FillOpacity, et::constant({1}));
  }
  ir::Diagnostics d;
  std::optional<ir::BuiltPackage> built = ir::build_package(p.wire(), d);
  if (!built) throw std::runtime_error("the test package does not build: " + et::messages(d));
  return std::move(built->file);
}

TEST(JobsGpu, APickFindsWhatStandsInTheWorldWhereTheCameraSeesIt) {
  if (!have_device()) GTEST_SKIP();
  Daemon daemon;
  const fs::path pkg = daemon.dir / "scene.pldn";
  const std::string hash = write_package(pkg, squares_in_the_world());
  // In units of the frame, from its middle; 40 pixels each.
  const auto pick = [&](std::uint32_t frame, std::vector<std::array<double, 2>> places) {
    std::vector<std::uint32_t> at;
    for (const auto& [x, y] : places) at.insert(at.end(), {std::uint32_t(320 + 40 * x), std::uint32_t(180 - 40 * y)});
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreatePickRequestDirect(b, schema_id(), pkg.c_str(), W::CreateRenderSettingsDirect(b, "preview", 640, 360), frame, &at,
                                        hash.c_str(), "loop"));
    const auto* r = daemon.call<W::PickReply>("pick", b);
    EXPECT_TRUE(r->outcome()->ok()) << diagnostics(r->outcome());
    std::vector<std::uint32_t> entities;
    if (r->picked())
      for (const W::Picked* p : *r->picked()) entities.push_back(p->entity());
    return entities;
  };
  const auto before = pick(0, {{4, 0}, {1, 0}, {-2, 0}}), after = pick(4, {{0, 0}, {1.5, 0}, {4, 0}});
  ASSERT_EQ(before.size(), 3u);
  EXPECT_NE(before[0], 0u);
  EXPECT_NE(before[1], 0u);
  EXPECT_NE(before[0], before[1]);
  EXPECT_EQ(before[2], 0u);
  EXPECT_EQ(after, before);
}

// A triangle that a rectangle lights, which no pass but the lit view's draws light of, and which casts a shadow.
std::vector<std::uint8_t> lit_by_a_panel(bool in_mist = false, bool under_a_sky = false, bool moves = false, bool bright = false, int frames = 0, bool unseen = false) {
  using P = S::PropertyId;
  et::Package p;
  p.t().root = p.frames(frames ? frames : moves ? 3 : 2);
  const auto camera = p.camera(), mesh = p.mesh(0), panel = p.light(0, S::LightKind::Rectangle);
  p.base(camera, P::VerticalFov, et::constant({2 * std::atan(4.0 / 20)}));
  p.base(camera, P::Translation, et::constant({0, 0, 20}));
  p.base(mesh, P::Scale, et::constant({3, 3, 1}));
  if (bright) p.base(mesh, P::BaseColor, et::constant({3, 1, .5}));
  if (moves) p.tween(mesh, P::Translation, p.t().root, et::constant({0, 0, 0}), et::constant({1, 0, 0}));
  p.base(panel, P::Translation, et::constant({0, 0, 5}));
  p.base(panel, P::Power, et::constant({900}));
  auto& of = *p.pkg->composition->nodes[panel]->kind.AsLight();
  of.width = of.height = 1;
  if (in_mist)
    if (const auto mist = p.density(S::DensityKind::Ball, true); unseen) p.base(mist, P::Visible, et::constant({0}));
  if (under_a_sky) {
    const auto sky = p.light(0, S::LightKind::Sky);
    p.base(sky, P::LightColor, et::constant({.8, .1, 0})), p.base(sky, P::HorizonColor, et::constant({.2, .3, .4})), p.base(sky, P::GroundColor, et::constant({.05, .05, .1}));
    p.base(sky, P::Illuminance, et::constant({1}));
  }
  ir::Diagnostics d;
  std::optional<ir::BuiltPackage> built = ir::build_package(p.wire(), d);
  if (!built) throw std::runtime_error("the test package does not build: " + et::messages(d));
  return std::move(built->file);
}

TEST(JobsGpu, WhoseAPixelIsNeedsNoLight) {
  if (!have_device()) GTEST_SKIP();
  Daemon daemon;
  const fs::path pkg = daemon.dir / "scene.pldn", out = daemon.dir / "render";
  const std::string hash = write_package(pkg, lit_by_a_panel());
  const std::vector<std::uint32_t> at{360, 140, 280, 220};  // in the triangle, and beside it
  flatbuffers::FlatBufferBuilder b;
  b.Finish(W::CreatePickRequestDirect(b, schema_id(), pkg.c_str(), W::CreateRenderSettingsDirect(b, "preview", 640, 360), 0, &at, hash.c_str(), "loop"));
  const auto* r = daemon.call<W::PickReply>("pick", b);
  ASSERT_TRUE(r->outcome()->ok()) << diagnostics(r->outcome());
  ASSERT_EQ(r->picked()->size(), 2u);
  const std::uint32_t triangle = r->picked()->Get(0)->entity();
  EXPECT_NE(triangle, 0u);
  EXPECT_EQ(r->picked()->Get(1)->entity(), 0u);
  flatbuffers::FlatBufferBuilder q;
  const std::vector<std::int64_t> frames{0};
  q.Finish(W::CreateRenderRequestDirect(q, schema_id(), pkg.c_str(), W::CreateRenderSettingsDirect(q, "preview", 640, 360), out.c_str(), &frames,
                                        true, true, hash.c_str()));
  const auto* whole = daemon.call<W::RenderReply>("render", q);
  ASSERT_TRUE(whole->outcome()->ok()) << diagnostics(whole->outcome());
  std::ifstream f(out / "frames" / "000000.entity", std::ios::binary);
  const std::string ids(std::istreambuf_iterator<char>(f), {});
  ASSERT_EQ(ids.size(), 640u * 360 * 4);
  std::uint32_t id = 0;
  std::memcpy(&id, ids.data() + 4 * (640 * 140 + 360), 4);
  EXPECT_EQ(id, triangle);
}

// Two equal squares at one place: the first shows for two frames, then the second for two.
std::vector<std::uint8_t> traded_squares() {
  et::Package p;
  std::uint32_t squares[2];
  for (std::uint32_t& n : squares) {
    n = p.path(0, et::unit_square());
    p.base(n, S::PropertyId::FillColor, et::constant({0.2, 0.6, 1.0}));
    p.base(n, S::PropertyId::FillOpacity, et::constant({1.0}));
  }
  p.base(squares[1], S::PropertyId::Visible, et::constant({0}));
  const std::uint32_t first = p.frames(2, "first"), second = p.frames(2, "second");
  p.t().root = p.seq({first, second});
  p.tween(squares[0], S::PropertyId::Visible, second, et::constant({0}), et::constant({0}));
  p.tween(squares[1], S::PropertyId::Visible, second, et::constant({1}), et::constant({1}));
  ir::Diagnostics d;
  std::optional<ir::BuiltPackage> built = ir::build_package(p.wire(), d);
  if (!built) throw std::runtime_error("the test package does not build: " + et::messages(d));
  return std::move(built->file);
}

// Frames that look the same share a key, a picture and what the loop keeps for it. Whose pixels they are is each frame's own.
// All the light of a frame (RenderSettings.light_samples) is the loop's to draw, in pictures alone; each count of samples is a picture of
// its own, and what isn't followed yet is named, with no other picture in its place.
bool follows_light() {
  if (!have_loop_device()) return false;
  palladion::gpu::DeviceOptions o;
  if (const char* name = std::getenv("PALLADION_GPU_ADAPTER")) o.adapter = name;
  o.rays = true;
  const auto device = palladion::gpu::Device::create(o);
  return device && device->facts().rays.enabled && device->deviceClass() == palladion::gpu::DeviceClass::VulkanCore;
}

TEST(JobsGpu, AllTheLightIsForPicturesAndNamesWhatItCannotFollow) {
  if (!follows_light()) GTEST_SKIP() << "all the light is followed on Vulkan alone, by a device that traces rays";
  Daemon daemon;
  const fs::path plain = daemon.dir / "plain.pldn", mist = daemon.dir / "mist.pldn", out = daemon.dir / "picture.png";
  const std::string plain_hash = write_package(plain, lit_by_a_panel(false, true)), mist_hash = write_package(mist, lit_by_a_panel(true));
  const auto settings = [](flatbuffers::FlatBufferBuilder& b, std::uint32_t samples, float grain = 0) {
    return W::CreateRenderSettingsDirect(b, "preview", 320, 180, nullptr, 0, 0, nullptr, nullptr, nullptr, nullptr, samples, nullptr, grain);
  };
  std::pair<float, float> said;  // the grain of the last picture, and its samples
  const auto draw = [&](const fs::path& of, const std::string& hash, std::uint32_t samples, const char* renderer = nullptr, float grain = 0) {
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreateFrameRequestDirect(b, schema_id(), of.c_str(), hash.c_str(), settings(b, samples, grain), 0, out.c_str(), false, renderer));
    const auto* r = daemon.call<W::FrameReply>("frame", b);
    said = {r->light_grain(), r->light_samples()};
    EXPECT_TRUE(r->outcome()->ok()) << diagnostics(r->outcome());
    EXPECT_EQ(r->renderer()->str(), "loop");
    EXPECT_EQ(r->backend_errors(), 0u);
    std::ifstream file(out, std::ios::binary);
    return std::pair{r->render_key()->str(), std::string(std::istreambuf_iterator<char>(file), {})};
  };
  const auto few = draw(plain, plain_hash, 16), more = draw(plain, plain_hash, 64), again = draw(plain, plain_hash, 16), without = draw(plain, plain_hash, 0, "loop");
  EXPECT_EQ(again, few);
  EXPECT_EQ(said, std::pair(0.f, 0.f)) << "drawn without all of its light";
  draw(plain, plain_hash, 2048);  // of many sums
  EXPECT_GE(said.second, 2048);
  // Until it is good enough.
  const auto good = draw(plain, plain_hash, 0, nullptr, 3);
  const auto [first, took] = said;
  EXPECT_TRUE(first > 0 && first <= 3.3f && took > 0) << first << " codes after " << took << " samples a pixel";
  const auto better = draw(plain, plain_hash, 0, nullptr, 1);
  EXPECT_TRUE(said.first > 0 && said.first <= 1.1f && said.second > took) << said.first << " codes after " << said.second << " samples a pixel";
  EXPECT_NE(better, good);
  EXPECT_EQ(draw(plain, plain_hash, 0, nullptr, 3), good) << "after a better one";
  {  // several frames are described by another worker than one: with the same light
    flatbuffers::FlatBufferBuilder b;
    const std::vector frames{W::CreateFrameDescriptor(b, 0), W::CreateFrameDescriptor(b, 1)};
    b.Finish(W::CreateKeysRequestDirect(b, schema_id(), plain.c_str(), settings(b, 16), &frames, plain_hash.c_str()));
    const auto* r = daemon.call<W::KeysReply>("keys", b);
    ASSERT_TRUE(r->outcome()->ok()) << diagnostics(r->outcome());
    EXPECT_EQ(r->render_keys()->Get(0)->str(), few.first);
  }
  EXPECT_EQ((std::set{few.first, more.first, without.first}).size(), 3u);
  EXPECT_EQ((std::set{few.second, more.second, without.second}).size(), 3u);
  fs::remove(out);
  expect_refused([&] { draw(mist, mist_hash, 16); }, "ALL_LIGHT_UNSUPPORTED: all the light isn't followed yet in a frame with light or mist in the air");
  EXPECT_FALSE(fs::exists(out));
  expect_refused([&] { draw(plain, plain_hash, 16, "present"); }, "ALL_LIGHT_UNSUPPORTED");

  // A colour above 1 is drawn, and who asked is told whose it is and what is held.
  const fs::path bright = daemon.dir / "bright.pldn";
  const std::string bright_hash = write_package(bright, lit_by_a_panel(false, false, false, true));
  flatbuffers::FlatBufferBuilder b;
  b.Finish(W::CreateFrameRequestDirect(b, schema_id(), bright.c_str(), bright_hash.c_str(), settings(b, 16), 0, out.c_str()));
  const auto* r = daemon.call<W::FrameReply>("frame", b);
  EXPECT_TRUE(r->outcome()->ok()) << diagnostics(r->outcome());
  EXPECT_NE(diagnostics(r->outcome()).find("LIGHT_HELD"), std::string::npos) << diagnostics(r->outcome());
}

TEST(JobsGpu, AVideoWithAllTheLight) {
  if (!follows_light()) GTEST_SKIP() << "all the light is followed on Vulkan alone, by a device that traces rays";
  Daemon daemon;
  const fs::path moves = daemon.dir / "moves.pldn", rests = daemon.dir / "rests.pldn";
  const std::string moves_hash = write_package(moves, lit_by_a_panel(false, true, true)), rests_hash = write_package(rests, lit_by_a_panel(false, true));
  const auto settings = [](flatbuffers::FlatBufferBuilder& b, std::uint32_t samples) {
    return W::CreateRenderSettingsDirect(b, "preview", 320, 180, nullptr, 0, 0, nullptr, nullptr, nullptr, nullptr, samples);
  };
  std::set<std::string> keys;
  for (const auto& [pkg, hash, drawn] : {std::tuple{moves, moves_hash, 3u}, std::tuple{rests, rests_hash, 1u}})
    for (const auto& [sink, bits] : std::vector<std::pair<std::string, std::uint8_t>>{{"readback", 8}, {"hardware", 8}, {"hardware", 10}}) {
      for (const std::uint32_t samples : {16u, 1024u}) {
        SCOPED_TRACE(pkg.filename().string() + ", " + sink + ", " + std::to_string(bits) + " bits, " + std::to_string(samples));
        flatbuffers::FlatBufferBuilder b;
        b.Finish(W::CreateChunkPlanRequestDirect(b, schema_id(), pkg.c_str(), hash.c_str(), settings(b, samples), sink.c_str(), "", false, 0, 0, bits));
        const W::ChunkPlanReply* plan = nullptr;
        try {
          plan = daemon.call<W::ChunkPlanReply>("chunk_plan", b);
        } catch (const std::exception& x) {
          if (std::string(x.what()).find("no hardware sink") == std::string::npos || std::getenv("PALLADION_REQUIRE_HARDWARE_ENCODER")) throw;
          continue;
        }
        ASSERT_TRUE(plan->outcome()->ok()) << diagnostics(plan->outcome());
        ASSERT_EQ(plan->chunks()->size(), 1u);
        const std::string epoch = plan->render_epoch()->str(), key = plan->chunks()->Get(0)->key()->str();
        const std::int64_t frames = plan->chunks()->Get(0)->count();
        EXPECT_TRUE(keys.insert(key).second) << "a chunk of another picture under the same name";
        const fs::path made = daemon.dir / key;
        fs::create_directories(made);
        flatbuffers::FlatBufferBuilder e;
        const std::vector specs{W::CreateChunkSpecDirect(e, 0, frames, key.c_str())};
        e.Finish(W::CreateChunkEncodeRequestDirect(e, schema_id(), pkg.c_str(), hash.c_str(), settings(e, samples), sink.c_str(), epoch.c_str(), &specs, made.c_str(), "", true, false, "", 0, bits));
        const auto* r = daemon.call<W::ChunkEncodeReply>("chunk_encode", e);
        ASSERT_TRUE(r->outcome()->ok()) << diagnostics(r->outcome());
        EXPECT_EQ(r->frames(), std::uint64_t(frames));
        EXPECT_EQ(r->rendered(), drawn);
        EXPECT_EQ(r->backend_errors(), 0u);
        std::uintmax_t bytes = 0;
        for (const auto& f : fs::recursive_directory_iterator(made)) bytes += f.is_regular_file() ? f.file_size() : 0;
        EXPECT_GT(bytes, 100u);
      }
    }

  // Cut by the second, as each frame of it is dear; the ordinary one is a single chunk.
  const fs::path longer = daemon.dir / "longer.pldn";
  const std::string longer_hash = write_package(longer, lit_by_a_panel(false, true, true, false, 240));
  for (const std::uint32_t samples : {0u, 16u}) {
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreateChunkPlanRequestDirect(b, schema_id(), longer.c_str(), longer_hash.c_str(), settings(b, samples), "readback"));
    const auto* plan = daemon.call<W::ChunkPlanReply>("chunk_plan", b);
    ASSERT_TRUE(plan->outcome()->ok()) << diagnostics(plan->outcome());
    EXPECT_EQ(plan->chunks()->size(), samples ? 240 * plan->rate_den() / plan->rate_num() : 1u) << plan->rate_num() << "/" << plan->rate_den();
  }
}

// A polished block beside a red one, under a sky that what stands in its way shuts out: the metal mirrors the red.
std::vector<std::uint8_t> metal_beside_red() {
  using P = S::PropertyId;
  et::Package p;
  p.t().root = p.frames(2);
  const auto camera = p.camera(), sky = p.light(0, S::LightKind::Sky);
  p.base(camera, P::VerticalFov, et::constant({2 * std::atan(4.0 / 20)}));
  p.base(camera, P::Translation, et::constant({0, 0, 20})), p.base(camera, P::ExposureEv100, et::constant({0}));
  for (const P part : {P::LightColor, P::HorizonColor, P::GroundColor}) p.base(sky, part, et::constant({.3, .4, .5}));
  p.base(sky, P::Illuminance, et::constant({1}));
  const auto plate = [&](std::array<double, 3> at, std::array<double, 4> turned, std::array<double, 3> color, double metal, double rough) {
    S::MeshResourceT m;
    m.data = std::make_unique<S::ResourceRef>(p.ref(et::mesh_data({-2, -2, 0, 2, -2, 0, 2, 2, 0, -2, 2, 0}, {0, 1, 2, 0, 2, 3})));
    S::SurfaceT s;
    s.source.Set(std::move(m));
    s.double_sided = true;
    S::NodeKindUnion k;
    k.Set(std::move(s));
    const auto n = p.add(std::move(k), 0, "Mesh");
    p.base(n, P::Translation, et::constant({at[0], at[1], at[2]})), p.base(n, P::Rotation, et::constant({turned[0], turned[1], turned[2], turned[3]}));
    p.base(n, P::BaseColor, et::constant({color[0], color[1], color[2]})), p.base(n, P::Metalness, et::constant({metal})), p.base(n, P::Roughness, et::constant({rough}));
  };
  // Turned by half a right angle to the camera, the metal shows what stands on its right, face to face with it.
  plate({-1, 0, 0}, {0, std::sin(M_PI / 8), 0, std::cos(M_PI / 8)}, {1, 1, 1}, 1, .05);
  plate({3, 0, 0}, {0, std::sin(M_PI / 4), 0, std::cos(M_PI / 4)}, {.9, .05, .05}, 0, 1);
  ir::Diagnostics d;
  std::optional<ir::BuiltPackage> built = ir::build_package(p.wire(), d);
  if (!built) throw std::runtime_error("the test package does not build: " + et::messages(d));
  return std::move(built->file);
}

// RenderSettings.light: "quick" leaves out what polished things mirror of those beside them. It is another picture under
// other keys, in a video's plan too; no word is "full".
TEST(JobsGpu, QuickLightMirrorsNoThingsAndSharesNoFrames) {
  if (!have_loop_device()) GTEST_SKIP();
  {
    palladion::gpu::DeviceOptions o;
    if (const char* name = std::getenv("PALLADION_GPU_ADAPTER")) o.adapter = name;
    o.rays = true;
    const auto device = palladion::gpu::Device::create(o);
    if (!device || !device->facts().rays.enabled) GTEST_SKIP() << "the device traces no rays";
    if (device->deviceClass() != palladion::gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "things are mirrored on Vulkan alone";
  }
  Daemon daemon;
  const fs::path lit = daemon.dir / "lit.pldn", flat = daemon.dir / "flat.pldn", out = daemon.dir / "picture.png";
  const std::string lit_hash = write_package(lit, metal_beside_red()), flat_hash = write_package(flat, sliding_square(2));
  const auto settings = [](flatbuffers::FlatBufferBuilder& b, const char* light, const char* preset = "preview") {
    return W::CreateRenderSettingsDirect(b, preset, 320, 180, nullptr, 0, 0, nullptr, nullptr, nullptr, nullptr, 0, light);
  };
  struct Drawn {
    std::string epoch, key, bytes;
    bool operator==(const Drawn&) const = default;
  };
  const auto draw = [&](const char* light) {
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreateFrameRequestDirect(b, schema_id(), lit.c_str(), lit_hash.c_str(), settings(b, light), 0, out.c_str()));
    const auto* r = daemon.call<W::FrameReply>("frame", b);
    EXPECT_TRUE(r->outcome()->ok()) << diagnostics(r->outcome());
    EXPECT_EQ(r->renderer()->str(), "loop");
    EXPECT_EQ(r->backend_errors(), 0u);
    std::ifstream file(out, std::ios::binary);
    return Drawn{r->render_epoch()->str(), r->render_key()->str(), std::string(std::istreambuf_iterator<char>(file), {})};
  };
  const Drawn unsaid = draw(nullptr), full = draw("full"), quick = draw("quick");
  EXPECT_EQ(unsaid, full);
  EXPECT_EQ(draw("quick"), quick);
  EXPECT_NE(quick.epoch, full.epoch);
  EXPECT_NE(quick.key, full.key);
  EXPECT_NE(quick.bytes, full.bytes);
  EXPECT_FALSE(quick.bytes.empty());

  // A finished video's 3D is drawn from two views and its flat frames are not: each by the same light's nodes.
  std::map<std::string, std::string> epochs, chunks;
  for (const auto& [pkg, hash] : {std::pair{lit, lit_hash}, std::pair{flat, flat_hash}})
    for (const char* light : {"", "full", "quick"}) {
      SCOPED_TRACE(pkg.filename().string() + " " + light);
      flatbuffers::FlatBufferBuilder b;
      b.Finish(W::CreateChunkPlanRequestDirect(b, schema_id(), pkg.c_str(), hash.c_str(), settings(b, light, "master-1080p"), "readback", "loop"));
      const auto* plan = daemon.call<W::ChunkPlanReply>("chunk_plan", b);
      ASSERT_TRUE(plan->outcome()->ok()) << diagnostics(plan->outcome());
      ASSERT_EQ(plan->chunks()->size(), 1u);
      const std::string name = pkg.stem().string() + light, epoch = plan->render_epoch()->str(), key = plan->chunks()->Get(0)->key()->str();
      const std::int64_t frames = plan->chunks()->Get(0)->count();
      epochs[name] = epoch, chunks[name] = key;
      if (std::string(light) == "full") continue;
      const fs::path made = daemon.dir / ("chunks" + name);
      fs::create_directories(made);
      flatbuffers::FlatBufferBuilder e;
      const std::vector specs{W::CreateChunkSpecDirect(e, 0, frames, key.c_str())};
      e.Finish(W::CreateChunkEncodeRequestDirect(e, schema_id(), pkg.c_str(), hash.c_str(), settings(e, light, "master-1080p"), "readback", epoch.c_str(), &specs,
                                                 made.c_str(), nullptr, true, false, "loop", nullptr, 8));
      const auto* r = daemon.call<W::ChunkEncodeReply>("chunk_encode", e);
      EXPECT_TRUE(r->outcome()->ok()) << diagnostics(r->outcome());
      EXPECT_EQ(r->frames(), std::uint64_t(frames));
      EXPECT_EQ(r->backend_errors(), 0u);
    }
  for (const std::string of : {"lit", "flat"}) {
    EXPECT_EQ(epochs[of], epochs[of + "full"]);
    EXPECT_EQ(chunks[of], chunks[of + "full"]);
    EXPECT_NE(epochs[of], epochs[of + "quick"]);
    EXPECT_NE(chunks[of], chunks[of + "quick"]);
  }
}

// Without rays too, where the registry that names an epoch is the same for both.
TEST(JobsGpu, QuickLightHasNamesOfItsOwnOnEveryDevice) {
  if (!have_loop_device()) GTEST_SKIP();
  Daemon daemon;
  const fs::path flat = daemon.dir / "flat.pldn";
  const std::string hash = write_package(flat, sliding_square(2));
  std::map<std::string, std::array<std::string, 2>> names;
  for (const char* light : {"full", "quick"}) {
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreateChunkPlanRequestDirect(b, schema_id(), flat.c_str(), hash.c_str(),
                                             W::CreateRenderSettingsDirect(b, "master-1080p", 320, 180, nullptr, 0, 0, nullptr, nullptr, nullptr, nullptr, 0, light), "readback", "loop"));
    const auto* plan = daemon.call<W::ChunkPlanReply>("chunk_plan", b);
    ASSERT_TRUE(plan->outcome()->ok()) << diagnostics(plan->outcome());
    ASSERT_EQ(plan->chunks()->size(), 1u);
    names[light] = {plan->render_epoch()->str(), plan->chunks()->Get(0)->key()->str()};
  }
  EXPECT_NE(names["quick"][0], names["full"][0]);
  EXPECT_NE(names["quick"][1], names["full"][1]);
}

// "plain" is a Mac's: another picture under other keys, sharp in a finished video too, and the full light's for a scene that it
// doesn't draw, which is told.
TEST(JobsGpu, PlainLightIsAMacsAndSharesNoFrames) {
  if (!have_loop_device()) GTEST_SKIP();
  Daemon daemon;
  const fs::path lit = daemon.dir / "lit.pldn", mist = daemon.dir / "mist.pldn", out = daemon.dir / "picture.png";
  const std::string lit_hash = write_package(lit, metal_beside_red()), mist_hash = write_package(mist, lit_by_a_panel(true));
  const auto settings = [](flatbuffers::FlatBufferBuilder& b, const char* light, const char* preset = "preview", std::uint32_t steps = 0, const char* output = nullptr) {
    return W::CreateRenderSettingsDirect(b, preset, 320, 180, nullptr, 0, steps, nullptr, output, nullptr, nullptr, 0, light);
  };
  struct Drawn {
    std::string epoch, key, bytes, said;
  };
  const auto draw = [&](const fs::path& of, const std::string& hash, const char* light, std::uint32_t steps = 0) {
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreateFrameRequestDirect(b, schema_id(), of.c_str(), hash.c_str(), settings(b, light, "preview", steps), 0, out.c_str()));
    const auto* r = daemon.call<W::FrameReply>("frame", b);
    EXPECT_TRUE(r->outcome()->ok()) << diagnostics(r->outcome());
    EXPECT_EQ(r->renderer()->str(), "loop");
    EXPECT_EQ(r->backend_errors(), 0u);
    std::ifstream file(out, std::ios::binary);
    return Drawn{r->render_epoch()->str(), r->render_key()->str(), std::string(std::istreambuf_iterator<char>(file), {}), diagnostics(r->outcome())};
  };
  palladion::gpu::DeviceOptions o;
  if (const char* name = std::getenv("PALLADION_GPU_ADAPTER")) o.adapter = name;
  if (palladion::gpu::Device::create(o)->deviceClass() != palladion::gpu::DeviceClass::AppleTile) {
    expect_refused([&] { draw(lit, lit_hash, "plain"); }, "PLAIN_LIGHT_UNSUPPORTED");
    return;
  }
  const Drawn full = draw(lit, lit_hash, "full"), plain = draw(lit, lit_hash, "plain");
  EXPECT_NE(plain.epoch, full.epoch);
  EXPECT_NE(plain.key, full.key);
  EXPECT_NE(plain.bytes, full.bytes);
  EXPECT_EQ(plain.said.find("PLAIN_LIGHT_NOT_USED"), std::string::npos) << plain.said;
  EXPECT_EQ(draw(lit, lit_hash, "full").bytes, full.bytes) << "after the plain one";
  const Drawn misty = draw(mist, mist_hash, "full"), still = draw(mist, mist_hash, "plain");
  EXPECT_EQ(still.bytes, misty.bytes);
  EXPECT_NE(still.said.find("PLAIN_LIGHT_NOT_USED"), std::string::npos) << still.said;
  expect_refused([&] { draw(lit, lit_hash, "plain", 8); }, "without motion blur");
  for (const char* output : {"PQ", "Display P3"}) {
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreateChunkPlanRequestDirect(b, schema_id(), lit.c_str(), lit_hash.c_str(), settings(b, "plain", "master-1080p", 0, output), "hardware"));
    expect_refused([&] { daemon.call<W::ChunkPlanReply>("chunk_plan", b); }, "no light above white");
  }
  // A frame that shows none of what plain light doesn't draw has full light too where its scene holds some: under a name of its own.
  const fs::path clear = daemon.dir / "clear.pldn", unseen = daemon.dir / "unseen.pldn";
  const std::string clear_hash = write_package(clear, lit_by_a_panel()), unseen_hash = write_package(unseen, lit_by_a_panel(true, false, false, false, 0, true));
  EXPECT_EQ(draw(clear, clear_hash, "full").key, draw(unseen, unseen_hash, "full").key);
  EXPECT_NE(draw(clear, clear_hash, "plain").key, draw(unseen, unseen_hash, "plain").key);

  // A master preset's video too, whose 3D is blurred by full light.
  flatbuffers::FlatBufferBuilder b;
  b.Finish(W::CreateChunkPlanRequestDirect(b, schema_id(), lit.c_str(), lit_hash.c_str(), settings(b, "plain", "master-1080p"), "readback"));
  const auto* plan = daemon.call<W::ChunkPlanReply>("chunk_plan", b);
  ASSERT_TRUE(plan->outcome()->ok()) << diagnostics(plan->outcome());
  ASSERT_EQ(plan->chunks()->size(), 1u);
  const std::string epoch = plan->render_epoch()->str(), key = plan->chunks()->Get(0)->key()->str();
  const std::int64_t frames = plan->chunks()->Get(0)->count();
  const fs::path made = daemon.dir / "chunks";
  fs::create_directories(made);
  flatbuffers::FlatBufferBuilder e;
  const std::vector specs{W::CreateChunkSpecDirect(e, 0, frames, key.c_str())};
  e.Finish(W::CreateChunkEncodeRequestDirect(e, schema_id(), lit.c_str(), lit_hash.c_str(), settings(e, "plain", "master-1080p"), "readback", epoch.c_str(), &specs, made.c_str(), nullptr, true, false, nullptr, nullptr, 8));
  const auto* r = daemon.call<W::ChunkEncodeReply>("chunk_encode", e);
  EXPECT_TRUE(r->outcome()->ok()) << diagnostics(r->outcome());
  EXPECT_EQ(r->frames(), std::uint64_t(frames));
  EXPECT_EQ(r->backend_errors(), 0u);
}

TEST(JobsGpu, FramesThatLookTheSameHaveIdsOfTheirOwn) {
  if (!have_device()) GTEST_SKIP();
  Daemon daemon;
  const fs::path pkg = daemon.dir / "scene.pldn";
  const std::string hash = write_package(pkg, traded_squares());
  constexpr std::uint32_t w = 160, h = 90;
  const auto read = [](const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
  };
  std::map<std::string, std::vector<std::string>> of;
  for (const std::string renderer : {"loop", "present"}) {
    SCOPED_TRACE(renderer);
    const fs::path out = daemon.dir / renderer;
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreateRenderRequestDirect(b, schema_id(), pkg.c_str(), size(b, w, h), out.c_str(), nullptr, true, true, hash.c_str(), true, renderer.c_str()));
    const auto* r = daemon.call<W::RenderReply>("render", b);
    ASSERT_TRUE(r->outcome()->ok()) << diagnostics(r->outcome());
    EXPECT_EQ(r->backend_errors(), 0u);
    std::vector<std::string>& ids = of[renderer];
    for (int f = 0; f < 4; ++f) {
      const std::string name = "00000" + std::to_string(f);
      EXPECT_EQ(read(out / "frames" / (name + ".rgba")), read(out / "frames/000000.rgba")) << f;
      ids.push_back(read(out / "frames" / (name + ".entity")));
      ASSERT_EQ(ids.back().size(), 4u * w * h);
    }
    EXPECT_TRUE(ids[0] == ids[1] && ids[2] == ids[3]);
    EXPECT_NE(ids[1], ids[2]) << "the second square has the first one's id";
    const std::vector<std::uint32_t> centre = {w / 2, h / 2};
    std::uint32_t picked[2];
    for (int k = 0; k < 2; ++k) {
      flatbuffers::FlatBufferBuilder q;
      q.Finish(W::CreatePickRequestDirect(q, schema_id(), pkg.c_str(), size(q, w, h), 1 + k, &centre, hash.c_str(), renderer.c_str()));
      const auto* p = daemon.call<W::PickReply>("pick", q);
      ASSERT_TRUE(p->outcome()->ok()) << diagnostics(p->outcome());
      picked[k] = p->picked()->Get(0)->entity();
    }
    EXPECT_TRUE(picked[0] && picked[1] && picked[0] != picked[1]) << picked[0] << " " << picked[1];
  }
  // The square's edges lie between pixels here, so the two renderers have to agree on every pixel.
  EXPECT_TRUE(of["loop"] == of["present"]);
}

// The render manifest's "tier1" (palladion frame's: whether the frame ran the 3D pass): on every line when no frame
// can come from the cache, false for a 2D-only frame and true for one with Tier-1 content, and absent when the cache
// could serve a frame, so the manifest stays fixed by the request.
TEST(JobsGpu, TheRenderManifestClassesEachFrameWhenNoneCanComeFromTheCache) {
  if (!have_device()) GTEST_SKIP();
  namespace dt = palladion::render::delegate::test;
  Daemon daemon;
  auto manifest = [&](const fs::path& pkg, const std::string& hash, const char* name, bool entity, bool cache) {
    const fs::path out = daemon.dir / name;
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreateRenderRequestDirect(b, schema_id(), pkg.c_str(), W::CreateRenderSettingsDirect(b, "preview", 64, 36),
                                          out.c_str(), nullptr, false, entity, hash.c_str(), cache));
    const auto* r = daemon.call<W::RenderReply>("render", b);
    EXPECT_TRUE(r->outcome()->ok()) << diagnostics(r->outcome());
    std::ifstream in(out / "frames.json", std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
  };
  auto count = [](const std::string& text, const std::string& what) {
    std::size_t n = 0;
    for (std::size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + 1)) ++n;
    return n;
  };
  const fs::path square = daemon.dir / "square.pldn", tier1 = daemon.dir / "tier1.pldn";
  const std::string square_hash = write_package(square, sliding_square(3));
  const std::string tier1_hash = write_package(tier1, dt::tier1_package());
  // No cache root here, so no frame can come from the cache, entity ids or not.
  for (bool entity : {false, true}) {
    SCOPED_TRACE(entity ? "entity" : "no entity");
    const std::string a = manifest(square, square_hash, entity ? "sq-e" : "sq", entity, true);
    EXPECT_EQ(count(a, "\"tier1\": false"), 3u) << a;
    EXPECT_EQ(count(a, "\"tier1\": true"), 0u) << a;
    const std::string b = manifest(tier1, tier1_hash, entity ? "t1-e" : "t1", entity, true);
    EXPECT_EQ(count(b, "\"tier1\": true"), 2u) << b;
    EXPECT_EQ(count(b, "\"tier1\": false"), 0u) << b;
  }
  // With a cache root and the cache on, a frame may come from it: no line carries the field; entity ids are never
  // served from the cache, so with them every line does.
  daemon.roots.cache = daemon.dir / "cache";
  EXPECT_EQ(count(manifest(tier1, tier1_hash, "cached", false, true), "\"tier1\""), 0u);
  EXPECT_EQ(count(manifest(tier1, tier1_hash, "cached-e", true, true), "\"tier1\": true"), 2u);
  EXPECT_EQ(count(manifest(tier1, tier1_hash, "nocache", false, false), "\"tier1\": true"), 2u);
}

}  // namespace
