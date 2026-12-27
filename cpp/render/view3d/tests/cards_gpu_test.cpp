// Cards read as pictures (card_pictures.h) on a GPU: frames of cards that stand still and that change, over, under and
// between surfaces, against the same frames with the cards drawn from their paths, and both against the picture that a
// frame of eight times as many pixels each way has where each of this one's lies. A pixel's edges are averaged as light by
// the paths and as encoded values within a picture, as in a flat drawing, so what is exact is all that lies between the two.
#include <array>
#include <chrono>
#include <cmath>
#include <numbers>

#include "palladion/gpu/testkit.h"
#include "raster_frames.h"

namespace palladion::render::view3d::raster_test {
namespace {
namespace tk = gpu::testkit;
constexpr U kFine = 8;  // pixels each way
constexpr U kInstants = 32;
struct Exact {
  float lo = 0, hi = 0;
};

struct Shot {
  enum Which { Kept, Drawn, Both } which = Both;
  U cards = 12;
  bool surfaces = true, glass = false;
  U pile = 0;         // cards over one another in one place, each letting some light through
  bool turned = false;  // in their own plane; those that change are then drawn from their paths
  U width = 192, height = 108;
  enum Case { Usual, OnePlane, OutOfRange, Wide, Crowded, Leaning, Away, Past, Turning, Pane, Plane, Floor, Crossing, Paved, Lines, Standing, Fan } what = Usual;  // of it alone, below
  double yaw = 0;      // of the camera, about the scene's middle, and of the cards with it
  bool ortho = false;
  U steps = 1;         // of the shutter, in which every third card stands and the others go
  float way = 0;       // so many px, each in its own direction
  bool back = false;   // and back again
  bool dolly = false;  // and the camera comes nearer
  int instant = -1;    // of the steps, this one alone
  U fine = kFine;
  bool carried = false;  // solid things that go as a card between them does, one before it and one behind
  bool pane = false;     // and glass behind that card, or 6 mm before the one that leans
  bool overlay = false;  // another one in each eighth of the shutter
  double lean = 0, spin = 0;  // degrees: of Plane, away from the picture, and before that about its own middle
  bool crowd = false;         // more on it in one tile than the front passes take
  float sight = 100;          // as far as the camera sees
  double spins = 0;    // evenly, so far within the shutter, those cards that go
  double within = 1e9;  // its rms from the long exposure, where the paths' own says too little
};

scene::Draw2 shape(const std::vector<std::vector<scene::Vec2>>& loops, scene::Vec4 colour, float opacity = 1) {
  scene::Draw2 d;
  std::vector<std::uint8_t> verbs;
  std::vector<scene::Vec2> points;
  for (const auto& loop : loops) {
    for (std::size_t i = 0; i < loop.size(); ++i) verbs.push_back(i ? 1 : 0), points.push_back(loop[i]);
    verbs.push_back(4);
  }
  d.geometry = scene::GeometryRef::generated(scene::make_path32(verbs, points));
  d.transform = {1, 0, 0, 1, 0, 0};
  d.color = colour, d.opacity = opacity;
  return d;
}
std::vector<scene::Vec2> round(float x, float y, float r, U sides = 40, float star = 1) {
  std::vector<scene::Vec2> out;
  for (U i = 0; i < sides; ++i) {
    const float a = 2 * std::numbers::pi_v<float> * float(i) / float(sides), k = i % 2 ? r * star : r;
    out.push_back({x + k * std::cos(a), y + k * std::sin(a)});
  }
  return out;
}
std::vector<scene::Vec2> box(float x0, float y0, float x1, float y1) { return {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}; }

// Of five looks: a disc with a hole under a star, hairlines at every slope, a panel that hides all behind it, letters, and
// one large shape that lets light through.
std::vector<scene::Draw2> content(U k) {
  const scene::Vec4 a{.92f, .35f + .05f * float(k % 7), .2f, 1}, b{.2f, .55f, .9f, 1}, c{.98f, .95f, .85f, 1};
  switch (k % 5) {
    case 0: {
      auto ring = shape({round(0, 0, .8f), round(.1f, 0, .45f)}, a);
      ring.fill_rule = schema::FillRule::EvenOdd;
      return {ring, shape({round(.3f, .2f, .5f, 14, .4f)}, b)};
    }
    case 1: {
      std::vector<scene::Draw2> out;
      for (U i = 0; i < 11; ++i) {
        const float t = std::numbers::pi_v<float> * float(i) / 11, x = std::cos(t), y = std::sin(t);
        const float half = .004f + .002f * float(i % 4), u = -y * half, w = x * half;
        out.push_back(shape({{{-x - u, -y - w}, {x - u, y - w}, {x + u, y + w}, {-x + u, -y + w}}}, i % 2 ? c : a));
      }
      return out;
    }
    case 2: return {shape({box(-1.3f, -.9f, 1.3f, .9f)}, {.12f, .14f, .2f, 1}), shape({round(-.5f, 0, .5f)}, b), shape({box(.2f, -.6f, 1.1f, -.5f)}, c), shape({box(.2f, -.4f, .9f, -.37f)}, c)};
    case 3: {
      std::vector<scene::Draw2> out;
      for (U i = 0; i < 24; ++i) {
        const float x = -1 + .25f * float(i % 8), y = .4f - .4f * float(i / 8), s = .2f;
        out.push_back(i % 3 ? shape({{{x, y}, {x + s, y}, {x + s, y + .25f * s}, {x + .3f * s, y + .25f * s}, {x + .3f * s, y + 1.4f * s}, {x, y + 1.4f * s}}}, c)
                            : shape({{{x, y}, {x + .45f * s, y + 1.4f * s}, {x + .9f * s, y}, {x + .65f * s, y}, {x + .45f * s, y + .8f * s}, {x + .25f * s, y}}}, c));
      }
      return out;
    }
    default: return {shape({round(0, 0, 1.4f, 60)}, {.3f, .8f, .5f, 1}, .35f)};
  }
}

std::shared_ptr<const scene::FrameDescription> describe(const Meshes& meshes, const Shot& s) {
  scene::DescriptionBuilder b;
  scene::View v;
  v.background = {.13f, .27f, .41f};
  v.frame_size = {8.f * float(s.width) / float(s.height), 8.f};
  const float yc = float(std::cos(s.yaw)), ys = float(std::sin(s.yaw));
  for (U k = s.instant < 0 ? 0 : U(s.instant); k < (s.instant < 0 ? s.dolly ? s.steps : 1 : U(s.instant) + 1); ++k)
    v.steps.push_back({{yc, 0, ys, 0, 0, 1, 0, 0, -ys, 0, yc, 0, 0, 0, -9 + .25f * (s.dolly ? (float(k) + .5f) / float(s.steps) : 0.f), 1}, s.ortho ? schema::Projection::Orthographic : schema::Projection::Perspective, .9f, 8.f, .1f, s.sight});
  // A place in front of the camera, in the scene.
  const auto faced = [&](float c, float q, float flip, float x, float y, float z) {
    return scene::Mat4{flip * c * yc, flip * q, -flip * c * ys, 0, -q * yc, c, q * ys, 0, ys, 0, yc, 0, x * yc + z * ys, y, z * yc - x * ys, 1};
  };
  b.view(v);
  const auto put = [&](const ir::Hash& mesh, float x, float y, float z, float size, float turn, scene::Vec4 colour, bool glass = false) {
    scene::Draw3 d;
    const float c = std::cos(turn) * size, q = std::sin(turn) * size;
    d.mesh = mesh;
    d.model = {scene::Mat4{c, q, 0, 0, -q * .8f, c * .8f, .6f * size, 0, q * .6f, -c * .6f, .8f * size, 0, x, y, z, 1}};
    d.domain = schema::RadiometricDomain::DisplayReferred;
    d.material = {colour, 0, .45f, {}};
    d.translucent = glass;
    b.draw3(d);
  };
  if (s.carried) {
    const float unit = s.way * 9 * .966f / float(s.height);
    // Straight on, so that all of its edges go with the card's.
    const auto plate = [&](float x, float y, float z, float half, scene::Vec4 colour) {
      scene::Draw3 d;
      d.mesh = meshes.cube;
      for (U i = s.instant < 0 ? 0 : U(s.instant); i < (s.instant < 0 ? s.steps : U(s.instant) + 1); ++i)
        d.model.push_back(scene::Mat4{half, 0, 0, 0, 0, half, 0, 0, 0, 0, .05f, 0, x + unit * (1 - z / 9) * (float(i) + .5f) / float(s.steps), y, z, 1});
      d.domain = schema::RadiometricDomain::DisplayReferred;
      d.material = {colour, 0, .45f, {}};
      b.draw3(d);
    };
    plate(-1.1f, .5f, .6f, .6f, {.95f, .9f, .8f, 1});
    plate(1.2f, -.4f, -.6f, 1.1f, {.95f, .5f, .1f, 1});
    if (s.pane) {
      scene::Draw3 d;
      d.mesh = meshes.cube, d.model = {scene::Mat4{1.8f, 0, 0, 0, 0, 1.4f, 0, 0, 0, 0, .01f, 0, 0, 0, -.3f, 1}};
      d.domain = schema::RadiometricDomain::DisplayReferred, d.material = {{.2f, .9f, .5f, .5f}, 0, .45f, {}}, d.translucent = true;
      b.draw3(d);
    }
    for (U k : {2u, 0u}) {
      std::vector<scene::Mat4> plane;
      for (U i = s.instant < 0 ? 0 : U(s.instant); i < (s.instant < 0 ? s.steps : U(s.instant) + 1); ++i) plane.push_back(faced(1, 0, 1, (k ? 0 : 1.2f) + unit * (float(i) + .5f) / float(s.steps), 0, k ? 0 : .3f));
      b.card(std::move(plane), schema::RadiometricDomain::DisplayReferred, content(k), 700 + k, true);
    }
  }
  if (s.overlay)
    for (U k = 0; k < 8; ++k) {
      if (s.instant >= 0 && k != U(s.instant) * 8 / s.steps) continue;
      scene::Draw2 d;
      d.opacity = 1 - .01f * float(k);
      b.overlay_step({d});
    }
  if (s.surfaces) {
    put(meshes.cube, -2.2f, .6f, 0, 1.1f, .4f, {.8f, .3f, .2f, 1});
    put(meshes.cube, 2.4f, -.8f, .4f, 1.2f, 1.1f, {.2f, .7f, .4f, 1});
  }
  if (s.glass) put(meshes.cube, .4f, .2f, 1, 1.3f, .3f, {.5f, .6f, .9f, .4f}, true);
  const auto card = [&](U k, float x, float y, float z, float size, float turn) {
    const float flip = k % 7 == 3 ? -1.f : 1.f;
    std::vector<scene::Mat4> plane;
    const float unit = s.way * (9 - z) * .966f / float(s.height), at = 1.7f * float(k);  // a px there, .966 = 2 tan(.45)
    const bool goes = s.way > 0 && k % 3;
    for (U i = s.instant < 0 ? 0 : U(s.instant); i < (s.instant < 0 ? goes ? s.steps : 1 : U(s.instant) + 1); ++i) {
      const float along = (float(i) + .5f) / float(s.steps), t = goes ? s.back ? std::sin(std::numbers::pi_v<float> * along) : along : 0;
      const float now = turn + (goes ? float(s.spins) * along : 0);
      plane.push_back(faced(size * std::cos(now), size * std::sin(now), flip, x + t * unit * std::cos(at), y + t * unit * std::sin(at), z));
    }
    b.card(std::move(plane), schema::RadiometricDomain::DisplayReferred, content(k), 100 + k,
           s.which == Shot::Kept || (s.which == Shot::Both && k % 2));
  };
  for (U k = 0; k < s.cards; ++k) {
    const float a = 2.4f * float(k), r = 4.6f * std::sqrt((float(k) + .3f) / float(s.cards));  // some past the frame's edge
    card(k, 1.5f * r * std::cos(a), .8f * r * std::sin(a), -3 + 5.5f * float(k * 7 % 16) / 16, .55f + .35f * float(k % 3), s.turned ? .3f + .4f * float(k) : 0);
  }
  const auto place = [&](std::vector<scene::Draw2> draws, float x, float y, float z, bool still) {
    b.card({faced(1, 0, 1, x, y, z)}, schema::RadiometricDomain::DisplayReferred, std::move(draws), 500, still);
  };
  const auto plain = [](float x0, float y0, float x1, float y1, scene::Vec4 colour) { return std::vector{shape({box(x0, y0, x1, y1)}, colour)}; };
  switch (s.what) {
    case Shot::Usual: break;
    case Shot::OnePlane:  // each over those before it: cards that hide what is behind, and one of letters on them
      for (U k = 0; k < 14; ++k) {
        const float at = -4 + .55f * float(k);
        place(plain(-1.1f, -1.3f, 1.1f, 1.3f, {.1f + .06f * float(k), .8f - .05f * float(k), k % 2 ? .9f : .2f, 1}), at, .13f * float(k % 5), .7f, k % 3 == 0);
        if (k % 4 == 1) place(content(3), at, .2f, .7f, k % 8 == 1);
      }
      break;
    case Shot::Leaning:  // a floor, whose middle is farther off than the camera sees, and one that faces it
      b.card({{1, 0, 0, 0, 0, .3f, .954f, 0, 0, -.954f, .3f, 0, 0, 0, -93, 1}}, schema::RadiometricDomain::DisplayReferred, plain(-3, -20, 3, 60, {.7f, .4f, .2f, 1}), 501, true);
      place(content(0), .5f, 0, 0, false);
      break;
    case Shot::Plane:
    case Shot::Floor:
    case Shot::Crossing: {  // a chequered drawing with lines and letters on it, another that lies in its plane, and what stands on it
      const auto leaning = [&](double lean, double spin, scene::Vec3 at, std::vector<scene::Draw2> draws, U entity) {
        const double a = lean * std::numbers::pi / 180, t = spin * std::numbers::pi / 180, ca = std::cos(a), sa = std::sin(a), ct = std::cos(t), st = std::sin(t);
        b.card({{float(ct), float(st * ca), float(-st * sa), 0, float(-st), float(ct * ca), float(-ct * sa), 0, 0, float(sa), float(ca), 0, at[0], at[1], at[2], 1}},
               schema::RadiometricDomain::DisplayReferred, std::move(draws), entity, true);
      };
      const float half = s.what == Shot::Floor ? 12 : 3;
      std::vector<std::vector<scene::Vec2>> squares;
      for (int y = 0; y < 16; ++y)
        for (int x = y % 2; x < 16; x += 2) squares.push_back(box(half * (x / 8.f - 1), half * (y / 8.f - 1), half * ((x + 1) / 8.f - 1), half * ((y + 1) / 8.f - 1)));
      std::vector<scene::Draw2> draws{shape({box(-half, -half, half, half)}, {.85f, .8f, .7f, 1}), shape(squares, {.25f, .3f, .45f, 1})};
      for (int k = 0; k < 12; ++k) draws.push_back(shape({box(-half, half * (k / 6.f - .97f), half, half * (k / 6.f - .97f) + .006f + .004f * float(k % 4))}, {.9f, .3f, .1f, 1}));
      if (s.crowd)
        for (U k = 0; k < 700; ++k) draws.push_back(shape({round(-1 + .01f * float(k % 25), -.4f + .01f * float(k / 25), .03f, 6)}, {.9f, .3f + .001f * float(k), .3f, 1}, .3f));
      auto letters = content(3);
      const scene::Vec3 at = s.what == Shot::Floor ? scene::Vec3{0, -1.6f, -6} : scene::Vec3{0, 0, s.way > 0 && s.what == Shot::Plane ? -5.f : 0.f};  // with a shutter behind the others
      const double lean = s.what == Shot::Floor ? 90 : s.lean;
      leaning(lean, s.spin, at, std::move(draws), 510);
      leaning(lean, s.spin, at, std::move(letters), 511);  // in one plane
      if (s.pane) {
        const double a = lean * std::numbers::pi / 180, t = s.spin * std::numbers::pi / 180, ca = std::cos(a), sa = std::sin(a), ct = std::cos(t), st = std::sin(t);
        scene::Draw3 d;  // turned as the card, .4 mm thick
        d.mesh = meshes.cube;
        d.model = {scene::Mat4{float(ct), float(st * ca), float(-st * sa), 0, float(-st), float(ct * ca), float(-ct * sa), 0, 0, float(sa * 2e-4), float(ca * 2e-4), 0, at[0], float(at[1] + sa * .006), float(at[2] + ca * .006), 1}};
        d.domain = schema::RadiometricDomain::DisplayReferred, d.material = {{.2f, .9f, .5f, .5f}, 0, .45f, {}}, d.translucent = true;
        b.draw3(d);
      }
      if (s.what == Shot::Crossing) leaning(-s.lean, s.spin + 20, {.4f, 0, .2f}, content(0), 512), leaning(s.lean, 0, {0, 0, -.4f}, content(4), 513);
      place(content(0), 1.5f, .6f, .5f, true);
      break;
    }
    case Shot::Standing:  // on a floor to the horizon, upright and turned, their feet a hair in it, with letters lying on it
    case Shot::Fan: {     // or 40 at as many angles, all about the solid things
      const auto at = [&](scene::Vec3 x, scene::Vec3 y, scene::Vec3 o, std::vector<scene::Draw2> draws, U entity) {
        b.card({{x[0], x[1], x[2], 0, y[0], y[1], y[2], 0, x[1] * y[2] - x[2] * y[1], x[2] * y[0] - x[0] * y[2], x[0] * y[1] - x[1] * y[0], 0, o[0], o[1], o[2], 1}},
               schema::RadiometricDomain::DisplayReferred, std::move(draws), entity, false);
      };
      if (s.what == Shot::Fan) {
        for (U k = 0; k < 40; ++k) {
          const float a = .9f * float(k), c = .8f * std::cos(a), q = .8f * std::sin(a);
          at({c, 0, q}, {0, .8f, 0}, {-4.4f + 1.2f * float(k % 8), -2 + float(k / 8), -1 + .7f * float(k * 5 % 7)}, content(k % 5 == 1 ? 3 : k), 540 + k);
        }
        break;
      }
      std::vector<std::vector<scene::Vec2>> squares;
      for (int y = -12; y < 12; ++y)
        for (int x = -12 + (y & 1); x < 12; x += 2) squares.push_back(box(float(x), float(y), float(x + 1), float(y + 1)));
      at({1, 0, 0}, {0, 0, -1}, {0, -1.6f, -4}, {shape({box(-200, -200, 200, 200)}, {.75f, .7f, .6f, 1}), shape(squares, {.3f, .35f, .5f, 1})}, 530);
      at({1, 0, 0}, {0, 0, -1}, {1, -1.6f, 1}, content(3), 531);
      for (U k = 0; k < 7; ++k) {
        const float a = k % 2 ? 0 : .35f * float(k) - .8f, c = std::cos(a), q = std::sin(a);
        std::vector<scene::Draw2> draws{shape({box(-.8f, 0, .8f, 2)}, {.2f + .1f * float(k), .3f, .8f - .1f * float(k), 1}, k == 5 ? .5f : 1.f)};
        for (auto& d : content(k)) d.transform = {.6f, 0, 0, .6f, 0, 1.1f}, draws.push_back(std::move(d));
        at({c, 0, q}, {0, 1, 0}, {-3.9f + 1.3f * float(k), -1.601f, -2.5f + 1.1f * float(k * 3 % 4)}, std::move(draws), 532 + k);
      }
      break;
    }
    case Shot::Paved:    // a floor from behind the camera to the horizon: light stones with dark joints, each a draw,
    case Shot::Lines: {  // or 200 lines each way
      const float r = float(s.spin * std::numbers::pi / 180), c = std::cos(r), q = std::sin(r);
      std::vector<scene::Draw2> draws;
      if (s.what == Shot::Paved) {
        draws.push_back(shape({box(-40, -40, 40, 40)}, {.2f, .19f, .18f, 1}));
        for (int y = -40; y < 40; ++y)
          for (int x = -40; x < 40; ++x) {
            const float a = float(x) + (y % 2 ? .5f : 0.f), b = float(y), tone = .04f * float((x * 7 + y * 13) & 3);
            draws.push_back(shape({box(a + .012f, b + .012f, a + .988f, b + .988f)}, {.86f - tone, .82f - tone, .74f - tone, 1}));
          }
      } else {
        for (int k = 0; k <= 200; ++k) {
          const float at = -50 + .5f * float(k), half = k % 10 ? .012f : .03f;
          for (const bool across : {false, true}) {
            draws.push_back(across ? shape({box(-50, at - half, 50, at + half)}, {.95f, .9f, .8f, 1}) : shape({box(at - half, -50, at + half, 50)}, {.95f, .9f, .8f, 1}));
          }
        }
      }
      b.card({{c, 0, -q, 0, -q, 0, -c, 0, 0, 1, 0, 0, .3f, -1.6f, 6, 1}}, schema::RadiometricDomain::DisplayReferred, std::move(draws), 520, false);
      break;
    }
    case Shot::OutOfRange:
      for (const float z : {8.95f, 9.5f, -95.f})
        for (const bool still : {false, true}) place(content(still ? 4 : 0), 0, 0, z, still);
      break;
    case Shot::Wide: {
      auto draws = plain(-190, -3, 190, 3, {.15f, .2f, .4f, 1});
      for (int k = -9; k <= 9; ++k) draws.push_back(shape({round(20.f * float(k) + 1.3f, .1f * float(k), 2, 14, .5f)}, {.9f, .7f, .3f, 1}));
      place(std::move(draws), 0, 0, 0, false);
      break;
    }
    case Shot::Pane: {  // so little before a card that halves of the depth hold no difference
      place(content(2), 0, 0, 0, true);
      scene::Draw3 d;
      d.mesh = meshes.cube, d.model = {scene::Mat4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, .0005f, 0, .3f, .2f, .002f, 1}};
      d.domain = schema::RadiometricDomain::DisplayReferred, d.material = {{.9f, .3f, .2f, .5f}, 0, .45f, {}}, d.translucent = true;
      b.draw3(d);
      break;
    }
    case Shot::Away:  // they go, and never come into view
      for (const bool still : {false, true}) {
        std::vector<scene::Mat4> plane;
        for (U i = s.instant < 0 ? 0 : U(s.instant); i < (s.instant < 0 ? s.steps : U(s.instant) + 1); ++i) plane.push_back(faced(1, 0, 1, 60 + 2 * (float(i) + .5f) / float(s.steps), 0, 0));
        b.card(std::move(plane), schema::RadiometricDomain::DisplayReferred, content(still ? 4 : 0), 503, still);
      }
      break;
    case Shot::Past: {  // it flies by the camera: seen at a quarter and at three, and behind it at the end
      std::vector<scene::Mat4> plane;
      for (U i = s.instant < 0 ? 0 : U(s.instant); i < (s.instant < 0 ? s.steps : U(s.instant) + 1); ++i)
        plane.push_back(faced(.3f, 0, 1, .5f, .3f, 4 + 5.6f * (float(i) + .5f) / float(s.steps)));
      b.card(std::move(plane), schema::RadiometricDomain::DisplayReferred, content(3), 503, false);
      break;
    }
    case Shot::Turning: {  // a kept one of two scales that starts to turn: only while it is upright can it be read as a picture
      std::vector<scene::Mat4> plane;
      for (U i = s.instant < 0 ? 0 : U(s.instant); i < (s.instant < 0 ? s.steps : U(s.instant) + 1); ++i) {
        const float t = std::max(0.f, (float(i) + .5f) / float(s.steps) - .5f), c = std::cos(.3f * t), q = std::sin(.3f * t);
        plane.push_back({1.6f * c, 1.6f * q, 0, 0, -.7f * q, .7f * c, 0, 0, 0, 0, 1, 0, 0, 0, .5f, 1});
      }
      b.card(std::move(plane), schema::RadiometricDomain::DisplayReferred, content(3), 502, true);
      break;
    }
    case Shot::Crowded: {  // more in one tile than the front passes take
      std::vector<scene::Draw2> draws;
      for (U k = 0; k < 700; ++k) draws.push_back(shape({round(.02f * float(k % 25), .02f * float(k / 25), .03f, 6)}, {.9f, .3f + .001f * float(k), .3f, 1}, .3f));
      place(std::move(draws), 0, 0, 0, false);
    }
  }
  for (U k = 0; k < s.pile; ++k) card(4 + 5 * k, .06f * float(k), -.04f * float(k), .1f * float(k * 5 % 11), .8f, 0);
  return b.finish();
}

double linear_of(double e) { return e <= .04045 ? e / 12.92 : std::pow((e + .055) / 1.055, 2.4); }
double encoded_of(double l) { return l <= .0031308 ? 12.92 * l : 1.055 * std::pow(l, 1 / 2.4) - .055; }

struct Off {
  double rms = 0, most = 0;
  std::size_t far = 0;  // values more than 12 of 255 off
  U x = 0, y = 0;
};
double apart(double a, const Exact& b) { return std::max({0., a - b.hi, b.lo - a}); }
double apart(double a, std::uint8_t b) { return std::abs(a - b); }
template <class T>
Off off(const std::vector<std::uint8_t>& a, const std::vector<T>& b, U width) {
  Off o;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (i % 4 == 3) continue;
    const double by = apart(a[i], b[i]);
    o.rms += by * by, o.far += by > 12;
    if (by > o.most) o.most = by, o.x = U(i / 4 % width), o.y = U(i / 4 / width);
  }
  o.rms = std::sqrt(o.rms / (.75 * double(a.size())));
  return o;
}

struct Drawer {
  gpu::Device& d;
  const Meshes& meshes;
  TestStore store;
  std::shared_ptr<const RegistrySnapshot> reg = registry(false);
  std::shared_ptr<const Pipelines> pl;
  std::multiset<std::string> ran;
  Drawer(gpu::Device& device, const Meshes& m) : d(device), meshes(m), store(device) {
    std::string why;
    pl = Pipelines::begin(*reg, d, nullptr, &why, 0);
    EXPECT_TRUE(pl) << why;
  }
  void operator()(const std::shared_ptr<const scene::FrameDescription>& desc, const Ask& ask, std::vector<std::uint8_t>& out) {
    Frame known;  // what the attempts before asked for
    for (U attempts = 1;; ++attempts) {
      ASSERT_LE(attempts, 4u) << "drawn again with what it asked for, and that was too small";
      Frame f;
      f.capacities = known.capacities, f.demands = known.demands;
      ASSERT_NO_FATAL_FAILURE(instantiate_frame(d, reg, pl, desc, meshes, store, ask, f));
      std::vector<std::pair<std::string, A>> demands;
      out.clear();
      ASSERT_NO_FATAL_FAILURE(run(d, nullptr, f, out, nullptr, &demands));
      if (demands.empty()) {
        ran = f.ran();
        ASSERT_EQ(out.size(), std::size_t(ask.width) * ask.height * 4);
        return;
      }
      known.capacities = f.capacities, known.demands = f.demands;
    }
  }
};

// Both the cards under glass and the ones clear of it must be drawn exactly once across a cut through their rows.
TEST(CardsGpu, ACutLeavesTheSameCardsUnderGlassAndBesideIt) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::AppleTile) GTEST_SKIP() << "Metal cuts the cards' passes into rows";
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  for (bool lit : {false, true}) {
    SCOPED_TRACE(lit);
    // At 5K, one dispatch for the whole view is over the hard ceiling. Plan it without allocating its pools.
    Frame large;
    const Shot one{.which = Shot::Drawn, .cards = 1, .width = 5120, .height = 2880};
    ASSERT_NO_FATAL_FAILURE(instantiate_frame(*dev, draw.reg, draw.pl, describe(meshes, one), meshes, draw.store,
                                              {.width = one.width, .height = one.height, .lit = lit, .cards = Ask::Cards::Pictures}, large));
    const Shot shot{.which = Shot::Drawn, .glass = true, .pile = 1, .width = 512, .height = 288};
    const auto frame = describe(meshes, shot);
    Ask ask{.width = shot.width, .height = shot.height, .lit = lit, .cards = Ask::Cards::Pictures};
    std::vector<std::uint8_t> whole, parts;
    ASSERT_NO_FATAL_FAILURE(draw(frame, ask, whole));
    ask.dispatch_ns = 100'000;
    ASSERT_NO_FATAL_FAILURE(draw(frame, ask, parts));
    EXPECT_TRUE(draw.ran.contains("coverage2d.cards"));
    EXPECT_EQ(parts, whole);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A Mac without ray tracing draws the full light of a panel in the raster. When a card moves that shading into
// the resolve, the panel must still light both the hills and the glass.
TEST(CardsGpu, ACardLeavesTheWholeLightOfAPanelOnTheOtherSurfaces) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::AppleTile) GTEST_SKIP() << "engine.lit3d draws panels here";
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  const Ask ask{.width = 256, .height = 144, .cards = Ask::Cards::Pictures};
  auto frame = std::make_shared<scene::FrameDescription>(*panels_for(*describe(meshes, {.translucent = true, .hills = true, .matte = true}, ask.width, ask.height)));
  auto scene = std::make_shared<scene::Scene3>(*frame->scene3);
  scene->cards = describe(meshes, Shot{.which = Shot::Drawn, .cards = 0, .pile = 1})->scene3->cards;
  frame->scene3 = scene;
  std::vector<std::uint8_t> paths, pictures;
  ASSERT_NO_FATAL_FAILURE(draw(frame, {.width = ask.width, .height = ask.height}, paths));
  ASSERT_NO_FATAL_FAILURE(draw(frame, ask, pictures));
  EXPECT_TRUE(draw.ran.contains("coverage2d.cards"));
  EXPECT_LT(off(pictures, paths, ask.width).rms, 1);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// The hub stays exactly at the middle of a tile. The spokes travel more than three pixels across it.
TEST(CardsGpu, SpokesTurnAboutTheMiddleOfATile) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  constexpr U size = 80, many = 32;
  std::vector<scene::Draw2> spokes;
  for (U i = 0; i < 4; ++i) {
    const float a = float(i) * std::numbers::pi_v<float> / 4;
    auto spoke = shape({box(-14, -.65f, 14, .65f)}, {1, 1, 1, 1});
    spoke.transform = {std::cos(a), std::sin(a), -std::sin(a), std::cos(a), 0, 0};
    spokes.push_back(spoke);
  }
  for (float slope : {0.f, .01f}) {
    const auto frame = [&](U steps, U first, U n) {
      scene::DescriptionBuilder b;
      scene::View v;
      v.frame_size = {size, size}, v.background = {0, 0, 0};
      v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -9, 1}, schema::Projection::Orthographic, 0, size, .1f, 100.f});
      b.view(v);
      std::vector<scene::Mat4> plane;
      for (U i = first; i < first + n; ++i) {
        const float a = ((float(i) + .5f) / float(steps) - .5f) * std::numbers::pi_v<float> / 6, c = std::cos(a), s = std::sin(a);
        plane.push_back({c, s, slope, 0, -s, c, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1});
      }
      b.card(std::move(plane), schema::RadiometricDomain::DisplayReferred, spokes, 0, true);
      return b.finish();
    };
    std::vector<std::uint8_t> got;
    std::vector<double> want(size * size);
    for (U i = 0; i < many; ++i) {
      ASSERT_NO_FATAL_FAILURE(draw(frame(many, i, 1), {.width = size, .height = size, .cards = Ask::Cards::Pictures}, got));
      for (U j = 0; j < size * size; ++j) want[j] += linear_of(got[4 * j] / 255.) / many;
    }
    ASSERT_NO_FATAL_FAILURE(draw(frame(8, 0, 8), {.width = size, .height = size, .steps = 8, .two_views = true, .cards = Ask::Cards::Pictures}, got));
    double squared = 0;
    for (U y = 32; y < 48; ++y)
      for (U x = 32; x < 48; ++x) {
        const U j = y * size + x;
        squared += std::pow(got[4 * j] - 255 * encoded_of(want[j]), 2);
      }
    const double rms = std::sqrt(squared / 256);
    std::printf("[cards] spokes, slope %.2f: %.2f codes rms in the middle tile\n", slope, rms);
    EXPECT_LT(rms, 28) << slope;
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Both sheets cover every sample; they meet through the middle of a column.
TEST(CardsGpu, OpaqueCardsExchangeDepthInsideAPixel) {
  PLD_GPU_OPEN(dev, tk::options());
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  scene::DescriptionBuilder b;
  scene::View v;
  v.frame_size = {128, 72};
  v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -9, 1}, schema::Projection::Orthographic, 0, 72, .1f, 100.f});
  b.view(v);
  for (const float slope : {-.1f, .1f}) {
    const scene::Vec4 colour = slope > 0 ? scene::Vec4{1, 0, 0, 1} : scene::Vec4{0, 0, 1, 1};
    b.card({scene::Mat4{1, 0, slope, 0, 0, 1, 0, 0, 0, 0, 1, 0, .5f, 0, 0, 1}}, schema::RadiometricDomain::DisplayReferred, {shape({box(-50, -30, 50, 30)}, colour)}, 0, false);
  }
  const auto frame = b.finish();
  for (bool lit : {false, true}) {
    std::vector<std::uint8_t> got;
    ASSERT_NO_FATAL_FAILURE(draw(frame, {.lit = lit, .cards = Ask::Cards::Pictures}, got));
    for (U channel : {0u, 2u}) EXPECT_NEAR(got[4 * (36 * 128 + 64) + channel], 255 * encoded_of(.5), 1) << lit;
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A drawing in the plane of a box's face, whose numbers differ from the face's in their last bits alone, lies on it at every
// moment: as one a thousandth of the box above it does.
TEST(CardsGpu, ADrawingOnAFaceLiesOnItWhileTheCameraMoves) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  constexpr U kWidth = 192, kHeight = 108;
  for (const double turn : {0., .37, .6, .9}) {  // steeper ones are drawn from their paths
    const auto frame = [&](double above, bool drawn) {
      scene::DescriptionBuilder b;
      scene::View v;
      v.frame_size = {8.f * float(kWidth) / float(kHeight), 8.f}, v.background = {0, 0, 0};
      for (U k = 0; k < 8; ++k) v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -.9f * (float(k) + .5f) / 8, 0, -9, 1}, schema::Projection::Perspective, .9f, 8.f, .1f, 100.f});
      b.view(v);
      const double c = std::cos(turn), q = std::sin(turn), g = std::cos(.6 * turn), h = std::sin(.6 * turn), half = 1.7;
      const double x[3] = {c, 0, -q}, y[3] = {q * h, g, c * h}, z[3] = {q * g, -h, c * g};  // the box's sides
      scene::Draw3 d;
      d.mesh = meshes.cube;
      d.model = {scene::Mat4{float(half * x[0]), float(half * x[1]), float(half * x[2]), 0, float(half * y[0]), float(half * y[1]), float(half * y[2]), 0,
                             float(half * z[0]), float(half * z[1]), float(half * z[2]), 0, .3f, -.2f, .1f, 1}};
      d.domain = schema::RadiometricDomain::DisplayReferred, d.material = {{0, 0, .4f, 1}, 0, 1, {}};
      b.draw3(d);
      if (drawn)
        b.card({{float(x[0]), float(x[1]), float(x[2]), 0, float(y[0]), float(y[1]), float(y[2]), 0, float(z[0]), float(z[1]), float(z[2]), 0,
                 float(.3 + half * (1 + above) * z[0]), float(-.2 + half * (1 + above) * z[1]), float(.1 + half * (1 + above) * z[2]), 1}},
               schema::RadiometricDomain::DisplayReferred, {shape({box(-1.2f, -1.1f, 1.2f, 1.1f)}, {1, .8f, .1f, 1})}, 900, true);
      return b.finish();
    };
    const Ask ask{.width = kWidth, .height = kHeight, .steps = 8, .two_views = true, .cards = Ask::Cards::Pictures};
    std::vector<std::uint8_t> on, above, none;
    ASSERT_NO_FATAL_FAILURE(draw(frame(0, true), ask, on));
    ASSERT_NO_FATAL_FAILURE(draw(frame(.001, true), ask, above));
    ASSERT_NO_FATAL_FAILURE(draw(frame(0, false), ask, none));
    const Off by = off(on, above, kWidth), there = off(above, none, kWidth);
    std::printf("[cards] on a face turned by %.2f: rms %.3f, at most %.0f at %u,%u; without the drawing %.1f\n", turn, by.rms, by.most, by.x, by.y, there.rms);
    EXPECT_GT(there.rms, 15);
    EXPECT_LT(by.rms, 1) << turn;
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// The tile at the cube's edge has light beside it but none through it, even where the drawing adds no alpha.
TEST(CardsGpu, ACardAddsLightOnlyBesideASolid) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  for (const float way : {.001f, 8.f}) {
    scene::DescriptionBuilder b;
    scene::View v;
    v.frame_size = {128, 72}, v.background = {0, 0, 0};
    v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -9, 1}, schema::Projection::Orthographic, 0, 72, .1f, 100.f});
    b.view(v);
    scene::Draw3 d;
    d.mesh = meshes.cube, d.model = {scene::Mat4{24, 0, 0, 0, 0, 24, 0, 0, 0, 0, .1f, 0, -16, 0, 2, 1}};
    d.domain = schema::RadiometricDomain::DisplayReferred, d.material = {{0, 0, 0, 1}, 0, 1, {}};
    b.draw3(d);
    auto light = shape({box(-50, -30, 50, 30)}, {1, 0, 0, 1});
    light.blend = schema::BlendMode::Plus;
    std::vector<scene::Mat4> plane;
    for (U k = 0; k < 8; ++k) plane.push_back({1, 0, .01f, 0, 0, 1, 0, 0, 0, 0, 1, 0, way * (float(k) + .5f) / 8, 0, 0, 1});
    b.card(std::move(plane), schema::RadiometricDomain::DisplayReferred, {light}, 0, false);
    const auto frame = b.finish();
    for (bool lit : {false, true}) {
      std::vector<std::uint8_t> got;
      ASSERT_NO_FATAL_FAILURE(draw(frame, {.steps = 8, .two_views = true, .wide = lit, .lit = lit, .cards = Ask::Cards::Pictures}, got));
      EXPECT_EQ(got[4 * (36 * 128 + 68)], 0) << way << " " << lit;
      EXPECT_EQ(got[4 * (36 * 128 + 76)], 255) << way << " " << lit;
    }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A card that passes a lamp at rest hides it for a part of the shutter, and what is left of its light is still looked at as the
// lamp's own: against the same frame of many plain steps, whose lights the composite adds up at each of a pixel's places.
TEST(CardsGpu, ACardThatPassesALampLeavesItsLightWhite) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  constexpr U kWidth = 192, kHeight = 108, kMany = 64;
  const auto frame = [&](U steps, float way, scene::Vec4 colour, bool glass) {
    scene::DescriptionBuilder b;
    scene::View v;
    v.frame_size = {8.f * float(kWidth) / float(kHeight), 8.f};
    v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -9, 1}, schema::Projection::Orthographic, 0, 8, .1f, 100.f});
    b.view(v);
    scene::Draw3 lamp;
    lamp.mesh = meshes.cube, lamp.model = {scene::Mat4{4, 0, 0, 0, 0, 2.5f, 0, 0, 0, 0, .1f, 0, 0, 0, 0, 1}};
    lamp.domain = schema::RadiometricDomain::SceneReferred, lamp.material = {{0, 0, 0, 1}, 0, 1, {12, 9, 6}};
    b.draw3(lamp);
    scene::Draw3 mover = lamp;  // so that the frame is one of two views, whatever the card does
    mover.model.clear();
    for (U k = 0; k < steps; ++k) mover.model.push_back(scene::Mat4{.2f, 0, 0, 0, 0, .2f, 0, 0, 0, 0, .1f, 0, -6 + .4f * (float(k) + .5f) / float(steps), 3.4f, 0, 1});
    b.draw3(mover);
    if (glass) {
      scene::Draw3 d;
      d.mesh = meshes.cube, d.model = {scene::Mat4{1, 0, 0, 0, 0, 3.3f, 0, 0, 0, 0, .01f, 0, 1.4f, 0, 1, 1}};
      d.domain = schema::RadiometricDomain::DisplayReferred, d.material = {{.2f, .9f, .5f, .3f}, 0, .45f, {}}, d.translucent = true;
      b.draw3(d);
    }
    std::vector<scene::Mat4> plane;
    for (U k = 0; k < (way == 0 ? 1 : steps); ++k) plane.push_back({1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, way * 8 / float(kHeight) * ((float(k) + .5f) / float(steps) - .5f), 0, 2, 1});
    b.card(std::move(plane), schema::RadiometricDomain::DisplayReferred, {shape({box(-1.4f, -1.5f, 1.4f, 3)}, colour)}, 900, true);
    return b.finish();
  };
  for (const auto& [name, way, colour, glass] : {std::tuple{"a black card, half its way", 24.f, scene::Vec4{0, 0, 0, 1}, false}, {"farther", 80.f, {0, 0, 0, 1}, false},
                                                 {"a light card", 24.f, {.5f, .5f, .5f, 1}, false}, {"a light one that lets light through", 24.f, {.3f, .3f, .3f, .5f}, false},
                                                 {"one that lets light through", 24.f, {.02f, .02f, .02f, .5f}, false}, {"at rest", 0.f, {0, 0, 0, 1}, false},
                                                 {"at rest over glass", 0.f, {0, 0, 0, 1}, true}}) {
    SCOPED_TRACE(name);
    std::vector<std::uint8_t> two, many;
    const Ask ask{.width = kWidth, .height = kHeight, .steps = 2, .two_views = true, .transform = "film 2", .cards = Ask::Cards::Pictures};
    Ask plain = ask;
    plain.steps = kMany, plain.two_views = false, plain.cards = Ask::Cards::Paths;  // steps of a card that goes have no picture of it
    ASSERT_NO_FATAL_FAILURE(draw(frame(2, way, colour, glass), ask, two));
    EXPECT_TRUE(draw.ran.contains("shutter.lookup") || draw.ran.contains("shutter.lookup.opaque"));
    ASSERT_NO_FATAL_FAILURE(draw(frame(kMany, way, colour, glass), plain, many));
    const Off by = off(two, many, kWidth);
    std::printf("[cards] before a lamp, %-28s from %u plain steps: rms %.3f, at most %.0f at %u,%u, %zu far\n", name, kMany, by.rms, by.most, by.x, by.y, by.far);
    EXPECT_LE(by.rms, 4);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A shutter's frame from two views: against the mean of as many frames of an instant.
TEST(CardsGpu, ABlurredPictureIsAsNearTheLongExposureAsThePathsAre) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  for (const auto& [name, s] : {std::pair<const char*, Shot>{"slide", {.surfaces = false, .way = 3.4f}},
                                {"far", {.way = 21}},
                                {"farther", {.way = 90}},
                                {"slide, all steps", {.surfaces = false, .steps = 16, .way = 3.4f}},
                                {"many, all steps", {.cards = 90, .width = 250, .height = 141, .steps = 16, .way = 6}},
                                {"spinning", {.which = Shot::Kept, .way = 3, .spins = .7}},
                                {"back again", {.steps = 16, .way = 14, .back = true}},
                                {"a pane just before it", {.cards = 4, .surfaces = false, .what = Shot::Pane, .way = 3}},
                                {"kept", {.which = Shot::Kept, .way = 7.3f}},
                                {"drawn", {.which = Shot::Drawn, .way = 7.3f}},
                                {"dolly", {.steps = 16, .way = 2.2f, .dolly = true}},
                                {"among glass", {.glass = true, .way = 5.5f}},
                                {"many", {.cards = 90, .width = 250, .height = 141, .way = 6}},
                                {"a pile", {.which = Shot::Drawn, .cards = 4, .pile = 14, .way = 4.5f}},
                                {"at rest beside one that goes", {.cards = 2, .pile = 1, .way = .01f}},
                                {"none in view", {.cards = 0, .what = Shot::Away}},
                                {"past the camera", {.cards = 4, .surfaces = false, .what = Shot::Past, .way = 3}},
                                {"with a solid", {.cards = 0, .surfaces = false, .way = 9, .carried = true}},
                                {"with a solid, before glass", {.cards = 0, .surfaces = false, .way = 9, .carried = true, .pane = true}},
                                {"under overlays", {.steps = 8, .way = 6, .overlay = true}},
                                {"under overlays, at rest", {.steps = 8, .way = .001f, .overlay = true}},
                                {"a floor under a dolly", {.which = Shot::Kept, .cards = 2, .what = Shot::Floor, .steps = 16, .way = 3, .dolly = true, .spin = 25}},
                                {"beside one that leans", {.cards = 5, .what = Shot::Plane, .way = 7, .lean = 60, .spin = 20}},
                                {"fast behind what stands, beside one that leans", {.cards = 9, .what = Shot::Plane, .steps = 32, .way = 60, .lean = 60, .spin = 20, .within = 1.7}},
                                {"that cross, under a dolly", {.which = Shot::Kept, .cards = 3, .what = Shot::Crossing, .steps = 16, .way = 3, .dolly = true, .lean = 50, .spin = 5}},
                                {"that cross, at rest", {.which = Shot::Kept, .cards = 3, .what = Shot::Crossing, .way = .001f, .lean = 50, .spin = 5}},
                                {"standing on a floor, under a dolly", {.cards = 0, .what = Shot::Standing, .steps = 16, .way = 3, .dolly = true}},
                                {"standing on a floor, at rest", {.which = Shot::Drawn, .cards = 3, .surfaces = false, .what = Shot::Standing, .way = .001f}},
                                {"40 at as many angles", {.cards = 0, .what = Shot::Fan, .steps = 16, .way = 3, .dolly = true}},
                                {"glass just before one that leans", {.cards = 0, .surfaces = false, .what = Shot::Plane, .steps = 16, .way = 3, .dolly = true, .pane = true, .lean = 60, .spin = 20}},
                                {"starting to turn", {.cards = 4, .what = Shot::Turning, .steps = 16, .way = 3}}}) {
    SCOPED_TRACE(name);
    if (const char* only = std::getenv("PLD_CARDS_ONLY"); only && !("|" + std::string(only) + "|").contains("|" + std::string(name) + "|")) continue;
    std::vector<std::uint8_t> paths, pictures, one;
    Shot few = s;
    few.steps = std::max(s.steps, 2u);  // two, as the frames of a scene are described where that says all of them
    const auto desc = describe(meshes, few);
    // Of each way to draw a card the mean of its own frames, since the two differ at the edges within one.
    std::vector<std::uint8_t> exact[2];
    for (const bool read : {false, true}) {
      std::vector<double> light;
      for (U k = 0; k < kInstants; ++k) {
        Shot at = s;
        at.steps = kInstants, at.instant = int(k);
        ASSERT_NO_FATAL_FAILURE(draw(describe(meshes, at), {.width = s.width, .height = s.height, .cards = read ? Ask::Cards::Pictures : Ask::Cards::Paths}, one));
        light.resize(one.size());
        for (std::size_t i = 0; i < one.size(); ++i) light[i] += linear_of(one[i] / 255.) / kInstants;
      }
      for (const double l : light) exact[read].push_back(std::uint8_t(std::lround(255 * encoded_of(l))));
    }
    ASSERT_NO_FATAL_FAILURE(draw(desc, {.width = s.width, .height = s.height, .steps = few.steps, .two_views = true}, paths));
    ASSERT_NO_FATAL_FAILURE(draw(desc, {.width = s.width, .height = s.height, .steps = few.steps, .two_views = true, .cards = Ask::Cards::Pictures}, pictures));
    EXPECT_EQ(draw.ran.contains("shutter.lookup") || draw.ran.contains("shutter.lookup.opaque"), true);
    EXPECT_EQ(draw.ran.contains("coverage2d.layer"), s.which != Shot::Drawn && s.what != Shot::Away && s.what != Shot::Standing && s.what != Shot::Fan);
    EXPECT_EQ(draw.ran.contains("coverage2d.cards"), (s.what == Shot::Plane && !s.pane) || s.what == Shot::Floor || s.what == Shot::Crossing || (s.what != Shot::Plane && s.which != Shot::Kept && !s.carried && s.what != Shot::Away));
    const auto& wanted = exact[!(s.what == Shot::Plane && s.pane)];  // these keep to their paths in such a frame
    const Off today = off(paths, exact[0], s.width), now = off(pictures, wanted, s.width), two = off(pictures, paths, s.width);
    std::printf("[cards] %-20s of 255, rms / most / far: paths %.3f %.0f %zu, pictures %.3f %.0f %zu at %u,%u; between them %.3f %.0f\n", name, today.rms, today.most,
                today.far, now.rms, now.most, now.far, now.x, now.y, two.rms, two.most);
    // And over views that other nodes draw and light (engine.shutter.lookup), whose reads and samples are the same.
    std::vector<std::uint8_t> given;
    ASSERT_NO_FATAL_FAILURE(draw(desc, {.width = s.width, .height = s.height, .steps = few.steps, .two_views = true, .wide = true, .lit = true, .cards = Ask::Cards::Pictures}, given));
    EXPECT_TRUE(draw.ran.contains("shutter.given") || draw.ran.contains("shutter.given.rigid"));
    const Off lit = off(given, wanted, s.width), ways = off(given, pictures, s.width);
    std::printf("[cards] %-20s lit: %.3f %.0f %zu at %u,%u; from the others %.3f %.0f at %u,%u\n", name, lit.rms, lit.most, lit.far, lit.x, lit.y, ways.rms, ways.most, ways.x, ways.y);
    EXPECT_LE(lit.rms, now.rms + .3);
    // Neighbouring tiles choose their moments by themselves: no line may show between them.
    double border[2][2] = {}, count[2] = {};
    for (std::size_t i = 0; i < pictures.size(); ++i) {
      if (i % 4 == 3) continue;
      const U x = U(i / 4 % s.width) % 16, y = U(i / 4 / s.width) % 16;
      const bool beside = x == 0 || x == 15 || y == 0 || y == 15;
      const double by[2] = {double(paths[i]) - exact[0][i], double(pictures[i]) - wanted[i]};
      for (int read = 0; read < 2; ++read) border[read][beside] += by[read] * by[read];
      ++count[beside];
    }
    const auto rms = [&](int read, int beside) { return std::sqrt(border[read][beside] / count[beside]); };
    std::printf("[cards] %-20s beside the tiles' borders %.3f, inside %.3f; the paths' %.3f, %.3f\n", name, rms(1, 1), rms(1, 0), rms(0, 1), rms(0, 0));
    EXPECT_LE(rms(1, 1), std::max(1.25 * rms(1, 0), rms(0, 1)) + .2);  // where edges happen to lie along borders the paths have it too
    if (const char* to = std::getenv("PLD_CARDS_OUT"))
      for (const auto& [what, bytes] : {std::pair{"exact", &wanted}, {"exact-paths", &exact[0]}, {"paths", &paths}, {"pictures", &pictures}, {"lit", &given}}) {
        std::string file = std::string(to) + "/blur-" + name + "." + what + ".ppm";
        std::ranges::replace(file, ' ', '-');
        if (FILE* f = std::fopen(file.c_str(), "wb")) {
          std::fprintf(f, "P6 %u %u 255\n", s.width, U(bytes->size() / 4 / s.width));
          for (std::size_t i = 0; i < bytes->size(); i += 4) std::fwrite(bytes->data() + i, 1, 3, f);
          std::fclose(f);
        }
      }
    // Beside glass that they go through cards are drawn from their paths, and an instant's frame reads them as pictures.
    // Before the pane a line thinner than a pixel lies in a picture that each instant reads at another part of a cell.
    EXPECT_LE(now.rms, s.within);
    // Where cards are cut the instants' frames have the line by a pixel's four samples and this one by eight places or more,
    // and where a card goes through a solid's edge there are three things to a pixel. Of 40 planes some share a bit.
    const bool cut = s.what == Shot::Crossing || s.what == Shot::Standing || s.what == Shot::Fan;
    EXPECT_LE(now.rms, today.rms + (s.what == Shot::Fan ? 1.5 : s.what == Shot::Standing ? .8 : cut ? 1.1 : s.glass ? .6 : s.pane || s.what == Shot::Pane ? .25 : .15));
    EXPECT_LE(now.most, today.most + (s.what == Shot::Fan ? 130 : cut ? 95 : 20));
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

/// The mean light, encoded, of what Paved and Lines show where a pixel holds several of their stones or lines, by the
/// share of the ground that each of their colours has.
std::array<double, 3> far_colour(Shot::Case what) {
  std::array<double, 3> to;
  for (U c = 0; c < 3; ++c) {
    double light = 0;
    if (what == Shot::Paved) {
      const double stones = .976 * .976;
      light = (1 - stones) * linear_of(std::array{.2, .19, .18}[c]);
      for (U k = 0; k < 4; ++k) light += stones / 4 * linear_of(std::array{.86, .82, .74}[c] - .04 * k);
    } else {  // nine thin ones and a wide one in 5 m, each way, over the background
      const double one = (9 * .024 + .06) / 5, lines = 1 - (1 - one) * (1 - one);
      light = lines * linear_of(std::array{.95, .9, .8}[c]) + (1 - lines) * linear_of(std::array{.13, .27, .41}[c]);
    }
    to[c] = 255 * encoded_of(light);
  }
  return to;
}

TEST(CardsGpu, APictureIsAsNearTheExactFrameAsThePathsAre) {
  PLD_GPU_OPEN(dev, tk::options());
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  for (const auto& [name, s] : {std::pair<const char*, Shot>{"kept", {.which = Shot::Kept}},
                                {"drawn", {.which = Shot::Drawn}},
                                {"both", {}},
                                {"no surfaces", {.surfaces = false}},
                                {"under glass", {.glass = true}},
                                {"many", {.cards = 90, .width = 250, .height = 141, .fine = 4}},  // twice as fine, one dispatch kept an L4 from other programs for so long that its driver gave up
                                {"turned", {.turned = true}},
                                {"a pile", {.which = Shot::Drawn, .cards = 4, .pile = 14}},
                                {"a pile under glass", {.which = Shot::Kept, .cards = 0, .glass = true, .pile = 9}},
                                {"one plane", {.cards = 0, .what = Shot::OnePlane}},
                                {"one plane, a turned camera", {.cards = 0, .what = Shot::OnePlane, .yaw = .6}},
                                {"one plane, orthographic", {.cards = 0, .what = Shot::OnePlane, .yaw = 2.1, .ortho = true}},
                                {"leaning, orthographic", {.which = Shot::Drawn, .cards = 0, .surfaces = false, .what = Shot::Leaning, .ortho = true}},
                                {"leaning 30", {.which = Shot::Kept, .cards = 0, .what = Shot::Plane, .lean = 30}},
                                {"leaning 60, turned 20", {.which = Shot::Kept, .cards = 0, .what = Shot::Plane, .lean = 60, .spin = 20}},
                                {"leaning 75, turned 45", {.which = Shot::Kept, .cards = 0, .surfaces = false, .what = Shot::Plane, .lean = 75, .spin = 45}},
                                {"leaning 85", {.which = Shot::Kept, .cards = 0, .surfaces = false, .what = Shot::Plane, .lean = 85}},
                                {"from behind", {.which = Shot::Kept, .cards = 3, .what = Shot::Plane, .lean = 140, .spin = 10}},
                                {"a floor", {.which = Shot::Kept, .cards = 2, .what = Shot::Floor, .spin = 25}},
                                {"paved to the horizon", {.which = Shot::Drawn, .cards = 0, .surfaces = false, .what = Shot::Paved, .spin = 20}},
                                {"paved as far as is seen", {.which = Shot::Drawn, .cards = 0, .surfaces = false, .what = Shot::Paved, .spin = 20, .sight = 24}},
                                {"more on a plane than can be drawn", {.which = Shot::Kept, .cards = 0, .what = Shot::Plane, .lean = 60, .spin = 20, .crowd = true}},
                                {"lines to the horizon", {.which = Shot::Drawn, .cards = 0, .surfaces = false, .what = Shot::Lines, .spin = 20}},
                                {"cards that cross", {.which = Shot::Kept, .cards = 3, .what = Shot::Crossing, .lean = 50, .spin = 5}},
                                {"cards that cross, in glass", {.which = Shot::Kept, .cards = 3, .glass = true, .what = Shot::Crossing, .lean = 50, .spin = 5}},
                                {"out of range", {.which = Shot::Both, .cards = 4, .what = Shot::OutOfRange}},
                                {"wide", {.which = Shot::Drawn, .cards = 0, .surfaces = false, .width = 2600, .height = 48, .what = Shot::Wide, .fine = 4}},
                                {"crowded", {.which = Shot::Kept, .cards = 3, .what = Shot::Crowded}}}) {
    SCOPED_TRACE(name);
    if (const char* only = std::getenv("PLD_CARDS_ONLY"); only && !("|" + std::string(only) + "|").contains("|" + std::string(name) + "|")) continue;
    const auto desc = describe(meshes, s);
    std::vector<std::uint8_t> fine, paths, pictures, unordered;
    const auto from = std::chrono::steady_clock::now();
    ASSERT_NO_FATAL_FAILURE(draw(desc, {.width = s.width * s.fine, .height = s.height * s.fine}, fine));
    ASSERT_NO_FATAL_FAILURE(draw(desc, {.width = s.width, .height = s.height}, paths));
    ASSERT_NO_FATAL_FAILURE(draw(desc, {.width = s.width, .height = s.height, .cards = Ask::Cards::Pictures}, pictures));
    const bool leans = s.what == Shot::Leaning || (s.what >= Shot::Plane && s.what <= Shot::Lines);
    EXPECT_EQ(draw.ran.contains("coverage2d.layer"), s.which != Shot::Drawn);
    EXPECT_EQ(draw.ran.contains("coverage2d.cards"), (leans && !s.crowd) || (s.which != Shot::Kept && !s.turned));
    ASSERT_NO_FATAL_FAILURE(draw(desc, {.width = s.width, .height = s.height, .cards = Ask::Cards::PicturesUnordered}, unordered));
    // A view that is lit from its surfaces, with all of the light, is the same view, and has the same cards.
    std::vector<std::uint8_t> lit;
    ASSERT_NO_FATAL_FAILURE(draw(desc, {.width = s.width, .height = s.height, .lit = true, .cards = Ask::Cards::Pictures}, lit));
    EXPECT_TRUE(draw.ran.contains(lit_implementation(dev->deviceClass())));
    int apart = 0;
    for (std::size_t i = 0; i < lit.size(); ++i) apart = std::max(apart, std::abs(int(lit[i]) - pictures[i]));
    std::printf("[cards] %-20s lit: %d of 255 at most\n", name, apart);
    EXPECT_LE(apart, 2);
    const bool ground = s.what == Shot::Paved || s.what == Shot::Lines;
    if (ground) {  // 18 to 30 m away; there the finer frame below is off itself, and nearer it is right
      for (U c = 0; c < 3 && s.sight == 100; ++c) {
        double light = 0, by_paths = 0;
        for (U i = 60 * s.width; i < 63 * s.width; ++i) light += linear_of(pictures[i * 4 + c] / 255.), by_paths += linear_of(paths[i * 4 + c] / 255.);
        const double got = 255 * encoded_of(light / (3 * s.width)), want = far_colour(s.what)[c];
        std::printf("[cards] %-20s far off: %.1f, the paths %.1f, the colour there %.1f\n", name, got, 255 * encoded_of(by_paths / (3 * s.width)), want);
        EXPECT_NEAR(got, want, 1.5);
      }
      for (auto* v : {&paths, &pictures, &unordered}) v->erase(v->begin(), v->begin() + std::ptrdiff_t(75 * s.width * 4));
      fine.erase(fine.begin(), fine.begin() + std::ptrdiff_t(75 * s.fine * s.width * s.fine * 4));
    }
    std::vector<Exact> exact(paths.size());
    for (U y = 0; y < exact.size() / 4 / s.width; ++y)
      for (U x = 0; x < s.width; ++x)
        for (U c = 0; c < 3; ++c) {
          double light = 0, sum = 0;
          for (U j = 0; j < s.fine; ++j)
            for (U i = 0; i < s.fine; ++i) {
              const double v = fine[(std::size_t(y * s.fine + j) * s.width * s.fine + x * s.fine + i) * 4 + c];
              light += linear_of(v / 255) / (s.fine * s.fine), sum += v / (s.fine * s.fine);
            }
          exact[(std::size_t(y) * s.width + x) * 4 + c] = {float(sum), float(255 * encoded_of(light))};
        }
    const Off today = off(paths, exact, s.width), now = off(pictures, exact, s.width), two = off(pictures, paths, s.width), ways = off(pictures, unordered, s.width);
    std::printf("[cards] %-20s of 255, rms / most / far: paths %.3f %.0f %zu, pictures %.3f %.0f %zu at %u,%u; between them %.3f %.0f; the orders %.4f %.0f; %.1f s\n", name, today.rms,
                today.most, today.far, now.rms, now.most, now.far, now.x, now.y, two.rms, two.most, ways.rms, ways.most,
                std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count());
    if (const char* to = std::getenv("PLD_CARDS_OUT")) {
      std::vector<std::uint8_t> rounded(exact.size(), 255);
      for (std::size_t i = 0; i < exact.size(); ++i)
        if (i % 4 < 3) rounded[i] = std::uint8_t(std::lround(exact[i].hi));
      for (const auto& [what, bytes] : {std::pair{"exact", &rounded}, {"paths", &paths}, {"pictures", &pictures}, {"unordered", &unordered}, {"lit", &lit}}) {
        std::string file = std::string(to) + "/" + name + "." + what + ".ppm";
        std::ranges::replace(file, ' ', '-');
        if (FILE* f = std::fopen(file.c_str(), "wb")) {
          std::fprintf(f, "P6 %u %u 255\n", s.width, U(bytes->size() / 4 / s.width));
          for (std::size_t i = 0; i < bytes->size(); i += 4) std::fwrite(bytes->data() + i, 1, 3, f);
          std::fclose(f);
        }
      }
    }
    // Lines thinner than a pixel, of which a kept picture knows the place to a cell, are what it has more of. A tile's
    // cells are bytes of the way between its least and its most, so its flat parts may be one value off; and from fewer
    // finer pixels less is known of an edge.
    EXPECT_LE(now.rms, today.rms + (s.which != Shot::Drawn ? 1.2 : .15) + (s.fine < kFine ? .45 : 0));
    EXPECT_LE(now.most, today.most + (s.fine < kFine ? 20 : 15));
    EXPECT_LE(ways.most, 1);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::view3d::raster_test
