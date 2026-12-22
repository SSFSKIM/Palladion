// D4's standing proof on the fixtures of the multistep arm (fixtures.h): the adapter's strips equal today's
// overlay_lists(to_snapshot(d)) strips per logical step at every wide-tile width D11 can choose; and the adapter's
// path cache parses a resource once.
#include <gtest/gtest.h>

#include "fixtures.h"
#include "strips_compare.h"
#include "palladion/render/tier0/thread_pool.h"

namespace palladion::render::overlay2d::test {
namespace {

TEST(Adapter, StripsEqualTodaysPerLogicalStepAtEveryWidth) {
  PathStore res;
  const auto all = fixtures(res);
  tier0::ThreadPool pool(4);
  tier0::StripBuilder builder(pool);
  const overlay2d::Resources lookup = [&](const ir::Hash& h) { return res(h); };
  for (const Fixture& f : all)
    for (int w : {8, 16, 32, 64})
      for (tier0::Mode mode : {tier0::Mode::Hybrid64, tier0::Mode::Analytic, tier0::Mode::Mask64}) {
        PathCache cache;
        StripsResult r;
        compare_strips(*f.d, f.steps, 640, 360, lookup, w, mode, builder, cache, r, f.name);
        EXPECT_EQ(r.steps, f.steps) << f.name;
        EXPECT_EQ(r.differing, 0u) << r.first;
        EXPECT_EQ(r.both_refused, 0u) << f.name;
      }
}

TEST(Adapter, TheBridgeCollapsesTheFixtureItShould) {
  PathStore res;
  for (const Fixture& f : fixtures(res)) {
    if (f.name != "collapsed-by-the-bridge") continue;
    ASSERT_EQ(f.d->overlay.size(), 8u);
    const auto bytes = scene::to_snapshot(*f.d);
    const auto& snap = *flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data());
    EXPECT_EQ(snap.overlay()->steps()->size(), 1u);
    // The thin stroke in view is not drawn: two draws of three.
    EXPECT_EQ(snap.overlay()->steps()->Get(0)->draws()->size(), 2u);
  }
}

TEST(Adapter, TheComparisonSeesAOneUlpMoveAndADroppedEntity) {
  // Negative controls of the comparison itself: the adapter's side changed by one ulp of one draw's translation, or by
  // one entity, differs on every logical step; unchanged, it does not.
  PathStore res;
  tier0::ThreadPool pool(1);
  tier0::StripBuilder builder(pool);
  const overlay2d::Resources lookup = [&](const ir::Hash& h) { return res(h); };
  for (const Fixture& f : fixtures(res)) {
    if (f.name != "every-step-different" && f.name != "one-step") continue;
    for (int control = 0; control < 2; ++control) {
      PathCache cache;
      StripsResult r;
      compare_strips(*f.d, f.steps, 640, 360, lookup, 64, tier0::Mode::Hybrid64, builder, cache, r, f.name,
                     [control](tier0::DisplayList& l) {
                       if (control == 0) l.draws[0].transform.e = std::nextafter(l.draws[0].transform.e, 1e9f);
                       else l.draws[0].entity += 1;
                     });
      EXPECT_EQ(r.differing, f.steps) << f.name << " control " << control;
    }
  }
}

TEST(Adapter, APathResourceIsParsedOncePerHash) {
  PathStore res;
  const ir::Hash h = res.add({M, L, L, Z}, {0, 0, 1, 0, 0, 1});
  PathCache cache;
  const auto lookup = [&](const ir::Hash& k) { return res(k); };
  auto a = cache.get(h, lookup, "x");
  auto b = cache.get(h, lookup, "x");
  EXPECT_EQ(a, b);
  EXPECT_EQ(cache.parses(), 1u);
  ir::Hash missing;
  missing.bytes[0] = 7;
  EXPECT_THROW(cache.get(missing, lookup, "overlay.steps[0].draws[2]"), std::invalid_argument);
}

}  // namespace
}  // namespace palladion::render::overlay2d::test
