#include <cstring>

#include "corpus.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/resolve.h"
#include "palladion/scene/bridge.h"

namespace palladion::scene::test {
// Private quality probe, not a new exposure rule. A closed package moves
// the same square out and back in frames 1, 2 and 3. All three tents have
// equal area; only their phase changes. Frame 0 is a genuine hold.
TEST(ShutterProbe, SampleAgreementCannotCertifyAContinuousHold) {
  Package s(30);
  const auto square = s.path(0, unit_square());
  styled(s, square, 0);
  const auto tick = s.b.time() * (30.0 * 256);
  const auto zero = s.b.constant(0);
  auto tent = [&](double center) { return max(zero, 1.0 - abs(tick - center) * (1.0 / 3)); };
  const auto x = tent(256 + 72) + tent(512 + 76) + tent(768 + 64);
  s.base(square, P::Translation, expr({x.id, zero.id, zero.id}));
  s.t().root = s.frames(4);
  const auto built = build(s);
  ASSERT_TRUE(built);
  ir::Diagnostics opening;
  const auto o = OpenedScene::open(built->file, opening);
  ASSERT_TRUE(o);
  Worker warm(o);
  namespace raster = render::tier0;
  raster::ThreadPool pool(1);
  raster::StripBuilder builder(pool);
  raster::StripBuffer strips;
  raster::Overlay overlay;
  const raster::PathResource paths = [&](const S::Hash256& h) {
    ir::Hash key;
    std::memcpy(key.bytes.data(), h.bytes()->data(), 32);
    return o->evaluator().resource(key).value();
  };
  for (unsigned n : {8u, 32u, 64u, 256u}) {
    ir::Diagnostics d;
    const auto hold = o->evaluator().snapshot(0, n, d);
    ASSERT_TRUE(hold) << messages(d);
    const auto still = describe_snapshot(*hold, d);
    ASSERT_TRUE(still);
    for (int f : {2, 0, 3, 1}) {
      SCOPED_TRACE(n);
      SCOPED_TRACE(f);
      // Expected intersections of the authored open intervals with
      // the grid. No request for a new preset or a 256-step renderer.
      const bool seen = f == 3 || (f == 1 && n >= 32) || (f == 2 && n >= 64);
      // The variation analysis sees a Time leaf even on frame 0;
      // the final digest, unlike this upstream warning, sees only samples.
      EXPECT_FALSE(o->holds_between(f, f, n));
      const auto reference = o->evaluator().snapshot(f, n, d);
      ASSERT_TRUE(reference) << messages(d);
      EXPECT_EQ(*reference == *hold, !seen);
      const auto frame = warm.describe(f, n, d);
      ASSERT_TRUE(frame) << messages(d);
      const auto cold = Worker(o).describe(f, n, d);
      ASSERT_TRUE(cold) << messages(d);
      ASSERT_TRUE(to_snapshot(*frame) == *reference);
      ASSERT_TRUE(to_snapshot(*cold) == *reference);
      EXPECT_EQ(frame->digest == still->digest, !seen);
      ASSERT_EQ(frame->overlay.size(), seen ? n : 1u);
      double sum = 0;
      for (const auto& step : frame->overlay) {
        ASSERT_FALSE(step->draws.empty());
        const auto& draw = *step->draws.front();
        ASSERT_EQ(draw.place, Place::Direct);
        sum += draw.transform[4];
      }
      EXPECT_NEAR(sum, !seen ? 0.0 : n == 256 ? 3.0 : 1.0, 1e-6);
      // Nine pixels/unit. Pixel (77,36) is centred at x=1.5,
      // outside the resting square. Over the pixel width the fraction
      // of the shutter covered varies linearly: 6*(2-x)/256.
      raster::OverlayLists lists;
      raster::overlay_lists(*flatbuffers::GetRoot<S::FrameSnapshot>(reference->data()),
                            128, 72, paths, raster::kFlattenTolerance, lists);
      ASSERT_EQ(lists.steps.size(), frame->overlay.size());
      double alpha = 0;
      for (const auto& list : lists.steps) {
        builder.build(list, {}, strips);
        raster::resolve(strips, pool, overlay);
        alpha += overlay.rgba[4 * (36 * 128 + 77) + 3];
      }
      EXPECT_EQ(alpha, !seen ? 0.0 : n == 256 ? 3.0 : 1.0);
      std::printf("shutter n=%u f=%d same_bytes=%d steps=%zu mean_x=%.9f pixel_alpha=%.9f\n",
                  n, f, *reference == *hold, lists.steps.size(), sum / n, alpha / lists.steps.size());
    }
  }
}

}  // namespace palladion::scene::test
