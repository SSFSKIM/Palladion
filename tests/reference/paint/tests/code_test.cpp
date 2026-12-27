// Paints that are code, and views: that what is stated of their error holds.
#include <gtest/gtest.h>

#include <cmath>
#include <functional>

#include "palladion/reference/overlay.h"

namespace palladion::reference {
namespace {

struct By : PaintCode {
  std::function<double(P2)> grey;
  explicit By(std::function<double(P2)> f) : grey(std::move(f)) {}
  Rgba at(P2 p, P2, P2, const std::array<double, 4>&) const override {
    const double v = grey(p);
    return {v, v, v, 1};
  }
};

Picture filled(Paint paint, std::array<double, 3> background = {}) {
  Picture p;
  p.width = p.height = 4, p.background = background;
  Contour c;
  c.start = {-1, -1};
  for (const P2 to : {P2{5, -1}, P2{5, 5}, P2{-1, 5}, P2{-1, -1}}) c.segments.push_back({.degree = 1, .p = {to}});
  c.closed = true;
  p.regions.push_back({.contours = {c}});
  Draw d;
  d.paint = std::move(paint);
  p.draws.push_back(d);
  return p;
}

TEST(Code, AStripeBetweenThePlacesThatARuleLooksAt) {
  for (const auto& [from, to] : {std::pair{0.02, 0.07}, {0.26, 0.31}, {0.51, 0.56}, {0.88, 0.93}}) {
    Paint paint;
    paint.kind = Paint::Kind::Code, paint.box = {-1, -1, 5, 5};
    paint.code = std::make_shared<By>([=](P2 p) { const double x = p.x - std::floor(p.x); return x > from && x < to ? 1.0 : 0.0; });
    const OverlayImage image = Overlay(filled(paint), {.tolerance_codes = 0.25}).draw(Ground::Background);
    for (std::size_t p = 0; p < 16; ++p) {
      EXPECT_NEAR(image.rgba[p * 4], to - from, 0.5 / 255) << from << " " << p;
      EXPECT_LE(image.error[p * 4], 0.25F);
    }
  }
}

TEST(Views, WhatABlendMakesOfTheirError) {
  const auto seen = std::make_shared<Seen>();
  seen->width = seen->height = 4, seen->rgb.assign(48, 0.5), seen->error.assign(16, 0.2F), seen->error[5] = 0;
  Paint paint;
  paint.kind = Paint::Kind::View, paint.seen = seen;
  for (const auto& [blend, times] : {std::pair{Blend::Normal, 1.0}, {Blend::HardLight, 2.0}, {Blend::ColorDodge, 1e9}}) {
    Picture p = filled(paint, {0.3, 0.3, 0.3});
    p.groups.push_back({.blend = blend});
    p.draws[0].group = 1;
    const OverlayImage image = Overlay(p, {.tolerance_codes = 0.25}).draw(Ground::Background);
    EXPECT_NEAR(double(image.error[0]), std::min(255.0, 0.2 * times), 1e-4);
    EXPECT_NEAR(double(image.error[5 * 4]), 0, 1e-4);
  }
}

}  // namespace
}  // namespace palladion::reference
