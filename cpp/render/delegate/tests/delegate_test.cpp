// The delegate's CPU side: the render epoch's inputs, built-in preset names, the package side's
// refusals and its frames.
#include <gtest/gtest.h>

#include <tuple>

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

TEST(Delegate, PackageSideRefusesWhatIsNotABuiltPackage) {
  ir::Diagnostics d;
  EXPECT_EQ(dl::PackageFrames::open(std::vector<std::uint8_t>{1, 2, 3}, d), nullptr);
  EXPECT_TRUE(d.contains("PACKAGE_INVALID"));
}

TEST(Delegate, PackageSideGivesSnapshotsAndTheirResources) {
  ir::Diagnostics d;
  auto pkg = dl::PackageFrames::open(dl::test::skeleton_package(), d);
  ASSERT_NE(pkg, nullptr) << dl::test::et::messages(d);
  EXPECT_EQ(pkg->frame_count(), 16);
  auto s0 = pkg->snapshot(0, 1, d);
  ASSERT_TRUE(s0);
  // Holds keep their keys; motion changes them.
  auto key = [&](std::int64_t f) { return *ir::frame_key(*pkg->snapshot(f, 1, d)); };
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
