#include "palladion/render/coverage2d/cpu.h"

#include <flatbuffers/flatbuffers.h>
#include <gtest/gtest.h>

#include <atomic>
#include <cmath>
#include <cstring>
#include <future>

#include "boundary_cases.h"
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

// Independent N1 -> snapshot -> display list -> scalar model, but for the
// strokes' outlines and the last maps, which both sides take from N5's one
// definition.
void compare(const CpuStep& step, const FrameDescription& f, size_t i,
             std::span<const uint8_t> resource = {}, float tolerance = .05f) {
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
  CpuFrame keyed(f, 80, 80), plain(f, 80, 80, {}, .05f, Keys::Skip);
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
  CpuFrame other(moved.finish(), 80, 80, {}, .05f, Keys::Skip);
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
  EXPECT_GE(frame.retained_bytes(), sizes.index + sizes.words + sizes.paint);
}
}  // namespace
}  // namespace palladion::render::coverage2d
