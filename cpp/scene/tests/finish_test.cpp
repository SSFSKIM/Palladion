// The finish of a scene in its frames' descriptions (package.fbs FrameFinish, description.h Finish): its values as a frame opens, what
// lies over it, and which frames it leaves alone. Each scene is held to the oracle's and to production's by expect_same.
#include <algorithm>
#include <bit>

#include "corpus.h"
#include "program.h"

namespace palladion::scene::test {
namespace {

constexpr eval::Shutter kEight{8, 180};

/// Over 32 frames: a square under the camera's group that moves over 0 to 4; a plate fixed to the frame, painted before it;
/// a title fixed to the frame, painted after it, that fades in over 8 to 12 and slides over 20 to 24; bloom that comes
/// up over 6 to 10; a tint over 14 to 16; and grain that comes up over 26 to 28.
struct Shot {
  Package s;
  std::uint32_t plate, square, title;
};
Shot shot(bool finish = true, bool grain = true, bool camera = true) {
  Shot x;
  Package& s = x.s;
  Spans span{s, {}};
  x.plate = s.path(0, unit_square());
  styled(s, x.plate);
  const auto view = s.group();
  if (camera) s.pkg->composition->view_group = view;
  x.square = s.path(view, unit_square());
  styled(s, x.square);
  s.tween(x.square, P::Translation, span(0, 4), constant({0, 0, 0}), constant({1, 0, 0}));
  const auto titles = s.group();  // fades as one
  s.base(titles, P::LayerOpacity, constant({0}));
  s.tween(titles, P::LayerOpacity, span(8, 4), constant({0}), constant({1}));
  x.title = s.path(titles, unit_square());
  styled(s, x.title);
  s.tween(x.title, P::Translation, span(20, 4), constant({0, 0, 0}), constant({0, 1, 0}));
  if (finish) {
    const auto f = s.picture_finish({x.plate, titles});
    s.tween(f, P::Bloom, span(6, 4), constant({0}), constant({0.5}));
    s.tween(f, P::TintDarks, span(14, 2), constant({0, 0, 0}), constant({-0.125, 0, 0.25}));
    if (grain) s.tween(f, P::FilmGrain, span(26, 2), constant({0}), constant({0.01}));
  }
  span.finish(32);
  return x;
}

std::unique_ptr<Built> built(bool finish, bool grain = true, bool camera = true) {
  Shot x = shot(finish, grain, camera);
  return build(x.s);
}

std::shared_ptr<const OpenedScene> open(const Built& b) {
  ir::Diagnostics d;
  auto o = OpenedScene::open(b.file, d);
  EXPECT_TRUE(o) << messages(d);
  return o;
}
std::shared_ptr<const FrameDescription> described(Worker& w, std::int64_t frame, const eval::Shutter& shutter = {}) {
  ir::Diagnostics d;
  auto out = w.describe(frame, shutter, d);
  EXPECT_TRUE(out) << "frame " << frame << ": " << messages(d);
  if (out) EXPECT_EQ(messages(validate_description(*out, shutter.steps)), "") << "frame " << frame;
  return out;
}

TEST(SceneFinish, WhatIsFixedToTheFrameLiesOverItAndTheRestUnderIt) {
  for (const bool camera : {true, false}) {
    const auto b = built(true, true, camera), plain = built(false, true, camera);
    ASSERT_TRUE(b && plain);
    expect_same(camera ? "finish" : "finish without a camera", *b);
    const auto o = open(*b), p = open(*plain);
    ASSERT_TRUE(o && p);
    Worker w(o), without(p);
    for (const eval::Shutter& shutter : {eval::Shutter{}, kEight})
      for (std::int64_t f = 0; f < 32; ++f) {
        const auto d = described(w, f, shutter), bare = described(without, f, shutter);
        ASSERT_TRUE(d && bare);
        EXPECT_FALSE(d->above_white);
        if (f <= 6) {  // as in a scene without one, to the name
          EXPECT_FALSE(d->finish) << f;
          EXPECT_EQ(d->digest, bare->digest) << f;
          continue;
        }
        ASSERT_TRUE(d->finish) << f;
        EXPECT_EQ(d->finish->bloom, 0.5f * std::clamp(float(f - 6) / 4, 0.0f, 1.0f)) << f;
        EXPECT_EQ(d->finish->tint_darks[2], 0.25f * std::clamp(float(f - 14) / 2, 0.0f, 1.0f)) << f;
        EXPECT_EQ(d->overlay.size(), 1u) << f << ": under the finish nothing moves";
        ASSERT_EQ(d->overlay[0]->draws.size(), 4u) << f;  // a fill and a stroke each
        ASSERT_TRUE(d->finish->fixed) << f;
        ASSERT_EQ(d->finish->fixed->draws.size(), 2u) << f;
        EXPECT_EQ(d->finish->fixed->draws[1]->entity, bare->overlay[0]->draws.back()->entity);
        EXPECT_EQ(d->finish->fixed->groups.size(), f < 12 ? 1u : 0u) << f << ": the title's own fade goes with it";
      }
  }
}

// Under a finish a lamp is brighter than white paper: every step of such a scene says from its first frame on that its light may
// pass white, so that no frame begins to. What is fixed over the finish ends at white, and so does a scene whose
// drawings have no such light.
TEST(SceneFinish, ADrawingMayShineUnderItAndNothingOverItDoes) {
  for (const bool shines : {true, false}) {
    Shot x = shot();
    Spans span{x.s, {x.s.t().root}};
    if (shines) x.s.tween(x.square, P::Brightness, span(12, 4), constant({1}), constant({9})), x.s.base(x.title, P::Brightness, constant({3})),
                  x.s.base(x.s.pkg->composition->nodes[x.title]->parent, P::LayerOpacity, constant({0.5}));  // it is there from the start
    else x.s.base(x.square, P::Brightness, constant({0.5}));
    span.finish(32);
    const auto b = build(x.s);
    ASSERT_TRUE(b);
    expect_same(shines ? "a lamp" : "no lamp", *b);
    ir::Hash rests{};
    const auto o = open(*b);
    ASSERT_TRUE(o);
    Worker w(o);
    for (const eval::Shutter& shutter : {eval::Shutter{}, kEight})
      for (std::int64_t f = 0; f < 32; ++f) {
        const auto d = described(w, f, shutter);
        ASSERT_TRUE(d);
        EXPECT_EQ(d->above_white, shines) << f;
        EXPECT_EQ(d->overlay_above, shines) << f;
        for (const auto& step : d->overlay) EXPECT_EQ(step->above, shines) << f;
        // Over light above white a caption mixes otherwise over the bend than under it, so it is over it before the finish comes in.
        if (f <= 6) {
          EXPECT_EQ(bool(d->finish), shines) << f;
          if (shines && f == 0 && d->finish) rests = d->finish->hash;
          if (shines && d->finish) EXPECT_EQ(d->finish->hash, rests) << f << ": it rests, whatever the time";
        }
        if (shines && f < 8) ASSERT_TRUE(d->finish && d->finish->fixed) << f;
        if (!shines || f < 17) continue;
        EXPECT_EQ(d->overlay[0]->draws[2]->brightness, 9.0f) << f;  // after the plate, which other drawings lie over
        ASSERT_TRUE(d->finish && d->finish->fixed) << f;
        EXPECT_FALSE(d->finish->fixed->above) << f;
        for (const Draw2* draw : d->finish->fixed->draws) EXPECT_EQ(draw->brightness, 1.0f) << f;
      }
  }
}

// Beside 3D a drawing glows from white on, whatever level lit things glow from. A scene's flat frames say so for theirs, or the
// haze of a white page over its black words would go as the first solid comes in.
TEST(SceneFinish, AFlatFrameOfASceneWith3DGlowsFromWhiteOn) {
  for (const bool solid : {true, false}) {
    Package s;
    Spans span{s, {}};
    styled(s, s.path(0, unit_square()));
    if (solid) {
      s.camera(0);
      const auto late = s.mesh(0);
      s.base(late, P::Visible, constant({0}));
      s.tween(late, P::Visible, span(8, 0), constant({0}), constant({1}));
    }
    const auto f = s.picture_finish({});
    s.base(f, P::Bloom, constant({0.5})), s.base(f, P::BloomFrom, constant({0.5}));
    span.finish(16);
    const auto b = build(s);
    ASSERT_TRUE(b);
    expect_same(solid ? "a solid that comes in" : "drawings", *b);
    const auto o = open(*b);
    ASSERT_TRUE(o);
    Worker w(o);
    for (const std::int64_t f : {0, 12}) {
      const auto d = described(w, f, {});
      ASSERT_TRUE(d && d->finish);
      EXPECT_EQ(d->finish->bloom_from, solid && f == 0 ? 1.0f : 0.5f) << f;
    }
  }
}

TEST(SceneFinish, FramesUnderItAreOneWhereItRestsAndNoneOfThemWithGrain) {
  for (const bool grain : {false, true}) {
    const auto b = built(true, grain);
    ASSERT_TRUE(b);
    const auto o = open(*b);
    ASSERT_TRUE(o);
    for (const eval::Shutter& shutter : {eval::Shutter{}, kEight}) {
      Worker w(o);
      std::vector<std::int64_t> starts;
      for (const OpenedScene::Run& r : o->runs(0, 32, shutter)) starts.push_back(r.first);
      for (std::int64_t f = 1; f < 32; ++f) {
        const bool holds = o->holds_between(f - 1, f, shutter);
        EXPECT_EQ(std::ranges::count(starts, f), holds ? 0 : 1) << f;
        if (holds) EXPECT_EQ(described(w, f - 1, shutter)->digest, described(w, f, shutter)->digest) << f;
      }
      EXPECT_EQ(o->holds_between(17, 18, shutter), !grain);
      EXPECT_FALSE(o->holds_between(7, 8, shutter));
      if (grain) EXPECT_NE(described(w, 30, shutter)->digest, described(w, 31, shutter)->digest);
    }
  }
}

TEST(SceneFinish, ANumberThatIsNoneAtAFrameIsRefusedThere) {
  Shot x = shot(false);
  const auto f = x.s.picture_finish();
  x.s.base(f, P::Contrast, expr({(1.0 / (x.s.b.time() - x.s.b.constant(0.0))).id}));
  const auto b = build(x.s);
  ASSERT_TRUE(b);
  const auto o = open(*b);
  ASSERT_TRUE(o);
  Worker w(o);
  ir::Diagnostics d;
  EXPECT_FALSE(w.describe(0, {}, d));
  EXPECT_NE(messages(d).find("contrast"), std::string::npos) << messages(d);
  EXPECT_TRUE(described(w, 3));
}

}  // namespace
}  // namespace palladion::scene::test
