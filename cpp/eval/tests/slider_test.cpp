// The closed-package slider test of K1.b (root I2: RuntimeInput kept honest by one
// end-to-end test): a .pldn written by the SDK holds a RuntimeInput slider and an
// ExprIR curve, and this process, which has no Python, moves the curve with the
// slider from the package alone. The package is the fixture `pld_eval_slider_package`
// writes; its path is the first argument.
#include <gtest/gtest.h>

#include <bit>
#include <cmath>
#include <numbers>

#include "palladion/eval/plot.h"
#include "palladion/eval/validate.h"
#include "palladion/ir/container.h"

namespace palladion::eval {
namespace {

namespace S = palladion::schema;

std::string g_path;

TEST(SliderPackage, ASliderMovesTheCurveWithNoPython) {
  std::string error;
  auto bytes = ir::read_file(g_path, error);
  ASSERT_TRUE(bytes) << error;
  ir::Diagnostics diagnostics;
  auto c = ir::parse_container(*bytes, ir::Verify::Full, diagnostics);
  ASSERT_TRUE(c) << (diagnostics.items().empty() ? "" : diagnostics.items()[0].message);
  ASSERT_TRUE(c->built());
  const S::ScenePackage& pkg = *c->package();
  EXPECT_TRUE(validate_expressions(pkg, diagnostics));

  // The slider: a declared slot, read by name.
  ASSERT_NE(pkg.runtime_inputs(), nullptr);
  ASSERT_EQ(pkg.runtime_inputs()->size(), 1u);
  const S::RuntimeInputSlot* slot = pkg.runtime_inputs()->Get(0);
  EXPECT_EQ(slot->name()->str(), "amplitude");
  EXPECT_EQ(slot->default_value(), 0.5);

  // The curve: the package's only ParametricCurve.
  const S::ParametricCurve* curve = nullptr;
  for (const S::Node* n : *pkg.composition()->nodes())
    if (const S::Path2D* path = n->kind_as_Path2D())
      if (path->source_as_ParametricCurve()) curve = path->source_as_ParametricCurve();
  ASSERT_NE(curve, nullptr);
  const Graph graph = from_schema(pkg.composition()->expr());
  const std::uint32_t outputs[2] = {curve->x(), curve->y()};
  auto program = Program::compile(graph, outputs, 1, 1, error);
  ASSERT_TRUE(program) << error;

  // Its binding time: it depends on the slider, so nothing about it is baked.
  const auto facts = validate(graph, 1, error);
  EXPECT_TRUE(facts[curve->y()].has_runtime_input);
  EXPECT_FALSE(facts[curve->x()].has_runtime_input);

  std::vector<double> v(2);
  for (double amplitude : {slot->default_value(), 0.25, 0.75, 1.0}) {
    const double inputs[1] = {amplitude};
    for (int i = 0; i <= 64; ++i) {
      const double t = curve->t_min() + (curve->t_max() - curve->t_min()) * i / 64;
      const double params[1] = {t};
      program->evaluate(Point{0.0, inputs, params}, v);
      EXPECT_EQ(std::bit_cast<std::uint64_t>(v[0]), std::bit_cast<std::uint64_t>(t));
      EXPECT_EQ(std::bit_cast<std::uint64_t>(v[1]), std::bit_cast<std::uint64_t>(amplitude * std::sin(t)))
          << "amplitude " << amplitude << " at t = " << t;
    }
  }
  // The same package at two slider values draws two different curves.
  const double t[1] = {std::numbers::pi / 2}, low[1] = {0.25}, high[1] = {0.75};
  std::vector<double> a(2), b(2);
  program->evaluate(Point{0.0, low, t}, a);
  program->evaluate(Point{0.0, high, t}, b);
  EXPECT_EQ(a[1], 0.25);
  EXPECT_EQ(b[1], 0.75);

  // Over the slider's whole range: one continuous piece, enclosed by the slot's bounds.
  const Interval range[1] = {Interval::of(slot->min(), slot->max())};
  const Interval none[1] = {};
  const PlotBreaks breaks = plot_breaks(*program, curve->t_min(), curve->t_max(), Box{Interval::point(0), range, none});
  ASSERT_EQ(breaks.pieces.size(), 1u);
  std::vector<Interval> iv(2);
  const Interval domain[1] = {Interval::of(curve->t_min(), curve->t_max())};
  program->evaluate(Box{Interval::point(0), range, domain}, iv);
  EXPECT_LE(iv[1].lo, -1.0 * slot->max() * 0.99);
  EXPECT_GE(iv[1].hi, 1.0 * slot->max() * 0.99);
  EXPECT_LE(iv[1].hi, 1.0 + 1e-12);
}

}  // namespace
}  // namespace palladion::eval

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  if (argc != 2) {
    std::fprintf(stderr, "usage: pld_eval_slider_test <slider.pldn>\n");
    return 2;
  }
  palladion::eval::g_path = argv[1];
  return RUN_ALL_TESTS();
}
