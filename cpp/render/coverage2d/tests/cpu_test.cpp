#include "palladion/render/coverage2d/cpu.h"
#include "palladion/render/coverage2d/soft.h"

#include <flatbuffers/flatbuffers.h>
#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <future>
#include <random>

#include "../src/cpu_lanes.h"
#include "boundary_cases.h"
#include "paint_scenes.h"
#include "streams_check.h"
#include "stroke_lists.h"
#include "palladion/render/coverage2d/oracle.h"

namespace palladion::render::coverage2d {
namespace {
using namespace scene;

Draw2 shape(uint32_t id = 3) {
  Draw2 d;
  d.geometry = GeometryRef::generated(make_path32({0, 1, 2, 3, 4}, {
      {-18, -4}, {10, -7}, {22, 13}, {0, 5}, {-1, 3}, {-14, 14}, {-6, 0}}));
  d.transform = {1, 0, 0, 1, 0, 0};
  d.color = {.2f, .7f, .125f, .875f};
  d.entity = id;
  d.opacity = .625f;
  return d;
}

// Independent description -> display list -> scalar model, but for the
// strokes' outlines and the last maps, which both sides take from N5's one
// definition.
void compare(const CpuStep& step, const FrameDescription& f, size_t i,
             std::span<const uint8_t> resource = {}, float tolerance = kCurveTolerance) {
  auto v = step.view();
  t0::OverlayLists lists;
  const CpuResources resources = [&](const ir::Hash&) { return resource; };
  testing::tier0_lists(f, v.width, v.height, resources, tolerance, lists);
  std::vector<std::vector<LastMap>> maps;
  testing::n5_lists(f, v.width, v.height, resources, tolerance, lists, maps);
  t0::ThreadPool pool(1);
  Output expected;
  Model(pool).render(lists.steps.at(i), expected, {}, tolerance, maps.at(i));
  ASSERT_EQ(v.index.size(), expected.index.size());
  for (size_t t = 0; t < v.index.size(); ++t) {
    SCOPED_TRACE(t);
    EXPECT_EQ(v.index[t].key, expected.index[t].key);
    EXPECT_EQ(canonical(v.tile(t)), canonical(expected.view().tile(t)));
  }
  auto result = step.finish();
  EXPECT_EQ(result.pixels, expected.pixels);
  EXPECT_EQ(result.entity, expected.entity);
}

TEST(CoverageCpu, ViewStrokeEvenOddDeepAndEmptyReuseOneWorker) {
  auto a = shape(), b = shape(0);
  b.place = Place::InView;
  b.transform = {};
  b.placement = {.87, .45, -.39, 1., .666666666666, .2};
  b.stroke = Stroke{0, schema::LineJoin::Round, schema::LineCap::Square, 2};
  b.width_in_view = .4;
  auto c = shape(7);
  c.place = Place::Own;
  c.scene_map = c.transform;
  c.fill_rule = schema::FillRule::EvenOdd;
  c.transform[4] += .375f;
  auto hidden = b;
  hidden.width_in_view = 0;
  auto solid = shape(55);
  solid.geometry = GeometryRef::generated(make_path32({0,1,1,1,4}, {{-55,-55}, {-55,55}, {55,55}, {55,-55}}));
  solid.opacity = solid.color[3] = 1;
  scene::DescriptionBuilder db;
  View view;
  view.frame_size = {23, 11};
  db.view(view);
  db.overlay_step({a, solid, hidden, c, b}, OverlayHeader{{1.37, 0, .2, .88, .125, 0}, 1.75});
  db.overlay_step(std::vector<Draw2>(515, a));
  db.overlay_step({});
  auto f = db.finish();
  for (int workers : {1, 4}) {
    CpuExecutor exec(workers);
    CpuFrame frame(f, 47, 23, {}, .03125f);
    for (size_t i = 0; i < 3; ++i) {
      EXPECT_THROW(frame.prepared(i), std::logic_error);
      auto& step = frame.sizes(i, exec);
      ASSERT_EQ(step.view().width, 47);
      ASSERT_EQ(step.view().height, 23);
      compare(step, *f, i, {}, .03125f);
      EXPECT_EQ(&step, &frame.sizes(i, exec));
      EXPECT_EQ(&step, &frame.prepared(i));
      if (i == 1) {
        ASSERT_FALSE(step.view().tile(0).empty());
        EXPECT_EQ(step.view().tile(0)[0], 515u);
      }
    }
  }
}

// The scalar model, given the same paints by draw, on lists that carry no colour of their own.
TEST(CoverageCpu, GradientsAndBlendsAreTheModels) {
  size_t gradients = 0, inside = 0, based = 0, pictures = 0, fields = 0, forms = 0, bent = 0, lapped = 0, creased = 0, squeezed = 0;
  SoftStore soft;
  for (const auto& scene : testing::PaintScenes::all()) {
    SCOPED_TRACE(scene.name);
    const auto& from = *scene.frame->overlay.at(0);
    if (!from.groups.empty()) continue;  // its draws are numbered with what the groups are made of: groups_fixture.h judges those
    std::vector<Draw2> bare;
    std::vector<Paint> draws;
    Placed placed;
    const std::vector<PlacedPicture>& seen = placed.pictures;
    const float px = float(scene.width) / scene.frame->view->frame_size[0];
    for (const auto* d : from.draws) {
      const auto map = to_pixels(*d, from.header, px, scene.width, scene.height);
      draws.push_back(paint_draw(*d, map, scene.width, scene.height, testing::scene_images, soft, placed, from.over_scene));
      soft.look(draws.back(), placed.pictures);
      forms += draws.back().kind() == PAINT_FORM, fields += draws.back().kind() == PAINT_FIELD, bent += draws.back().net != 0;
      if (draws.back().kind() == PAINT_PICTURE && !d->rest) {
        const auto& at = seen[draws.back().gradient].reach;
        const auto box = picture_box(*d, map, testing::scene_images);
        ASSERT_TRUE(box);
        for (size_t k = 0; k < 2; ++k)
          EXPECT_TRUE(at[k] >= at[k + 2] || ((*box)[k] <= at[k] && at[k + 2] <= (*box)[k + 2])) << at[k] << " " << at[k + 2] << " " << (*box)[k] << " " << (*box)[k + 2];
      }
      auto& b = bare.emplace_back(*d);
      if (d->geometry.kind == GeometryRef::Kind::Whole || d->edge) {
        scene::Path32 path;
        if (draws.back().whole()) path = whole_path(draws.back().reach(placed));
        for (auto& p : path.points) p = {p[0] - .5f * float(scene.width), .5f * float(scene.height) - p[1]};
        b.geometry = GeometryRef::generated(make_path32({path.verbs.begin(), path.verbs.end()}, {path.points.begin(), path.points.end()})), b.transform = {1, 0, 0, 1, 0, 0};
        if (d->edge) b.fill_rule = schema::FillRule::NonZero;
      }
      b.picture = nullptr, b.gradient = nullptr, b.field = nullptr, b.form = nullptr, b.edge = nullptr, b.rest = nullptr, b.paint = PaintKind::Solid, b.blend = schema::BlendMode::Normal, b.color = {0, 0, 0, d->color[3]};
    }
    DescriptionBuilder db;
    db.view(*scene.frame->view);
    db.overlay_step(std::move(bare));
    const auto plain = db.finish();
    t0::OverlayLists lists;
    testing::tier0_lists(*plain, scene.width, scene.height, {}, kCurveTolerance, lists);
    std::vector<std::vector<LastMap>> maps;
    testing::n5_lists(*plain, scene.width, scene.height, {}, kCurveTolerance, lists, maps);
    t0::ThreadPool pool(1);
    Output expected;
    const Paints paints(draws, placed.gradients, from.base ? std::optional(base_colour(*from.base)) : std::nullopt, nullptr, seen, placed.nets.placed, placed.forms, placed.edges);
    Model(pool).render(lists.steps.at(0), expected, {}, kCurveTolerance, maps.at(0), &paints);

    CpuExecutor worker(2);
    CpuFrame frame(scene.frame, scene.width, scene.height, testing::scene_images);
    const auto& step = frame.sizes(0, worker);
    for (size_t t = 0; t < step.view().index.size(); ++t) {
      ASSERT_EQ(step.view().index[t].key, expected.index[t].key) << t;
      ASSERT_EQ(canonical(step.view().tile(t)), canonical(expected.view().tile(t))) << t;
      inside += step.view().index[t].length && !step.counts()[t].edged && !one_value(step, t);
    }
    const auto result = step.finish();
    ASSERT_EQ(result.pixels, expected.pixels);
    ASSERT_EQ(result.entity, expected.entity);
    ASSERT_NO_THROW(creased += testing::check_streams(step).creased);
    for (const auto& n : placed.nets.placed)
      for (uint32_t c = 0; c < n.words[NET_COLUMNS] * n.words[NET_ROWS]; ++c) {
        const uint32_t count = n.words[NET_HEADER + 2 * c + 1];
        lapped += (count & NET_LAPS) != 0, squeezed += (count & NET_SQUEEZES) != 0;
      }
    gradients += step.paints().gradients.size(), based += from.base.has_value(), pictures += seen.size();
  }
  EXPECT_GT(pictures, 60u);
  EXPECT_GT(fields, 60u);
  EXPECT_GT(forms, 60u);
  EXPECT_GT(bent, 60u);
  EXPECT_GT(lapped, 1000u);  // cells of nets: what is drawn on the GPU against this has pixels of several places
  EXPECT_GT(squeezed, 1000u);
  EXPECT_GT(creased, 1000u);  // tiles
  EXPECT_GT(gradients, 100u);
  EXPECT_GT(inside, 100u);
  EXPECT_GT(based, 5u);
}

TEST(CoverageCpu, AChangeOfPaintAloneDrawsNoCoverage) {
  testing::PaintScenes make(41);
  const auto scene = make.scene("", 160, 90, 12, true);
  const auto& from = *scene.frame->overlay.at(0);
  std::vector<Draw2> first, second, third;
  for (const auto* d : from.draws) {
    auto& a = first.emplace_back(*d);
    a.opacity = std::min(a.opacity, .9f);  // nothing hides what is below it, in any of the three
    if (!linear_blend(uint32_t(a.blend))) a.blend = schema::BlendMode::Screen;  // whose pixels would want samples
    auto& b = second.emplace_back(a);
    b.gradient = make.gradient(false, 40), b.paint = PaintKind::Linear, b.color = {0, 0, 0, 1};
    auto& c = third.emplace_back(a);
    c.gradient = nullptr, c.paint = PaintKind::Solid, c.color = {.3f, .6f, .1f, 1}, c.blend = schema::BlendMode::Multiply;
  }
  auto reuse = std::make_shared<CpuReuse>(CpuReuse::Mode::Copy);
  CpuExecutor worker;
  size_t frames = 0;
  for (auto* draws : {&first, &first, &second, &third}) {
    DescriptionBuilder db;
    db.view(*scene.frame->view);
    db.overlay_step(*draws, std::nullopt, scene.frame->view->background);
    const auto f = db.finish();
    CpuFrame kept(f, scene.width, scene.height, {}, kCurveTolerance, Keys::Write, reuse), fresh(f, scene.width, scene.height);
    const auto &a = kept.sizes(0, worker), &b = fresh.sizes(0, worker);
    size_t busy = 0;
    for (const auto& ix : b.view().index) busy += ix.length != 0;
    if (frames++) { EXPECT_EQ(a.reused(), busy); }
    if (frames > 2) { EXPECT_EQ(a.reused_draws(), draws->size()); }
    EXPECT_EQ(a.finish().pixels, b.finish().pixels);
  }
}

TEST(CoverageCpu, DenseMaskRowsWideSideTestsAndTinyLoop) {
  auto a = shape();
  std::vector<uint8_t> verbs{0};
  std::vector<Vec2> points{{-9, 0}};
  for (int i = 0; i < 137; ++i) {
    verbs.push_back(1);
    points.push_back({float(i) / 512, (i & 1) ? -7.f : 7.f});
  }
  a.geometry = GeometryRef::generated(make_path32(verbs, points));
  a.fill_rule = schema::FillRule::EvenOdd;
  auto b = shape(14);
  b.geometry = GeometryRef::generated(make_path32({0,1,1,4}, {{-1000,-725},{1000,725},{0,2}}));
  auto ring = shape(8);
  ring.geometry = GeometryRef::generated(make_path32({0,1,1,1,4},
      {{-8.8f,7.999f},{-8.2f,7.999f},{-8.2f,7.995f},{-8.8f,7.995f}}));
  DescriptionBuilder db;
  View view;
  view.frame_size = {18, 16};
  db.view(view);
  db.overlay_step({a, b, ring});
  auto f = db.finish();
  CpuExecutor ex(3);
  CpuFrame frame(f, 18, 16);
  compare(frame.sizes(0, ex), *f, 0);
}

TEST(CoverageCpu, RejectInvalidPremultiplicationAndMalformedInlinePaths) {
  CpuExecutor worker(2);
  auto reject = [&](Draw2 d) {
    DescriptionBuilder db;
    View view;
    view.frame_size = {32, 32};
    db.view(view);
    db.overlay_step({d, shape()});
    CpuFrame frame(db.finish(), 32, 32);
    EXPECT_THROW(frame.sizes(0, worker), std::invalid_argument);
    EXPECT_THROW(frame.prepared(0), std::logic_error);
  };
  auto d = shape();
  d.color[0] = -.5f;
  reject(d);
  d = shape();
  d.opacity = 1.001f;
  reject(d);
  d = shape();
  d.geometry = GeometryRef::generated(make_path32({1,1}, {{1,0}, {3,4}}));
  reject(d);
  d.geometry = GeometryRef::generated(make_path32({0,1}, {{1,0}, {INFINITY,4}}));
  reject(d);
  d.geometry = GeometryRef::generated(make_path32({0,1}, {{500,500}}));
  reject(d);
}

// Most of an animated scene can be objects not yet shown. Their paths are
// not read, looked up or checked; their paint slots stay.
TEST(CoverageCpu, ClearDrawsKeepTheirSlotsWithoutReadingPaths) {
  auto clear = shape(), missing = shape();
  clear.opacity = 0;
  clear.geometry = GeometryRef::generated(make_path32({1}, {{INFINITY, 0}}));
  missing.color[3] = 0;
  missing.geometry = GeometryRef::resource(ir::Hash{});
  DescriptionBuilder db, only;
  View view;
  view.frame_size = {32, 32};
  db.view(view);
  only.view(view);
  db.overlay_step({clear, shape(4), missing, shape(5)});
  only.overlay_step({shape(4), shape(5)});
  auto f = only.finish();
  CpuFrame with(db.finish(), 32, 32), without(f, 32, 32);
  CpuExecutor worker(2);
  const auto& step = with.sizes(0, worker);
  ASSERT_EQ(step.paints().size(), 4u);
  EXPECT_EQ(step.paints()[0].color[3], 0);
  EXPECT_EQ(step.paints()[1].entity, 4u);
  EXPECT_EQ(step.paints()[3].entity, 5u);
  const auto& plain = without.sizes(0, worker);
  compare(plain, *f, 0);
  EXPECT_EQ(step.finish().pixels, plain.finish().pixels);
  EXPECT_EQ(step.finish().entity, plain.finish().entity);
  for (size_t t = 0; t < step.view().index.size(); ++t) EXPECT_EQ(step.view().index[t].key, plain.view().index[t].key);
}

// Without keys the picture is the same and the step says so: two such
// frames' equal, empty keys must never pass for a match.
TEST(CoverageCpu, KeysAreOnlyWrittenOnRequest) {
  auto a = shape(), b = shape(6);
  b.transform[4] = 9;
  DescriptionBuilder db;
  View view;
  view.frame_size = {40, 40};
  db.view(view);
  db.overlay_step({a, b});
  auto f = db.finish();
  CpuExecutor worker(2);
  CpuFrame keyed(f, 80, 80), plain(f, 80, 80, {}, kCurveTolerance, Keys::Skip);
  CpuProfile profile;
  const auto& k = keyed.sizes(0, worker);
  const auto& p = plain.sizes(0, worker, &profile);
  EXPECT_TRUE(k.keyed());
  EXPECT_FALSE(p.keyed());
  EXPECT_EQ(profile.key_replay_ns, 0u);
  compare(k, *f, 0);
  ASSERT_EQ(k.view().index.size(), p.view().index.size());
  for (size_t t = 0; t < p.view().index.size(); ++t) {
    EXPECT_EQ(p.view().index[t].key, Key{});
    EXPECT_NE(k.view().index[t].key, Key{});
    EXPECT_TRUE(std::ranges::equal(p.view().tile(t), k.view().tile(t))) << t;
  }
  EXPECT_EQ(p.finish().pixels, k.finish().pixels);
  EXPECT_EQ(p.finish().entity, k.finish().entity);
  // Another picture with the same entries and flags in some tile.
  b.transform[4] += .25f;
  DescriptionBuilder moved;
  moved.view(view);
  moved.overlay_step({a, b});
  CpuFrame other(moved.finish(), 80, 80, {}, kCurveTolerance, Keys::Skip);
  const auto& o = other.sizes(0, worker);
  size_t proven = 0;
  for (size_t t = 0; t < p.view().index.size(); ++t) {
    EXPECT_FALSE(rebase(o.view(), p.view(), t)) << t;
    EXPECT_FALSE(rebase(p.view(), p.view(), t)) << t;
    proven += rebase(k.view(), k.view(), t).has_value();
  }
  EXPECT_GT(proven, 0u);
}

// Same tile count in another shape, then back: positions, not counts,
// name the empty tiles, and no list of an earlier frame survives.
TEST(CoverageCpu, OneWorkerAcrossFrameSizes) {
  auto d = shape();
  d.transform[4] = -20;
  CpuExecutor worker(2);
  for (auto [w, h] : {std::pair{128, 32}, {32, 128}, {64, 64}, {128, 32}, {300, 200}, {32, 128}}) {
    SCOPED_TRACE(w);
    DescriptionBuilder db;
    View view;
    view.frame_size = {float(w), float(h)};
    db.view(view);
    db.overlay_step({d});
    auto f = db.finish();
    CpuFrame frame(f, w, h);
    compare(frame.sizes(0, worker), *f, 0);
  }
}

// A run of frames through one store: a moving object, a zooming and turning
// camera, and a step without a camera. Kept outlines change nothing.
TEST(CoverageCpu, KeptOutlinesChangeNothing) {
  auto stroke = shape();
  stroke.stroke = Stroke{1.5f, schema::LineJoin::Round, schema::LineCap::Butt, 4};
  auto seen = stroke;
  seen.place = Place::InView;
  seen.transform = {};
  seen.placement = {.6, .1, -.1, .6, 0, 0};
  seen.width_in_view = .8;
  auto store = std::make_shared<OutlineStore>();
  CpuExecutor keeps(3, store), other(1, store), fresh(3);
  View view;
  view.frame_size = {60, 40};
  size_t built = 0;
  for (int i = 0; i < 6; ++i) {
    SCOPED_TRACE(i);
    stroke.transform[4] = float(i) * 1.37f;
    seen.placement[5] = -i * .77;
    const double k = 1.05 + .05 * i, a = .1 * i;
    DescriptionBuilder db;
    db.view(view);
    db.overlay_step({stroke, shape(5), seen}, OverlayHeader{{k * std::cos(a), k * std::sin(a), -k * std::sin(a), k * std::cos(a), .3 * i, 0}, k});
    auto f = db.finish();
    CpuFrame with(f, 120, 80), without(f, 120, 80);
    CpuProfile p, q;
    const auto& w = with.sizes(0, i % 2 ? other : keeps, &p);
    const auto& o = without.sizes(0, fresh, &q);
    compare(w, *f, 0);
    EXPECT_TRUE(std::ranges::equal(w.view().words, o.view().words));
    EXPECT_TRUE(std::ranges::equal(w.view().index, o.view().index));
    EXPECT_EQ(p.strokes, 2u);
    EXPECT_EQ(q.outlines_built, 2u);
    built += p.outlines_built;
  }
  EXPECT_EQ(built, 2u);
  EXPECT_EQ(store->built(), 2u);
}

// One frame of 128x96 pixels holding these draws.
std::shared_ptr<const FrameDescription> picture(std::vector<Draw2> draws) {
  DescriptionBuilder db;
  View view;
  view.frame_size = {128, 96};
  db.view(view);
  db.overlay_step(std::move(draws));
  return db.finish();
}

Draw2 at(uint32_t id, float x, float y) {
  auto d = shape(id);
  d.transform[4] = x, d.transform[5] = y;
  return d;
}

Draw2 cover(uint32_t id, float opacity) {  // four tiles and more, whole
  auto d = at(id, 30, -20);
  d.geometry = GeometryRef::generated(make_path32({0,1,1,1,4}, {{-30,-20}, {-30,20}, {30,20}, {30,-20}}));
  d.color[3] = 1;
  d.opacity = opacity;
  return d;
}

void expect_same(const CpuStep& a, const CpuStep& b) {
  EXPECT_TRUE(std::ranges::equal(a.view().index, b.view().index));
  EXPECT_TRUE(std::ranges::equal(a.view().words, b.view().words));
  const auto x = a.finish(), y = b.finish();
  EXPECT_EQ(x.pixels, y.pixels);
  EXPECT_EQ(x.entity, y.entity);
}

size_t busy(const CpuStep& s) {
  return size_t(std::ranges::count_if(s.view().index, [](auto& ix) { return ix.length != 0; }));
}

struct Altered {
  const char* name;
  std::vector<Draw2> before, after;
  bool all;  // every tile can be copied
};

// The frames of an edit. `a` and `b` overlap; `c` stands apart, so its tiles
// hold still but for their draw indices.
std::vector<Altered> altered() {
  auto a = at(1, -30, 10), b = at(2, -22, 14);
  const auto c = at(3, 40, 20);
  // Its inner loop turns the same way: a hole by the even-odd rule only.
  a.geometry = GeometryRef::generated(make_path32({0,1,1,1,4, 0,1,1,1,4},
      {{-18,-7}, {15,-9}, {19,12}, {-16,11}, {-8,-3}, {7,-2}, {8,5}, {-9,4}}));
  b.color = {.9f, .3f, .1f, .8f};
  auto recoloured = a, faded = a, moved = a, odd = a;
  recoloured.color = {.1f, .1f, .9f, 1};
  recoloured.opacity = .5f;
  faded.opacity = 0;
  moved.transform[4] += 1.f / 256;
  odd.fill_rule = schema::FillRule::EvenOdd;
  // Of the same size as `a`, in the same tiles.
  auto turned = a;
  turned.transform = {-1, 0, 0, 1, a.transform[4] + 4, a.transform[5]};
  const auto sheet = cover(9, .5f), wall = cover(9, 1);
  return {
      {"recoloured", {a, b, c}, {recoloured, b, c}, true},
      {"inserted", {b, c}, {a, b, c}, false},
      {"removed", {a, b, c}, {b, c}, false},
      {"reordered", {a, b, c}, {b, a, c}, false},
      {"faded to zero", {a, b, c}, {faded, b, c}, false},
      {"back from zero", {faded, b, c}, {a, b, c}, false},
      {"moved by 1/256 unit", {a, b, c}, {moved, b, c}, false},
      {"another rule", {a, b, c}, {odd, b, c}, false},
      {"mirrored", {a, b, c}, {turned, b, c}, false},
      {"newly opaque", {c, a, at(4, 30, -20), sheet, at(5, 34, -16)}, {c, a, at(4, 30, -20), wall, at(5, 34, -16)}, false},
      {"no longer opaque", {c, a, at(4, 30, -20), wall, at(5, 34, -16)}, {c, a, at(4, 30, -20), sheet, at(5, 34, -16)}, false},
  };
}

TEST(CoverageCpu, ReuseCopiesOnlyWhatStayedAndChangesNothing) {
  for (int threads : {1, 4})
    for (const auto& edit : altered()) {
      SCOPED_TRACE(edit.name);
      CpuExecutor worker(threads);
      const auto was = picture(edit.before), is = picture(edit.after);
      auto on = std::make_shared<CpuReuse>(), checked = std::make_shared<CpuReuse>(CpuReuse::Mode::Check);
      for (const auto& reuse : {on, checked}) {
        CpuFrame first(was, 128, 96, {}, kCurveTolerance, Keys::Write, reuse), again(was, 128, 96, {}, kCurveTolerance, Keys::Write, reuse);
        CpuFrame next(is, 128, 96, {}, kCurveTolerance, Keys::Write, reuse), fresh(is, 128, 96);
        EXPECT_EQ(first.sizes(0, worker).reused(), 0u);
        EXPECT_EQ(again.sizes(0, worker).reused(), busy(first.prepared(0)));
        EXPECT_EQ(again.prepared(0).reused_draws(), 0u);  // seen twice now, so kept from here on
        const auto& step = next.sizes(0, worker);
        expect_same(step, fresh.sizes(0, worker));
        compare(step, *is, 0);
        EXPECT_GT(step.reused(), 0u);
        if (edit.all) EXPECT_EQ(step.reused(), busy(step));
        else EXPECT_LT(step.reused(), busy(step));
        const auto same = std::ranges::count_if(edit.after, [&](const Draw2& d) {
          return d.opacity > 0 && std::ranges::any_of(edit.before, [&](const Draw2& o) {
            return o.opacity > 0 && o.geometry.hash == d.geometry.hash && o.transform == d.transform && o.fill_rule == d.fill_rule;
          });
        });
        EXPECT_EQ(step.reused_draws(), size_t(same));
        const auto n = step.bytes();
        EXPECT_GT(reuse->bytes(), sizeof(CpuStep) + n.index + n.words + n.paint);
      }
    }
}

// A draw's segments are taken over only while all they depend on is the
// same: each field of the draw in turn, then the camera.
TEST(CoverageCpu, ReuseKeepsADrawUntilAFieldOfItsShapeChanges) {
  auto seen = shape(4);
  seen.place = Place::InView;
  seen.transform = {};
  seen.placement = {1.2, .1, -.1, 1.2, -20, 6};
  seen.stroke = Stroke{0, schema::LineJoin::Miter, schema::LineCap::Butt, 4};
  seen.width_in_view = 1.25;
  auto own = at(5, 30, 12);
  own.place = Place::Own;
  own.stroke = Stroke{1.5f, schema::LineJoin::Miter, schema::LineCap::Butt, 4};
  own.scene_map = Affine2{1e-4f, 0, 0, 1e-4f, 0, 0};
  // A last point near the first: closed in one map's units, open in another's.
  own.geometry = GeometryRef::generated(make_path32(
      {0, 1, 1, 1, 0, 1}, {{-8, -4}, {10, -7}, {12, 9}, {-8, -3.9995f}, {15, -9}, {18, 5}}));
  const auto plain = at(6, -30, -30);
  using Change = std::function<void(Draw2&, Draw2&, OverlayHeader&)>;
  const std::vector<std::pair<const char*, Change>> shapes = {
      {"path", [](Draw2& a, Draw2&, OverlayHeader&) { a.geometry = GeometryRef::generated(make_path32({0, 1, 1}, {{0, 0}, {9, 2}, {3, 9}})); }},
      {"placement", [](Draw2& a, Draw2&, OverlayHeader&) { a.placement[5] += .01; }},
      {"width in view", [](Draw2& a, Draw2&, OverlayHeader&) { a.width_in_view = 1.5; }},
      {"place", [](Draw2& a, Draw2&, OverlayHeader&) { a.place = Place::Direct, a.transform = {1, 0, 0, 1, -20, 6}, a.placement = {}, a.stroke->width = 1; }},
      {"join", [](Draw2& a, Draw2&, OverlayHeader&) { a.stroke->join = schema::LineJoin::Round; }},
      {"fill for stroke", [](Draw2& a, Draw2&, OverlayHeader&) { a.stroke.reset(), a.width_in_view = 0; }},
      {"transform", [](Draw2&, Draw2& b, OverlayHeader&) { b.transform[0] = 1.01f; }},
      {"scene map", [](Draw2&, Draw2& b, OverlayHeader&) { b.scene_map = Affine2{100, 0, 0, 100, 0, 0}; }},
      {"cap", [](Draw2&, Draw2& b, OverlayHeader&) { b.stroke->cap = schema::LineCap::Square; }},
      {"width", [](Draw2&, Draw2& b, OverlayHeader&) { b.stroke->width = 1.75f; }},
      {"miter limit", [](Draw2&, Draw2& b, OverlayHeader&) { b.stroke->miter_limit = 1; }},
      {"camera", [](Draw2&, Draw2&, OverlayHeader& h) { h.transform[4] += .5; }},
      {"stroke scale", [](Draw2&, Draw2&, OverlayHeader& h) { h.stroke_scale = 1.5; }},
  };
  const std::vector<std::pair<const char*, Change>> paints = {
      {"nothing", [](Draw2&, Draw2&, OverlayHeader&) {}},
      {"colour", [](Draw2& a, Draw2&, OverlayHeader&) { a.color[1] = .1f; }},
      {"opacity", [](Draw2& a, Draw2&, OverlayHeader&) { a.opacity = .3f; }},
      {"entity", [](Draw2& a, Draw2&, OverlayHeader&) { a.entity = 99; }},
  };
  CpuExecutor worker(2, std::make_shared<OutlineStore>());
  View view;
  view.frame_size = {128, 96};
  auto picture = [&](const Change* change) {
    auto a = seen, b = own;
    OverlayHeader h{{1, 0, 0, 1, 0, 0}, 1};
    if (change) (*change)(a, b, h);
    DescriptionBuilder db;
    db.view(view);
    db.overlay_step({a, b, plain}, h);
    return db.finish();
  };
  for (auto mode : {CpuReuse::Mode::Copy, CpuReuse::Mode::Check})
    for (const auto* list : {&shapes, &paints})
      for (const auto& [what, change] : *list) {
        SCOPED_TRACE(what);
        auto reuse = std::make_shared<CpuReuse>(mode);
        const auto f = picture(&change);
        const auto was = picture(nullptr);
        CpuFrame first(was, 256, 192, {}, kCurveTolerance, Keys::Write, reuse), again(was, 256, 192, {}, kCurveTolerance, Keys::Write, reuse);
        CpuFrame next(f, 256, 192, {}, kCurveTolerance, Keys::Write, reuse), fresh(f, 256, 192);
        first.sizes(0, worker);
        again.sizes(0, worker);
        const auto& step = next.sizes(0, worker);
        expect_same(step, fresh.sizes(0, worker));
        compare(step, *f, 0);
        EXPECT_EQ(step.reused_draws(), list == &shapes ? 2u : 3u);
        if (list == &shapes) EXPECT_FALSE(std::ranges::equal(step.view().words, first.prepared(0).view().words));
      }
}

TEST(CoverageCpu, ReuseForgetsOnRequestAndIgnoresOtherExtentsAndTolerances) {
  CpuExecutor worker(2);
  const auto f = picture({at(1, -30, 10), at(3, 40, 20)});
  auto reuse = std::make_shared<CpuReuse>();
  auto build = [&](int w, int h, float tolerance) {
    CpuFrame frame(f, w, h, {}, tolerance, Keys::Write, reuse), fresh(f, w, h, {}, tolerance);
    const auto& step = frame.sizes(0, worker);
    expect_same(step, fresh.sizes(0, worker));
    return step.reused();
  };
  EXPECT_EQ(build(128, 96, kCurveTolerance), 0u);
  EXPECT_GT(build(128, 96, kCurveTolerance), 0u);
  reuse->clear();
  EXPECT_EQ(reuse->bytes(), 0u);
  EXPECT_EQ(build(128, 96, kCurveTolerance), 0u);
  EXPECT_EQ(build(128, 96, .04f), 0u);
  EXPECT_EQ(build(96, 128, .04f), 0u);  // as many tiles
  EXPECT_EQ(build(256, 192, .04f), 0u);
  EXPECT_GT(build(256, 192, .04f), 0u);
  CpuFrame keyless(f, 256, 192, {}, .04f, Keys::Skip, reuse);
  EXPECT_EQ(keyless.sizes(0, worker).reused(), 0u);
  EXPECT_FALSE(keyless.prepared(0).keyed());
}

// Kept by who started last, not who finished last: a frame that starts
// first and ends after the next one does not replace it.
TEST(CoverageCpu, ReuseLooksInTheNewestFinishedStep) {
  schema::PathDataT path;
  path.verbs = {0,1,1,4};
  path.points = {-4, -3, 3.25, -2.875, 5.75, 2};
  flatbuffers::FlatBufferBuilder buf;
  buf.Finish(schema::PathData::Pack(buf, &path));
  const std::span<const uint8_t> data(buf.GetBufferPointer(), buf.GetSize());
  auto slow = at(1, -30, 10);
  slow.geometry = GeometryRef::resource(ir::blake3(data));
  const auto old = picture({slow}), now = picture({at(3, 40, 20)});
  auto reuse = std::make_shared<CpuReuse>();
  CpuExecutor worker(1), other(1);
  CpuFrame second(now, 128, 96, {}, kCurveTolerance, Keys::Write, reuse);
  CpuFrame first(old, 128, 96, [&](const ir::Hash&) {
    second.sizes(0, other);
    return data;
  }, kCurveTolerance, Keys::Write, reuse);
  first.sizes(0, worker);
  EXPECT_EQ(second.prepared(0).reused(), 0u);  // did not wait for the first
  CpuFrame third(now, 128, 96, {}, kCurveTolerance, Keys::Write, reuse);
  EXPECT_EQ(third.sizes(0, worker).reused(), busy(second.prepared(0)));
}

TEST(CoverageCpu, ReuseServesLaterShutterSteps) {
  DescriptionBuilder db;
  View view;
  view.frame_size = {128, 96};
  db.view(view);
  for (int i = 0; i < 3; ++i) db.overlay_step({at(1, -30 + i * .3f, 10), at(3, 40, 20)});
  const auto f = db.finish();
  CpuExecutor worker(2);
  auto reuse = std::make_shared<CpuReuse>();
  CpuFrame frame(f, 128, 96, {}, kCurveTolerance, Keys::Write, reuse), fresh(f, 128, 96);
  for (size_t i = 0; i < 3; ++i) {
    expect_same(frame.sizes(i, worker), fresh.sizes(i, worker));
    EXPECT_EQ(frame.prepared(i).reused() > 0, i > 0);
  }
}

// The standing check sees a tile taken on a wrong key: give the earlier
// step the later one's keys, as if every match were taken on trust.
TEST(CoverageCpu, TheCheckCatchesAWrongMatch) {
  CpuExecutor worker(2);
  for (const char* name : {"reordered", "moved by 1/256 unit", "another rule", "mirrored"}) {
    SCOPED_TRACE(name);
    const auto edits = altered();
    const auto& edit = *std::ranges::find_if(edits, [&](auto& e) { return std::string_view(e.name) == name; });
    const auto is = picture(edit.after);
    CpuFrame fresh(is, 128, 96);
    const auto& right = fresh.sizes(0, worker);
    for (auto mode : {CpuReuse::Mode::Copy, CpuReuse::Mode::Check}) {
      auto reuse = std::make_shared<CpuReuse>(mode);
      CpuFrame first(picture(edit.before), 128, 96, {}, kCurveTolerance, Keys::Write, reuse), next(is, 128, 96, {}, kCurveTolerance, Keys::Write, reuse);
      const auto index = first.sizes(0, worker).view().index;
      for (size_t t = 0; t < index.size(); ++t) const_cast<Index&>(index[t]).key = right.view().index[t].key;
      if (mode == CpuReuse::Mode::Check) EXPECT_THROW(next.sizes(0, worker), std::logic_error);
      else EXPECT_NE(next.sizes(0, worker).finish().pixels, right.finish().pixels);
    }
  }
}

// And a draw taken over wrongly: its resource gives another path under the
// same name.
TEST(CoverageCpu, TheCheckCatchesAWrongDraw) {
  CpuExecutor worker(2);
  auto pack = [](std::vector<double> points) {
    schema::PathDataT path;
    if (!points.empty()) path.verbs = {0,1,1,4};
    path.points = std::move(points);
    flatbuffers::FlatBufferBuilder buf;
    buf.Finish(schema::PathData::Pack(buf, &path));
    return std::vector<uint8_t>(buf.GetBufferPointer(), buf.GetBufferPointer() + buf.GetSize());
  };
  const auto right = pack({-4, -3, 3.25, -2.875, 5.75, 2}), wrong = pack({-4, -3, 3.25, -2.875, 5.75, 9});
  auto d = at(1, -30, 10);
  d.geometry = GeometryRef::resource(ir::blake3(right));
  const auto f = picture({d});
  for (auto mode : {CpuReuse::Mode::Copy, CpuReuse::Mode::Check}) {
    auto reuse = std::make_shared<CpuReuse>(mode);
    auto draw = [&](const std::vector<uint8_t>& data) {
      CpuFrame frame(f, 128, 96, [&](const ir::Hash&) { return std::span<const uint8_t>(data); }, kCurveTolerance, Keys::Write, reuse);
      return frame.sizes(0, worker).reused_draws();
    };
    EXPECT_EQ(draw(right), 0u);
    EXPECT_EQ(draw(right), 0u);
    EXPECT_EQ(draw(right), 1u);
    if (mode == CpuReuse::Mode::Check) {
      EXPECT_THROW(draw(wrong), std::logic_error);
      EXPECT_THROW(draw(pack({})), std::logic_error);
    }
    else EXPECT_EQ(draw({}), 1u);  // not even read
  }
}

TEST(CoverageCpu, DeepZoomTakesTheLastMap) {
  // Seen as shape() is, but 3,000 frame units from the path's origin.
  constexpr double k = 600;
  std::vector<Vec2> points;
  for (auto p : shape().geometry.path->points) points.push_back({float(5 + p[0] / k), float(-3 + p[1] / k)});
  auto fill = shape();
  fill.geometry = GeometryRef::generated(make_path32({0, 1, 2, 3, 4}, std::move(points)));
  fill.place = Place::InView;
  fill.transform = {};
  fill.placement = {1, 0, 0, 1, 0, 0};
  auto stroke = fill;
  stroke.entity = 5;
  stroke.stroke = Stroke{0, schema::LineJoin::Round, schema::LineCap::Butt, 4};
  stroke.width_in_view = 1.5 / k;
  View view;
  view.frame_size = {60, 40};
  CpuExecutor ex(2, std::make_shared<OutlineStore>());
  for (double a : {0., .3}) {
    const double c = k * std::cos(a), s = k * std::sin(a);
    const OverlayHeader camera{{c, s, -s, c, -(c * 5 + s * 3) + .21, -(s * 5 - c * 3) + .13}, k};
    ASSERT_FALSE(fill_map(fill, camera, 2, 120, 80).about == curve::Point{});
    DescriptionBuilder db;
    db.view(view);
    db.overlay_step({fill, stroke}, camera);
    const auto f = db.finish();
    CpuFrame frame(f, 120, 80);
    const auto& step = frame.sizes(0, ex);
    compare(step, *f, 0);
    EXPECT_GT(std::ranges::count_if(step.view().index, [](auto& ix) { return ix.length != 0; }), 4);
  }
}

TEST(CoverageCpu, ClosedTileBoundsOnBothAxesAndLastColumn) {
  // The shape begins at (16,16). All four closed tiles see a segment;
  // a single visible column must not skip its right-hand boundary either.
  for (int width : {16, 32}) {
    auto d = shape();
    d.geometry = GeometryRef::generated(make_path32({0,1,1,1,4}, {{0,0}, {8,0}, {8,-8}, {0,-8}}));
    d.transform[4] = 16 - width * .5f;
    DescriptionBuilder db;
    View view;
    view.frame_size = {float(width), 32};
    db.view(view);
    db.overlay_step({d});
    auto f = db.finish();
    CpuFrame frame(f, width, 32);
    CpuExecutor ex(2);
    const auto& step = frame.sizes(0, ex);
    for (const auto& ix : step.view().index) EXPECT_GT(ix.length, 0u);
    compare(step, *f, 0);
  }
}

TEST(CoverageCpu, SharedBoundaryPairsKeepSliverComplex) {
  CpuExecutor ex(2);
  for (const auto& pair : testing::boundary_pairs()) {
    SCOPED_TRACE(pair.name);
    auto polygon = [](const testing::Polygon& points) {
      auto d = shape();
      std::vector<uint8_t> verbs(points.size(), 1);
      verbs[0] = 0;
      verbs.push_back(4);
      std::vector<Vec2> xy;
      for (auto p : points) xy.push_back({p.x, p.y});
      d.geometry = GeometryRef::generated(make_path32(std::move(verbs), std::move(xy)));
      d.transform = {1, 0, 0, -1, -8, 8};  // (7,7) maps to (15,15)
      return d;
    };
    DescriptionBuilder db;
    View view;
    view.frame_size = {32, 32};
    db.view(view);
    db.overlay_step({polygon(pair.first), polygon(pair.second)});
    auto f = db.finish();
    CpuFrame frame(f, 32, 32);
    auto& step = frame.sizes(0, ex);
    compare(step, *f, 0);
    auto tile = step.view().tile(0);
    ASSERT_GE(tile.size(), 10u);
    ASSERT_TRUE(tile[1] & kHasComplex);
    EXPECT_NE(tile[9] & (1u << 31), 0u);
  }
}

TEST(CoverageCpu, MaximumAlignedWidthFitsTheGrid) {
  auto d = shape();
  d.transform[4] = 8190;
  DescriptionBuilder db;
  View view;
  view.frame_size = {16384, 1};
  db.view(view);
  db.overlay_step({d});
  auto f = db.finish();
  CpuFrame frame(f, 16384, 1);
  CpuExecutor ex;
  compare(frame.sizes(0, ex), *f, 0);
}

TEST(CoverageCpu, ResourceOnceAcrossConcurrentSizingAndExactCopy) {
  schema::PathDataT path;
  path.verbs = {0,1,1,4};
  path.points = {-4, -3, 3.25, -2.875, 5.75, 2};
  flatbuffers::FlatBufferBuilder buf;
  buf.Finish(schema::PathData::Pack(buf, &path));
  std::span<const uint8_t> data(buf.GetBufferPointer(), buf.GetSize());
  auto d = shape();
  d.geometry = GeometryRef::resource(ir::blake3(data));
  DescriptionBuilder db;
  View view;
  view.frame_size = {18, 9};
  db.view(view);
  db.overlay_step({d, d});
  auto f = db.finish();
  std::atomic<int> calls = 0;
  CpuFrame frame(f, 36, 18, [&](const ir::Hash& h) {
    EXPECT_EQ(h, d.geometry.hash);
    ++calls;
    return data;
  });
  auto run = [&] {
    CpuExecutor ex(2);
    return &frame.sizes(0, ex);
  };
  auto future = std::async(std::launch::async, run);
  auto* step = run();
  ASSERT_EQ(step, future.get());
  ASSERT_EQ(step, &frame.prepared(0));  // both executor leases ended
  EXPECT_EQ(calls, 1);
  compare(*step, *f, 0, data);
  auto v = step->view();
  auto sizes = step->bytes();
  ASSERT_EQ(sizes.index, v.index.size_bytes());
  ASSERT_EQ(sizes.words, v.words.size_bytes());
  ASSERT_EQ(sizes.paint, 2 * sizeof(Paint));
  std::vector<std::byte> i(sizes.index), w(sizes.words), p(sizes.paint);
  step->copy_to(i, w, p);
  EXPECT_EQ(std::memcmp(i.data(), v.index.data(), i.size()), 0);
  EXPECT_EQ(std::memcmp(w.data(), v.words.data(), w.size()), 0);
  EXPECT_EQ(std::memcmp(p.data(), step->paints().data(), p.size()), 0);
  EXPECT_THROW(step->copy_to(i, {}, p), std::invalid_argument);
  EXPECT_GE(frame.retained_bytes(), sizeof(CpuFrame) + sizeof(CpuStep) + sizes.index + sizes.words + sizes.paint);
}

TEST(CoverageCpu, AResourcesWidthsAreItsStrokes) {
  schema::PathDataT path;
  path.verbs = {0, 1, 1}, path.points = {-4, -3, 3.25, -2.875, 5.75, 2}, path.widths = {0, 1, .25f};
  flatbuffers::FlatBufferBuilder buf;
  buf.Finish(schema::PathData::Pack(buf, &path));
  std::span<const uint8_t> data(buf.GetBufferPointer(), buf.GetSize());
  auto words = [&](const GeometryRef& g, float opacity = 1) {
    auto d = shape();
    d.geometry = g, d.stroke = Stroke{1.5f, schema::LineJoin::Round, schema::LineCap::Round, 4}, d.opacity = opacity;
    DescriptionBuilder db;
    View view;
    view.frame_size = {18, 9};
    db.view(view);
    db.overlay_step({d});
    auto f = db.finish();
    CpuFrame frame(f, 180, 90, [&](const ir::Hash&) { return data; });
    CpuExecutor ex(2);
    (void)frame.sizes(0, ex);
    const auto v = frame.prepared(0).view();
    return std::vector<uint32_t>(reinterpret_cast<const uint32_t*>(v.words.data()), reinterpret_cast<const uint32_t*>(v.words.data()) + v.words.size_bytes() / 4);
  };
  const std::vector<Vec2> points{{-4, -3}, {3.25f, -2.875f}, {5.75f, 2}};
  const auto got = words(GeometryRef::resource(ir::blake3(data)));
  EXPECT_FALSE(got.empty());
  EXPECT_EQ(got, words(GeometryRef::generated(make_path32({0, 1, 1}, points, {0, 1, .25f}))));
  EXPECT_NE(got, words(GeometryRef::generated(make_path32({0, 1, 1}, points))));
}

// The processor's own lanes against the plain loops, and windings in binary against counting them.
TEST(CoverageCpu, LanesInBitsAreTheLanesOneByOne) {
  std::mt19937_64 random(5);
  const auto below = [&](uint64_t n) { return int64_t(random() % n); };
  size_t mixed = 0;
  for (int round = 0; round < 20000; ++round) {
    const int bits = int(1 + below(20)), n = int(1 + below(16));
    const auto dy = int32_t(below(1 << bits)), dx = int32_t(below(2 << bits) - (1 << bits) + 1);
    int32_t nF[16];
    for (int32_t& f : nF) f = int32_t(below(4) ? below(2048ll << bits) - (1024ll << bits) : int64_t(random()));
    int from = int(below(64)), to = int(below(64));
    if (from > to) std::swap(from, to);
    const uint64_t range = (~0ull << from) & (~0ull >> (63 - to));
    uint64_t fast[16], plain[16];
    cpu::lanes().sides(dy, dx, nF, n, from, to, fast);
    cpu::lanes(true).sides(dy, dx, nF, n, from, to, plain);
    for (int j = 0; j < n; ++j) {
      ASSERT_EQ(fast[j] & range, plain[j] & range) << round;
      mixed += (plain[j] & range) && (plain[j] & range) != range;
    }
    const int64_t all = (below(9) - 4) * (below(50) ? 1 : 100'000'007);
    const auto times = size_t(below(14));
    cpu::Windings windings(all, times);
    std::array<int64_t, 64> counted;
    counted.fill(all);
    for (size_t i = 0; i < times; ++i) {
      const uint64_t at = random() & random();
      const int64_t dir = below(2) ? 1 : -1;
      windings.add(at, dir);
      for (int k = 0; k < 64; ++k) counted[size_t(k)] += (at >> k) & 1 ? dir : 0;
    }
    for (int rule : {0, 1}) {
      uint64_t covered = 0;
      for (int k = 0; k < 64; ++k) covered |= uint64_t(rule ? counted[size_t(k)] & 1 : counted[size_t(k)] != 0) << k;
      ASSERT_EQ(windings.covered(rule), covered) << round;
    }
  }
  EXPECT_GT(mixed, 10000u);
}
}  // namespace
}  // namespace palladion::render::coverage2d
