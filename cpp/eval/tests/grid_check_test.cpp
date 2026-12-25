// How far a stated grid is off its surface in a picture (grid_check.h), against every edge of it.
#include "palladion/eval/grid_check.h"

#include <gtest/gtest.h>

#include <chrono>
#include <cmath>

#include "palladion/eval/testing/surfaces.h"

namespace palladion::eval {
namespace {

Eye eye_of(const testing::Look& l, double height) {
  Eye e;
  double n = 0;
  for (std::size_t k = 0; k < 3; ++k) e.at[k] = l.eye[k], e.ahead[k] = l.at[k] - l.eye[k], n += e.ahead[k] * e.ahead[k];
  for (double& x : e.ahead) x /= std::sqrt(n);
  const double t = std::tan(l.fov * 3.14159265358979 / 360);
  e.pixel = 2 * t / height, e.corner = std::atan(t * std::hypot(1, 16 / 9.));
  return e;
}

TEST(GridCheck, NoEdgeOfAGridIsFurtherOffThanItSaysAndOneIsNearlyThatFar) {
  for (const testing::Shape& s : testing::shapes()) {
    if (s.name == "ripple-wide" || s.name == "wind") continue;  // a hundred million edges, or a hundred waves
    std::string error;
    const auto p = Program::compile(s.graph.graph, s.outputs, 2, error);
    ASSERT_TRUE(p) << error;
    const Program* chain[] = {&*p};
    const auto m = Misses::compile(chain, error);
    ASSERT_TRUE(m) << error;
    const Eye eye = eye_of(s.flight(0), 1080);
    const std::uint32_t nu = std::min(s.stated_u, 400u), nv = std::min(s.stated_v, 300u);
    const auto from = std::chrono::steady_clock::now();
    const GridCheck c = check_grid(*p, *m, s.time, {}, {s.u0, s.u1, s.v0, s.v1}, {nu, nv}, kAtRest, eye);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
    const double du = (s.u1 - s.u0) / nu, dv = (s.v1 - s.v0) / nv;
    double most = 0;
    for (std::uint32_t y = 0; y < nv; ++y)
      for (std::uint32_t x = 0; x < nu; ++x) {
        const auto at = [&](double u, double v) {
          const double uv[] = {u, v};
          std::array<double, 3> o;
          p->evaluate(Point{s.time, uv}, std::span<double>(o));
          return o;
        };
        const double u = s.u0 + du * (x + .5), v = s.v0 + dv * (y + .5);
        const auto a = at(u, v), b = at(u - du / 2, v - dv / 2), d = at(u + du / 2, v + dv / 2);
        double off = 0, far = 0, along = 0;
        for (std::size_t k = 0; k < 3; ++k) off += std::pow(a[k] - .5 * (b[k] + d[k]), 2), far += std::pow(a[k] - eye.at[k], 2), along += (a[k] - eye.at[k]) * eye.ahead[k];
        far = std::sqrt(far);
        if (std::acos(along / far) <= eye.corner) most = std::max(most, std::sqrt(off) / (far * eye.pixel));
      }
    const double times = times_finer(*p, *m, s.time, {}, {s.u0, s.u1, s.v0, s.v1}, {nu, nv}, kAtRest, eye);
    printf("%-8s %4u x %4u cells, 1080p: off by %.3f pixels at most (found %.3f, of all diagonals %.3f), wants %.1f times the cells each way; %.1f ms\n", s.name.c_str(), nu, nv, c.at_most, c.found, most, times, ms);
    EXPECT_GE(c.at_most * 1.0001 + 1e-9, most) << s.name;
    EXPECT_GE(c.at_most, c.found) << s.name;
    if (most > .25) EXPECT_GE(c.found, .9 * most) << s.name;  // the worst edge, or one like it
    EXPECT_EQ(c.found > .25, times > 1) << s.name;
  }
}

TEST(GridCheck, SoManyTimesTheCellsAreEnoughAndHalfOfThatIsNot) {
  for (const testing::Shape& s : testing::shapes()) {
    if (s.name != "sphere" && s.name != "torus" && s.name != "storm" && s.name != "ripple" && s.name != "jump") continue;
    std::string error;
    const auto p = Program::compile(s.graph.graph, s.outputs, 2, error);
    const Program* chain[] = {&*p};
    const auto m = Misses::compile(chain, error);
    const Eye eye = eye_of(s.flight(0), 1080);
    const std::array domain{s.u0, s.u1, s.v0, s.v1};
    const std::uint32_t n = s.name == "sphere" || s.name == "torus" ? 24 : 200;
    const double times = times_finer(*p, *m, s.time, {}, domain, {n, n}, kAtRest, eye);
    if (s.name == "jump") {
      EXPECT_EQ(times, INFINITY);
      continue;
    }
    ASSERT_GT(times, 2) << s.name;
    ASSERT_LT(times, 64) << s.name;
    const auto of = [&](double by) { return check_grid(*p, *m, s.time, {}, domain, {std::uint32_t(std::ceil(n * by)), std::uint32_t(std::ceil(n * by))}, kAtRest, eye).found; };
    EXPECT_LE(of(times), .25) << s.name;
    EXPECT_GT(of(times / 2), .25) << s.name << ", " << times;
  }
}

TEST(GridCheck, AStandThatMakesItLargerMakesItCoarser) {
  Builder b;
  const E u = b.param(0), v = b.param(1);
  std::string error;
  const std::uint32_t outputs[] = {u.id, v.id, (sin(u * 3.0) * .5).id};
  const auto p = Program::compile(b.graph, outputs, 2, error);
  const Program* chain[] = {&*p};
  const auto m = Misses::compile(chain, error);
  Eye eye;
  eye.perspective = false, eye.pixel = .01;
  Stand twice = kAtRest;
  for (std::size_t k : {0, 4, 8}) twice[k] = 2;
  EXPECT_DOUBLE_EQ(longest(kAtRest), std::sqrt(1.) * (1 + 0));
  EXPECT_NEAR(longest({0, 3, 0, -1, 0, 0, 0, 0, 2, 5, 6, 7}), 3, 1e-6);
  const auto at = [&](const Stand& s) { return check_grid(*p, *m, 0, {}, {0, 6, 0, 1}, {20, 4}, s, eye).at_most; };
  EXPECT_NEAR(at(twice), 2 * at(kAtRest), .05 * at(twice));
  EXPECT_NEAR(at(kAtRest), .5 * .9 * .9 / 8 / .01, .5);
}

}  // namespace
}  // namespace palladion::eval
