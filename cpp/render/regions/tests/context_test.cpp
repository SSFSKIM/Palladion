#include <gtest/gtest.h>

#include "palladion/render/regions/context.h"

namespace palladion::render::regions {
namespace {

schema::PresetSettingsT settings() {
  schema::PresetSettingsT s;
  s.output_width = 100;
  s.output_height = 50;
  s.samples_3d = 4;
  s.shutter_steps = 1;
  s.tier0_mode = schema::Tier0Mode::Mask64;
  return s;
}

TEST(FrameContext, EachFramePinsItsOwnInputsThroughTheLastReaderWithoutAViewProducer) {
  std::weak_ptr<const scene::FrameDescription> pin;
  std::weak_ptr<const std::vector<std::uint8_t>> package;
  const auto make = [&](std::uint8_t marker) {
    auto bytes = std::make_shared<const std::vector<std::uint8_t>>(4, marker);
    scene::DescriptionBuilder builder;
    builder.pin(bytes);
    scene::Draw2 draw;
    draw.entity = marker;
    draw.geometry = scene::GeometryRef::resource(ir::blake3(*bytes));
    builder.overlay_step({draw});
    auto desc = builder.finish();
    pin = desc;
    package = bytes;
    auto s = settings();
    auto context = std::make_shared<const FrameContext>(desc, s,
        [data = bytes.get(), hash = draw.geometry.hash](const ir::Hash& h) -> std::span<const std::uint8_t> {
          return h == hash ? std::span(*data) : std::span<const std::uint8_t>{};
        });
    s.tier0_mode = schema::Tier0Mode::Hybrid64;
    return context;
  };
  auto current = make(7);
  auto neighbour = make(9);
  auto retry = neighbour;
  const void* other = neighbour->context();
  neighbour.reset();
  ASSERT_FALSE(pin.expired());
  ASSERT_FALSE(package.expired());
  const auto& frame = FrameContext::from(other);
  EXPECT_EQ(frame.settings.tier0_mode, schema::Tier0Mode::Mask64);
  EXPECT_EQ(frame.context()->width(), 100u);
  EXPECT_EQ(frame.producers.view, nullptr);
  const auto& draw = *frame.description->overlay.front()->draws.front();
  ASSERT_EQ(draw.entity, 9u);
  const auto resource = frame.resources(draw.geometry.hash);
  ASSERT_EQ(resource.size(), 4u);
  EXPECT_EQ(resource[0], 9u);
  EXPECT_TRUE(FrameContext::from(current->context()).resources(draw.geometry.hash).empty());
  retry.reset();
  EXPECT_TRUE(pin.expired());
  EXPECT_TRUE(package.expired());
}

TEST(FrameContext, LocalInkOnlyKeepsGeneralHistoryWhereEitherInputCanChange) {
  auto s = settings();
  s.output_width = 3840;
  s.output_height = 2160;
  s.shutter_steps = 8;
  s.view_transform = "AgX";
  auto shot = [](bool moving, bool orbit) {
    scene::DescriptionBuilder b;
    scene::View v;
    v.frame_size = {3840, 2160};
    for (U k = 0; k < (orbit ? 8u : 1u); ++k) {
      scene::Mat4 pose{1,0,0,0, 0,1,0,0, 0,0,1,0, float(k),0,0,1};
      v.steps.push_back({pose});
    }
    b.view(v);
    scene::Draw3 mesh;
    for (U k = 0; k < (moving ? 8u : 1u); ++k)
      mesh.model.push_back({1,0,0,0, 0,1,0,0, 0,0,1,0, float(k),0,0,1});
    b.draw3(mesh);
    for (U k = 0; k < 8; ++k) {
      scene::Draw2 bar;
      bar.transform = {1, 0, 0, 1, float(k), 0};
      b.overlay_step({bar});
    }
    return b.finish();
  };
  const auto d = shot(false, false);
  // Conservative W-3d progress-bar rows, here over a held backdrop.
  const Rect ink[] = {{0, 2080, 3840, 2104}};
  const auto damage = std::span<const Rect>(ink);
  const auto full = 3840ull * 2160 * 64;
  EXPECT_EQ(FrameContext(d, s, {}, {}, {}, true).run_bytes(), full);
  EXPECT_EQ(FrameContext(d, s, {}, {}, {}, false, damage).run_bytes(), full);
  const FrameContext local(d, s, {}, {}, {}, true, damage);
  EXPECT_FALSE(local.single_run());
  EXPECT_EQ(local.run_bytes(), 3840ull * 24 * 64);
  const FrameContext empty(d, s, {}, {}, {}, true, std::span<const Rect>{});
  EXPECT_TRUE(empty.local());
  EXPECT_EQ(empty.active(), 0u);
  EXPECT_EQ(empty.run_bytes(), 64u);  // initialized sentinel, no active tiles

  const auto movers = shot(true, false);
  // Opening and intermediate positions outside the ink, then overlap.
  const auto bounds = [](size_t, U k) {
    if (!k) return Rect{0, 0, 1, 1};
    if (k == 3) return Rect{15, 7, 17, 8};
    return Rect{0, 2082, 1, 2084};
  };
  const FrameContext both(movers, s, {}, {}, bounds, true, damage);
  ASSERT_TRUE(both.local());
  EXPECT_EQ(both.active(), 480u * 3 + 3);
  EXPECT_EQ(both.run_bytes(), local.run_bytes() + 3 * 64 * 64);
  EXPECT_EQ(FrameContext(movers, s, {}, {}, {}, true, damage).run_bytes(), full);
  EXPECT_EQ(FrameContext(shot(true, true), s, {}, {}, bounds, true, damage).run_bytes(), full);

  // Two active groups on the ragged bottom row would pad 81 pixels to 128.
  s.output_width = s.output_height = 9;
  const Rect bottom[] = {{0, 8, 9, 9}};
  const FrameContext ragged(d, s, {}, {}, {}, true, std::span<const Rect>(bottom));
  EXPECT_FALSE(ragged.local());
  EXPECT_EQ(ragged.run_bytes(), 9u * 9 * 64);
}

TEST(FrameContext, RejectsMissingDescriptionOrCompositeOnlyFixture) {
  EXPECT_THROW(FrameContext(nullptr, settings()), std::invalid_argument);
  EXPECT_THROW(FrameContext::from(nullptr), std::invalid_argument);
  const CompositeFrame fixture({}, settings());
  EXPECT_THROW(FrameContext::from(&fixture), std::invalid_argument);
}

}  // namespace
}  // namespace palladion::render::regions
