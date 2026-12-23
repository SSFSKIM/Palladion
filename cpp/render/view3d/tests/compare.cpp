// Independent inputs: production unpacks the snapshot; N4 sees only the validated N1 description.
#include <flatbuffers/flatbuffers.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <span>

#include "internal.h"  // production Tier1Pass::Prepared, test only
#include "palladion/perf/w3d.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/scene/bridge.h"

namespace palladion::render::view3d {
namespace {

template <class A, class B>
void identical(const char* label, const std::vector<A>& a, const std::vector<B>& b) {
  static_assert(sizeof(A) == sizeof(B));
  ASSERT_EQ(a.size(), b.size()) << label;
  auto x = std::as_bytes(std::span(a)), y = std::as_bytes(std::span(b));
  auto mismatch = std::ranges::mismatch(x, y);
  if (mismatch.in1 != x.end()) {
    const auto offset = std::size_t(mismatch.in1 - x.begin());
    FAIL() << label << " record " << offset / sizeof(A) << " byte " << offset % sizeof(A)
           << ": legacy " << int(*mismatch.in1) << ", N4 " << int(*mismatch.in2);
  }
}

TEST(View3dCompare, AllPreparedShaderRecordsAndEntitiesMatchTier1) {
  rhi::DeviceOptions options;
  options.validation = true;
  options.onError = [](const char* text) { ADD_FAILURE() << text; };
#ifdef __APPLE__
  auto device = rhi::createDevice(rhi::Backend::Metal, options);
#else
  auto device = rhi::createDevice(rhi::Backend::Vulkan, options);
#endif
  ASSERT_TRUE(device && device->caps().validation);
  const perf::w3d::Workload workload;
  const ResourceFn resources = [&](const ir::Hash& hash) -> std::span<const std::uint8_t> {
    return workload.resources().at(hash);
  };
  ShapeCache shapes;
  for (auto width : {1920u, 3840u}) {
    const auto height = width * 9 / 16;
    const auto preset = workload.preset(width, height);
    schema::PresetSettingsT settings;
    flatbuffers::GetRoot<schema::Preset>(preset.data())->settings()->UnPackTo(&settings);
    tier1::Tier1Pass legacy(*device, width, height, 1);
    for (auto frame : {0u, 17u, 34u, 51u, 68u, 85u, 102u, 119u}) {
      SCOPED_TRACE(::testing::Message() << width << " frame " << frame);
      const auto snapshot = workload.snapshot(frame);
      const auto expected = legacy.prepare(*flatbuffers::GetRoot<schema::FrameSnapshot>(snapshot.data()),
                                           settings.shutter_steps, resources);
      ir::Diagnostics diag;
      auto desc = scene::describe_snapshot(snapshot, diag);
      ASSERT_TRUE(desc);
      auto actual = prepare_view(*desc, settings, resources, shapes);
      ASSERT_EQ(expected->steps3d, 8u);
      ASSERT_EQ(expected->steps3d, actual.steps3d);
      ASSERT_EQ(expected->draw_count, actual.draw_count);
      ASSERT_EQ(expected->lights, actual.lights);
      ASSERT_EQ(expected->record_count, actual.record_count);
      ASSERT_EQ(expected->cards.size(), actual.cards.size());
      for (std::size_t i = 0; i < actual.cards.size(); ++i) {
        SCOPED_TRACE(::testing::Message() << "card " << i);
        ASSERT_EQ(expected->cards[i].draw, actual.cards[i].draw);
        ASSERT_EQ(expected->cards[i].first_glyph, actual.cards[i].first_glyph);
        ASSERT_EQ(expected->cards[i].glyphs, actual.cards[i].glyphs);
      }
      ASSERT_NO_FATAL_FAILURE(identical("steps", expected->steps, actual.steps));
      std::vector<char> both_faces(actual.draw_count);  // which Tier 1 keeps beside the records
      for (std::uint32_t i = 0; i < actual.draw_count; ++i) both_faces[i] = actual.double_sided(i);
      for (auto& r : actual.records) r.meta[0] &= ~kFlagDoubleSided;
      ASSERT_NO_FATAL_FAILURE(identical("draws, planes and glyph maps", expected->records, actual.records));
      ASSERT_NO_FATAL_FAILURE(identical("glyphs", expected->glyphs, actual.glyphs));
      ASSERT_NO_FATAL_FAILURE(identical("curves", expected->curves, actual.curves));
      ASSERT_EQ(expected->words, actual.words);
      ASSERT_EQ(expected->entities, actual.entities);
      ASSERT_TRUE(std::ranges::equal(expected->opaque, actual.list->opaque()));
      ASSERT_TRUE(std::ranges::equal(expected->translucent, actual.list->translucent()));
      for (std::uint32_t k = 0; k < actual.steps3d; ++k) {
        for (std::uint32_t i = 0; i < actual.draw_count; ++i) {
          const auto face = actual.mirrored(k, i) ? rhi::CullMode::Front : rhi::CullMode::Back;
          ASSERT_EQ(expected->cull_of(k, i), both_faces[i] ? rhi::CullMode::None : face);
        }
      }
    }
  }
  EXPECT_EQ(device->errorCount(), 0u);
}

}  // namespace
}  // namespace palladion::render::view3d
