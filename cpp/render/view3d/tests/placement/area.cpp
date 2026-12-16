// Independent affine-normal foil, double precision. One column with
// no y variation or background light; an opaque black edge covers the
// left half of the strip on four of the eight equal exposures.
#include <OpenColorIO/OpenColorIO.h>
#include <gtest/gtest.h>

#include <cmath>
#include <iostream>
#include <numbers>
namespace {
namespace oc = OCIO_NAMESPACE;
constexpr double pi = std::numbers::pi;

struct Strip {
  double left, right, r;
  double light(double x) const {
    const double t = x * 2;
    const double nx = std::lerp(left, right, t);
    const double nz = std::lerp(std::sqrt(1-left*left), std::sqrt(1-right*right), t);
    const double q = nz / std::hypot(nx, nz);  // n.v = n.l = n.h
    const double a2 = r*r*r*r;
    const double d = (1-q*q) + q*q*a2;
    const double spec = .01 * a2 / (pi * d*d * std::sqrt(q*q + (1-q*q)*a2));
    return (.03 / 1.2) * (.01 * .96 * q / pi + spec);
  }
};

struct Film {
  double energy = 0, weight = 0;
  void add(double x, double mass, const Strip& strip) {
    weight += mass * .75;
    energy += mass * .75 * strip.light(x);
  }
  double code() const {
    static const auto cpu = [] {
      auto cfg = oc::Config::CreateFromFile("cpp/render/frame/colour/agx.ocio");
      auto t = oc::DisplayViewTransform::Create();
      t->setSrc("Linear Rec.709 (sRGB)");
      t->setDisplay("sRGB - Display");
      t->setView("AgX");
      return cfg->getProcessor(t)->getOptimizedCPUProcessor(
          oc::BIT_DEPTH_F32, oc::BIT_DEPTH_F32, oc::OPTIMIZATION_LOSSLESS);
    }();
    const auto q = float(energy / weight);
    float rgb[] = {q,q,q};
    cpu->applyRGB(rgb);
    const double e = rgb[0];
    const double b = weight * (e <= .04045 ? e/12.92 : std::pow((e+.055)/1.055,2.4));
    return 255 * (b <= .0031308 ? 12.92*b : 1.055*std::pow(b,1/2.4)-.055);
  }
};

Film integrate(Strip s, int cells) {
  Film f;
  for (int i = 0; i < cells; ++i) {
    const double x = .25 * (i + .5) / cells;
    f.add(x, .125 / cells, s);
    f.add(x + .25, .25 / cells, s);
  }
  return f;
}

TEST(Area, Constant) {
  auto f = integrate({0,0,.10}, 8);
  EXPECT_DOUBLE_EQ(f.weight, .28125);
  EXPECT_NEAR(f.energy, .28125 * .025 * (.0096 + 100) / pi, 1e-12);
}

TEST(Area, Foil) {
  for (Strip s : {Strip{-.2,.2,.10}, Strip{-.30,.10,.065}}) {
    const auto lanes = integrate(s, 1);
    const auto coarse = integrate(s, 4096);
    const auto dense = integrate(s, 65536);
    EXPECT_DOUBLE_EQ(dense.weight, .28125);
    EXPECT_NEAR(dense.energy, coarse.energy, 1e-7);
    EXPECT_NEAR(dense.code(), coarse.code(), .001);
    // The peak is between samples on the original and under the
    // exposed sample on the shifted foil. Point and area must disagree.
    if (s.left == -.2) EXPECT_GT(dense.energy, lanes.energy);
    else EXPECT_LT(dense.energy, lanes.energy);
    std::cout << "area r=" << s.r << " W=" << dense.weight << " energy=" << dense.energy
              << " code=" << dense.code() << " coarseDelta=" << coarse.code() - dense.code()
              << " laneEnergy=" << lanes.energy << " laneCode=" << lanes.code() << "\n";
  }
}
}
