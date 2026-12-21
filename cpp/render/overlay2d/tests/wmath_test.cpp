// D20's converter on a small synthetic capture (the real one stays in the blob store): through the adapter, each
// draw's device transform matches the PDL replay's within float32's reach at both render scales, and its colour,
// coverage rule and entity equal the replay's exactly; the adapter's strips equal today's (D4) on every frame.
#include <gtest/gtest.h>

#include <cmath>

#include "palladion/render/tier0/thread_pool.h"
#include "strips_compare.h"
#include "wmath.h"

namespace palladion::render::overlay2d::test {
namespace {

perf::pdl::File capture() {
  perf::pdl::File f;
  f.width = 1920;
  f.height = 1080;
  f.fps = 60;
  f.frame_count = 3;
  f.n_groups = 2;
  f.paths.push_back(curve::Path::from(
      std::vector<curve::Verb>{curve::Verb::Move, curve::Verb::Line, curve::Verb::Quad, curve::Verb::Close},
      std::vector<curve::Point>{{0, 0}, {40.5f, 0}, {60, 30}, {20, 50.25f}}));
  f.paths.push_back(curve::Path::from(
      std::vector<curve::Verb>{curve::Verb::Move, curve::Verb::Cubic, curve::Verb::Line, curve::Verb::Close},
      std::vector<curve::Point>{{-10, -10}, {30, -40}, {70, 40}, {10, 10}, {-10, 20}}));
  f.solid = {{230 / 255.f, 40 / 255.f, 20 / 255.f, 1.f}, {20 / 255.f, 140 / 255.f, 250 / 255.f, 128 / 255.f}};
  for (std::uint32_t n = 0; n < 4; ++n) {
    perf::pdl::DrawNode d;
    d.node = 10 + n;
    d.path = n % 2;
    d.paint = n % 2;
    d.group = n / 2;
    d.rule = n == 3 ? tier0::FillRule::EvenOdd : tier0::FillRule::NonZero;
    d.local = {1.25f, 0.1f, -0.2f, 0.9f, 300.f + 211.37f * float(n), 400.f - 17.3f * float(n)};
    d.opacity = n == 2 ? 0.7f : 1.f;
    f.draws.push_back(d);
  }
  for (std::uint32_t fr = 0; fr < f.frame_count; ++fr)
    for (std::uint32_t g = 0; g < f.n_groups; ++g)
      f.groups.push_back({{1.f + 0.013f * float(fr), 0.002f * float(g), 0, 1.f - 0.007f * float(fr),
                           13.7f * float(fr) + 101.f * float(g), -9.1f * float(fr)},
                          g == 1 ? 0.6f : 1.f});
  return f;
}

TEST(WMath, ADescribedDrawMatchesTheReplaysDeviceTransformAndPaint) {
  const perf::pdl::File f = capture();
  const PdlDescriptions run(f);
  ASSERT_EQ(run.frames(), 3u);
  const Resources none = [](const ir::Hash&) { return std::span<const std::uint8_t>{}; };
  for (std::uint32_t fr = 0; fr < run.frames(); ++fr) {
    const auto d = run.frame(fr);
    ASSERT_EQ(d->overlay.size(), 1u);
    ASSERT_EQ(d->scene3->draws.size(), 0u);
    for (float scale : {1.f, 2.f}) {
      const auto replay = perf::pdl::frame(f, fr, scale);
      PathCache cache;
      StepList ours;
      display_list(*d->overlay[0], 0, d->view->frame_size, run.width(scale), run.height(scale), none, cache, 0.1f, ours);
      ASSERT_EQ(ours.list.width, replay.width);
      ASSERT_EQ(ours.list.height, replay.height);
      ASSERT_EQ(ours.list.draws.size(), replay.draws.size());
      for (std::size_t i = 0; i < replay.draws.size(); ++i) {
        const auto& a = ours.list.draws[i];
        const auto& b = replay.draws[i];
        EXPECT_EQ(a.color, b.color) << "frame " << fr << " draw " << i;
        EXPECT_EQ(a.entity, b.entity);
        EXPECT_EQ(a.rule, b.rule);
        EXPECT_EQ(a.path->verbs(), b.path->verbs());
        EXPECT_EQ(a.path->points(), b.path->points());
        // Float32's reach on a 4K canvas: a few ulps of the largest coefficient involved.
        const float m[6] = {a.transform.a, a.transform.b, a.transform.c, a.transform.d, a.transform.e, a.transform.f};
        const float n[6] = {b.transform.a, b.transform.b, b.transform.c, b.transform.d, b.transform.e, b.transform.f};
        for (int k = 0; k < 6; ++k)
          EXPECT_LE(std::abs(m[k] - n[k]), (k < 4 ? 4e-7f : 1e-3f) * std::max(1.f, std::abs(n[k])) + (k < 4 ? 0 : 1e-3f))
              << "frame " << fr << " draw " << i << " coefficient " << k << " scale " << scale;
      }
    }
  }
}

TEST(WMath, TheAdaptersStripsEqualTodaysOnEveryFrameAndScale) {
  const PdlDescriptions run(capture());
  tier0::ThreadPool pool(2);
  tier0::StripBuilder builder(pool);
  const Resources none = [](const ir::Hash&) { return std::span<const std::uint8_t>{}; };
  for (float scale : {1.f, 2.f}) {
    PathCache cache;
    StripsResult r;
    for (std::uint32_t fr = 0; fr < run.frames(); ++fr)
      for (int w : {8, 64})
        compare_strips(*run.frame(fr), 1, run.width(scale), run.height(scale), none, w, tier0::Mode::Hybrid64, builder,
                       cache, r, "frame " + std::to_string(fr));
    EXPECT_EQ(r.steps, run.frames() * 2u);
    EXPECT_EQ(r.differing, 0u) << r.first;
    EXPECT_EQ(r.refused + r.both_refused, 0u);
  }
}

}  // namespace
}  // namespace palladion::render::overlay2d::test
