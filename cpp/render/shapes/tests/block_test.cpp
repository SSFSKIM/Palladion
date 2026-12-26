// A block read on the processor (ir/shape_block.h) gives what was written, in every form; one that is cut short or says what it has not
// is refused.
#include <gtest/gtest.h>

#include "block_build.h"

namespace palladion::render::shapes::testing {
namespace {

Sample waves(std::uint32_t n) {
  Sample s;
  s.each = 3;
  for (std::uint32_t i = 0; i < n; ++i) {
    const double t = i * .37;
    s.places.push_back({1000 + std::sin(t), -20 + .01 * i, std::cos(t) * .5});
    s.speeds.push_back({std::cos(t) * 3, .5, -std::sin(t)});
    s.normals.push_back({std::sin(t) * .6, std::cos(t) * .6, i % 2 ? .8 : -.8});
    for (int k = 0; k < 3; ++k) s.values.push_back(k + std::sin(t + k));
  }
  return s;
}

TEST(ShapeBlock, GivesWhatWasWrittenInEveryForm) {
  for (const auto places : {ir::PlaceForm::Groups, ir::PlaceForm::Floats})
    for (const auto speeds : {ir::SpeedForm::None, ir::SpeedForm::Groups, ir::SpeedForm::Floats})
      for (const auto values : {ir::ValueForm::Bytes, ir::ValueForm::Words}) {
        Sample s = waves(200);
        s.place_form = places, s.speed_form = speeds, s.value_form = values;
        if (speeds == ir::SpeedForm::None) s.speeds.clear();
        const auto bytes = block(s);
        std::string why;
        const auto h = ir::shape_head(bytes, bytes.size(), why);
        ASSERT_TRUE(h) << why;
        for (std::uint32_t i = 0; i < 200; ++i) {
          const auto p = ir::shape_point(*h, bytes.data(), i);
          for (int k = 0; k < 3; ++k) {
            EXPECT_NEAR(p.place[k], s.places[i][k], places == ir::PlaceForm::Groups ? 1.3e-4 : 6.2e-5);  // floats at 1000 are 6e-5 apart
            EXPECT_NEAR(p.speed[k], speeds == ir::SpeedForm::None ? 0 : s.speeds[i][k], 4e-3);
            EXPECT_NEAR(p.values[k], s.values[3 * i + k], values == ir::ValueForm::Bytes ? 4.1e-3 : 2e-5);
          }
        }
      }
}

TEST(ShapeBlock, RefusesWhatItCannotHold) {
  const auto good = block(waves(70));
  std::string why;
  ASSERT_TRUE(ir::shape_head(good, good.size(), why)) << why;
  const auto with = [&](auto change) {
    auto bytes = good;
    ir::ShapeHead h;
    std::memcpy(&h, bytes.data(), sizeof h);
    change(h);
    std::memcpy(bytes.data(), &h, sizeof h);
    why.clear();
    return ir::shape_head(bytes, bytes.size(), why).has_value();
  };
  EXPECT_FALSE(with([](auto& h) { h.magic[0] = 'P'; }));
  EXPECT_FALSE(with([](auto& h) { h.bytes += 4; }));
  EXPECT_FALSE(with([](auto& h) { h.points = 0; }));
  EXPECT_FALSE(with([](auto& h) { h.points = 7000; }));
  EXPECT_FALSE(with([](auto& h) { h.places = ir::PlaceForm(9); }));
  EXPECT_FALSE(with([](auto& h) { h.values = 5; }));
  EXPECT_FALSE(with([](auto& h) { h.speeds_at = 1; }));
  EXPECT_FALSE(with([](auto& h) { h.normals_at = h.bytes; }));
  EXPECT_FALSE(ir::shape_head(std::span(good).first(100), 100, why));
}

}  // namespace
}  // namespace palladion::render::shapes::testing
