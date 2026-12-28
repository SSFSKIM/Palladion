// Layers on planes on a GPU, against the exact renderer's pictures (planes_scenes.h), which are kept in planes_exact/. A new
// scene, or one that has changed, needs its own: PLD_PLANES_DRAW=1 (planes_exact.h).
#include <gtest/gtest.h>

#include "planes_exact.h"

namespace palladion::render::world2d::test {
namespace {

constexpr int kWide = 480, kHigh = 270;
/// The mean that counts as the exact picture, in codes of 8 bits: nobody sees it, and light that is lost is many of them.
constexpr double kSame = .5;
constexpr double kRoom = 256;  // for all pixels to be laid by their looks, in frames as small as these too, where most lie on some edge
constexpr std::uint32_t kRays = 600, kFine = 2000;  // of a pixel; the more where a soft edge would be off by its own grain
const Rgb kStone{.75, .7, .6}, kDark{.25, .22, .3}, kRed{.8, .15, .1}, kGreen{.2, .6, .25}, kBlue{.15, .25, .8}, kInk{.05, .05, .08};

struct PlanesGpu : ::testing::Test {
  static inline std::unique_ptr<Stage> stage;
  void SetUp() override {
    if (ExactPictures::drawing()) return;
    if (!stage) {
      try {
        stage = std::make_unique<Stage>(32, kRoom);
      } catch (const std::exception& e) {
        if (gpu::testkit::required()) FAIL() << e.what();
        GTEST_SKIP() << e.what();
      }
    }
    PLD_GPU_COMPARES_KERNEL_BYTES(*stage->device);
    stage->forget();
  }
  static void TearDownTestSuite() { stage.reset(); }
  void TearDown() override {
    if (stage) EXPECT_TRUE(gpu::testkit::noErrors(*stage->device));
  }
  /// Within so many codes of the exact picture: the mean, and the 99.9th percentile. `rays`: if any, of the picture by rays, for what
  /// is so steep that the exact one, which divides a pixel until it is right, takes many minutes; and wherever a lens or a
  /// shutter mixes what lies before and behind, since the exact one mixes each layer first and then lays them.
  static void near(const Scenery& s, double mean, double high, std::uint32_t rays = 0) {
    SCOPED_TRACE(s.name);
    judge(s.name, Filmed(s), mean, high, rays);
  }
  static void judge(const std::string& name, const Filmed& film, double mean, double high, std::uint32_t rays, const std::function<void(const Picture& got, const Picture& want)>& also = {}) {
    const Frame d = film.described();
    ASSERT_TRUE(d);
    std::string why;
    const std::optional<Picture> exact = exact_picture(name, film, kWide, kHigh, rays, why);
    ASSERT_TRUE(exact) << why;
    if (ExactPictures::drawing()) return;
    const Picture& want = *exact;
    stage->resources = film.resources();
    const Picture got = stage->draw(d, kWide, kHigh);
    keep(name + "-gpu", got), keep(name + "-exact", want);
    const Off o = apart(got, want);
    std::printf("%-60s mean %6.3f  99.9%% %6.2f  most %6.1f  contrast %.3f\n", name.c_str(), o.mean, o.high, o.most, o.contrast);
    EXPECT_LE(o.mean, mean);
    EXPECT_LE(o.high, high);
    if (also) also(got, want);
  }
};

/// The camera goes from its place to another within so many frames about the one that is drawn.
void travels(Town& t, std::array<double, 3> from, std::array<double, 3> to, int frames = 20) {
  t.s.tween(t.camera, P::Translation, t.span(0, frames), kit::constant({from[0], from[1], from[2]}), kit::constant({to[0], to[1], to[2]}));
}

TEST_F(PlanesGpu, SharpPlanesAreWhereTheyAreAndCoverOneAnother) {
  const auto street = [](Town& t) {
    const auto floor = t.floor();
    t.flags(floor, -10, -6, 10, 34, 2, kStone, kDark);
    return floor;
  };
  near({"a floor to the horizon", [&](Town& t) { t.flags(t.floor(), -30, -6, 30, 94, 4, kStone, kDark); }}, kSame, 13);
  near({"a floor and a wall that sweeps by", [&](Town& t) {
          street(t);
          const auto wall = t.plane(12, {-3, 0}, turned(1, 1.2));
          t.flags(wall, -8, -4, 6, 4, 1, kBlue, kStone);
        }}, kSame, 13);
  near({"who stands on it isn't cut", [&](Town& t) {
          const auto floor = street(t);
          for (const auto& [far, x, c] : {std::tuple{9., -2., kRed}, {14., 0., kGreen}, {25., 2., kBlue}}) {
            const auto boy = t.stands(far, floor);
            t.box(boy, x, -2.2, 1, 3.5, c, .7), t.box(boy, x, -3.6, .6, .6, kInk);  // some of him is under the floor
          }
        }}, kSame, 13);
  near({"what stands by itself is cut by it", [&](Town& t) {
          street(t);
          for (const auto& [far, x, c] : {std::tuple{9., -2., kRed}, {14., 0., kGreen}, {25., 2., kBlue}}) t.box(t.layer(far), x, -2.2, 1, 3.5, c, .7);
        }}, kSame, 13);
  near({"a shadow and a light on it", [&](Town& t) {
          const auto floor = street(t), shadow = t.lies(floor), glow = t.lies(floor), stain = t.lies(shadow);
          t.box(shadow, 0, 4, 6, 6, kInk, .5, .4), t.box(glow, 3, 2, 3, 5, {.4, .3, .1}), t.box(stain, -1, 3, 4, 4, {.9, .6, .5});
          t.s.pkg->composition->nodes[glow]->blend = S::BlendMode::Plus;
          t.s.pkg->composition->nodes[stain]->blend = S::BlendMode::Multiply;
        }}, kSame, 13);
  near({"two planes through one another", [&](Town& t) {
          const auto a = t.plane(14, {0, 0}, turned(1, .9)), b = t.plane(14, {0, 0}, turned(1, -.7));
          t.flags(a, -6, -3, 6, 3, 1, kRed, kStone), t.flags(b, -6, -3, 6, 3, 1, kBlue, kDark);
          t.box(t.layer(14), 0, 0, 1.5, 7, kGreen, .6);
        }}, kSame, 13);
  near({"a road and a pavement with a boy", [&](Town& t) {
          const auto road = t.floor(), pavement = t.floor();
          t.flags(road, -10, -6, 2, 34, 2, kStone, kDark), t.box(pavement, 6, 14, 10, 40, {.5, .5, .55});
          t.box(t.stands(12, road), 1, -2.2, 3, 3.5, kRed);
        }}, kSame, 13);
  near({"a stain on what is clear", [&](Town& t) {
          const auto glass = t.plane(12, {0, 0}, turned(1, .5));
          const auto stain = t.lies(glass);
          t.box(t.layer(30), 0, 0, 20, 3, kStone);
          t.box(glass, 0, 0, 6, 4, kBlue, .4), t.box(stain, 1, 0, 6, 2, {.9, .6, .2});
          t.s.pkg->composition->nodes[stain]->blend = S::BlendMode::Multiply;
        }}, kSame, 13);
  near({"it fades before the eye", [&](Town& t) {
          t.s.tween(t.camera, P::Translation, t.span(0, 0), kit::constant({0, 0, 20}), kit::constant({0, -1.2, 12}));
          t.flags(t.plane(11.5, {0, 0}, turned(1, 1.35)), -6, -2, 6, 2, .5, kRed, kStone);
          street(t);
        }}, kSame, 13);
}

TEST_F(PlanesGpu, OutOfFocusEachPlaceOfAPlaneHasItsOwnDisc) {
  const auto lens = [](Town& t, double aperture, double focus) {
    t.s.base(t.camera, P::Aperture, kit::constant({aperture})), t.s.base(t.camera, P::FocusDistance, kit::constant({focus}));
  };
  const auto street = [](Town& t) {
    const auto floor = t.floor();
    t.flags(floor, -10, -6, 10, 34, 2, kStone, kDark);
    return floor;
  };
  near({"a soft floor, sharp in the middle", [&](Town& t) { street(t), lens(t, .25, 14); }}, kSame, 13, kFine);
  near({"a wall that sweeps by, soft", [&](Town& t) {
          street(t), lens(t, .4, 16);
          t.flags(t.plane(12, {-3, 0}, turned(1, 1.2)), -8, -4, 6, 4, 1, kBlue, kStone);
        }}, kSame, 15, kFine);
  near({"a small bright lamp on a floor", [&](Town& t) {
          const auto floor = t.floor(), lamps = t.lies(floor);
          t.box(floor, 0, 20, 60, 60, {.1, .1, .12}), lens(t, .5, 30);
          for (const auto& [x, y] : {std::pair{-3., -1.}, {0., 4.}, {4., 12.}, {-6., 25.}}) t.box(lamps, x, y, .4, .4, {1, .9, .7});
          t.s.base(lamps, P::Brightness, kit::constant({20}));
        }}, kSame, 15, kFine);
  near({"a boy on a soft floor", [&](Town& t) {
          const auto floor = street(t);
          lens(t, .3, 25);
          for (const auto& [far, x, c] : {std::tuple{9., -2., kRed}, {14., 0., kGreen}, {25., 2., kBlue}}) t.box(t.stands(far, floor), x, -2.2, 1, 3.5, c, .7);
          t.box(t.layer(12), 4, -2, 1, 5, kInk);  // and one who stands on nothing
        }}, kSame, 13, kFine);
  near({"a patch and a shadow on soft paving", [&](Town& t) {
          const auto floor = street(t), shadow = t.lies(floor), patch = t.lies(floor);
          t.box(shadow, 0, 4, 6, 6, kInk, .5, .4), t.box(patch, 3, 2, 3, 5, kRed), lens(t, .4, 25);
          t.s.pkg->composition->nodes[shadow]->blend = S::BlendMode::Multiply;
        }}, kSame, 13, kFine);
  // One tile holds what is sharp and what is very soft.
  near({"a steep wall, sharp in the middle", [&](Town& t) {
          street(t), lens(t, 1.2, 12);
          t.flags(t.plane(12, {0, 0}, turned(1, 1.42)), -8, -2.8, 8, 2.8, .4, kBlue, kStone);
        }}, .8, 13, kFine);
  near({"two soft planes through one another", [&](Town& t) {
          t.flags(t.plane(14, {0, 0}, turned(1, .9)), -6, -3, 6, 3, 1, kRed, kStone), t.flags(t.plane(14, {0, 0}, turned(1, -.7)), -6, -3, 6, 3, 1, kBlue, kDark);
          lens(t, .5, 20);
        }}, kSame, 13, kFine);  // what each hides of the other at their upper edges, no order of whole pictures has
}

TEST_F(PlanesGpu, WhileTheShutterIsOpenPlanesGoByTheirOwnMaps) {
  const auto lens = [](Town& t, double aperture, double focus) {
    t.s.base(t.camera, P::Aperture, kit::constant({aperture})), t.s.base(t.camera, P::FocusDistance, kit::constant({focus}));
  };
  const auto street = [](Town& t) {
    const auto floor = t.floor();
    t.flags(floor, -14, -6, 14, 34, 2, kStone, kDark);
    return floor;
  };
  near({"a floor in a travel", [&](Town& t) { street(t), travels(t, {-1, 0, 20}, {1, 0, 18}); }, 10, 8}, kSame, 13, kFine);
  near({"a floor close to the camera in a travel", [&](Town& t) { t.flags(t.floor(.8), -14, -6, 14, 34, 1, kStone, kDark), travels(t, {-3, 0, 20}, {3, 0, 18}); }, 10, 8}, .65, 16, kFine);
  near({"a wall sweeps by a boy on the floor", [&](Town& t) {
          const auto floor = street(t);
          t.flags(t.plane(9, {-1, 0}, turned(1, 1.2)), -3, -4, 3, 4, 1, kBlue, kStone);
          t.box(t.stands(12, floor), 1, -2.2, 1, 3.5, kRed), travels(t, {-2, 0, 20}, {2, 0, 19});
        }, 10, 8}, kSame, 13, kFine);
  near({"a door that turns", [&](Town& t) {
          const auto door = t.layer(12);
          t.set(door, S::LayerPlane::InPlan, {0, 0});
          t.s.tween(door, P::PlaneTurn, t.span(0, 20), turned(1, -1), turned(1, 1.4));
          t.flags(door, -2, -3, 2, 3, 1, kRed, kStone);
        }, 10, 8}, kSame, 16, kFine);
  // Edge-on in the middle of the shutter, it is seen before and after.
  near({"a door that turns past its edge", [&](Town& t) {
          const auto door = t.layer(12);
          t.set(door, S::LayerPlane::InPlan, {0, 0});
          t.s.tween(door, P::PlaneTurn, t.span(8, 4), turned(1, kDown * -1 - .9), turned(1, kDown * -1 + .7));
          t.box(t.layer(20), 0, 0, 20, 4, kStone), t.flags(door, -2, -3, 2, 3, 1, kRed, kDark);
        }, 10, 8}, .7, 80, kFine);  // a line of few pixels, whose pattern is seen from one side alone
  near({"a soft floor in a travel", [&](Town& t) { street(t), lens(t, .4, 16), travels(t, {-1, 0, 20}, {1, 0, 18}); }, 10, 8}, kSame, 13, kFine);
  // While nothing of the pane changes, its place among the layers does.
  for (const double angle : {0., .3})
    near({angle ? "a boy goes through a pane that is turned" : "a boy goes through a pane", [&](Town& t) {
            const auto boy = t.layer(13.125);
            t.box(t.plane(12, {0, 0}, turned(1, angle)), 0, 0, 5, 4, kBlue), t.box(boy, 0, -1, 1.5, 4, kRed);
            t.s.tween(boy, P::Distance, t.span(8, 4), kit::constant({13.125}), kit::constant({11.125}));
          }, 10, 8}, kSame, 24);  // the picture by rays has him where he is in the middle of the shutter
  near({"two walls through one another in a travel", [&](Town& t) {
          t.flags(t.plane(14, {0, 0}, turned(1, .9)), -6, -3, 6, 3, 1, kRed, kStone), t.flags(t.plane(14, {0, 0}, turned(1, -.7)), -6, -3, 6, 3, 1, kBlue, kDark);
          travels(t, {-2, 0, 20}, {2, 0, 20});
        }, 10, 8}, kSame, 60, kFine);  // the cover of each goes to its own side of the line, its colour is the pixel's mean: a pattern's hidden part mixes in
}

/// Pictures, gradients, glows, soft edges, blurs and groups, on what lies and on what leans.
TEST_F(PlanesGpu, EveryPaintLiesAndLeansAsItIsDrawn) {
  struct Case {
    const char* name;
    std::function<void(Town&)> make;
    double mean = kSame, high = 13;
  };
  const auto street = [](Town& t) {
    const auto floor = t.floor();
    t.flags(floor, -14, -6, 14, 34, 2, kStone, kDark);
    return floor;
  };
  const auto adds = [](Town& t, std::uint32_t node) { t.s.pkg->composition->nodes[node]->blend = S::BlendMode::Plus; };
  const auto dusk = [](Town& t) { return t.s.stop_list({{0, kInk}, {.3, kBlue}, {.7, {.9, .45, .3}}, {1, {1, .9, .6}}}); };
  constexpr double kSmall = 21;  // an image seen small has the edges between its tiles from its coarser copies, as on a card
  const std::vector<Case> cases{
      {"a picture on a floor", [&](Town& t) { t.painted(t.floor(), 0, 9, 24, 30, t.tiles(), true); }, kSame, kSmall},
      {"a picture on a wall that sweeps by", [&](Town& t) { street(t), t.painted(t.plane(12, {-3, 0}, turned(1, 1.1)), -1, 0, 14, 8, t.tiles(), true); }, kSame, kSmall},
      {"a gradient along a floor", [&](Town& t) { t.painted(t.floor(), 0, 14, 30, 40, t.s.gradient<S::LinearGradientT>(dusk(t), {-.2, -1, 0}, {.2, 1, 0})); }},
      {"a gradient up a wall that sweeps by", [&](Town& t) { street(t), t.painted(t.plane(12, {-3, 0}, turned(1, 1.1)), -1, 0, 14, 8, t.s.gradient<S::LinearGradientT>(dusk(t), {-1, -1, 0}, {1, 1, 0})); }},
      {"a pool of light on a floor",
       [&](Town& t) {
         const auto pool = t.lies(street(t));
         const auto glow = t.s.stop_list({{0, {.6, .4, .15}, 1}, {.4, {.4, .22, .07}, .6}, {1, {.2, .1, .02}, 0}});
         t.painted(pool, 0, 5, 12, 12, t.s.gradient<S::RadialGradientT>(glow, {0, 0, 0}, {0, 0, 1})), adds(t, pool);
       }},
      {"what ends softly, on a floor and on a wall",
       [&](Town& t) {
         const auto stain = t.lies(street(t)), wall = t.plane(12, {2, 0}, turned(1, -.9));
         t.s.edge_with(t.box(stain, -2, 5, 5, 8, kInk, .8), t.s.edge(.5));
         t.s.edge_with(t.box(wall, 2, 0, 6, 4, kRed), t.s.edge(.3));
       }},
      {"a blurred shadow beside what throws it",
       [&](Town& t) {
         const auto on = t.lies(street(t));
         const auto shadow = t.s.whole_picture(on, 0, .7);
         const auto thing = t.box(on, -1, 4, 3, 4, kGreen);
         t.s.base(shadow, P::FillColor, kit::constant({kInk[0], kInk[1], kInk[2]}));
         t.s.paint_with(shadow, true, t.s.soft_picture(thing, {.5, .5}, true), S::PaintUnit::User, std::array<double, 6>{1, 0, 0, 1, 1.5, 1});
       }},
      {"half-clear parts of one drawing on a wall",
       [&](Town& t) {
         street(t);
         const auto wall = t.plane(12, {0, 0}, turned(1, .9)), both = t.s.group(wall);
         t.s.base(both, P::LayerOpacity, kit::constant({.6}));
         t.box(both, -1, 0, 5, 4, kRed), t.box(both, 1, -1, 4, 3, kBlue), t.painted(both, 2, 1, 3, 2, t.tiles(64, 4), true);
       }},
  };
  for (const Case& c : cases)
    for (const char* how : {"sharp", "soft", "in a travel"}) {
      const bool soft = how[1] == 'o', moves = how[0] == 'i';
      near({(std::string(c.name) + ", " + how).c_str(), [&](Town& t) {
              c.make(t);
              if (soft) t.s.base(t.camera, P::Aperture, kit::constant({.3})), t.s.base(t.camera, P::FocusDistance, kit::constant({25}));
              if (moves) travels(t, {-1, 0, 20}, {1, 0, 18});
            }, 10, moves ? 8u : 1u}, c.mean, c.high);
    }
}

/// A sign that begins upright as it was seen on its wall is, at that moment, the picture of the wall; and it stands among the
/// others as an upright layer does.
TEST_F(PlanesGpu, WhatIsTakenOffItsWallIsAsItWasSeen) {
  if (ExactPictures::drawing()) return;  // it has none
  for (const bool soft : {false, true}) {
    const auto shown = [&](bool taken, bool boy) {
      const std::string name = std::string("a sign ") + (taken ? "off" : "on") + " its wall" + (soft ? ", soft" : "") + (boy ? ", and a boy" : "");
      const Filmed film({name.c_str(), [&](Town& t) {
                           const auto floor = t.floor();
                           t.flags(floor, -10, -6, 10, 34, 2, kStone, kDark);
                           const auto sign = t.plane(12, {-1, 0}, turned(1, .8));
                           t.flags(sign, -4, -2, 3, 2.4, 1, kRed, kStone);
                           if (taken) {
                             auto& e = t.entry(sign, S::Stands::World, t.span(10, 4), true);
                             e.anchor = std::make_unique<S::Vec2>(-1, 0);
                             t.choose(sign, 10, 2);
                           }
                           if (boy) t.box(t.stands(14, floor), 0, -2.2, 1, 3.5, kGreen, .7), t.box(t.layer(10), 1, -1, 1, 4, kBlue, .7);
                           if (soft) t.s.base(t.camera, P::Aperture, kit::constant({.3})), t.s.base(t.camera, P::FocusDistance, kit::constant({30}));
                         }});
      const Frame d = film.described();
      if (!d) throw std::runtime_error("nothing described");
      stage->resources = film.resources();
      const Picture got = stage->draw(d, kWide, kHigh);
      keep(name, got);
      return got;
    };
    const Off o = apart(shown(true, false), shown(false, false));
    std::printf("taken off%s: mean %.3f  99.9%% %.2f  most %.1f\n", soft ? ", soft" : "", o.mean, o.high, o.most);
    if (!soft) EXPECT_LE(o.most, 2);  // each picture is kept in steps of its own; its blur would be even over all of it
    shown(true, true);
  }
}

/// A drawing painted as a picture and bent on a net, on a wall that is turned, is the drawing whose corners were moved by hand.
TEST_F(PlanesGpu, APictureBentOnAWallIsTheDrawingBentByHand) {
  if (ExactPictures::drawing()) return;  // it has none
  const auto to = [](double x, double y) { return x < 0 ? Point{x, y} : Point{1.5 * x, y + .3 * x}; };
  for (const double angle : {.6, 1.2}) {
    const auto shown = [&](bool net) {
      const std::string name = std::string("bars bent ") + (net ? "on a net" : "by hand") + ", turned by " + std::to_string(angle);
      const Filmed film({name.c_str(), [&](Town& t) {
                           using V = S::PathVerb;
                           const std::vector<V> four{V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close};
                           const auto filled = [&](std::uint32_t n, Rgb c) {
                             t.s.base(n, P::FillColor, kit::constant({c[0], c[1], c[2]})), t.s.base(n, P::FillOpacity, kit::constant({1})), t.s.base(n, P::StrokeOpacity, kit::constant({0}));
                           };
                           t.box(t.layer(30), 0, 0, 30, 14, kStone);
                           const auto wall = t.plane(12, {0, 0}, turned(1, angle));
                           std::uint32_t in = wall;
                           if (net) in = t.s.group(), t.s.base(in, P::Translation, kit::constant({900, 0, 0}));  // the drawing itself is out of sight
                           for (int k = -6; k < 6; ++k) {
                             const double x = .5 * k + .1, wide = .3;
                             std::vector<double> corners;
                             for (const auto& [u, v] : {std::pair{x, -1.8}, {x + wide, -1.8}, {x + wide, 1.8}, {x, 1.8}}) {
                               const Point p = net ? Point{u, v} : to(u, v);
                               corners.insert(corners.end(), p.begin(), p.end());
                             }
                             filled(t.s.path(in, kit::path_data(four, corners)), k % 3 ? kRed : kGreen);
                           }
                           if (!net) return;
                           const auto carrier = t.s.path(wall, kit::path_data(four, {-4, -3, 6, -3, 6, 4, -4, 4}));
                           filled(carrier, {1, 1, 1});
                           std::vector<float> rest;
                           std::vector<double> now(12);
                           for (std::size_t k = 0; k < 6; ++k) {
                             const double u = 4. * (double(k % 3) - 1), v = k < 3 ? -2.5 : 2.5;
                             const Point p = to(u, v);
                             rest.push_back(float(u)), rest.push_back(float(v)), now[k] = p[0], now[6 + k] = p[1];
                           }
                           const auto zero = t.s.b.constant(0), one = t.s.b.constant(1);
                           t.s.lies_on(carrier, t.s.rest_mesh(rest, {0, 1, 4, 0, 4, 3, 1, 2, 5, 1, 5, 4}, {{kit::linear_data(6, now), {one, zero, zero, one}}}));
                           t.s.paint_with(carrier, true, t.s.soft_picture(in, {0, 0}), S::PaintUnit::Rest);
                         }});
      const Frame d = film.described();
      if (!d) throw std::runtime_error("nothing described");
      stage->resources = film.resources();
      const Picture got = stage->draw(d, kWide, kHigh);
      keep(name, got);
      return got;
    };
    const Off o = apart(shown(true), shown(false));
    std::printf("bent on a wall turned by %.1f: mean %.3f  99.9%% %.2f  most %.1f  contrast %.3f\n", angle, o.mean, o.high, o.most, o.contrast);
    EXPECT_LE(o.mean, .8);
    EXPECT_GT(o.contrast, .85);
  }
}

/// A picture that is blurred along one of its own axes alone, or more along one, on a wall that is turned: as the same drawing with its axes
/// changed over, blurred along the other. Its two passes go along x and then along y, whichever is the wider.
TEST_F(PlanesGpu, ABlurAlongOneAxisGoesAlongThatAxisOnAWall) {
  if (ExactPictures::drawing()) return;  // it has none
  for (const auto& [along, across] : {std::pair{.4, 0.}, {.03, 0.}, {.5, .04}})
    for (const bool tinted : {false, true}) {
      const auto shown = [&](bool over) {
        const std::string name = "blurred " + std::to_string(along) + " by " + std::to_string(across) + (tinted ? ", tinted" : "") + (over ? ", its axes changed over" : "");
        const Filmed film({name.c_str(), [&](Town& t) {
                             t.box(t.layer(30), 0, 0, 30, 14, kStone);
                             const auto wall = t.plane(12, {0, 0}, turned(1, .9)), in = t.s.group();
                             t.s.base(in, P::Translation, kit::constant({900, 0, 0}));  // the drawing itself is out of sight
                             for (int k = -3; k < 4; ++k) {
                               const double x = 1.1 * k, y = .3 * k, wide = .5, high = 2;
                               const Rgb c = tinted ? kInk : k % 2 ? kRed : kGreen;
                               over ? t.box(in, y, -x, high, wide, c) : t.box(in, x, y, wide, high, c);
                             }
                             const auto shows = t.s.whole_picture(wall, 0);
                             if (tinted) t.s.base(shows, P::FillColor, kit::constant({kBlue[0], kBlue[1], kBlue[2]}));
                             const std::array<double, 2> sigma = over ? std::array{across, along} : std::array{along, across};
                             t.s.paint_with(shows, true, t.s.soft_picture(in, sigma, tinted), S::PaintUnit::User,
                                            over ? std::array<double, 6>{0, 1, -1, 0, 0, -900} : std::array<double, 6>{1, 0, 0, 1, -900, 0});
                           }});
        const Frame d = film.described();
        if (!d) throw std::runtime_error("nothing described");
        stage->resources = film.resources();
        const Picture got = stage->draw(d, kWide, kHigh);
        keep(name, got);
        return got;
      };
      const Off o = apart(shown(false), shown(true));
      std::printf("blurred %.2f by %.2f%s: mean %.3f  99.9%% %.2f  most %.1f  contrast %.3f\n", along, across, tinted ? ", tinted" : "", o.mean, o.high, o.most, o.contrast);
      EXPECT_GT(o.contrast, .95);  // of two that show nothing it is 0
      EXPECT_LE(o.mean, .2);
      EXPECT_LE(o.high, 4);
    }
}

/// What a plane covers says neither how much light it has nor what still passes it: many over one another, light where nothing
/// covers, and a lamp's own light through the ground that it stands on.
TEST_F(PlanesGpu, NoLightOfAPlaneIsLost) {
  const auto adds = [](Town& t, std::uint32_t node) { t.s.pkg->composition->nodes[node]->blend = S::BlendMode::Plus; };
  const auto lens = [](Town& t) { t.s.base(t.camera, P::Aperture, kit::constant({.3})), t.s.base(t.camera, P::FocusDistance, kit::constant({14})); };
  // Boards one behind another, each larger than those before it by less than its distance makes it smaller; so many hide the
  // pixels of the middle. `clear`: they let half of what is behind them through, and some layers stand between them.
  const auto boards = [](Town& t, bool clear, double angle) {
    const Rgb of[] = {kRed, kStone, kGreen, kDark, kBlue, {.9, .8, .2}, {.2, .7, .8}, {.6, .3, .7}, {.9, .5, .2}};
    for (int k = 0; k < 9; ++k) t.box(t.plane(10 + k, {0, 0}, turned(1, angle)), .1 * k, 0, 3 + .5 * k, 3 + .4 * k, of[k], clear ? .5 : 1);
    if (clear) t.box(t.layer(12.5), 0, 1, 1, 5, kInk), t.box(t.layer(16.5), 0, -1, 7, 1, kStone);
  };
  for (const double angle : {0., .5}) {
    const std::string turned_ = angle ? ", turned" : "";
    near({("nine boards" + turned_).c_str(), [&](Town& t) { boards(t, false, angle); }}, kSame, 13);
    near({("nine clear boards and two layers" + turned_).c_str(), [&](Town& t) { boards(t, true, angle); }}, kSame, 13);
  }
  // Its nine edges go over one line of pixels, each by its own mean over the shutter.
  near({"nine boards in a travel", [&](Town& t) { boards(t, false, .5), travels(t, {-1, 0, 20}, {1, 0, 20}); }, 10, 8}, kSame, 26);
  for (const bool soft : {false, true}) {
    const auto name = [&](const char* of) { return std::string(of) + (soft ? ", soft" : ""); };
    near({name("a light on a plane of its own").c_str(), [&](Town& t) {
            const auto glow = t.plane(12, {0, 0}, turned(1, .6));
            t.box(t.layer(20), 0, 0, 30, 4, kBlue), t.box(glow, 0, 0, 4, 5, {.5, .3, .1}), adds(t, glow);
            if (soft) lens(t);
          }}, kSame, 13);
    near({name("a light that goes through a wall").c_str(), [&](Town& t) {
            const auto glow = t.plane(12, {0, 0}, turned(1, .8));
            t.box(t.plane(12, {0, 0}, turned(1, -.5)), 0, 0, 8, 3, kBlue), t.box(glow, 0, 0, 6, 5, {.5, .3, .1}), adds(t, glow);
            if (soft) lens(t);
          }}, kSame, 13);
    near({name("a lamp that stands on a floor").c_str(), [&](Town& t) {
            const auto floor = t.floor(), lamp = t.stands(12, floor), mixed = t.stands(15, floor);
            t.flags(floor, -10, -6, 10, 34, 2, kStone, kDark);
            t.box(lamp, -2, -2.5, 2, 3, {.4, .3, .1}), adds(t, lamp);  // its light goes on below the line where it stands
            t.box(mixed, 2, -1.6, .4, 2.6, kRed), adds(t, t.box(mixed, 2, -2.2, 2, 2.4, {.4, .3, .1}));  // so does what shines about a post
            t.box(t.layer(9), 0, -3, 8, .5, kGreen, .5);
            if (soft) lens(t);
          }}, kSame, 13);
  }
}

/// What lies in one place goes by its number; a figure who hides his ground lets what is between them be seen; and what is nearer
/// is laid by itself before what is farther, though both ask for looks.
TEST_F(PlanesGpu, WhatIsBetweenThemStays) {
  for (const bool soft : {false, true}) {
    const auto name = [&](const char* of) { return std::string(of) + (soft ? ", soft" : ""); };
    const auto lens = [&](Town& t) {
      if (soft) t.s.base(t.camera, P::Aperture, kit::constant({1})), t.s.base(t.camera, P::FocusDistance, kit::constant({40}));
    };
    near({name("two floors in one place").c_str(), [&](Town& t) {
            t.box(t.floor(), -2, 8, 8, 20, kStone), t.box(t.floor(), 2, 8, 8, 14, kRed);
            lens(t);
          }}, .3, 16, kRays);
    near({name("a mist between a ground and who stands on it").c_str(), [&](Town& t) {
            const auto floor = t.floor();
            t.box(floor, 0, 14, 40, 40, kStone);
            t.box(t.layer(12), 0, -2, 14, 4, kBlue, .5), t.box(t.stands(14, floor), 0, -2.5, 3, 5, kGreen);
            lens(t);
          }}, .3, 16, kRays);
    near({name("a crossing before a crossing").c_str(), [&](Town& t) {
            for (const double z : {30., 9.})
              for (int k = 0; k < 4; ++k) t.box(t.plane(z, {(z > 20 ? 1 : -1) + .2 * k, 0}, turned(1, .4 * k - .5)), (z > 20 ? 1 : -1) + .2 * k, 0, z > 20 ? 18 : 3, z > 20 ? 12 : 2, k % 2 ? kRed : kBlue, z > 20 ? 1 : .6);
            t.box(t.layer(17), 3, 2, 5, 4, kGreen, .5);
            lens(t);
          }}, .3, 16, kRays);
  }
}

/// Where planes meet, against rays that each have their own order and their own cover: neither layer's mean is laid over the
/// other's there as if they had nothing to do with one another.
TEST_F(PlanesGpu, WherePlanesMeet) {
  constexpr double kFloor = -1.5 / .7;  // of a wall 14 ahead
  const Rgb a{.7, .5, .4}, b{.5, .4, .35};
  struct Case {
    const char* name;
    std::function<void(Town&)> make;
    double mean = .15, high = 9;
  };
  const auto corner = [&](double left, double right, bool through, double opacity) {
    return [=](Town& t) {
      const auto l = t.plane(14, {0, 0}, turned(1, left)), r = t.plane(14, {0, 0}, turned(1, right));
      t.box(l, through ? -3 : -4, 0, through ? 10 : 8, 6, a, opacity), t.box(r, through ? 3 : 4, 0, through ? 10 : 8, 6, b, opacity);
    };
  };
  const auto ends = [&](Town& t, double at, bool boy) {  // the floor, at a wall 14 ahead
    const auto floor = t.floor();
    t.box(floor, 0, (at - 6) / 2, 40, at + 6, kStone);
    t.box(t.layer(14), 0, (kFloor + 3) / 2, 16, 3 - kFloor, a);  // by whose units the floor is at kFloor, too
    if (boy) t.box(t.stands(13.6, floor), .5, -1.2, 1, 2.2, kGreen);
  };
  const std::vector<Case> cases{
      {"an inner corner", corner(.9, -.7, false, 1)},
      {"an outer corner", corner(-.7, .9, false, 1)},
      {"walls through one another", corner(.9, -.7, true, 1), .2, 16},  // where their soft tops meet, half covered both
      {"half-opaque walls that end there", corner(.9, -.7, false, .5)},
      {"half-opaque walls through one another", corner(.9, -.7, true, .5)},
      {"a wall on a floor",
       [&](Town& t) {
         t.box(t.floor(), 0, 14, 40, 40, kStone);
         t.box(t.plane(14, {0, 0}, turned(1, .5)), 0, (kFloor + 2) / 2, 8, 2 - kFloor, a);
       }},
      // The same with walls that face the camera: a plane is met by an upright layer as by another plane. In a travel their own
      // sharp edges are off by up to 16 codes, as an upright layer's are.
      {"a floor that ends at an upright wall", [&](Town& t) { ends(t, 5, false); }, .3, 16},
      {"a floor that ends at an upright wall, with a boy", [&](Town& t) { ends(t, 5, true); }, .3, 16},
      {"a floor that runs on under an upright wall", [&](Town& t) { ends(t, 30, false); }, .3, 16},
      {"a floor that runs on under an upright wall, with a boy", [&](Town& t) { ends(t, 30, true); }, .3, 16},
      {"a half-clear boy and what lies under the floor behind him",
       [&](Town& t) {
         const auto floor = t.floor();
         t.box(floor, 0, 14, 40, 40, kStone), t.box(t.plane(17, {0, 0}, turned(1, .4)), 0, -2, 9, 8, a), t.box(t.layer(19), 0, -3, 5, 9, b);
         t.box(t.stands(13.6, floor), .5, -2.4, 3, 4, kGreen, .5);
       }, .3, 16},
      {"a floor that goes through a boy who stands on nothing",
       [&](Town& t) {
         t.box(t.floor(), 0, 14, 40, 40, kStone);
         t.box(t.layer(14), 0, -1.6, 2, 3.4, kGreen);  // some of him under it
       }, .3, 16},
      {"a room with an upright back wall",
       [&](Town& t) {
         ends(t, 5, false);
         t.box(t.plane(14, {-4, 0}, turned(1, 1.3)), -4 - 5, (kFloor + 3) / 2, 10, 3 - kFloor, kBlue);
       }, .5, 21},
      {"a door ajar in its frame",
       [&](Town& t) {
         const auto wall = t.plane(14, {0, 0}, turned(1, .3));
         t.box(wall, -4, 0, 6, 5, a), t.box(wall, 5, 0, 6, 5, a);
         const double far = 14 - .7 * std::sin(.3), x = -20 * .7 * std::cos(.3) / far;  // the hinge
         t.box(t.plane(far, {x, 0}, turned(1, 1.1)), x + 1.5, 0, 3, 5, b);
       }},
      {"a corner of a room",
       [&](Town& t) {
         t.box(t.floor(), 0, 14, 40, 40, kStone);
         const auto l = t.plane(14, {0, 0}, turned(1, .9)), r = t.plane(14, {0, 0}, turned(1, -.7));
         t.box(l, -4, (kFloor + 3) / 2, 8, 3 - kFloor, a), t.box(r, 4, (kFloor + 3) / 2, 8, 3 - kFloor, b);
       }, .3, 10},
      {"a corner of a room, all through one another",
       [&](Town& t) {
         t.box(t.floor(), 0, 14, 40, 40, kStone);
         const auto l = t.plane(14, {0, 0}, turned(1, .9)), r = t.plane(14, {0, 0}, turned(1, -.7));
         t.box(l, -3, 0, 10, 6, a), t.box(r, 3, 0, 10, 6, b);
       }, .95, 23},  // and what of them lies under the floor, past its soft edge
  };
  for (const Case& c : cases)
    for (const char* how : {"sharp", "soft", "in a travel"}) {
      const bool soft = how[1] == 'o', moves = how[0] == 'i';
      const std::string name = std::string(c.name) + ", " + how;
      SCOPED_TRACE(name);
      const Filmed film({name.c_str(), [&](Town& t) {
                           c.make(t);
                           if (soft) t.s.base(t.camera, P::Aperture, kit::constant({1})), t.s.base(t.camera, P::FocusDistance, kit::constant({30}));
                           if (moves) travels(t, {-4, 0, 20}, {4, 0, 19});
                         }, 10, moves ? 16u : 1u});
      judge(name, film, c.mean, c.high, kRays);
    }
}

/// Narrow sides that share their edges close: what lies behind them is seen nowhere between them, sharp, through the lens and in
/// a travel, though each covers but a part of what a pixel sees, and more of them lie under one than anything counts.
TEST_F(PlanesGpu, SidesThatMeetAddUp) {
  constexpr int kSides = 24;
  constexpr double kFar = 14, kRound = .62;  // metres: about 8 px a side, 60 px across
  const auto ring = [&](Town& t) {
    t.box(t.layer(30), 0, 0, 40, 20, {1, 1, 1});
    for (int k = 0; k < kSides; ++k) {
      const double turn = 2 * std::numbers::pi * (k + .5) / kSides, z = kFar - kRound * std::cos(turn), x = 20 * kRound * std::sin(turn) / z;
      const double wide = 2 * kRound * std::tan(std::numbers::pi / kSides) * 20 / z;
      t.box(t.plane(z, {x, 0}, turned(1, turn)), x, 0, wide, 5 * kFar / z, kBlue);
    }
  };
  for (const std::string how : {"sharp", "soft", "very soft", "in a travel", "soft, in a travel"}) {
    const std::string name = "a ring of sides, " + how;
    SCOPED_TRACE(name);
    const bool soft = how.contains("soft"), moves = how.contains("travel");
    const Filmed film({name.c_str(), [&](Town& t) {
                         ring(t);
                         if (soft) t.s.base(t.camera, P::Aperture, kit::constant({how[0] == 'v' ? 1.2 : .6})), t.s.base(t.camera, P::FocusDistance, kit::constant({40}));
                         if (moves) travels(t, {-2, 0, 20}, {2, 0, 19});
                       }, 10, moves ? 16u : 1u});
    judge(name, film, kSame, 13, kRays, [&](const Picture& got, const Picture& want) {
      double most = 0;  // in the middle, light of what is behind
      for (int y = kHigh / 2 - 20; y < kHigh / 2 + 20; ++y)
        for (int x = kWide / 2 - 14; x < kWide / 2 + 14; ++x)
          for (int c = 0; c < 3; ++c) most = std::max(most, double(std::fabs(got.at[std::size_t(4 * (y * kWide + x) + c)] - want.at[std::size_t(4 * (y * kWide + x) + c)])));
      std::printf("%-60s in the middle %.4f of light\n", name.c_str(), most);
      EXPECT_LE(most, how[0] == 'v' ? .015 : .01);
    });
  }
}

/// Two wide soft edges that pass over one another by a tenth of a pixel a frame, on an even ground: one set of looks for all
/// pixels errs alike in neighbours, which would stand in the blur as bars and crawl. Upright edges as these cover as much of
/// one another as can be, or as little: so of what the lens makes of each by itself it is known what both together show.
TEST_F(PlanesGpu, SoftEdgesPassOverOneAnotherWithoutSteps) {
  if (ExactPictures::drawing()) return;  // it has none
  constexpr int kAcross = 240, kDown_ = 135, kFrames = 8;
  constexpr double kGround = .5, kLight = .9, kInk = .2;  // not black, where a thousandth of the light is three codes
  for (const bool same : {false, true}) {  // two that come from both sides, or a nearer one before a larger
    std::vector<double> before;
    double most = 0, bar = 0, crawl = 0;
    for (int f = 0; f < kFrames; ++f) {
      const auto drawn = [&](bool light, bool ink) {
        const std::string name = std::string("soft edges, ") + (same ? "one before another " : "from both sides ") + std::to_string(f) + (light ? ink ? "" : ", light" : ", ink");
        const Filmed film({name.c_str(), [&](Town& t) {
                             t.box(t.layer(30), 0, 0, 40, 20, {kGround, kGround, kGround});
                             if (light) t.box(t.plane(16, {0, 0}, turned(1, .5)), same ? -4 : 4.1, 0, 8, 20, {kLight, kLight, kLight});
                             if (ink) t.box(t.plane(12, {0, 0}, turned(1, -.4)), -4 + f * .1 * 8 / kDown_, 0, 8, 20, {kInk, kInk, kInk});
                             t.s.base(t.camera, P::Aperture, kit::constant({1.2})), t.s.base(t.camera, P::FocusDistance, kit::constant({40}));
                           }});
        const Frame d = film.described();
        stage->resources = film.resources();
        Picture p = stage->draw(d, kAcross, kDown_);
        keep(name, p);
        return p;
      };
      const Picture got = drawn(true, true), light = drawn(true, false), ink = drawn(false, true);
      const double ground = decoded(float(kGround)), bright = decoded(float(kLight)), dark = decoded(float(kInk));
      std::vector<double> off;
      for (int x = 0; x < kAcross; ++x) {
        const std::size_t i = std::size_t(4 * (kDown_ / 2 * kAcross + x));
        const double a = (light.at[i] - ground) / (bright - ground), b = (ink.at[i] - ground) / (dark - ground);
        const double seen = same ? std::max(a - b, 0.) : std::min(a, 1 - b);
        off.push_back(255 * (encoded(got.at[i]) - encoded(float(bright * seen + dark * b + ground * (1 - seen - b)))));
        if (x <= kAcross / 4) off.back() = 0;  // their other edges
        most = std::max(most, std::fabs(off.back()));
        if (x) bar = std::max(bar, std::fabs(off[std::size_t(x)] - off[std::size_t(x) - 1]));
        if (f) crawl = std::max(crawl, std::fabs(off.back() - before[std::size_t(x)]));
      }
      before = std::move(off);
    }
    std::printf("soft edges, %-19s off by %.2f codes, %.2f from pixel to pixel, %.2f from frame to frame\n", same ? "one before another:" : "from both sides:", most, bar, crawl);
    EXPECT_LE(most, 3);
    EXPECT_LE(bar, 2);
    EXPECT_LE(crawl, same ? 1.2 : .5);  // where the farther one begins to be seen past the nearer's edge
  }
}

/// Where more pixels ask for their looks than a frame has room for, its things' means lay all of it: the same picture every time,
/// soft where they go through one another and nowhere without what is there.
TEST_F(PlanesGpu, WithoutRoomForTheirLooksPlanesAreLaidByTheirMeans) {
  if (ExactPictures::drawing()) return;  // those of the scenes above
  Stage small(32, .01);
  for (const double by : {.9, .3}) {
    const std::string name = "walls through one another, by means " + std::to_string(by);
    const Filmed film({name.c_str(), [&](Town& t) {
                         const auto l = t.plane(14, {0, 0}, turned(1, by)), r = t.plane(14, {0, 0}, turned(1, -by));
                         t.box(t.layer(30), 0, 0, 40, 20, {1, 1, 1});
                         t.box(l, -2, 0, 9, 6, {.7, .5, .4}), t.box(r, 2, 0, 9, 6, {.7, .5, .4});
                         t.s.base(t.camera, P::Aperture, kit::constant({1})), t.s.base(t.camera, P::FocusDistance, kit::constant({40}));
                       }});
    const Frame d = film.described();
    small.resources = film.resources();
    const Picture one = small.draw(d, kWide, kHigh), two = small.draw(d, kWide, kHigh);
    keep(name, one);
    EXPECT_EQ(one.raw, two.raw);
    // Both are of one colour, so where they cross nothing is seen but that.
    double most = 0;
    for (int y = kHigh / 2 - 20; y < kHigh / 2 + 20; ++y)
      for (int x = kWide / 2 - 40; x < kWide / 2 + 40; ++x)
        for (int c = 0; c < 3; ++c) most = std::max(most, double(std::fabs(encoded(one.at[std::size_t(4 * (y * kWide + x) + c)]) - std::array{.7f, .5f, .4f}[std::size_t(c)])));
    EXPECT_LE(255 * most, 1);
  }
  EXPECT_TRUE(gpu::testkit::noErrors(*small.device));
}

/// Nor is a frame of a film's size refused: a Mac takes no dispatch that may last too long, however many pixels ask.
TEST_F(PlanesGpu, AFrameOf2160LinesIsTaken) {
  if (ExactPictures::drawing()) return;
  Stage usual(32);  // with the room that a render has
  const Filmed film({"a wall through a floor, large", [&](Town& t) {
                       t.box(t.floor(), 0, 14, 40, 40, kStone);
                       t.box(t.plane(14, {0, 0}, turned(1, .5)), 0, 0, 12, 8, {.7, .5, .4});
                       t.s.base(t.camera, P::Aperture, kit::constant({1})), t.s.base(t.camera, P::FocusDistance, kit::constant({30}));
                     }});
  usual.resources = film.resources();
  const Picture got = usual.draw(film.described(), 3840, 2160);
  EXPECT_EQ(got.at.size(), std::size_t(4) * 3840 * 2160);
  EXPECT_TRUE(gpu::testkit::noErrors(*usual.device));
}

/// A soft shadow and a sharp patch on paving, out of focus: at rest, sliding, and in the frame in which the sliding begins. What
/// slides has a picture of its own, and is blurred by itself: that may not show where it begins.
TEST_F(PlanesGpu, WhatBeginsToSlideKeepsItsShade) {
  for (const int from : {30, 10, 5}) {  // later than the frame; with it; before it
    const std::string name = from > 10 ? "patches at rest" : from == 10 ? "patches that begin to slide" : "patches that slide";
    near({name.c_str(), [&](Town& t) {
            const auto floor = t.floor(), shadow = t.lies(floor), patch = t.lies(floor);
            t.flags(floor, -14, -6, 14, 34, .5, kStone, kDark);
            for (int k = 0; k < 8; ++k) t.box(shadow, 0, 4, 6 - .6 * k, 6 - .6 * k, kInk, .1);
            t.box(patch, 4, 3, 3, 4, kRed);
            t.s.base(t.camera, P::Aperture, kit::constant({.4})), t.s.base(t.camera, P::FocusDistance, kit::constant({30}));
            if (from < 20)
              for (const auto l : {shadow, patch}) t.s.tween(l, P::Translation, t.span(from, 10), kit::constant({0, 0, 0}), kit::constant({1.5, 0, 0}));
          }, 10, 8}, .35, 13);
  }
}

}  // namespace
}  // namespace palladion::render::world2d::test
