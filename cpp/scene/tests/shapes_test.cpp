// A mesh whose points are given over time (package.fbs SampledMesh, description.h Shape): the samples that a frame names, when
// one frame's is another's, and what stands between a shutter's two steps.
#include <gtest/gtest.h>

#include "corpus.h"
#include "palladion/scene/moments.h"
#include "shape_build.h"

namespace palladion::scene::test {
namespace {

using eval::test::Sheet;

struct Film {
  std::shared_ptr<const OpenedScene> scene;
  explicit Film(Sheet& s) {
    const auto b = eval::test::build(s);
    ir::Diagnostics d;
    if (b) scene = OpenedScene::open(b->file, d, {});
    EXPECT_TRUE(scene) << messages(d);
  }
  std::shared_ptr<const FrameDescription> at(std::int64_t frame, std::uint32_t steps = 1) const {
    Worker w(scene);
    ir::Diagnostics d;
    auto out = w.describe(frame, {steps}, d);
    EXPECT_TRUE(out) << messages(d);
    if (out) EXPECT_TRUE(validate_description(*out, steps).items().empty());
    return out;
  }
};
Hash blob(std::uint32_t k) {
  Hash h;
  const auto id = eval::test::blob_id(k);
  std::copy(id.begin(), id.end(), h.bytes.begin());
  return h;
}
const Shape& shape(const FrameDescription& d) { return *d.scene3->draw(0).shape; }
using At = Shape::At;

TEST(SceneShapes, AFrameNamesTheSamplesRoundItsMoments) {
  Sheet s;
  s.along(expr({s.b.time().id}));
  s.by_value();
  const Film f(s);
  ASSERT_TRUE(f.scene);
  const auto d = f.at(90);
  ASSERT_TRUE(d && d->scene3 && d->scene3->draw_count == 1);
  const Draw3& draw = d->scene3->draw(0);
  ASSERT_EQ(draw.kind, Draw3::Kind::Shape);
  EXPECT_EQ(shape(*d).samples, (std::vector<Hash>{blob(1), blob(2)}));
  EXPECT_EQ(shape(*d).at, (std::vector<At>{{0, 1, .5f}}));
  EXPECT_EQ(shape(*d).rest, blob(0));
  EXPECT_EQ(shape(*d).step, 1);
  EXPECT_TRUE(shape(*d).carried);
  EXPECT_EQ(shape(*d).points, 4u);
  EXPECT_EQ(shape(*d).triangles, 2u);
  EXPECT_EQ(draw.color_by->output, 0u);
  EXPECT_TRUE(d->scene3->runs[0].run->sampled);

  const auto on = f.at(120);
  EXPECT_EQ(shape(*on).samples, std::vector<Hash>{blob(2)}) << "at a sample it needs no other";
  EXPECT_EQ(shape(*on).at, (std::vector<At>{{0, 0, 0}}));
  EXPECT_NE(on->digest, d->digest);
}

TEST(SceneShapes, AShutterAcrossASampleReadsThree) {
  Sheet s;
  s.along(expr({(17.0 * s.b.time()).id}));  // more than a quarter of a sample a frame
  const Film f(s);
  ASSERT_TRUE(f.scene);
  auto d = f.at(1, 2);
  for (std::int64_t k = 2; k < 11 && shape(*d).samples.size() < 3; ++k) d = f.at(k, 2);
  const Shape& x = shape(*d);
  ASSERT_EQ(x.samples.size(), 3u) << "no frame's steps lie on both sides of a sample";
  ASSERT_EQ(x.at.size(), 2u);
  const auto along = [&](const At& a) { return double(x.samples[a.from].bytes[0]) - 1 + a.share; };
  EXPECT_LT(along(x.at[0]), along(x.middle));
  EXPECT_LT(along(x.middle), along(x.at[1]));
  EXPECT_NEAR(along(x.middle), (along(x.at[0]) + along(x.at[1])) / 2, 1e-6);

  const auto three = with_middle(*d);
  const Shape& y = shape(*three);
  EXPECT_EQ(y.at, (std::vector<At>{x.at[0], x.middle, x.at[1]}));
  EXPECT_EQ(y.samples, x.samples);
}

TEST(SceneShapes, WhatIsHeldIsOneFrame) {
  Sheet s;
  s.along(expr({select(lt(s.b.time(), s.b.constant(1.0)), s.b.time(), s.b.constant(1.0)).id}));
  const Film f(s);
  ASSERT_TRUE(f.scene);
  const auto a = f.at(100, 4), b = f.at(150, 4);
  EXPECT_EQ(shape(*a).at.size(), 1u);
  EXPECT_EQ(a->digest, b->digest);
  EXPECT_NE(f.at(30, 4)->digest, a->digest);
}

TEST(SceneShapes, TheSceneAgreesWithTheEvaluatorInEveryMode) {
  Sheet s;
  s.along(expr({(1.7 * s.b.time()).id}));
  s.base(s.mesh, P::Translation, constant({0, 1, 0}));
  Film f(s);
  ASSERT_TRUE(f.scene);
  Worker one(f.scene);
  for (const std::int64_t frame : {0, 1, 2, 77, 76, 200}) {  // a worker that has other frames behind it
    ir::Diagnostics d;
    const auto got = one.describe(frame, {2}, d);
    ASSERT_TRUE(got) << messages(d);
    EXPECT_EQ(got->digest, f.at(frame, 2)->digest) << frame;
  }
}

}  // namespace
}  // namespace palladion::scene::test
