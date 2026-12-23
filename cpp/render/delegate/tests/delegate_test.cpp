// The delegate's CPU side: the render epoch's inputs, built-in preset names, the package side's
// refusals and its frames.
#include <gtest/gtest.h>

#include <array>
#include <set>
#include <tuple>

#include "../../../eval/src/scene_impl.h"
#include "palladion/render/delegate/delegate.h"
#include "palladion/render/frame/view_transform.h"
#include "skeleton_package.h"

namespace dl = palladion::render::delegate;
namespace rhi = palladion::rhi;
namespace ir = palladion::ir;

namespace {

rhi::Caps caps(rhi::Backend b, std::string adapter, std::string driver) {
  rhi::Caps c;
  c.backend = b;
  c.adapter = std::move(adapter);
  c.driverVersion = std::move(driver);
  return c;
}

TEST(Delegate, RenderEpochNamesBuildAndDevice) {
  ir::Hash a, b;
  a.bytes[0] = 1;
  b.bytes[0] = 2;
  const rhi::Caps m = caps(rhi::Backend::Metal, "GPU", "1");
  EXPECT_EQ(dl::render_epoch(a, m), dl::render_epoch(a, m));
  EXPECT_NE(dl::render_epoch(a, m), dl::render_epoch(b, m));
  EXPECT_NE(dl::render_epoch(a, m), dl::render_epoch(a, caps(rhi::Backend::Vulkan, "GPU", "1")));
  EXPECT_NE(dl::render_epoch(a, m), dl::render_epoch(a, caps(rhi::Backend::Metal, "GPU2", "1")));
  EXPECT_NE(dl::render_epoch(a, m), dl::render_epoch(a, caps(rhi::Backend::Metal, "GPU", "2")));
  EXPECT_FALSE(dl::shader_pack_hash().is_zero());
  // The epoch's inputs are the shader pack, K6.b's colour configuration and the device.
  ir::RenderEpochInputs in;
  in.engine_build_id = a;
  in.shader_pack = dl::shader_pack_hash();
  in.colour_config = palladion::render::frame::colour_configuration_hash();
  in.device = dl::fingerprint(m);
  EXPECT_EQ(dl::render_epoch(a, m), ir::render_epoch(in));
  in.colour_config.bytes[0] ^= 1;
  EXPECT_NE(dl::render_epoch(a, m), ir::render_epoch(in));
}

TEST(Delegate, UnknownPresetIsNamed) {
  std::string error;
  EXPECT_FALSE(dl::resolve_builtin("no-such-preset", caps(rhi::Backend::Metal, "GPU", "1"), 0, 0, &error));
  EXPECT_NE(error.find("preview"), std::string::npos) << error;
}

TEST(Delegate, TheKeyIsOfTheShutterThatIsDrawn) {
  rhi::Caps device = caps(rhi::Backend::Metal, "GPU", "1");
  device.sampleCounts = 1 | 4;
  const auto key = [&](std::uint32_t steps, std::uint32_t angle) {
    std::string error;
    const auto p = dl::resolve_builtin("shared", device, 0, 0, &error, [&](palladion::schema::PresetSettingsT& s) {
      palladion::eval::choose_shutter(s, steps, angle);
    });
    EXPECT_TRUE(p) << error;
    return p ? p->key : ir::Hash{};
  };
  std::string error;
  const auto plain = dl::resolve_builtin("shared", device, 0, 0, &error);
  ASSERT_TRUE(plain) << error;
  EXPECT_EQ(key(0, 0), plain->key);
  EXPECT_EQ(key(1, 0), plain->key);
  EXPECT_EQ(key(1, 90), plain->key);
  EXPECT_EQ(key(0, 90), key(8, 90)) << "an angle alone is not drawn as its key says";
  EXPECT_EQ(key(4, 0), key(4, 180));
  EXPECT_EQ((std::set<ir::Hash>{plain->key, key(4, 90), key(4, 180), key(8, 90), key(8, 360)}).size(), 5u);
}

TEST(Delegate, AnOutputSizeBeyondTheDevicesTextureLimitIsRefused) {
  rhi::Caps vk = caps(rhi::Backend::Vulkan, "GPU", "1");
  vk.manifest = {{"max_array_count", "64"}, {"max_image_dimension_2d", "4096"}};
  EXPECT_EQ(dl::max_texture_dimension(vk), 4096u);
  const rhi::Caps mtl = caps(rhi::Backend::Metal, "GPU", "1");
  EXPECT_EQ(dl::max_texture_dimension(mtl), 16384u);
  for (const auto& [device, w, h] : {std::tuple{vk, 4097u, 64u}, std::tuple{vk, 64u, 4097u},
                                     std::tuple{mtl, 16385u, 64u}, std::tuple{mtl, 0xFFFFFFFFu, 0xFFFFFFFFu}}) {
    std::string error;
    EXPECT_FALSE(dl::resolve_builtin("preview", device, w, h, &error)) << w << "x" << h;
    EXPECT_NE(error.find("2D texture limit"), std::string::npos) << error;
  }
  // At the limit the size is not what refuses (these devices are stand-ins: the preset's
  // own resolution may refuse them for other reasons).
  for (const auto& [device, w, h] : {std::tuple{vk, 4096u, 4096u}, std::tuple{mtl, 16384u, 9u}}) {
    std::string error;
    dl::resolve_builtin("preview", device, w, h, &error);
    EXPECT_EQ(error.find("2D texture limit"), std::string::npos) << error;
  }
}

// The frame every example in examples/SUPPORTED authors: palladion.Scene's default (8 units high
// at Fraction(16, 9), as a double), which the C++ test packages (et::Package) also set.
constexpr std::array<double, 2> kSceneFrame = {8.0 * 16 / 9, 8.0};

bool fits(const std::array<double, 2>& frame, std::uint32_t w, std::uint32_t h) {
  return dl::output_matches_frame(frame, w, h);
}

TEST(Delegate, AnOutputMatchesTheFramesAspectToWithinAPixelOfRounding) {
  // 16:9 at 480 lines: 853.33 wide, so 853 and 854 (the width rounded either way) pass and a
  // pixel further either way does not; at 854 wide the frame is 480.375 high, so only 480 passes.
  for (const std::array<double, 2>& frame : {kSceneFrame, std::array<double, 2>{16, 9}}) {
    SCOPED_TRACE(std::to_string(frame[0]) + " x " + std::to_string(frame[1]));
    EXPECT_TRUE(fits(frame, 854, 480));
    EXPECT_TRUE(fits(frame, 853, 480));
    EXPECT_FALSE(fits(frame, 855, 480));
    EXPECT_FALSE(fits(frame, 852, 480));
    EXPECT_FALSE(fits(frame, 854, 481));
    EXPECT_FALSE(fits(frame, 854, 479));
    EXPECT_TRUE(fits(frame, 1920, 1080));
    EXPECT_TRUE(fits(frame, 1921, 1081));  // 1080.56 high at 1921 wide, 1921.78 wide at 1081 high
    EXPECT_FALSE(fits(frame, 1080, 1920));
    EXPECT_FALSE(fits(frame, 64, 64));
    // The same bound across the other axis: a vertical frame.
    const std::array<double, 2> vertical = {frame[1], frame[0]};
    EXPECT_TRUE(fits(vertical, 480, 854));
    EXPECT_TRUE(fits(vertical, 480, 853));
    EXPECT_FALSE(fits(vertical, 480, 855));
    EXPECT_FALSE(fits(vertical, 481, 854));
    EXPECT_TRUE(fits(vertical, 1080, 1920));
  }
  // Exactly at the bound, in exact arithmetic (integer frame sides): a side one whole pixel from
  // the size the frame implies is refused. 1921 x 1080 at 16 x 9: (1921 - 1) * 9 = 1080 * 16;
  // across the height axis, 1080 x 1921 at 9 x 16 is the same.
  EXPECT_FALSE(fits({16, 9}, 1921, 1080));
  EXPECT_FALSE(fits({16, 9}, 1919, 1080));
  EXPECT_FALSE(fits({9, 16}, 1080, 1921));
  EXPECT_FALSE(fits({9, 16}, 1080, 1919));
  // The bound does not depend on the frame's units: a square frame of fractional units refuses a
  // pixel off square as an 8 x 8 one does (rounded products of 8.2 differ by 8.1999999999989 there).
  for (const double side : {8.0, 8.2, 0.1, 1e6 / 3}) {
    SCOPED_TRACE(side);
    EXPECT_TRUE(fits({side, side}, 1080, 1080));
    EXPECT_FALSE(fits({side, side}, 1081, 1080));
    EXPECT_FALSE(fits({side, side}, 1080, 1081));
    EXPECT_FALSE(fits({side, side}, 1079, 1080));
  }
  // A frame with no size has no aspect to keep (the renderers refuse what needs one).
  EXPECT_TRUE(fits({0, 0}, 64, 64));
}

TEST(Delegate, AMismatchedOutputIsRefusedNamingBothAspects) {
  std::string error;
  EXPECT_FALSE(dl::output_matches_frame(kSceneFrame, 1080, 1920, &error));
  EXPECT_NE(error.find("1080x1920"), std::string::npos) << error;
  EXPECT_NE(error.find("0.5625"), std::string::npos) << error;  // the output's aspect
  EXPECT_NE(error.find("1.7778"), std::string::npos) << error;  // the frame's
  error.clear();
  EXPECT_TRUE(dl::output_matches_frame(kSceneFrame, 854, 480, &error));
  EXPECT_TRUE(error.empty()) << error;
}

TEST(Delegate, EveryBuiltInPresetsOutputMatchesTheExamplesFrame) {
  // examples/SUPPORTED's scenes all author Scene's default frame (kSceneFrame) and render at each
  // built-in preset's size, or at the 640x360 their lines pass.
  for (const std::string& name : rhi::builtinPresetNames()) {
    std::optional<palladion::schema::PresetT> p = rhi::builtinPreset(name, dl::registry());
    ASSERT_TRUE(p && p->settings) << name;
    std::string error;
    EXPECT_TRUE(dl::output_matches_frame(kSceneFrame, p->settings->output_width, p->settings->output_height, &error))
        << name << ": " << error;
  }
  EXPECT_TRUE(fits(kSceneFrame, 640, 360));
}

TEST(Delegate, ABuiltInPresetsOutputSizeIsKnownWithoutADevice) {
  // The size resolve_builtin gives the preset (both take it from replace_size), so palladiond holds
  // it to the frame before it opens a device: the preset's own, replaced only when both sides are given.
  using Size = std::array<std::uint32_t, 2>;
  EXPECT_EQ(dl::builtin_output_size("preview", 0, 0), (Size{1920, 1080}));
  EXPECT_EQ(dl::builtin_output_size("master-4k", 0, 0), (Size{3840, 2160}));
  EXPECT_EQ(dl::builtin_output_size("master-4k", 640, 0), (Size{3840, 2160}));
  EXPECT_EQ(dl::builtin_output_size("preview", 64, 64), (Size{64, 64}));
  EXPECT_FALSE(dl::builtin_output_size("no-such-preset", 64, 36));
}

TEST(Delegate, PackageSideRefusesWhatIsNotABuiltPackage) {
  ir::Diagnostics d;
  EXPECT_EQ(dl::PackageFrames::open(std::vector<std::uint8_t>{1, 2, 3}, d), nullptr);
  EXPECT_TRUE(d.contains("PACKAGE_INVALID"));
}

TEST(Delegate, AKeptPackageKeepsNoFramesStorageOfARequest) {
  ir::Diagnostics d;
  const auto kept = palladion::eval::OpenedPackage::open(dl::test::skeleton_package(), d);
  ASSERT_TRUE(kept && kept->evaluator(d)) << dl::test::et::messages(d);
  const auto& e = palladion::eval::impl_of(*kept->evaluator(d));
  std::optional<std::vector<std::uint8_t>> first;
  for (int request = 0; request < 2; ++request) {
    const auto pkg = dl::PackageFrames::open(kept, d);
    const auto frame = pkg->snapshot(3, {8}, d);
    ASSERT_TRUE(frame);
    if (!first) first = frame;
    EXPECT_EQ(frame, first);
    EXPECT_FALSE(e.step_scratch.free.empty() || e.builder_scratch.free.empty()) << "for the request's next frame";
  }
  EXPECT_TRUE(e.step_scratch.free.empty() && e.builder_scratch.free.empty());
}

TEST(Delegate, PackageSideGivesSnapshotsAndTheirResources) {
  ir::Diagnostics d;
  auto pkg = dl::PackageFrames::open(dl::test::skeleton_package(), d);
  ASSERT_NE(pkg, nullptr) << dl::test::et::messages(d);
  EXPECT_EQ(pkg->frame_count(), 16);
  EXPECT_EQ(pkg->frame_size(), kSceneFrame);  // what render_frames holds the output to
  auto s0 = pkg->snapshot(0, {1}, d);
  ASSERT_TRUE(s0);
  // Holds keep their keys; motion changes them.
  auto key = [&](std::int64_t f) { return *ir::frame_key(*pkg->snapshot(f, {1}, d)); };
  EXPECT_NE(key(0), key(3));
  EXPECT_EQ(key(6), key(7));
  EXPECT_EQ(key(6), key(11));
  EXPECT_NE(key(11), key(13));
  // Every path the overlay names resolves.
  const auto& snap = *flatbuffers::GetRoot<palladion::schema::FrameSnapshot>(s0->data());
  ASSERT_TRUE(snap.overlay() && snap.overlay()->steps() && snap.overlay()->steps()->size() == 1);
  std::size_t named = 0;
  for (const auto* draw : *snap.overlay()->steps()->Get(0)->draws()) {
    if (const auto* g = draw->geometry_as_PathGeometry()) {
      ir::Hash h;
      std::copy(g->path()->bytes()->begin(), g->path()->bytes()->end(), h.bytes.begin());
      EXPECT_FALSE(pkg->resource(h).empty());
      ++named;
    }
  }
  EXPECT_GT(named, 0u);
}

}  // namespace
