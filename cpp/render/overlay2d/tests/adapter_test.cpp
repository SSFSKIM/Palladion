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

// The lists the strips are built from, bit for bit: what the corpus compares at every frame (strips_tool.cpp).
TEST(Adapter, ListsEqualTodaysPerLogicalStep) {
  PathStore res;
  const overlay2d::Resources lookup = [&](const ir::Hash& h) { return res(h); };
  for (const Fixture& f : fixtures(res)) {
    PathCache cache;
    StripsResult r;
    compare_lists(*f.d, f.steps, 640, 360, lookup, cache, r, f.name);
    EXPECT_EQ(r.steps, f.steps) << f.name;
    EXPECT_EQ(r.differing, 0u) << r.first;
    EXPECT_EQ(r.both_refused, 0u) << f.name;
  }
}

// A gradient, a blend mode and a base are refused by name, as today's overlay_lists refuses them (overlay_test.cpp).
TEST(Adapter, RefusesTheGradientsAndBlendModesItDoesNotDraw) {
  scene::Draw2 plain;
  plain.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 4}, {{0, 0}, {1, 0}, {0, 1}}));
  plain.color = {1, 1, 1, 1};
  plain.opacity = 1;
  const auto says = [](scene::Draw2 d, std::optional<scene::Vec3> base) -> std::string {
    scene::DescriptionBuilder b;
    b.overlay_step({std::move(d)}, std::nullopt, base);
    PathCache cache;
    StepList out;
    try {
      display_list(*b.finish()->overlay[0], 0, {16, 9}, 320, 180, {}, cache, 0.25f, out);
    } catch (const std::invalid_argument& e) {
      return e.what();
    }
    return "";
  };
  EXPECT_EQ(says(plain, std::nullopt), "");
  scene::Draw2 graded = plain, blended = plain;
  graded.paint = scene::PaintKind::Linear;
  graded.gradient = std::make_shared<scene::Gradient>();
  blended.blend = schema::BlendMode::Plus;
  EXPECT_NE(says(graded, std::nullopt).find("overlay.steps[0].draws[0]: is painted by a gradient"), std::string::npos);
  EXPECT_NE(says(blended, std::nullopt).find("overlay.steps[0].draws[0]: blends by Plus"), std::string::npos);
  EXPECT_NE(says(blended, scene::Vec3{1, 1, 1}).find("overlay.steps[0]: lies on a base"), std::string::npos);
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

TEST(Adapter, TheListsComparisonSeesEveryFieldMoveAndADroppedDraw) {
  // Its negative controls, a field of a draw at a time, each by the least it can move: every logical step differs, by
  // that field's name.
  PathStore res;
  const overlay2d::Resources lookup = [&](const ir::Hash& h) { return res(h); };
  const auto ulp = [](float& v) { v = std::nextafter(v, 1e9f); };
  const auto path = [](StepList& l, const auto& change) {
    std::vector<curve::Verb> verbs = l.list.draws[0].path->verbs();
    std::vector<curve::Point> points = l.list.draws[0].path->points();
    change(verbs, points);
    l.paths.push_back(curve::Path::from(verbs, points));
    l.list.draws[0].path = &l.paths.back();
  };
  const std::pair<const char*, std::function<void(StepList&)>> controls[] = {
      {"size", [&](StepList& l) { ++l.list.width; }},
      {"draws", [&](StepList& l) { l.list.draws.pop_back(); }},
      {"draw 0's transform", [&](StepList& l) { ulp(l.list.draws[0].transform.e); }},
      {"draw 0's colour", [&](StepList& l) { ulp(l.list.draws[0].color[2]); }},
      {"draw 0's fill rule",
       [&](StepList& l) {
         tier0::FillRule& r = l.list.draws[0].rule;
         r = r == tier0::FillRule::NonZero ? tier0::FillRule::EvenOdd : tier0::FillRule::NonZero;
       }},
      {"draw 0's entity", [&](StepList& l) { ++l.list.draws[0].entity; }},
      {"draw 0's path",
       [&](StepList& l) { path(l, [](auto& v, auto& p) { v.push_back(curve::Verb::Move), p.push_back({}); }); }},
      {"draw 0's points", [&](StepList& l) { path(l, [&](auto&, auto& p) { ulp(p.back().x); }); }},
  };
  for (const Fixture& f : fixtures(res)) {
    if (f.name != "every-step-different" && f.name != "one-step") continue;
    for (const auto& [what, change] : controls) {
      PathCache cache;
      StripsResult r;
      compare_lists(*f.d, f.steps, 640, 360, lookup, cache, r, f.name, change);
      EXPECT_EQ(r.steps, f.steps) << f.name << " " << what;
      EXPECT_EQ(r.differing, f.steps) << f.name << " " << what;
      EXPECT_NE(r.first.find(std::string(": ") + what), std::string::npos) << r.first;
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
