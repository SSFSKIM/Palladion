#include "palladion/render/coverage2d/rows.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <random>
#include <utility>

#include "paint_scenes.h"

namespace palladion::render::coverage2d {
namespace {
using namespace scene;
using Rows = std::vector<std::array<uint64_t, 2>>;

constexpr int kWidth = 208, kHeight = 150, kRows = 10;  // the last row of tiles is cut
constexpr uint32_t kRest[] = {7, 9};

Draw2 polygon(std::vector<Vec2> points, std::array<float, 4> color, float opacity) {
  std::vector<uint8_t> verbs(points.size(), 1);
  verbs[0] = 0;
  verbs.push_back(4);
  Draw2 d;
  d.geometry = GeometryRef::generated(make_path32(std::move(verbs), std::move(points)));
  d.transform = {1, 0, 0, 1, 0, 0};
  d.color = {color[0], color[1], color[2], color[3]};
  d.opacity = opacity;
  d.entity = 3;
  return d;
}
Draw2 box(float x0, float y0, float x1, float y1, float opacity = 1) {
  return polygon({{x0, y0}, {x0, y1}, {x1, y1}, {x1, y0}}, {.2f, .7f, .125f, 1}, opacity);
}

struct Picture {
  Rows rows, reached;  // from the tiles, and from the draws alone
  std::vector<Y5> pixels;
};
Picture draw(std::vector<Draw2> draws, std::shared_ptr<CpuReuse> reuse = nullptr, std::span<const uint32_t> rest = kRest,
             std::optional<OverlayHeader> header = std::nullopt, std::optional<Vec3> base = std::nullopt) {
  DescriptionBuilder db;
  View view;
  view.frame_size = {kWidth, kHeight};
  db.view(view);
  db.overlay_step(std::move(draws), header, base);
  CpuExecutor worker;
  const auto description = db.finish();
  CpuFrame frame(description, kWidth, kHeight, {}, .05f, Keys::Write, std::move(reuse));
  const CpuStep& step = frame.sizes(0, worker);
  return {row_hashes(tile_lists(step), step, rest), row_hashes(*description, 0, kWidth, kHeight, {}, rest), step.finish().pixels};
}

std::vector<int> differ(const Rows& a, const Rows& b) {
  std::vector<int> out;
  EXPECT_EQ(a.size(), size_t(kRows));
  EXPECT_EQ(b.size(), size_t(kRows));
  for (int r = 0; r < kRows; ++r)
    if (a[size_t(r)] != b[size_t(r)]) out.push_back(r);
  return out;
}
bool pixels_differ(const Picture& a, const Picture& b, int row) {
  const auto begin = ptrdiff_t(row) * kTile * kWidth, end = std::min<ptrdiff_t>(begin + kTile * kWidth, kWidth * kHeight);
  return !std::equal(a.pixels.begin() + begin, a.pixels.begin() + end, b.pixels.begin() + begin);
}

TEST(CoverageRows, NameTheRowsADrawWasInAndIsIn) {
  // y goes up from the middle. The top box is in row 1, the other goes from row 7 to row 8.
  const auto still = box(-60, 45, -30, 57), before = box(10, -50, 30, -40), after = box(10, -65, 30, -56);
  const auto a = draw({still, before}), b = draw({still, after});
  EXPECT_EQ(differ(a.rows, draw({still, before}).rows), std::vector<int>{});
  EXPECT_EQ(differ(a.rows, b.rows), (std::vector<int>{7, 8}));
  EXPECT_EQ(differ(a.rows, draw({still}).rows), (std::vector<int>{7}));
}

TEST(CoverageRows, ChangeWithEveryKindOfPaintAndOrder) {
  const auto back = box(-90, -70, 90, 70), glass = box(-40, -30, 40, 40, .5f);  // flat tiles and edged ones
  const auto glass_rows = std::vector<int>{2, 3, 4, 5, 6};
  const auto a = draw({back, glass});
  auto colour = glass, faint = glass, other = glass;
  colour.color[2] += 1.f / 64;
  faint.opacity = .51f;
  other.entity = 12;
  EXPECT_EQ(differ(a.rows, draw({back, colour}).rows), glass_rows);
  EXPECT_EQ(differ(a.rows, draw({back, faint}).rows), glass_rows);
  EXPECT_EQ(differ(a.rows, draw({glass, back}).rows), glass_rows);
  EXPECT_EQ(differ(a.rows, draw({back, other}).rows), std::vector<int>{});  // who drew it is no pixel's
}

TEST(CoverageRows, ChangeWithEachPartOfAGradientAndWithABlend) {
  const auto back = box(-90, -70, 90, 70), glass = box(-40, -30, 40, 40, .5f);
  auto lit = glass;
  Gradient g;
  g.stops = make_stop_list({{0, {1, 0, 0, 1}}, {.5f, {0, 1, 0, .5f}}, {1, {0, 0, 1, 1}}}, schema::Interpolation::Encoded, false);
  g.from = {-20, 0}, g.to = {25, 3}, g.to_radius = 30;
  lit.paint = PaintKind::Radial, lit.color = {0, 0, 0, 1};
  const auto with = [&](auto&& edit) {
    auto d = lit;
    auto own = g;
    edit(d, own);
    d.gradient = std::make_shared<Gradient>(own);
    return draw({back, d});
  };
  const auto none = [](auto&, auto&) {};
  const auto glass_rows = std::vector<int>{2, 3, 4, 5, 6};
  const auto a = with(none);
  const auto same = with(none), other_id = with([](auto& d, auto&) { d.entity = 12; });
  for (const auto* b : {&same, &other_id}) {
    EXPECT_EQ(differ(a.rows, b->rows), std::vector<int>{});
    EXPECT_EQ(differ(a.reached, b->reached), std::vector<int>{});
  }
  const auto named = [&](const char* what, auto&& edit) {
    const auto b = with(edit);
    EXPECT_EQ(differ(a.rows, b.rows), glass_rows) << what;
    EXPECT_EQ(differ(a.reached, b.reached), glass_rows) << what;
  };
  named("a colour", [](auto&, Gradient& o) {
    auto stops = o.stops->stops;
    stops[1].color[0] = .25f;
    o.stops = make_stop_list(std::move(stops), schema::Interpolation::Encoded, false);
  });
  named("how they mix", [](auto&, Gradient& o) { o.stops = make_stop_list(o.stops->stops, schema::Interpolation::OkLab, false); });
  named("the spread", [](auto&, Gradient& o) { o.spread = schema::Spread::Reflect; });
  named("the map", [](auto&, Gradient& o) { o.place[4] = 1; });
  named("a circle", [](auto&, Gradient& o) { o.to_radius = 31; });
  named("the opacity", [](Draw2& d, auto&) { d.opacity = .51f; });
  named("the kind", [](Draw2& d, Gradient& o) { d.paint = PaintKind::Linear, o.to_radius = 0; });
  named("a blend", [](Draw2& d, auto&) { d.blend = schema::BlendMode::Screen; });
  // What the step lies on shows everywhere.
  std::vector<int> all(kRows);
  for (int r = 0; r < kRows; ++r) all[size_t(r)] = r;
  const auto dark = draw({glass}, nullptr, kRest, {}, Vec3{0, 0, 0}), light = draw({glass}, nullptr, kRest, {}, Vec3{1, 1, 1});
  EXPECT_EQ(differ(dark.rows, light.rows), all);
  EXPECT_EQ(differ(dark.reached, light.reached), all);
  EXPECT_EQ(differ(dark.rows, draw({glass}).rows), all);
}

TEST(CoverageRows, NeverMissAChangedPixelOfPaints) {
  testing::PaintScenes make(5);
  std::mt19937 random(8);
  std::vector<Draw2> draws;
  const auto any = [&] {
    auto d = make.draw(random() % 3 ? 20 : 90, true);
    d.transform[5] *= .7f;
    return d;
  };
  for (int i = 0; i < 10; ++i) draws.push_back(any());
  const auto reuse = std::make_shared<CpuReuse>();
  const auto shoot = [&] { return draw(draws, reuse, kRest, {}, Vec3{.1f, .2f, .3f}); };
  auto last = shoot();
  int changed = 0, held = 0;
  for (int k = 0; k < 100; ++k) {
    auto& d = draws[random() % draws.size()];
    if (const auto now = any(); random() % 2) d = now;
    else d.paint = now.paint, d.gradient = now.gradient, d.color = now.color, d.blend = now.blend;
    const auto next = shoot();
    for (int r = 0; r < kRows; ++r) {
      const bool differs = pixels_differ(last, next, r), listed = last.rows[size_t(r)] != next.rows[size_t(r)];
      EXPECT_FALSE(differs && !listed) << k << ", row " << r;
      EXPECT_FALSE(differs && last.reached[size_t(r)] == next.reached[size_t(r)]) << k << ", row " << r << ", from the draws";
      changed += differs, held += !listed;
    }
    last = next;
  }
  EXPECT_GT(changed, 200);
  EXPECT_GT(held, 100);
}

TEST(CoverageRows, ChangeWithAPictureOfWholeTilesOnly) {
  const auto sheet = box(-200, -200, 200, 200, .5f);
  auto colour = sheet;
  colour.color[1] += 1.f / 64;
  std::vector<int> all(kRows);
  for (int r = 0; r < kRows; ++r) all[size_t(r)] = r;
  const auto a = draw({sheet});
  EXPECT_EQ(differ(a.rows, draw({sheet}).rows), std::vector<int>{});
  EXPECT_EQ(differ(a.rows, draw({colour}).rows), all);
  EXPECT_EQ(differ(a.rows, draw({sheet, sheet}).rows), all);
  EXPECT_EQ(differ(a.rows, draw({}).rows), all);
}

TEST(CoverageRows, HoldWhatElseThePictureDependsOn) {
  const uint32_t other[] = {7, 10};
  std::vector<int> all(kRows);
  for (int r = 0; r < kRows; ++r) all[size_t(r)] = r;
  const auto a = draw({box(0, 0, 9, 9)});
  EXPECT_EQ(differ(a.rows, draw({box(0, 0, 9, 9)}, nullptr, other).rows), all);
  // Without an overlay: the same everywhere, and no drawn step's, though a clear one has the same pixels.
  const auto none = row_hashes(size_t(kRows), kRest);
  EXPECT_EQ(none, Rows(size_t(kRows), none[0]));
  EXPECT_EQ(differ(none, draw({}).rows), all);
  EXPECT_NE(none, row_hashes(size_t(kRows), other));
}

TEST(CoverageRows, NeedKeys) {
  DescriptionBuilder db;
  View view;
  view.frame_size = {kWidth, kHeight};
  db.view(view);
  db.overlay_step({box(0, 0, 9, 9)});
  CpuExecutor worker;
  CpuFrame frame(db.finish(), kWidth, kHeight, {}, .05f, Keys::Skip);
  const CpuStep& step = frame.sizes(0, worker);
  EXPECT_THROW(row_hashes(tile_lists(step), step, kRest), std::logic_error);
}

// How far a stroke reaches beyond its path, and what else of a draw its values say: one change at a time.
TEST(CoverageRows, KnowAStrokesReachAndADrawsShape) {
  const auto line = [](std::vector<Vec2> points, Stroke stroke) {
    auto d = polygon({{0, 0}}, {.9f, .4f, .1f, 1}, 1);
    std::vector<uint8_t> verbs(points.size(), 1);
    verbs[0] = 0;
    d.geometry = GeometryRef::generated(make_path32(std::move(verbs), std::move(points)));
    d.stroke = stroke;
    return d;
  };
  using schema::LineCap, schema::LineJoin;
  const auto all_named = [](const Picture& a, const Picture& b, const char* what) {
    int changed = 0;
    for (int r = 0; r < kRows; ++r) {
      if (!pixels_differ(a, b, r)) continue;
      ++changed;
      EXPECT_NE(a.reached[size_t(r)], b.reached[size_t(r)]) << what << ", row " << r;
      EXPECT_NE(a.rows[size_t(r)], b.rows[size_t(r)]) << what << ", row " << r;
    }
    EXPECT_GT(changed, 0) << what;
  };
  const auto nothing = draw({});
  // A sharp corner that points up, its spike some 40 px above the path; caps on a slanted line; a wide round one.
  const auto spike = line({{-6, -40}, {0, 0}, {6, -40}}, {12, LineJoin::Miter, LineCap::Butt, 20});
  const auto square = line({{-20, -23.3f}, {-6, -9}}, {34, LineJoin::Round, LineCap::Square, 4});
  const auto round = line({{-20, -6}, {20, -6}}, {60, LineJoin::Round, LineCap::Round, 4});
  all_named(nothing, draw({spike}), "a spike");
  all_named(nothing, draw({square}), "square caps");
  all_named(nothing, draw({round}), "a wide line");
  auto thin = round, flat = spike, butt = square, other = spike;
  thin.stroke->width = 50;
  flat.stroke->miter_limit = 1;
  butt.stroke->cap = LineCap::Butt;
  other.geometry = line({{-6, -40}, {2, 0}, {6, -40}}, *spike.stroke).geometry;
  all_named(draw({round}), draw({thin}), "another width");
  all_named(draw({spike}), draw({flat}), "another miter limit");
  all_named(draw({square}), draw({butt}), "another cap");
  all_named(draw({spike}), draw({other}), "another path");
}

// A film of random edits: a row whose pixels change is always named, whatever the stores hold, and a row that no
// edited draw touches never is.
TEST(CoverageRows, NeverMissAChangedPixel) {
  std::mt19937 random(20261223);
  const auto within = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(random); };
  const auto any = [&] {
    std::vector<Vec2> points;
    const float x = within(-100, 100), y = within(-75, 75), size = random() % 4 ? within(1, 24) : within(40, 160);
    for (unsigned n = 3 + random() % 4; n; --n) points.push_back({x + within(-size, size), y + within(-size, size)});
    auto d = polygon(std::move(points), {within(0, 1), within(0, 1), within(0, 1), 1}, random() % 2 ? 1 : within(0, 1));
    if (random() % 3 == 0)
      d.stroke = Stroke{within(.2f, 6), std::array{schema::LineJoin::Round, schema::LineJoin::Miter, schema::LineJoin::Bevel}[random() % 3],
                        std::array{schema::LineCap::Butt, schema::LineCap::Square, schema::LineCap::Round}[random() % 3], within(1, 8)};
    if (d.stroke && random() % 2) d.geometry = GeometryRef::generated(make_path32({0, 2, 1}, {{x, y}, {x + 9, y + size}, {x + 20, y}, {x - 9, y - 9}}));
    if (random() % 2) d.transform = {within(-1, 1), within(-1, 1), within(-1, 1), within(-1, 1), within(-20, 20), within(-20, 20)};
    if (random() % 2) {
      d.place = Place::InView;
      std::ranges::copy(d.transform, d.placement.begin());
      d.transform = {};
      if (d.stroke) d.width_in_view = std::exchange(d.stroke->width, 0.f);
    }
    return d;
  };
  std::vector<Draw2> draws;
  for (int i = 0; i < 14; ++i) draws.push_back(any());
  OverlayHeader camera;
  const auto shoot = [&](std::shared_ptr<CpuReuse> kept) { return draw(draws, std::move(kept), kRest, camera); };
  const auto reuse = std::make_shared<CpuReuse>();
  auto last = shoot(reuse);
  int changed = 0, named = 0, held = 0, reached = 0;
  for (int k = 0; k < 400; ++k) {
    const size_t i = random() % draws.size();
    switch (random() % 7) {
      case 0: draws[i] = any(); break;
      case 1: draws[i].color[random() % 3] = within(0, 1); break;
      case 2: draws[i].opacity = random() % 3 ? within(0, 1) : 1; break;
      case 3:
        if (draws[i].place == Place::InView) draws[i].placement[4] += within(-1, 1);
        else draws[i].transform[4] += within(-1, 1);
        break;
      case 4: draws[i].transform[5] += draws[i].place == Place::InView ? 0 : within(-.01f, .01f); break;
      case 5:
        if (random() % 8 == 0) {
          const double a = within(-3, 3), z = within(.5f, 3);
          camera = {{z * std::cos(a), z * std::sin(a), -z * std::sin(a), z * std::cos(a), within(-20, 20), within(-20, 20)}, z};
        }
        break;
      default: std::swap(draws[i], draws[random() % draws.size()]);
    }
    const auto next = shoot(reuse);
    EXPECT_EQ(next.rows, shoot(nullptr).rows) << k;  // nothing kept: the same list
    for (int r = 0; r < kRows; ++r) {
      const bool listed = last.rows[size_t(r)] != next.rows[size_t(r)], differs = pixels_differ(last, next, r);
      EXPECT_FALSE(differs && !listed) << k << ", row " << r;
      const bool touched = last.reached[size_t(r)] != next.reached[size_t(r)];
      EXPECT_FALSE(differs && !touched) << k << ", row " << r << ", from the draws";
      changed += differs, named += listed, held += !listed, reached += touched;
    }
    last = next;
  }
  EXPECT_GT(changed, 400);
  EXPECT_GT(held, 400);
  EXPECT_LT(named, changed * 3 / 2);  // and seldom without need
  EXPECT_LT(reached, changed * 2);
}

}  // namespace
}  // namespace palladion::render::coverage2d
