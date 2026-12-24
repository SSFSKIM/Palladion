// Where a drawing on a plane is seen, by the frame's description and by the exact renderer (tests/reference/paint,
// standing.h), which has the same page and an arithmetic of its own: scenes at random, of planes laid out one after
// another, drawings that lie on them and figures that stand there, under a camera that goes, turns and shifts its lens
// and a frame that zooms.
#include <cmath>
#include <map>
#include <random>

#include "palladion/scene/planes.h"
#include "standing.h"
#include "world_scene.h"

namespace palladion::scene::test {
namespace {

namespace exact = palladion::reference::standing;
using Point = std::array<double, 2>;

struct Dice {
  std::mt19937 of;
  double in(double low, double high) { return std::uniform_real_distribution<double>(low, high)(of); }
  bool one_in(int n) { return std::uniform_int_distribution<int>(1, n)(of) == 1; }
  S::ValueUnion turn(double most) {
    std::array<double, 3> axis{in(-1, 1), in(-1, 1), in(-1, 1)};
    const double l = std::hypot(axis[0], axis[1], axis[2]) + 1e-9, a = in(-most, most) / 2;
    return constant({axis[0] / l * std::sin(a), axis[1] / l * std::sin(a), axis[2] / l * std::sin(a), std::cos(a)});
  }
};

struct Random : World {
  Dice dice;
  std::vector<std::uint32_t> layers;

  explicit Random(unsigned seed) : dice{std::mt19937(seed)} {
    const auto whole = [&] { return span(int(dice.in(0, 4)), int(dice.in(8, 14))); };
    s.base(camera, P::LensShift, constant({dice.in(-.2, .2), dice.in(-.2, .2)}));
    s.tween(camera, P::Translation, whole(), constant({0, 0, 20}), constant({dice.in(-3, 3), dice.in(-2, 2), dice.in(14, 24)}));
    s.tween(camera, P::Rotation, whole(), constant({0, 0, 0, 1}), dice.turn(0.3));
    const double zoom = dice.in(0.7, 1.6);
    s.tween(view, P::Scale, whole(), constant({1, 1, 1}), constant({zoom, zoom, 1}));
    s.tween(view, P::Translation, whole(), constant({0, 0, 0}), constant({dice.in(-1, 1), dice.in(-1, 1), 0}));
    s.tween(view, P::Angle, whole(), constant({0}), constant({dice.in(-.5, .5)}));
    // The last of them stands.
    for (int k = 0; k < 4; ++k) add(k == 3);
  }
  void add(bool stands) {
    const std::uint32_t l = s.group(view);
    // Two entries, the second from the middle of the scene on, some of them as the first is seen there.
    const std::uint32_t at = span(std::int64_t(dice.in(5, 13)), 0);
    entry(l), entry(l, S::Stands::World, at, dice.one_in(2) && !stands);
    s.base(l, P::WorldChoice, constant({1}));
    s.tween(l, P::WorldChoice, at, constant({1}), constant({2}));
    const double from = dice.in(8, 14);
    s.base(l, P::Distance, constant({from}));
    s.tween(l, P::Distance, span(1, 12), constant({from}), constant({dice.in(8, 14)}));
    const bool wall = dice.one_in(2);
    const double a = wall ? 0 : -std::numbers::pi / 2 + dice.in(0, 0.3);
    s.base(l, P::PlaneTurn, constant({std::sin(a / 2), 0, 0, std::cos(a / 2)}));
    if (wall || dice.one_in(3)) s.tween(l, P::PlaneTurn, span(3, 12), dice.turn(0.6), dice.turn(0.6));
    const std::uint32_t ground = layers.empty() ? 0 : layers[std::size_t(dice.in(0, double(layers.size()) - 1e-9))];
    const bool lies = !layers.empty() && !stands && dice.one_in(2);
    for (std::size_t k = 0; k < 2; ++k) {
      S::WorldLayerT& e = *node(l).world[k];
      if (stands || lies) e.on = ground, e.on_as = stands ? S::OnLayer::Stands : S::OnLayer::Lies;
      if (stands) continue;
      // In plan only on what is in plan itself.
      const bool may = !lies || node(ground).world[0]->plane == S::LayerPlane::InPlan;
      e.plane = may && (k ? node(l).world[0]->plane == S::LayerPlane::InPlan : dice.one_in(2)) ? S::LayerPlane::InPlan : S::LayerPlane::AsSeen;
      e.anchor = std::make_unique<S::Vec2>(dice.in(-2, 2), dice.in(-3.5, -1));
    }
    square(l);
    if (!stands) layers.push_back(l);
  }
};

TEST(PlanesJudged, EachPlaceIsSeenWhereTheExactRendererSeesIt) {
  int cards = 0, places = 0, refused = 0;
  std::map<std::string, int> why;
  for (unsigned seed = 1; seed <= 120; ++seed) {
    Random w(seed);
    w.span.finish(20);
    ir::Diagnostics said;
    Opened o;
    o.built = build(w.s);
    ASSERT_TRUE(o.built);
    if (o.scene = OpenedScene::open(o.built->file, said); !o.scene) {  // an entry begins with its anchor past the horizon
      ++refused, ++why[messages(said)];
      continue;
    }
    const auto evaluator = eval::SceneEvaluator::create(*o.built->container, said);
    ASSERT_TRUE(evaluator) << messages(said);
    Worker worker(o.scene);
    const auto node_of = [&](std::uint32_t entity) { return o.built->container->package()->entities()->Get(entity)->node(); };
    for (const std::int64_t f : {0, 4, 9, 13, 19}) {
      SCOPED_TRACE("scene " + std::to_string(seed) + ", frame " + std::to_string(f));
      ir::Diagnostics d;
      const auto frame = worker.describe(f, {1, 360u}, d);
      if (!frame) {
        ADD_FAILURE() << messages(d);
        continue;
      }
      const eval::EvaluatedScene now = evaluator->evaluate(evaluator->grid().frame_start(f));
      const exact::Layers judge(*o.built->container, *evaluator, now);
      const double height = frame->view->frame_size[1];
      const CameraStep& eye = frame->view->steps[0];
      const double lens = height / 2 / std::tan(double(eye.vertical_fov) / 2);
      static const std::vector<Card> none;
      const auto& shown = frame->scene3 ? frame->scene3->cards : none;
      std::map<std::uint32_t, std::uint32_t> grounds;  // the numbers of the shown ones, by their nodes
      for (const Card& c : shown)
        if (!judge.ground(node_of(c.entity))) grounds[node_of(c.entity)] = c.layer->ground;
      for (const SeenLayer& l : frame->world)
        if (const auto on = judge.ground(node_of(l.entity)); on && grounds.contains(*on)) EXPECT_EQ(l.ground, grounds[*on]);
      for (const Card& c : shown) {
        const S::NodeT& drawn = *w.s.pkg->composition->nodes[node_of(c.entity)];
        // In plan on another's plan it has that one's own places, which ScenePlanes judges.
        if (drawn.world[0]->plane == S::LayerPlane::InPlan && drawn.world[0]->on != 0xFFFFFFFFu) continue;
        ++cards;
        if (const auto on = judge.ground(node_of(c.entity)); on && grounds.contains(*on)) EXPECT_EQ(c.layer->ground, grounds[*on]);
        const auto onto = judge.onto_plane(node_of(c.entity));
        ASSERT_TRUE(onto);
        const reference::Nine before = judge.plane_seen(node_of(c.entity), now);
        for (const Point p : {Point{0, 0}, {0, -3}, {3, -2}, {-4, 1}, {1, 3}, {-2, -5}}) {
          const reference::P2 q{p[0], p[1]};
          const double third = reference::at(reference::row_of(*onto, 2), q);
          const reference::P2 on = reference::on(*onto, q);
          const double z = reference::at(reference::row_of(before, 2), on);
          const Mat4& m = c.plane[0];
          std::array<double, 4> x{}, v{};
          for (std::size_t k = 0; k < 4; ++k) x[k] = double(m[k]) * p[0] + double(m[4 + k]) * p[1] + double(m[12 + k]);
          for (std::size_t k = 0; k < 4; ++k)
            for (std::size_t j = 0; j < 4; ++j) v[k] += double(eye.view_from_world[4 * j + k]) * x[j];
          // Next to the drawing's horizon a place is as uncertain as its binary32 numbers make it.
          const double size = std::fabs(double(m[3]) * p[0]) + std::fabs(double(m[7]) * p[1]) + std::fabs(double(m[15]));
          if (std::fabs(x[3]) < 0.02 * size) continue;
          EXPECT_EQ(third > 0, x[3] > 0);
          const double mine = -v[2] / v[3];
          EXPECT_NEAR(mine / z, 1, 2e-3) << z;
          if (std::fabs(z) < 0.5 || std::fabs(z) > 200) continue;
          ++places;
          const reference::P2 seen = reference::on(before, on);
          const double by = 1e-3 * (1 + std::hypot(seen.x, seen.y));
          EXPECT_NEAR(lens * v[0] / v[3] / mine + double(eye.shift[0]) * height, seen.x, by);
          EXPECT_NEAR(lens * v[1] / v[3] / mine + double(eye.shift[1]) * height, seen.y, by);
        }
      }
    }
    if (HasFailure()) return;
  }
  EXPECT_GT(cards, 400);
  EXPECT_GT(places, 3000);
  std::string said;
  for (const auto& [text, n] : why) said += std::to_string(n) + " x " + text + "\n";
  EXPECT_LT(refused, 20) << said;
}

}  // namespace
}  // namespace palladion::scene::test
