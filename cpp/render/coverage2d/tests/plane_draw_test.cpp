// A drawing laid out through a plane's map (plane_draw.h): at places all over the picture, how often each of its paths goes
// around is what the drawing's own path does around the place that is seen there.
#include <gtest/gtest.h>

#include <cmath>
#include <random>

#include "paint_scenes.h"
#include "rest_scenes.h"
#include "palladion/render/coverage2d/plane_draw.h"
#include "palladion/render/coverage2d/soft.h"
#include "palladion/scene/hashes.h"

namespace palladion::render::coverage2d {
namespace {
struct P { double x, y; };
// How often a path goes around p, its curves as `pieces` lines each; and how near to p it comes.
struct Around { int times = 0; double near = INFINITY; };
Around around(const scene::Path32& path, P p, int pieces) {
  Around out;
  P from{}, start{};
  const auto line = [&](P a, P b) {
    const double dx = b.x - a.x, dy = b.y - a.y, len = dx * dx + dy * dy, t = len > 0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / len, 0., 1.) : 0;
    out.near = std::min(out.near, std::hypot(a.x + t * dx - p.x, a.y + t * dy - p.y));
    if ((a.y <= p.y) != (b.y <= p.y) && (a.x + (p.y - a.y) / dy * dx > p.x)) out.times += b.y > a.y ? 1 : -1;
  };
  std::size_t i = 0;
  const auto next = [&] { const auto& q = path.points[i++]; return P{q[0], q[1]}; };
  for (const auto verb : path.verbs) {
    if (verb == 0 || verb == 4) {
      line(from, start), from = start;
      if (verb == 0) from = start = next();
      continue;
    }
    std::array<P, 4> c{from};
    for (int k = 1; k <= verb; ++k) c[std::size_t(k)] = next();
    P last = from;
    for (int n = 1; n <= (verb == 1 ? 1 : pieces); ++n) {
      const double t = double(n) / (verb == 1 ? 1 : pieces);
      auto d = c;
      for (int k = verb; k > 0; --k)
        for (int j = 0; j < k; ++j) d[std::size_t(j)] = {d[std::size_t(j)].x + t * (d[std::size_t(j) + 1].x - d[std::size_t(j)].x), d[std::size_t(j)].y + t * (d[std::size_t(j) + 1].y - d[std::size_t(j)].y)};
      line(last, d[0]), last = d[0];
    }
    from = c[std::size_t(verb)];
  }
  line(from, start);
  return out;
}

scene::Draw2 fill(std::vector<std::uint8_t> verbs, std::vector<scene::Vec2> points) {
  scene::Draw2 d;
  d.geometry = scene::GeometryRef::generated(scene::make_path32(verbs, points));
  d.transform = {1, 0, 0, 1, 0, 0}, d.color = {1, 1, 1, 1}, d.opacity = 1;
  return d;
}

constexpr double kWide = 640, kHigh = 360, kNear = .1;
// A plane turned by `yaw`, then `pitch`, at a place ahead of an eye that looks along -z.
PlaneMap seen(double yaw, double pitch, P at, double away) {
  const double cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch), f = kHigh;
  const PlaneMap::Row X{cy, sy * sp, at.x}, Y{0, cp, at.y}, Z{-sy, cy * sp, -away};
  PlaneMap m;
  for (std::size_t k = 0; k < 3; ++k) m.w[k] = -Z[k], m.x[k] = f * X[k] - .5 * kWide * Z[k], m.y[k] = -f * Y[k] - .5 * kHigh * Z[k];
  m.keep = {{m.w[0], m.w[1], m.w[2] - kNear}};
  return m;
}

TEST(PlaneDraw, APathGoesAroundAPlaceAsOftenAsInTheDrawing) {
  std::mt19937 random(11);
  std::uniform_real_distribution<double> any(-1, 1);
  int inside = 0, checked = 0, cut = 0;
  for (int round = 0; round < 300; ++round) {
    const double size = round % 3 == 0 ? 30 : 2;  // the large ones reach behind the eye
    std::vector<std::uint8_t> verbs;
    std::vector<scene::Vec2> points;
    const auto point = [&] { points.push_back({float(size * any(random)), float(size * any(random))}); };
    for (int loop = 0; loop < 2; ++loop) {
      verbs.push_back(0), point();
      for (int k = 0; k < 6; ++k) {
        const int n = 1 + (round + k) % 3;
        verbs.push_back(std::uint8_t(n));
        for (int i = 0; i < n; ++i) point();
      }
      if (loop) verbs.push_back(4);
    }
    auto draw = fill(verbs, points);
    if (round % 2) draw.transform = {.8f, .3f, -.5f, 1.1f, .4f, -.2f};
    const auto map = seen(1.4 * any(random), 1.5 * any(random), {any(random), any(random)}, 3 + 2 * any(random));
    scene::PictureContent content;
    content.draws = {draw};
    const auto drawing = plane_drawing(content, map, {0, 0, kWide, kHigh}, {});
    ASSERT_TRUE(drawing);
    if (drawing->content->draws.empty()) continue;
    const auto& path = *drawing->content->draws[0].geometry.path;
    for (const auto& p : path.points) {
      ASSERT_TRUE(p[0] > -1 && p[0] < kWide + 1 && p[1] > -1 && p[1] < kHigh + 1) << p[0] << " " << p[1];
      cut += p[0] < .01 || p[1] < .01;
    }
    for (int k = 0; k < 40; ++k) {
      const P pixel{kWide * (.5 + .5 * any(random)), kHigh * (.5 + .5 * any(random))};
      // The place there, by the map's inverse.
      const double u = pixel.x, v = pixel.y;
      const PlaneMap::Row a{map.x[0] - u * map.w[0], map.x[1] - u * map.w[1], map.x[2] - u * map.w[2]}, b{map.y[0] - v * map.w[0], map.y[1] - v * map.w[1], map.y[2] - v * map.w[2]};
      const double det = a[0] * b[1] - a[1] * b[0];
      const P place{(a[1] * b[2] - a[2] * b[1]) / det, (a[2] * b[0] - a[0] * b[2]) / det};
      const double w = map.w[0] * place.x + map.w[1] * place.y + map.w[2];
      const Around now = around(path, pixel, 64);
      if (now.near < .1) continue;
      if (w < kNear) {
        if (std::fabs(w - kNear) > 1e-3) EXPECT_EQ(now.times, 0) << round;
        continue;
      }
      const auto& t = draw.transform;
      const double det2 = double(t[0]) * t[3] - double(t[1]) * t[2], x = place.x - t[4], y = place.y - t[5];
      const P own{(t[3] * x - t[2] * y) / det2, (-t[1] * x + t[0] * y) / det2};
      const Around was = around(*draw.geometry.path, own, 600);
      EXPECT_EQ(now.times, det > 0 ? was.times : -was.times) << round << " at " << pixel.x << "," << pixel.y << ", " << now.near << " from it";
      inside += was.times != 0, ++checked;
    }
  }
  EXPECT_GT(checked, 5000); EXPECT_GT(inside, 1000); EXPECT_GT(cut, 100);
}

TEST(PlaneDraw, ALineNarrowsAsItGoesAway) {
  scene::Draw2 line = fill({0, 1}, {{0, -50}, {0, 50}});  // from behind the eye to far off, on a floor 1.5 below it
  line.stroke = scene::Stroke{.1f};
  scene::PictureContent content;
  content.draws = {line};
  const auto map = seen(0, -1.5707963267948966, {0, -1.5}, 0);
  const auto drawing = plane_drawing(content, map, {0, 0, kWide, kHigh}, {});
  ASSERT_TRUE(drawing);
  ASSERT_EQ(drawing->content->draws.size(), 1u);
  EXPECT_FALSE(drawing->content->draws[0].stroke);
  const auto& path = *drawing->content->draws[0].geometry.path;
  for (const double y : {200., 250., 350.}) {
    const double away = 1.5 * kHigh / (y - .5 * kHigh), half = .05 * kHigh / away;
    EXPECT_NE(around(path, {.5 * kWide + .95 * half, y}, 8).times, 0) << y;
    EXPECT_EQ(around(path, {.5 * kWide + 1.05 * half, y}, 8).times, 0) << y;
  }
  EXPECT_NEAR(drawing->box[1], .5 * kHigh + 1.5 * kHigh / 50, .01);
}

// A floor of thin stones, seen level and from a camera that looks down: rows that the picture doesn't have are not drawn.
TEST(PlaneDraw, StripsAreOfTheRowsThatThePictureHas) {
  scene::PictureContent content;
  for (int y = -40; y < 40; ++y) {
    const float from = float(y) + .02f, to = float(y) + .98f;
    content.draws.push_back(fill({0, 1, 1, 1}, {{-40, from}, {40, from}, {40, to}, {-40, to}}));
  }
  const std::array<double, 4> window{0, 0, kWide, kHigh};
  const auto level = plane_strips(content, seen(0, -1.5707963267948966, {0, -1.5}, 0), window, {});
  ASSERT_FALSE(level.all.empty());
  EXPECT_EQ(level.all.back().from, 0);
  const auto map = seen(0, -1.5707963267948966, {0, -1.5}, 0);
  const auto below = [&](double px) {  // the same floor, of which the picture begins so far under the horizon
    auto m = map;
    for (size_t k = 0; k < 3; ++k) m.y[k] -= (px + .5 * kHigh) * m.w[k];
    return plane_strips(content, m, window, {});
  };
  EXPECT_TRUE(below(2000).all.empty());
  const auto some = below(6);
  ASSERT_FALSE(some.all.empty());
  EXPECT_LT(some.all[0].cells, kMostCells);
  EXPECT_GE(some.all.back().from, 5);
}

TEST(PlaneDraw, WhatIsPlacedInViewIsRefusedAndWhatIsOutOfSightLeftOut) {
  scene::PictureContent content;
  content.draws = {fill({0, 1, 1}, {{0, 0}, {1, 0}, {0, 1}}), fill({0, 1, 1}, {{900, 0}, {901, 0}, {900, 1}})};
  const auto map = seen(.3, .2, {0, 0}, 4);
  const auto drawing = plane_drawing(content, map, {0, 0, kWide, kHigh}, {});
  ASSERT_TRUE(drawing);
  EXPECT_EQ(drawing->content->draws.size(), 1u);
  content.draws[0].place = scene::Place::InView;
  EXPECT_FALSE(plane_drawing(content, map, {0, 0, kWide, kHigh}, {}));
}

// A blur of a wide ground is as many pixels wide in the nearest row as a drawing of its own could be, so its cells are not
// made for that row: no more of them than 2^23, whatever its width.
TEST(PlaneDraw, ABlurOnAWideGroundTakesNoMoreCellsThanANarrowOne) {
  constexpr uint32_t W = 1920, H = 1080;
  constexpr double f = 1303;  // 45 degrees high, level, a unit and a half above the ground
  const PlaneMap::Row X{1, 0, 0}, Y{0, 0, -1.5}, Z{0, -1, 0};
  PlaneMap map;
  for (size_t i = 0; i < 3; ++i) map.w[i] = -Z[i], map.x[i] = f * X[i] - .5 * W * Z[i], map.y[i] = -f * Y[i] - .5 * H * Z[i];
  map.keep = {{map.w[0], map.w[1], map.w[2] - kNear}};
  for (const double sigma : {.01, .02, .2}) {
    scene::PictureContent content;
    auto& d = content.draws.emplace_back(fill({0, 1, 1, 1}, {{-52, -52}, {52, -52}, {52, 52}, {-52, 52}}));
    auto inner = scene::make_picture_content({fill({0, 1, 1, 1}, {{-50, -50}, {50, -50}, {50, 50}, {-50, 50}})});
    scene::paint_with(d, scene::make_soft_picture(std::move(inner), {sigma, sigma}, schema::Interpolation::Encoded, false), {1, 0, 0, 1, 0, 0}, {}, 1, false);
    const auto drawing = plane_drawing(content, map, {0, 0, W, H}, {});
    ASSERT_TRUE(drawing);
    SoftStore soft;
    Cells got;
    ASSERT_NO_THROW(got = draw_cells({drawing->content, {1, 0, 0, 1, 0, 0}, W, H, {true, false, 0}, {}, {}}, {}, soft)) << sigma;
    EXPECT_GT(got.at(W / 2, H - 9, 3), 65000u) << sigma;
    EXPECT_LT(got.at(W / 2, H / 2 - 9, 3), 500u) << sigma;
  }
}

// The outer loop reaches five million pixels each way. The hole and its soft edge lie in view.
TEST(PlaneDraw, ASoftBackdropKeepsItsWindingAtALargeScale) {
  constexpr uint32_t W = 160, H = 120;
  PlaneMap map;
  map.x = {5000, 0, W / 2}, map.y = {0, -2500, H / 2}, map.w = {0, 0, 1};
  auto d = fill({0, 1, 1, 1, 4, 0, 1, 1, 1, 4}, {{-1000, -1000}, {1000, -1000}, {1000, 1000}, {-1000, 1000},
                                                 {-.004f, -.008f}, {-.004f, .008f}, {.004f, .008f}, {.004f, -.008f}});
  scene::EdgeUse edge;
  edge.softness = .002;
  d.edge = scene::make_edge(edge);
  const auto drawing = plane_drawing(*scene::make_picture_content({d}), map, {0, 0, W, H}, {});
  ASSERT_TRUE(drawing);
  SoftStore soft;
  const Cells got = draw_cells({drawing->content, {1, 0, 0, 1, 0, 0}, W, H, {true, false, 0}, {}, {}}, {}, soft);
  EXPECT_GT(got.at(10, 10, 3), 65000u);
  EXPECT_GT(got.at(W - 2, H - 2, 3), 65000u);
  EXPECT_EQ(got.at(W / 2, H / 2, 3), 0u);
  EXPECT_GT(got.at(W / 2 + 20, H / 2, 3), 32768u);
  EXPECT_LT(got.at(W / 2 + 20, H / 2, 3), 55000u);
}

// At the layout camera the drawing has no perspective, but a corner lies beyond the horizon.
TEST(PlaneDraw, TheHorizonCutsASoftFillAndAWholeBlur) {
  constexpr uint32_t W = 96, H = 96;
  PlaneMap map;
  map.x = {1, 0, 0}, map.y = {0, 1, 0}, map.w = {0, 0, 1}, map.keep = {{1, 1, -80}};
  for (bool blur : {false, true}) {
    auto d = fill({0, 1, 1, 1}, {{0, 0}, {96, 0}, {96, 96}, {0, 96}});
    if (blur) {
      auto inner = scene::make_picture_content({d});
      d.geometry = scene::GeometryRef::whole();
      scene::paint_with(d, scene::make_soft_picture(inner, {2, 2}, schema::Interpolation::Encoded, false), {1, 0, 0, 1, 0, 0}, {});
    } else {
      scene::EdgeUse edge;
      edge.softness = 8;
      d.edge = scene::make_edge(edge);
    }
    const auto drawing = plane_drawing(*scene::make_picture_content({d}), map, {0, 0, W, H}, {});
    ASSERT_TRUE(drawing);
    SoftStore soft;
    const Cells got = draw_cells({drawing->content, {1, 0, 0, 1, 0, 0}, W, H, {true, false, 0}, {}, {}}, {}, soft);
    EXPECT_EQ(got.at(20, 20, 3), 0u) << blur;
    EXPECT_NEAR(got.at(39, 40, 3), 32768, 1024) << blur;
    EXPECT_GT(got.at(60, 60, 3), 65000u) << blur;
  }
}

// Flat drawings filter codes, and so does a plane between an image's pixels; what a pixel sees of many it averages in light.
// For that, give the flat reader the image's light as codes, then compare in light.
double light(double c) { return c <= .04045 ? c / 12.92 : std::pow((c + .055) / 1.055, 2.4); }
std::vector<uint8_t> in_light(const ir::Hash& image) {
  const auto* data = flatbuffers::GetRoot<schema::ImageData>(testing::scene_images(image).data());
  std::vector<uint8_t> v(data->pixels()->begin(), data->pixels()->end());
  for (size_t i = 0; i < v.size(); ++i)
    if (i % 4 != 3) v[i] = uint8_t(std::lround(255 * light(v[i] / 255.)));
  flatbuffers::FlatBufferBuilder b;
  b.Finish(schema::CreateImageData(b, data->width(), data->height(), b.CreateVector(v)));
  return {b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize()};
}

TEST(PlaneDraw, APaintInThePicturesPlaneIsAsFlat) {
  constexpr uint32_t W = 200, H = 120;
  const CpuResources images = [](const ir::Hash& h) { return testing::scene_images(h); };
  const double c = std::cos(.3), s = std::sin(.3);
  PlaneMap map;
  map.x = {c, -s, .5 * W}, map.y = {-s, -c, .5 * H}, map.w = {0, 0, 1}, map.keep = {};
  int shown = 0;
  for (uint32_t k = 0; k < 40; ++k) {
    testing::PaintScenes make(900 + k);
    const auto scene = make.scene("", W, H, 7, false, false, k % 7 == 1 || k % 7 == 5, k % 7 == 2 || k % 7 >= 5, k % 7 == 3 || k % 7 >= 5, k % 7 == 6, k % 7 >= 4, k % 7 == 5);
    for (const scene::Draw2* const& d : scene.frame->overlay[0]->draws) {
      auto content = std::make_shared<scene::PictureContent>();
      content->draws.push_back(*d);
      content->hash = scene::card_content_hash(content->draws, {});
      SoftStore soft;
      const auto drawing = plane_drawing(*content, map, {0, 0, W, H}, images);
      const bool colour = d->picture && !d->picture->soft && !d->picture->tinted;
      const auto linear = colour ? in_light(d->picture->image) : std::vector<uint8_t>{};
      const CpuResources flat_images = [&](const ir::Hash& h) {
        return h.bytes[1] == 0x99 ? std::span<const uint8_t>(linear) : testing::scene_images(h);
      };
      const Cells got = draw_cells({drawing->content, {1, 0, 0, 1, 0, 0}, W, H, {true, false, 0}, {}, {}}, images, soft);
      double square = HUGE_VAL, most = 0, all = 0;
      for (bool lit : {false, true}) {
        if (lit && !colour) break;
        if (lit) {  // A grain may read the original image as numbers.
          auto copy = std::make_shared<scene::PictureUse>(*d->picture);
          copy->image.bytes[1] = 0x99;
          content->draws[0].picture = std::move(copy);
          content->hash = scene::card_content_hash(content->draws, {});
        }
        const Cells flat = draw_cells({content, {c, -s, -s, -c, .5 * W, .5 * H}, W, H, {true, false, 0}, {}, {}}, flat_images, soft);
        double sum = 0, worst = 0;
        for (uint32_t i = 0; i < 4 * W * H; ++i) {
          const uint32_t x = i / 4 % W, y = i / 4 / W;
          const double code = got.at(x, y, i % 4) / 257., alpha = got.at(x, y, 3) / 257.;
          const double a = lit && i % 4 != 3 && alpha > 0 ? alpha * light(code / alpha) : code, b = flat.at(x, y, i % 4) / 257.;
          sum += (a - b) * (a - b), worst = std::max(worst, std::fabs(a - b)), all += b;
        }
        if (sum < square) square = sum, most = worst;
      }
      shown += all > 0;
      const double rms = std::sqrt(square / (4 * W * H));
      const std::string is = std::to_string(k) + "." + std::to_string(&d - scene.frame->overlay[0]->draws.data()) + ", paint " + std::to_string(int(d->paint));
      // Where a form's lights cut hard, a place that is off by a thousandth of a pixel shows. One through a net has its strokes
      // or its image as fine as the net squeezes them here, and the flat one as the net does on the whole.
      const bool grows = d->picture && d->picture->soft && !d->picture->soft->growth.even();  // two such steps, mixed
      // So it does where grain breaks a hard stop beside a field's pictures.
      const bool grained = d->field && !d->field->grain.is_zero();
      if (d->form && d->rest) EXPECT_LT(rms, 25) << is;
      else EXPECT_LT(rms, grained ? 1.2 : d->form ? .8 : d->picture ? (d->rest ? 2 : grows ? .7 : .5) : .3) << is;
      if (!d->form && !grained) EXPECT_LT(most, grows ? 25 : d->picture ? 20 : 12) << is;  // a blur of hardly a pixel is read from cells about as large
    }
  }
  EXPECT_GT(shown, 200);
}

// A drawing laid flat, and seen from a plane that leans by `pitch`.
struct Leaning {
  static constexpr uint32_t W = 200, H = 120, kFlat = 480, kFine = 3, kEach = 8;
  std::shared_ptr<const scene::PictureContent> content;
  SoftStore soft;
  Cells flat;
  static std::span<const uint8_t> images(const ir::Hash& h) { return testing::scene_images(h); }

  // `as`: other draws that show the same, of which the flat drawing is.
  explicit Leaning(std::span<const scene::Draw2> draws, std::span<const scene::Draw2> as = {}) {
    const auto over_ground = [](std::span<const scene::Draw2> all) {
      auto made = std::make_shared<scene::PictureContent>();
      auto ground = fill({0, 1, 1, 1}, {{-900, -900}, {900, -900}, {900, 900}, {-900, 900}});
      ground.color = {.4f, .3f, .6f, 1};
      made->draws.push_back(ground);
      made->draws.insert(made->draws.end(), all.begin(), all.end());
      made->hash = scene::card_content_hash(made->draws, {});
      return made;
    };
    content = over_ground(draws);
    flat = draw_cells({as.empty() ? content : over_ground(as), {double(kFine), 0, 0, -double(kFine), .5 * kFlat * kFine, .5 * kFlat * kFine}, kFlat * kFine, kFlat * kFine, {true, false, 0}, {}, {}}, images, soft);
  }
  // The plane goes through the eye's axis at a distance where it is seen at its own size there.
  static PlaneMap map_of(double pitch) {
    const double f = 1.2 * W, c = std::cos(pitch), s = std::sin(pitch), turn = .3;
    const PlaneMap::Row X{std::cos(turn), -std::sin(turn), 0}, Y{c * std::sin(turn), c * std::cos(turn), 0}, Z{-s * std::sin(turn), -s * std::cos(turn), -f};
    PlaneMap map;
    for (size_t i = 0; i < 3; ++i) map.w[i] = -Z[i], map.x[i] = f * X[i] - .5 * W * Z[i], map.y[i] = -f * Y[i] - .5 * H * Z[i];
    map.keep = {{map.w[0], map.w[1], map.w[2] - 1}};
    return map;
  }
  // How far it is, rms in 255ths, from many places of each pixel looked up in the flat drawing; `far`: the share of the pixels that
  // are off by more than 6. Values are of encoded colours here; the kernels mix what a pixel's edges part in light.
  double off(double pitch, const std::string& name, double& far) {
    const PlaneMap map = map_of(pitch);
    const auto drawing = plane_drawing(*content, map, {0, 0, W, H}, images);
    EXPECT_TRUE(drawing);
    if (!drawing) return INFINITY;
    const Cells got = draw_cells({drawing->content, {1, 0, 0, 1, 0, 0}, W, H, {true, false, 0}, {}, {}}, images, soft);
    double square = 0;
    int many = 0;
    std::vector<uint8_t> pic;
    for (uint32_t y = 0; y < H; ++y)
      for (uint32_t x = 0; x < W; ++x) {
        std::array<double, 3> sum{};
        for (uint32_t i = 0; i < kEach * kEach; ++i) {
          const double u = x + (i % kEach + .5) / kEach, v = y + (i / kEach + .5) / kEach;
          const PlaneMap::Row a{map.x[0] - u * map.w[0], map.x[1] - u * map.w[1], map.x[2] - u * map.w[2]}, b{map.y[0] - v * map.w[0], map.y[1] - v * map.w[1], map.y[2] - v * map.w[2]};
          const double det = a[0] * b[1] - a[1] * b[0], px = (a[1] * b[2] - a[2] * b[1]) / det, py = (a[2] * b[0] - a[0] * b[2]) / det;
          const auto at = [](double p) { return uint32_t(std::clamp(kFine * (.5 * kFlat + p), 0., double(kFlat * kFine - 1))); };
          for (uint32_t q = 0; q < 3; ++q) sum[q] += flat.at(at(px), at(-py), q);
        }
        double most = 0;
        for (uint32_t q = 0; q < 3; ++q) {
          const double by = (got.at(x, y, q) - sum[q] / (kEach * kEach)) / 257;
          square += by * by, most = std::max(most, std::fabs(by));
        }
        many += most > 6;
        for (uint32_t q = 0; q < 6; ++q) pic.push_back(uint8_t(q < 3 ? got.at(x, y, q) / 257 : sum[q - 3] / (kEach * kEach) / 257));
      }
    if (const char* to = std::getenv("PLD_PLANE_OUT"))
      if (FILE* f = std::fopen((std::string(to) + "/plane-" + name + "-" + std::to_string(int(pitch * 100)) + ".ppm").c_str(), "wb")) {
        std::fprintf(f, "P6 %u %u 255\n", 2 * W, H);
        for (uint32_t y = 0; y < H; ++y)
          for (const size_t half : {size_t(0), size_t(3)})
            for (uint32_t x = 0; x < W; ++x) std::fwrite(pic.data() + 6 * (size_t(y) * W + x) + half, 1, 3, f);
        std::fclose(f);
      }
    far = double(many) / (W * H);
    return std::sqrt(square / (3 * W * H));
  }
};

// Random drawings of every paint, soft edge and net, seen at an angle, against the flat drawing.
TEST(PlaneDraw, APaintIsThatOfThePlaceThatIsSeen) {
  for (uint32_t k = 0; k < 21; ++k) {
    static constexpr std::array names{"gradients", "blurs", "images", "fields", "forms", "edges", "bent"};
    testing::PaintScenes make(900 + k);
    const uint32_t kind = k % 7;
    const auto scene = make.scene("", Leaning::W, Leaning::H, 7, false, false, kind == 1 || kind == 5, kind == 2 || kind >= 5, kind == 3 || kind >= 5, kind == 6, kind >= 4, kind == 5);
    std::vector<scene::Draw2> draws;
    for (const scene::Draw2* d : scene.frame->overlay[0]->draws) draws.push_back(*d);
    Leaning is(draws);
    double level = 0;  // what of it is the flat drawing's, whose pixels are smaller: that of the plane that doesn't lean
    for (const double pitch : {0., .8, 1.15}) {
      double far = 0;
      const double rms = is.off(pitch, std::string(names[kind]) + "-" + std::to_string(k / 7), far);
      if (pitch == 0) level = rms;
      EXPECT_LT(rms, 1.3 * level + (kind == 4 ? 3.5 : .7)) << names[kind] << " " << k / 7 << " at " << pitch << ": " << 100 * far << " % are off by more than 6 of 255";
    }
  }
}

// A drawing painted as a picture and bent on a net that lies on a leaning plane goes through both maps: it is where the drawing
// is whose corners were moved by hand, and its edges are as even.
TEST(PlaneDraw, APictureBentOnALeaningPlaneIsTheDrawingBentByHand) {
  const auto to = [](const testing::Point& p) { return p[0] < 0 ? testing::Point{p[0], p[1]} : testing::Point{1.6 * p[0], p[1] + .4 * p[0]}; };
  std::vector<scene::Draw2> source, moved;
  for (int k = -8; k < 8; ++k) {
    const double x = 6 * k + 1, wide = 4, high = 40 - 2 * std::abs(k);
    auto bar = fill({0, 1, 1, 1, 4}, {{float(x), float(-high)}, {float(x + wide), float(-high)}, {float(x + wide), float(high)}, {float(x), float(high)}});
    bar.color = k % 3 ? scene::Vec4{.9f, .3f, .1f, 1} : scene::Vec4{.1f, .8f, .5f, 1};
    std::vector<scene::Vec2> corners;
    for (const auto& p : bar.geometry.path->points) corners.push_back({float(to({p[0], p[1]})[0]), float(to({p[0], p[1]})[1])});
    auto by_hand = fill({0, 1, 1, 1, 4}, corners);
    by_hand.color = bar.color;
    source.push_back(bar), moved.push_back(by_hand);
  }
  for (const bool net : {true, false})  // and a picture of what was moved by hand
    for (const double sigma : {0., .001}) {
      auto card = fill({0, 1, 1, 1, 4}, {{-60, -60}, {90, -60}, {90, 90}, {-60, 90}});
      if (!net) card = fill({0, 1, 1, 1, 4}, {{-90, -90}, {90, -90}, {90, 90}, {-90, 90}});
      scene::paint_with(card, scene::make_soft_picture(scene::make_picture_content(net ? source : moved), {sigma, sigma}, schema::Interpolation::Encoded, false), {1, 0, 0, 1, 0, 0}, {}, 1, false);
      if (net) card.rest = testing::grid(4, 60, to);
      Leaning is(std::array{card}, moved);
      for (const double pitch : {0., .8, 1.15}) {
        double far = 0;
        const double rms = is.off(pitch, (net ? "bent-" : "whole-") + std::to_string(sigma), far);
        std::printf("[%s] %.3f at %.2f: %.3f of 255 rms, %.1f %% off by more than 6\n", net ? "bent" : "whole", sigma, pitch, rms, 100 * far);
        EXPECT_LT(rms, 2.2) << net << " " << sigma << " at " << pitch;  // with a read for every four cells it is 4.3 on the net and 2.6 without one at .8, their edges ragged
      }
    }
}

// Beside its pictures a field's distance is held: a pixel there meets one colour, however wide it is, flat and leaning, and so do
// the finer ones in it.
TEST(PlaneDraw, AFieldBesideItsPictureHasItsEdgesColour) {
  auto d = fill({0, 1, 1, 1}, {{-230, -230}, {230, -230}, {230, 230}, {-230, 230}});
  scene::FieldUse f;
  f.stops = scene::make_stop_list({{.8f, {.9f, .2f, .1f, 1}}, {.81f, {.1f, .3f, .8f, 1}}}, schema::Interpolation::Encoded, false);
  f.width = f.height = 40, f.place = {1, 0, 0, 1, -20, -20}, f.offset = -22.5, f.softness = 4;
  scene::FieldSet set;
  set.picture = testing::scene_numbers(5), set.weight = 1, set.low = 0, set.high = 40;
  f.sets = {set};
  d.color = {0, 0, 0, 1}, d.paint = scene::PaintKind::Field, d.field = scene::make_field(std::move(f));
  Leaning is(std::span(&d, 1));
  for (const double pitch : {0., .8, 1.15}) {
    double far = 0;
    EXPECT_LT(is.off(pitch, "field", far), 1) << pitch << ": " << 100 * far << " % are off by more than 6 of 255";
  }
  constexpr uint32_t N = Leaning::kFlat, k = Leaning::kFine;
  const Cells flat = draw_cells({is.content, {1, 0, 0, -1, .5 * N, .5 * N}, N, N, {true, false, 0}, {}, {}}, Leaning::images, is.soft);
  double square = 0;
  for (uint32_t i = 0; i < 3 * N * N; ++i) {
    const uint32_t q = i % 3, x = i / 3 % N, y = i / 3 / N;
    double mean = 0;
    for (uint32_t j = 0; j < k * k; ++j) mean += is.flat.at(k * x + j % k, k * y + j / k, q);
    square += std::pow((flat.at(x, y, q) - mean / (k * k)) / 257, 2);
  }
  EXPECT_LT(std::sqrt(square / (3 * N * N)), 1);
}

// A pixel across the edge of a field's pictures has a part where the distance is held and one where it changes: a hard stop close inside
// the edge takes as much of it as lies past that stop, wherever the pixels begin.
TEST(PlaneDraw, AFieldAtItsPicturesEdgeHasTheMeanOfItsPixels) {
  constexpr uint32_t kCells = 12, kEach = 32, N = 24;
  const auto ramp = [] {
    std::vector<uint16_t> v;
    for (uint32_t i = 0; i < 3 * kCells; ++i) v.push_back(uint16_t(std::lround(65535. * (i % kCells) / (kCells - 1))));
    flatbuffers::FlatBufferBuilder b;
    b.Finish(schema::CreateImageData(b, kCells, 3, 0, b.CreateVector(v), 1));
    return std::vector<uint8_t>(b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize());
  }();
  const CpuResources numbers = [&](const ir::Hash&) { return std::span<const uint8_t>(ramp); };
  double most = 0, fair = 0;
  for (const double inside : {.05, .25, .45, .8, 9.6})  // of a cell, and near the other edge
    for (const double from : {5., 5.2, 5.45, 5.7, 5.9})
      for (const bool upright : {false, true}) {
        scene::FieldUse f;
        f.stops = scene::make_stop_list({{.5f, {1, 1, 1, 1}}, {.5f, {0, 0, 0, 1}}}, schema::Interpolation::Encoded, false);
        f.width = kCells, f.height = 3, f.offset = -.5 - inside, f.softness = 0;
        f.place = upright ? scene::Affine2d{0, .9, -.9, 0, 3, from} : scene::Affine2d{.9, 0, 0, .9, from, 3};
        scene::FieldSet set;
        set.picture = testing::scene_numbers(0), set.weight = 1, set.low = 0, set.high = kCells - 1;
        f.sets = {set};
        auto d = fill({0, 1, 1, 1}, {{-9, -9}, {99, -9}, {99, 99}, {-9, 99}});
        d.color = {0, 0, 0, 1}, d.paint = scene::PaintKind::Field, d.field = scene::make_field(std::move(f));
        auto made = std::make_shared<scene::PictureContent>();
        made->draws.push_back(d), made->hash = scene::card_content_hash(made->draws, {});
        SoftStore soft;
        const auto draw = [&](uint32_t k) { return draw_cells({made, {double(k), 0, 0, double(k), 0, 0}, N * k, N * k, {true, false, 0}, {}, {}}, numbers, soft); };
        const Cells got = draw(1), fine = draw(kEach);
        double low = 255, high = 0;
        for (uint32_t i = 0; i < N * N; ++i) {
          double mean = 0;
          for (uint32_t j = 0; j < kEach * kEach; ++j) mean += fine.at(kEach * (i % N) + j % kEach, kEach * (i / N) + j / kEach, 0) / 257. / (kEach * kEach);
          const double off = std::fabs(got.at(i % N, i / N, 0) / 257. - mean);
          most = std::max(most, off), low = std::min(low, mean), high = std::max(high, mean);
          EXPECT_LT(off, 4) << inside << " from " << from << (upright ? ", upright" : "") << ", pixel " << i % N << " " << i / N << ": " << got.at(i % N, i / N, 0) / 257. << " for " << mean;
        }
        fair = std::max(fair, 255 - (high - low));
      }
  EXPECT_LT(fair, 1);  // both colours are seen in every one
  std::printf("a field at its picture's edge: %.2f of 255 at most\n", most);
}

// The tiles that a net names (CREASES_*) hold every pixel that shows more than one place of the drawing, on a plane too, and not many others.
TEST(PlaneDraw, APixelOfSeveralPlacesLiesInATileThatItsNetNames) {
  constexpr uint32_t W = Leaning::W, H = Leaning::H;
  for (const double pitch : {-1., 0., .8, 1.15}) {  // below 0: on no plane
    int several = 0, creased = 0, tiles = 0, beside = 0;
    for (uint32_t k = 0; k < 40; ++k) {
      testing::PaintScenes make(300 + k);
      const auto scene = make.scene("", W, H, 8, false, false, false, true, true, true, k % 2, false);
      scene::PictureContent content;
      for (const scene::Draw2* d : scene.frame->overlay[0]->draws) content.draws.push_back(*d);
      content.hash = scene::card_content_hash(content.draws, {});
      const auto drawing = pitch < 0 ? std::nullopt : plane_drawing(content, Leaning::map_of(pitch), {0, 0, W, H}, Leaning::images);
      SoftStore soft;
      for (const scene::Draw2& d : drawing ? drawing->content->draws : content.draws) {
        Placed placed;
        const Paint p = paint_draw(d, pitch < 0 ? scene::Affine2d{1, 0, 0, -1, .5 * W, .5 * H} : scene::Affine2d{1, 0, 0, 1, 0, 0}, W, H, Leaning::images, soft, placed);
        if (!p.net) continue;
        const PlacedNet& net = placed.nets.placed.at(p.net - 1);
        ASSERT_EQ(net.leans, pitch >= 0);
        if (net.leans && !net.within) continue;
        std::array<bool, (W + 15) / 16 * ((H + 15) / 16)> some{};
        for (uint32_t y = 0; y < H; ++y)
          for (uint32_t x = 0; x < W; ++x) {
            const RestPlaces at = net.leans ? RestPlaces(plane_at(net.words, float(x), float(y)), true, placed.nets.placed.at(net.within - 1).words) : RestPlaces({float(x), float(y)}, false, net.words);
            if (at.parts() == 1 && at.size(0) == 1) continue;
            ++several, some[y / 16 * ((W + 15) / 16) + x / 16] = true;
            ASSERT_TRUE(net.creased_in(net.creases, x / 16, y / 16, x / 16, y / 16)) << k << " at " << x << " " << y;
          }
        for (uint32_t t = 0; t < some.size(); ++t) {
          const uint32_t x = t % ((W + 15) / 16), y = t / ((W + 15) / 16);
          const bool named = net.creased_in(net.creases, x, y, x, y);
          creased += named, beside += named && !some[t], ++tiles;
        }
      }
    }
    std::printf("[creases] at %.2f: %d pixels of several places; %d of %d tiles are named, %d of them without such a pixel\n", pitch, several, creased, tiles, beside);
    EXPECT_GT(several, 5000);
    EXPECT_LT(creased, tiles / 2);
  }
}

// A shadow's edge is as wide as the root of what a pixel covers of the drawing, however much that is, and whole.
TEST(PlaneDraw, AShadowsEdgeIsAsWideAsItsPixelCoversFarOff) {
  using Shape = scene::FormPiece::Shape;
  constexpr double f = 240, half = 3000, radius = 150;
  scene::FormUse form;
  form.form = scene::make_form(0, {{.shape = Shape::Swell, .from = {9e5, 9e5, 0, 1}, .to = {9e5, 9e5, 0, 1}}}), form.base = {0, 0, 0, 1};
  scene::FormLight sun;
  sun.stops = scene::make_stop_list({{0, {1, 1, 1, 1}}, {1, {1, 1, 1, 1}}}, schema::Interpolation::Encoded, false), sun.far = true, sun.lamp = {0, 0, 1}, sun.softness = 1, sun.shadowed = 1;
  form.lights = {sun}, form.shadow_reach = 5;
  form.casters.push_back({scene::make_form(0, {{.shape = Shape::Capsule, .from = {0, -2 * half, 5000, radius}, .to = {0, 2 * half, 5000, radius}, .flat = 1}}), {1, 0, 0, 1, 0, 0}, 0, 1});
  auto d = fill({0, 1, 1, 1}, {{-half, -half}, {half, -half}, {half, half}, {-half, half}});
  d.color = {0, 0, 0, 1}, d.paint = scene::PaintKind::Form, d.form = scene::make_form_use(std::move(form));
  scene::PictureContent content;
  content.draws = {d}, content.hash = scene::card_content_hash(content.draws, {});
  const double c = std::cos(1.4), s = std::sin(1.4);
  constexpr uint32_t W = 200, H = 120;
  PlaneMap map;  // the drawing's y goes away from the eye
  const PlaneMap::Row X{1, 0, 0}, Y{0, c, 0}, Z{0, -s, -f};
  for (size_t i = 0; i < 3; ++i) map.w[i] = -Z[i], map.x[i] = f * X[i] - .5 * W * Z[i], map.y[i] = -f * Y[i] - .5 * H * Z[i];
  map.keep = {{map.w[0], map.w[1], map.w[2] - 1}};
  const auto images = [](const ir::Hash&) { return std::span<const uint8_t>{}; };
  const auto drawing = plane_drawing(content, map, {0, 0, W, H}, images);
  ASSERT_TRUE(drawing);
  SoftStore soft;
  const Cells got = draw_cells({drawing->content, {1, 0, 0, 1, 0, 0}, W, H, {true, false, 0}, {}, {}}, images, soft);
  double most = 0, widest = 0;
  int between = 0;
  for (uint32_t y = 22; y < H; ++y) {
    const double v = .5 * H - y - .5, at = v * f / (f * c - v * s), w = f + s * at, across = w / f, wide = std::sqrt(across * w * w / (f * f * c));
    widest = std::max(widest, wide / across);
    for (uint32_t x = 0; x < W; ++x) {
      const double off = std::fabs(across * (x + .5 - .5 * W)), dark = std::clamp((radius - off) / wide + .5, 0., 1.);
      between += dark > .1 && dark < .9;
      most = std::max(most, std::fabs(got.at(x, y, 0) / 65535. - (1 - dark)));
    }
  }
  EXPECT_LT(most, .02);
  EXPECT_GT(widest, 5);  // pixels
  EXPECT_GT(between, 100);
}

// Light on strokes, and what throws a shadow on them, is averaged over what a pixel spans of the plane.
TEST(PlaneDraw, LitStrokesAreThoseOfThePlaceThatIsSeen) {
  for (uint32_t variant = 0; variant < 18; ++variant) {
    Leaning is(std::array{testing::lit_strokes(variant, 50)});
    double level = 0;
    for (const double pitch : {0., .8, 1.15}) {
      double far = 0;
      const double rms = is.off(pitch, "strokes-" + std::to_string(variant), far);
      if (pitch == 0) level = rms;
      std::printf("[strokes] %2u at %.2f: %.3f of 255 rms, %.1f %% off by more than 6\n", variant, pitch, rms, 100 * far);
      EXPECT_LT(rms, 1.3 * level + 3.5) << variant << " at " << pitch;
    }
  }
}

// The shadow of what lies flat over a drawing, finer than a pixel spans of the plane, is averaged over that: a fence of thin bars under a
// lamp far away, under one near by, and with an end to its shadow, over what is itself in relief.
TEST(PlaneDraw, AFinePicturesShadowIsAveragedOverAPixel) {
  using Shape = scene::FormPiece::Shape;
  scene::PictureContent bars;
  for (int k = -30; k < 30; ++k) {
    auto d = fill({0, 1, 1, 1}, {{3.f * k, -90}, {3.f * k + 1.3f, -90}, {3.f * k + 1.3f, 90}, {3.f * k, 90}});
    d.color = {0, 0, 0, 1}, bars.draws.push_back(d);
  }
  const auto soft = scene::make_soft_picture(scene::make_picture_content(std::move(bars.draws)), {.05, .05}, schema::Interpolation::Encoded, true).picture;
  for (uint32_t variant = 0; variant < 4; ++variant) {
    scene::FormUse f;
    f.form = scene::make_form(0, {{.shape = Shape::Swell, .from = {10, 5, 3, 60}, .to = {10, 5, 3, 60}}}), f.base = {0, 0, 0, 1};
    scene::FormLight sun;
    sun.stops = scene::make_stop_list({{0, {1, 1, 1, 1}}, {1, {1, 1, 1, 1}}}, schema::Interpolation::Encoded, false);
    sun.far = variant != 1, sun.lamp = sun.far ? std::array{.3, .2, .93} : std::array{20., 30., 160.}, sun.softness = 1, sun.shadowed = 1;
    f.lights = {sun};
    auto by = std::make_shared<scene::PictureUse>();
    by->soft = soft, by->tinted = true, by->place = {.96, .28, -.28, .96, 0, 0};
    scene::FormCaster fence;
    fence.picture = std::move(by), fence.rise = 5, fence.lies = variant == 3, fence.far = variant >= 2 ? 4 : 0;
    f.casters = {fence};
    auto d = fill({0, 1, 1, 1}, {{-900, -900}, {900, -900}, {900, 900}, {-900, 900}});
    d.color = {0, 0, 0, 1}, d.paint = scene::PaintKind::Form, d.form = scene::make_form_use(std::move(f));
    Leaning is(std::array{d});
    double level = 0;
    for (const double pitch : {0., .8, 1.15}) {
      double far = 0;
      const double rms = is.off(pitch, "fence-" + std::to_string(variant), far);
      if (pitch == 0) level = rms;
      std::printf("[fence] %u at %.2f: %.3f of 255 rms, %.1f %% off by more than 6\n", variant, pitch, rms, 100 * far);
      EXPECT_LT(rms, 1.3 * level + 2) << variant << " at " << pitch;
    }
  }
}
}  // namespace
}  // namespace palladion::render::coverage2d
