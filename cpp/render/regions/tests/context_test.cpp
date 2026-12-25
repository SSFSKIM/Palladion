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

scene::Draw2 bar(float top, float bottom) {
  scene::Draw2 draw;
  draw.transform = {1, 0, 0, 1, 0, 0};
  draw.color = {1, 1, 1, 1};
  draw.opacity = 1;
  draw.geometry = scene::GeometryRef::generated(scene::make_path32(
      {0, 1, 1, 1, 4}, {{0, top}, {1, top}, {1, bottom}, {0, bottom}}));
  return draw;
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
    v.frame_size = {1920, 1080};
    for (U k = 0; k < (orbit ? 8u : 1u); ++k) {
      scene::Mat4 pose{1,0,0,0, 0,1,0,0, 0,0,1,0, float(k),0,0,1};
      v.steps.push_back({pose, schema::Projection::Perspective, 1, 0, .1f, 100.f});
    }
    b.view(v);
    scene::Draw3 mesh;
    for (U k = 0; k < (moving ? 8u : 1u); ++k)
      mesh.model.push_back(scene::Mat4{1,0,0,0, 0,1,0,0, 0,0,1,0, float(k),0,0,1});
    b.draw3(mesh);
    auto unchanged = bar(0, -30);
    unchanged.stroke.emplace().width = 1;
    for (U k = 0; k < 8; ++k) {
      auto ink = bar(-500, -508);
      ink.transform[4] = float(k);
      b.overlay_step({unchanged, ink, unchanged});
    }
    return b.finish();
  };
  const auto d = shot(false, false);
  // The final horizontal edge at y=2096 can change the next strip's classification.
  constexpr auto src = OverlaySource::Tier0;
  const auto full = 3840ull * 2160 * (64 + 96);
  EXPECT_EQ(FrameContext(d, s, {}, {}, {}, true).run_bytes(), full);
  EXPECT_EQ(FrameContext(d, s, {}, {}, {}, false, src).run_bytes(), full);
  const FrameContext local(d, s, {}, {}, {}, true, src);
  EXPECT_FALSE(local.single_run());
  EXPECT_EQ(local.run_bytes(), 3840ull * 24 * (64 + 96));
  const auto movers = shot(true, false);
  // Opening and intermediate positions outside the ink, then overlap.
  const auto bounds = [](size_t, Region& out) {
    out.insert(out.end(), {{0, 0, 1, 1}, {0, 2082, 1, 2084}, {15, 7, 17, 8}});
    return true;
  };
  const FrameContext both(movers, s, {}, {}, bounds, true, src);
  ASSERT_TRUE(both.local());
  EXPECT_EQ(both.active(), 480u * 3 + 3);
  EXPECT_EQ(both.run_bytes(), local.run_bytes() + 3 * 64 * (64 + 96));
  EXPECT_EQ(FrameContext(movers, s, {}, {}, {}, true, src).run_bytes(), full);
  EXPECT_EQ(FrameContext(shot(true, true), s, {}, {}, bounds, true, src).run_bytes(), full);
}

TEST(FrameContext, ChangingInkIncludesOldAndTransientRowsButNeverAssumesUnknownSupportIsBlank) {
  auto s = settings();
  s.output_width = s.output_height = 64;
  s.shutter_steps = 3;
  auto plan = [&](std::vector<scene::Draw2> a, std::vector<scene::Draw2> b, std::vector<scene::Draw2> c) {
    scene::DescriptionBuilder builder;
    scene::View v;
    v.frame_size = {64, 64};
    v.steps.push_back({{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}});
    builder.view(v);
    builder.overlay_step(std::move(a));
    builder.overlay_step(std::move(b));
    builder.overlay_step(std::move(c));
    return FrameContext(builder.finish(), s, {}, {}, {}, true, OverlaySource::Tier0);
  };
  auto top = bar(31, 30);
  auto bottom = bar(-27, -28);
  const auto crossed = plan({top}, {bottom}, {});
  ASSERT_TRUE(crossed.local());
  EXPECT_EQ(crossed.active(), 16u);
  EXPECT_NE(crossed.tiles().front(), 0u);
  EXPECT_NE(crossed.tiles()[63], 0u);
  const auto blink = plan({}, {bottom}, {});
  EXPECT_EQ(blink.active(), 8u);
  auto off = bar(100, 99);
  const auto empty = plan({}, {off}, {});
  EXPECT_TRUE(empty.local());
  EXPECT_EQ(empty.run_bytes(), 64u + 96);
  auto unknown = top;
  unknown.geometry = scene::GeometryRef::resource({});
  EXPECT_FALSE(plan({top}, {unknown}, {top}).local());
  bottom.stroke.emplace().width = 2;
  EXPECT_FALSE(plan({top}, {bottom}, {top}).local());

  s.output_height = 61;
  // Endpoints at 62 and 63 are outside the picture but inside the
  // strip that also contains row 60. They can change edge classification.
  const auto tail = plan({}, {bar(-31.5f, -32.5f)}, {});
  EXPECT_EQ(tail.active(), 8u);
  ASSERT_TRUE(tail.local());
  EXPECT_NE(tail.tiles()[63], 0u);
  s.output_width = s.output_height = 9;
  // Two active groups on the last row would pad 81 pixels to 128.
  EXPECT_FALSE(plan({}, {bar(-26, -30)}, {}).local());
}

TEST(FrameContext, RejectsMissingDescriptionOrCompositeOnlyFixture) {
  EXPECT_THROW(FrameContext(nullptr, settings()), std::invalid_argument);
  EXPECT_THROW(FrameContext::from(nullptr), std::invalid_argument);
  const CompositeFrame fixture({}, settings());
  EXPECT_THROW(FrameContext::from(&fixture), std::invalid_argument);
}

}  // namespace
}  // namespace palladion::render::regions
