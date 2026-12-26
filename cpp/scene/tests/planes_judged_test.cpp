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
  std::vector<std::uint32_t> layers, all;  // those on planes; and the figure too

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
    for (int k = 0; k < 5; ++k) add(k == 4);
  }
  /// Three entries, by which it may lie or stand on another each time.
  void add(bool stands) {
    const std::uint32_t l = s.group(view);
    const std::int64_t first = std::int64_t(dice.in(4, 9)), then = std::int64_t(dice.in(first + 1, 15));
    const std::array<std::uint32_t, 3> at{0, span(first, 0), span(then, 0)};
    entry(l), s.base(l, P::WorldChoice, constant({1}));
    for (std::size_t k = 1; k < 3; ++k) {
      entry(l, S::Stands::World, at[k], !stands && dice.one_in(2));
      s.tween(l, P::WorldChoice, at[k], constant({double(k)}), constant({double(k + 1)}));
    }
    const double from = dice.in(8, 14), to = dice.in(8, 14);
    const bool wall = dice.one_in(2), turns = wall || dice.one_in(3);
    const double a = wall ? 0 : -std::numbers::pi / 2 + dice.in(0, 0.3);
    const std::uint32_t goes = span(1, 12), during = span(3, 12);
    const std::array<S::ValueUnion, 2> turn{dice.turn(0.6), dice.turn(0.6)};
    const auto stand = [&](std::uint32_t n) {
      s.base(n, P::Distance, constant({from}));
      s.tween(n, P::Distance, goes, constant({from}), constant({to}));
      s.base(n, P::PlaneTurn, constant({std::sin(a / 2), 0, 0, std::cos(a / 2)}));
      if (turns) s.tween(n, P::PlaneTurn, during, turn[0], turn[1]);
    };
    stand(l);
    // In plan it lies on what is in plan itself, all the time.
    const bool plan = !stands && dice.one_in(2);
    std::vector<std::uint32_t> under;
    for (const std::uint32_t g : layers)
      if (!plan || node(g).world[0]->plane == S::LayerPlane::InPlan) under.push_back(g);
    for (std::size_t k = 0; k < 3; ++k) {
      S::WorldLayerT& e = *node(l).world[k];
      if (!under.empty() && (stands || dice.one_in(3) || k * dice.in(0, 1) > 0.4))
        e.on = under[std::size_t(dice.in(0, double(under.size()) - 1e-9))], e.on_as = stands ? S::OnLayer::Stands : S::OnLayer::Lies;
      if (stands) continue;
      e.plane = plan ? S::LayerPlane::InPlan : S::LayerPlane::AsSeen;
      e.anchor = std::make_unique<S::Vec2>(dice.in(-2, 2), dice.in(-3.5, -1));
    }
    finish(l, !stands);
    if (stands || !dice.one_in(3)) return;
    // And another ground that goes as this one does by itself: wherever that lies on nothing, the two are in one plane.
    const std::uint32_t twin = s.group(view);
    s.base(twin, P::WorldChoice, constant({1}));
    for (std::size_t k = 0; k < 3; ++k) {
      const S::WorldLayerT& of = *node(l).world[k];
      S::WorldLayerT& e = k ? entry(twin, S::Stands::World, at[k], of.as_seen && dice.one_in(3)) : entry(twin);
      e.plane = of.plane, e.anchor = std::make_unique<S::Vec2>(*node(l).world[k]->anchor);
      if (k) s.tween(twin, P::WorldChoice, at[k], constant({double(k)}), constant({double(k + 1)}));
    }
    stand(twin);
    finish(twin, true);
  }
  void finish(std::uint32_t l, bool ground) {
    if (dice.one_in(5)) s.base(l, P::Visible, constant({0}));
    if (dice.one_in(2)) s.base(l, P::ZIndex, constant({std::floor(dice.in(-3, 4))}));
    square(l);
    all.push_back(l);
    if (ground) layers.push_back(l);
  }
};

/// The layers that show, with all that those are on: of all whose ground is there already, or that lie on none, the one that
/// is painted first comes next.
std::vector<std::uint32_t> in_turn(const Random& w, const eval::EvaluatedScene& now) {
  const auto entry = [&](std::uint32_t l) -> const S::WorldLayerT& {
    return *w.s.pkg->composition->nodes[l]->world[std::size_t(now.nodes[l][P::WorldChoice][0]) - 1];
  };
  std::vector<std::uint32_t> all, painted, out;
  const auto has = [](const std::vector<std::uint32_t>& v, std::uint32_t l) { return std::ranges::find(v, l) != v.end(); };
  for (const std::uint32_t l : w.all)
    if (now.nodes[l].visible)
      for (std::uint32_t at = l; at != 0xFFFFFFFFu && !has(all, at); at = entry(at).on) all.push_back(at);
  painted = all;
  std::ranges::sort(painted, {}, [&](std::uint32_t l) { return std::pair(now.nodes[l][P::ZIndex][0], l); });
  while (out.size() < all.size())
    for (const std::uint32_t l : painted) {
      const S::WorldLayerT& e = entry(l);
      if (has(out, l) || (e.on != 0xFFFFFFFFu && e.on_as == S::OnLayer::Lies && !has(out, e.on))) continue;
      out.push_back(l);
      break;
    }
  return out;
}

/// Whether two planes that are seen so, a place of each to the picture with its distance, are one.
bool one_plane(const reference::Nine& a, const reference::Nine& b) {
  // Three places of the one, as the picture has them, on the other: as far off there.
  const std::optional<reference::Nine> back = reference::inverse(b);
  if (!back) return false;
  for (const Point p : {Point{0, 0}, {1, 0}, {0, 1}}) {
    const reference::P2 q{p[0], p[1]};
    const double z = reference::at(reference::row_of(a, 2), q);
    if (!(std::fabs(reference::at(reference::row_of(*back, 2), reference::on(a, q)) * z - 1) < 1e-7)) return false;
  }
  return true;
}

TEST(PlanesJudged, EachPlaceIsSeenWhereTheExactRendererSeesIt) {
  int cards = 0, places = 0, refused = 0, shared = 0;
  std::map<std::string, int> why;
  for (unsigned seed = 1; seed <= 400; ++seed) {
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
      const std::vector<std::uint32_t> order = in_turn(w, now);
      const auto rank = [&](std::uint32_t node) { return std::uint32_t(std::ranges::find(order, node) - order.begin()) + 1; };
      // The first in its plane of all that lie on nothing.
      const auto plane = [&](std::uint32_t ground) {
        for (const std::uint32_t n : order)
          if (judge.on_plane(n) && judge.ground(n).value_or(n) == n && (n == ground || one_plane(judge.plane_seen(n, now), judge.plane_seen(ground, now)))) {
            shared += n != ground;
            return rank(n);
          }
        return 0u;
      };
      for (const SeenLayer& l : frame->world) {
        const auto on = judge.ground(node_of(l.entity));
        EXPECT_EQ(l.rank, shown.empty() ? 0 : rank(node_of(l.entity)));
        EXPECT_EQ(l.ground, on && !shown.empty() ? plane(*on) : 0);
      }
      for (const Card& c : shown) {
        const std::uint32_t node = node_of(c.entity);
        EXPECT_EQ(c.layer->rank, rank(node));
        EXPECT_EQ(c.layer->ground, plane(judge.ground(node).value_or(node)));
        ++cards;
        const auto onto = judge.onto_plane(node);
        ASSERT_TRUE(onto);
        const reference::Nine before = judge.plane_seen(node, now);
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
  EXPECT_GT(cards, 2000);
  EXPECT_GT(places, 3000);
  EXPECT_GT(shared, 100);
  std::string said;
  for (const auto& [text, n] : why) said += std::to_string(n) + " x " + text + "\n";
  EXPECT_LT(refused, 200) << said;
}

}  // namespace
}  // namespace palladion::scene::test
