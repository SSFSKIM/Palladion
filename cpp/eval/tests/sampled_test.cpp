// From the package alone (K1.d): a .pldn written by the SDK holds a function the
// builder could not trace, sampled in Python at build time into a SampledFunction
// resource, and a traced curve under a slider; this process, which has no Python,
// evaluates both into its snapshots. The package is the fixture
// `pld_eval_sampled_package` writes (tests/py/sampled_scene.py); its path is the
// first argument.
#include <gtest/gtest.h>

#include <bit>
#include <cmath>

#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "palladion/ir/snapshot.h"

namespace palladion::eval {
namespace {

namespace S = palladion::schema;

std::string g_path;

/// sampled_scene.py's bumpy(), which Python sampled at numpy.linspace(-2, 2, 81).
double bumpy(double x) { return x > 0 ? std::floor(x) * 0.5 : -x * x; }

std::uint32_t node_by_key(const S::ScenePackage& pkg, const char* key) {
  const auto& nodes = *pkg.composition()->nodes();
  for (std::uint32_t i = 0; i < nodes.size(); ++i)
    if (nodes.Get(i)->key() && nodes.Get(i)->key()->str() == key) return i;
  ADD_FAILURE() << "no node keyed " << key;
  return 0;
}

TEST(SampledPackage, SampledAndTracedCurvesEvaluateWithNoPython) {
  std::string error;
  auto bytes = ir::read_file(g_path, error);
  ASSERT_TRUE(bytes) << error;
  ir::Diagnostics d;
  auto c = ir::parse_container(*bytes, ir::Verify::Full, d);
  ASSERT_TRUE(c);
  auto e = SceneEvaluator::create(*c, d);
  ASSERT_TRUE(e) << (d.items().empty() ? "" : d.items()[0].message);
  const std::uint32_t bumps = node_by_key(*c->package(), "bumps");
  const std::uint32_t wave = node_by_key(*c->package(), "wave");
  EXPECT_EQ(e->duration(), 45);

  // The sampled function: each sample where Python took it, with its value.
  const EvaluatedScene sc = e->evaluate(e->grid().frame_start(20));
  ASSERT_EQ(sc.nodes[bumps].geometry.kind, NodeGeometry::Kind::Path);
  const EvaluatedPath& p = *sc.nodes[bumps].geometry.path;
  ASSERT_EQ(p.verbs.size(), 81u);
  const double step = 4.0 / 80;
  for (std::uint32_t k = 0; k < 81; ++k) {
    const double x = k == 80 ? 2.0 : double(k) * step + -2.0;
    EXPECT_EQ(std::bit_cast<std::uint64_t>(p.points[2 * k]), std::bit_cast<std::uint64_t>(x)) << k;
    EXPECT_EQ(std::bit_cast<std::uint64_t>(p.points[2 * k + 1]), std::bit_cast<std::uint64_t>(bumpy(x))) << k;
  }
  // The tween on its opacity, 1 -> 0.25 over the fade [15, 45).
  EXPECT_DOUBLE_EQ(sc.nodes[bumps].opacity, 1.0 + (0.25 - 1.0) * (5.0 / 30));

  // The traced curve under the slider's default, and under another value.
  const EvaluatedPath& w = *sc.nodes[wave].geometry.path;
  ASSERT_GT(w.verbs.size(), 64u);
  for (std::size_t k = 0; k < w.verbs.size(); ++k) EXPECT_EQ(w.points[2 * k + 1], 0.5 * std::sin(w.points[2 * k]));
  const double high[1] = {1.0};
  auto e2 = SceneEvaluator::create(*c, d, high);
  ASSERT_TRUE(e2);
  const EvaluatedPath& w2 = *e2->evaluate(0).nodes[wave].geometry.path;
  for (std::size_t k = 0; k < w2.verbs.size(); ++k) EXPECT_EQ(w2.points[2 * k + 1], std::sin(w2.points[2 * k]));

  // Every frame's snapshot is in its one encoding, the curves inline.
  for (std::int64_t frame = 0; frame < 50; ++frame)
    for (std::uint32_t steps : {1u, 2u}) {
      auto snap = e->snapshot(frame, steps, d);
      ASSERT_TRUE(snap) << frame;
      EXPECT_TRUE(ir::validate_snapshot(*snap, steps).items().empty());
      const auto& draws = *flatbuffers::GetRoot<S::FrameSnapshot>(snap->data())->overlay()->steps()->Get(0)->draws();
      ASSERT_EQ(draws.size(), 2u);
      EXPECT_EQ(draws.Get(0)->geometry_type(), S::Geometry2D::InlinePath);
      EXPECT_EQ(draws.Get(1)->geometry_type(), S::Geometry2D::InlinePath);
    }
}

}  // namespace
}  // namespace palladion::eval

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  if (argc != 2) {
    std::fprintf(stderr, "usage: pld_eval_sampled_test <sampled.pldn>\n");
    return 2;
  }
  palladion::eval::g_path = argv[1];
  return RUN_ALL_TESTS();
}
