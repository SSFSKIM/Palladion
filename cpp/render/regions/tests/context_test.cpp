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

TEST(FrameContext, RejectsMissingDescriptionOrCompositeOnlyFixture) {
  EXPECT_THROW(FrameContext(nullptr, settings()), std::invalid_argument);
  EXPECT_THROW(FrameContext::from(nullptr), std::invalid_argument);
  const CompositeFrame fixture({}, settings());
  EXPECT_THROW(FrameContext::from(&fixture), std::invalid_argument);
}

}  // namespace
}  // namespace palladion::render::regions
