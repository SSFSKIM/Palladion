// Time of its own for a node (package.fbs Node.shown_frame, Node.own_time; own_times.h) in the frame program: random
// scenes of every kind of node, with times of every kind on some of them, described in every mode as production has them;
// and what it is for: a frame that shows what the one before it showed is told so without being described, and one in
// which a held thing stands runs none of its steps.
#include <gtest/gtest.h>

#include <algorithm>
#include <functional>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <vector>

#include "corpus.h"
#include "palladion/scene/frame_program.h"
#include "program.h"
#include "still.h"
#include "table_build.h"
#include "world_scene.h"

namespace palladion::scene::test {
namespace {

using V = S::PathVerb;

std::unique_ptr<S::ExprRefT> of(E e) {
  auto r = std::make_unique<S::ExprRefT>();
  r->outputs = {e.id};
  return r;
}
void own_time(Package& s, std::uint32_t node, E seconds) { s.pkg->composition->nodes[node]->own_time = of(seconds); }
void hold(Package& s, std::uint32_t node, double n) {
  s.pkg->composition->nodes[node]->shown_frame = of(floor(s.b.param(0) / n) * n);
}

/// Paints that are worked out from other nodes, some of them in the groups `up` and some of them moved, by the time or by a
/// clip: light from forms and lamps, the light between a lamp's places, a gradient, an image and a blurred shape that move by
/// themselves; nets at rest that bend; and soft edges with a grain, whose places move.
struct AnyPaints {
  std::vector<std::uint32_t> paints, nets, edges, moving;
  AnyPaints(Package& s, Spans& span, std::span<const std::uint32_t> up, std::mt19937_64& rng, const std::function<E()>& value) {
    const auto below = [&](std::uint64_t n) { return std::uint32_t(rng() % n); };
    const auto real = [&](double lo, double hi) { return lo + (hi - lo) * double(rng() >> 11) * 0x1p-53; };
    const auto somewhere = [&] { return up[below(up.size())]; };
    const E t = s.b.time(), zero = s.b.constant(0), one = s.b.constant(1);
    const auto sometimes = [&](std::uint32_t n, P property, std::vector<double> to) {
      if (below(2)) s.tween(n, property, span(below(10), 1 + below(8)), from_current(), constant(std::move(to)));
    };
    const auto anything = [&] { return below(3) == 0 ? t * real(-2, 2) : below(2) ? value() : s.b.constant(real(-1, 1)); };
    const auto stops = s.stop_list({{0, {1, 1, 0.8}}, {1, {0.1, 0.1, 0.3}, 0}}, somewhere());
    sometimes(stops + 1, P::StopOffset, {0.4});
    std::vector<std::uint32_t> lamps;
    for (int k = 0; k < 3; ++k) {
      const auto g = s.group(somewhere());
      if (below(2)) s.base(g, P::Translation, expr({anything().id, zero.id, zero.id}));
      moving.push_back(g);
      lamps.push_back(s.form_lamp({real(-2, 2), real(-2, 2), 1}, g, k == 2 ? S::FormLampKind::Far : S::FormLampKind::Near));
      sometimes(lamps.back(), P::Translation, {real(-2, 2), 0, 2}), sometimes(lamps.back(), P::LightGain, {0.5});
    }
    for (int k = 0; k < 2; ++k) {
      S::FormPieceT limb;
      limb.from = 0, limb.to = 1;
      const auto form = s.form({zero.id, zero.id, zero.id, one.id, anything().id, one.id, zero.id, s.b.constant(0.4).id}, {limb}, somewhere());
      sometimes(form, P::FormMelt, {0.4});
      const auto lit = s.form_paint(form, {0.6, 0.4, 0.3}, somewhere());
      sometimes(lit, P::FillColor, {0.2, 0.2, 0.9});
      for (const auto lamp : lamps)
        if (below(3)) sometimes(s.form_light(lit, lamp, stops, 0.2, 0.1), P::LightAt, {0.6});
      paints.push_back(lit);
    }
    const auto field = s.field_paint(stops, {4, 4}, somewhere());
    s.field_set(field, eval::test::line_data(8, 4, 1), {-100, 100}, 1);
    sometimes(s.field_set(field, eval::test::line_data(8, 4, 3), {-100, 100}, 0.1), P::FieldWeight, {1});
    sometimes(field, P::FieldOffset, {0.5}), sometimes(field, P::FieldSoftness, {1});
    paints.push_back(field);
    const auto wash = s.gradient<S::LinearGradientT>(stops, {-1, 0, 0}, {1, 0, 0}, S::Spread::Pad, somewhere());
    sometimes(wash, P::GradientTo, {3, 0, 0});
    const auto photo = s.image_paint(eval::test::image_data(2, 1, {255, 0, 0, 255, 0, 0, 255, 255}), false, somewhere());
    sometimes(photo, P::Translation, {1, 0, 0}), sometimes(photo, P::Angle, {2});
    paints.insert(paints.end(), {wash, photo});
    for (int k = 0; k < 2; ++k)
      nets.push_back(s.rest_mesh({-1, -1, 1, -1, 1, 1, -1, 1}, {0, 1, 2, 0, 2, 3},
                                 {{eval::test::linear_data(4, {-1, 1, 1, -1, -1, -1, 1, 1}), {one, zero, zero, one}},
                                  {eval::test::linear_data(4, {0, 0, 1, 1}), {anything(), zero}}},
                                 somewhere()));
    for (int k = 0; k < 2; ++k) {
      const auto e = edges.emplace_back(s.edge(0.3, {{-1, 0, 0.2}, {1, 1, 1}}, somewhere()));
      sometimes(e, P::EdgeSoftness, {0.8}), sometimes(e + 1, P::Translation, {0, 1, 0}), sometimes(e + 2, P::EdgeSoftness, {0});
      s.base(e, P::Grain, expr({(anything() * 0.2 + 0.4).id}));
    }
    grain = photo;
  }
  std::uint32_t any(std::mt19937_64& rng) const { return paints[rng() % paints.size()]; }
  std::uint32_t grain = 0;  // the picture of the edges'
};

/// A scene of some twenty nodes of every kind, `domains` of them with a time of their own; `painted`: its shapes by any paint.
std::unique_ptr<Built> any_scene(std::uint64_t seed, std::int64_t frames, int& domains, bool painted = false) {
  std::mt19937_64 rng(seed);
  const auto below = [&](std::uint64_t n) { return std::uint32_t(rng() % n); };
  const auto real = [&](double lo, double hi) { return lo + (hi - lo) * double(rng() >> 11) * 0x1p-53; };
  Package s(24);
  Spans span{s, {}};
  const E t = s.b.time(), zero = s.b.constant(0), one = s.b.constant(1);
  const bool three_d = seed % 5 == 0;
  if (three_d) {
    const auto cam = s.camera();
    s.tween(cam, P::Translation, span(3, 6), constant({0, -6, 1}), constant({1, -5, 1}));
    s.light();
  }
  std::uint32_t top = 0;
  if (seed % 3 == 0) {  // a camera over the drawing
    top = s.group();
    s.pkg->composition->view_group = top;
    if (seed % 2) s.tween(top, P::Translation, span(2, 9), constant({0, 0, 0}), constant({1.5, -0.75, 0}));
  }
  std::vector<std::uint32_t> groups{top}, all;
  for (int k = 0; k < 2; ++k) groups.push_back(s.group(top)), all.push_back(groups.back());
  std::vector<std::uint32_t> trackers;
  for (int k = 0; k < 4; ++k) {
    const auto n = tracker(s, k == 0 ? 0 : groups[below(groups.size())]);
    if (below(2)) s.base(n, P::Value, expr({(t * real(-1, 1) + real(0, 1)).id, zero.id}));
    else {
      s.base(n, P::Value, constant({real(0, 1), 0}));
      s.tween(n, P::Value, span(below(8), 1 + below(8)), from_current(), constant({real(-1, 2), 0}));
    }
    trackers.push_back(n);
  }
  // Of every other scene, numbers that count and go by the film's frame, each in some group or one of several in a group of
  // their own; and outside every group what says times, one directly and one through another value.
  std::vector<std::uint32_t> says;
  if (seed % 2 == 0) {
    const auto counts = [&](std::uint32_t up, bool marked) {
      const auto n = tracker(s, up);
      s.base(n, P::Value, expr({(floor(t * real(4, 30)) * real(0.03, 0.2)).id, zero.id}));
      s.pkg->composition->nodes[n]->at_opening = marked;
      return n;
    };
    const auto together = s.group(groups[below(groups.size())]);
    s.pkg->composition->nodes[together]->at_opening = true;
    trackers.push_back(counts(groups[below(groups.size())], true));
    trackers.push_back(counts(together, false)), trackers.push_back(counts(together, false));
    says.push_back(counts(0, true)), says.push_back(tracker(s, 0));
    s.base(says[1], P::Value, expr({(read(s, says[0], C::Property, 0, P::Value) * 0.7 + t * (seed % 4 ? 0.0 : 0.3)).id, zero.id}));
  }
  const auto stops = s.stop_list({{0, {1, 0, 0}}, {1, {0, 0, 1}}});
  const auto wash = s.gradient<S::LinearGradientT>(stops, {-1, 0, 0}, {1, 0, 0});
  s.tween(wash, P::GradientTo, span(4, 8), constant({1, 0, 0}), constant({3, 0, 0}));
  const auto value = [&] { return read(s, trackers[below(trackers.size())], C::Property, 0, P::Value); };
  /// A place at the scene's own time, by some rule.
  const auto place = [&](std::uint32_t n) {
    switch (below(6)) {
      case 0: s.base(n, P::Translation, constant({real(-3, 3), real(-2, 2), 0})); break;
      case 1: s.base(n, P::Translation, expr({(t * real(-2, 2)).id, value().id, zero.id})); break;
      case 2:
        s.base(n, P::Translation, constant({real(-3, 3), 0, 0}));
        s.tween(n, P::Translation, span(below(10), 1 + below(8)), from_current(), constant({real(-3, 3), 1, 0}));
        break;
      case 3:
        s.base(n, P::Angle, constant({0}));
        s.spring(n, P::Angle, span(below(6), 2 + below(12)), constant({2}), 60, 5);
        break;
      case 4:
        s.step(n, P::Translation, span(below(6), 2 + below(12)),
               {(s.b.param(1) + s.b.param(5) * value()).id, s.b.param(2).id, s.b.param(3).id}, n);
        break;
      default: s.base(n, P::Translation, expr({value().id, real(0, 1) < 0.5 ? value().id : zero.id, zero.id})); break;
    }
    if (below(4) == 0) {
      s.base(n, P::Visible, constant({double(below(2))}));
      s.tween(n, P::Visible, span(1 + below(12), 0), constant({1}), constant({1}));
      if (below(2)) s.tween(n, P::Visible, span(13 + below(8), 0), constant({0}), constant({0}));
    } else if (below(6) == 0) {  // on and off, frame by frame
      s.step(n, P::Visible, span(below(6), 4 + below(12)), {select(lt(s.b.param(1), s.b.constant(0.5)), one, zero).id}, n);
    } else if (below(8) == 0) {
      s.base(n, P::Visible, expr({select(lt(sin(t * 9.0), zero), one, zero).id}));
    }
    if (below(5) == 0) s.base(n, P::ZIndex, expr({select(lt(t, s.b.constant(real(0, 1))), one, zero).id}));
    if (below(5) == 0) s.tween(n, P::Opacity, span(below(12), 1 + below(6)), constant({1}), constant({0.25}));
  };
  std::optional<AnyPaints> any;
  if (painted) {
    any.emplace(s, span, groups, rng, value);
    all.insert(all.end(), any->moving.begin(), any->moving.end());
  }
  std::vector<std::uint32_t> shapes;
  const auto paint = [&](std::uint32_t n) {
    const auto unit = [&] { return below(2) ? S::PaintUnit::Rest : below(2) ? S::PaintUnit::Box : S::PaintUnit::User; };
    const auto use = [&](bool fill) {
      const auto by = any->any(rng);
      const bool form = s.pkg->composition->nodes[by]->kind.AsFormPaint();
      s.paint_with(n, fill, by, form && below(2) ? S::PaintUnit::User : form ? S::PaintUnit::Rest : unit());
    };
    s.lies_on(n, any->nets[below(2)]);
    if (below(4)) use(true);
    if (below(3) == 0) use(false);
    if (below(3) == 0) {
      auto& edge = s.edge_with(n, any->edges[below(2)]);
      if (!edge.grain && below(2)) edge.grain = std::make_unique<S::PaintUseT>(), edge.grain->node = any->grain;
    }
    shapes.push_back(n);
  };
  const std::uint32_t count = 6 + below(14);
  for (std::uint32_t k = 0; k < count; ++k) {
    const std::uint32_t up = groups[below(groups.size())];
    std::uint32_t n = 0;
    const E v = s.b.param(0);
    switch (below(three_d ? 9 : 8)) {
      case 0:
      case 1:
        n = s.group(up);
        groups.push_back(n);
        if (below(4) == 0) s.pkg->composition->nodes[n]->isolate = true;
        break;
      case 2: n = s.curve(up, v, sin(v * 3.0 + (below(2) ? t : value())), 0, 2); break;
      case 3: n = s.expr_path(up, path_verbs(std::vector<V>{V::MoveTo, V::LineTo}), {value(), zero, t, one}); break;
      case 4:
        n = s.curve(up, v, v * v, -1, 1);
        s.tween(n, P::TrimEnd, span(below(8), 2 + below(8)), constant({0}), constant({1}));
        break;
      case 8: n = s.surface(0, s.b.param(0), s.b.param(1), sin(s.b.param(0) * 3.0 + (below(2) ? t : value()))); break;
      default:
        if (painted && below(3) == 0) {  // a head of three drawings, two with something of their own
          std::vector<S::PathSourceUnion> heads(3);
          for (auto& u : heads) {
            S::PathResourceT r;
            r.data = std::make_unique<S::ResourceRef>(s.ref(unit_square()));
            u.Set(std::move(r));
          }
          n = s.path_switch(up, std::move(heads));
          paint(n);
          auto& alternates = s.pkg->composition->nodes[n]->kind.AsPath2D()->source.AsPathSwitch()->alternates;
          alternates[1]->fill_paint = std::make_unique<S::PaintUseT>();
          alternates[1]->fill_paint->node = any->any(rng);
          alternates[2]->rest = any->nets[below(2)];
          s.base(n, P::Choice, constant({1}));
          for (std::int64_t at = 1 + below(4); at < 18; at += 2 + below(6)) span.choose(n, at, 1 + below(3));
          s.base(n, P::FillOpacity, constant({1}));
          break;
        }
        n = s.path(up, unit_square());
        if (painted) paint(n);
        else if (below(3) == 0) s.paint_with(n, true, wash);
        else if (below(2)) s.base(n, P::FillColor, expr({value().id, zero.id, one.id}));
        s.base(n, P::FillOpacity, constant({1}));
        if (below(5) == 0 && up != top) s.pkg->composition->nodes[n]->part = S::Part::Clip, s.pkg->composition->nodes[n]->kind.AsPath2D()->edge = eval::kNone;
        break;
    }
    if (!s.pkg->composition->nodes[n]->kind.AsGroup() && !s.pkg->composition->nodes[n]->kind.AsSurface()) {
      s.base(n, P::StrokeOpacity, constant({1}));
      s.base(n, P::StrokeWidth, constant({0.05}));
    }
    place(n);
    all.push_back(n);
  }
  // A clip is its group's first of them, and its only one.
  std::vector<char> clipped(s.pkg->composition->nodes.size(), 0);
  for (const std::uint32_t n : all) {
    auto& node = *s.pkg->composition->nodes[n];
    if (node.part == S::Part::Clip && std::exchange(clipped[std::size_t(node.parent)], char(1))) node.part = S::Part::Content;
  }
  // A blurred picture of a shape, which moves by itself, beside it.
  std::erase_if(shapes, [&](std::uint32_t n) { return s.pkg->composition->nodes[n]->part == S::Part::Clip; });
  if (!shapes.empty()) {
    const auto of = shapes[below(shapes.size())];
    const auto shadow = s.soft_picture(of, {0.1, 0.1}, false, false, top);
    s.tween(shadow, P::Angle, span(below(8), 6), constant({0}), constant({1}));
    s.whole_picture(std::uint32_t(s.pkg->composition->nodes[of]->parent), shadow);
  }
  // A tracker written after all else, as the SDK writes one that nothing places: it says times, and a thing on twos reads
  // what goes by them beside what it says.
  const auto last = tracker(s), twos = s.group();
  s.base(last, P::Value, expr({(t * 0.5 - 0.1).id, zero.id}));
  hold(s, twos, 2);
  const auto held = s.path(twos, unit_square()), on = s.path(0, unit_square());
  s.base(on, P::Translation, expr({(read(s, all.back(), C::Property, 0) + read(s, last, C::Property, 0, P::Value)).id, zero.id, zero.id}));
  s.base(held, P::Translation, expr({read(s, on, C::Property, 0).id, one.id, zero.id}));
  // Something in a layer that is ahead of the scene, a value of the scene's that follows it, and in a layer that is behind
  // things that follow that: they see the first as the scene has it at their own time, which no frame may show.
  const auto ahead = s.group(), behind = s.group(), moves = s.path(ahead, unit_square());
  own_time(s, ahead, t + real(0.1, 0.9)), own_time(s, behind, t - real(0.1, 0.9));
  s.tween(moves, P::Translation, span(0, 6 + below(8)), constant({0, 1, 0}), constant({1, 1, 0}));
  const auto follows = tracker(s);
  const E half = read(s, moves, below(2) ? C::Property : C::World, 0) * 2.0;
  s.base(follows, P::Value, expr({(below(2) ? half + t : half).id, zero.id}));
  for (int k = 0; k < 2; ++k) {
    const auto n = s.path(behind, unit_square());
    s.base(n, P::Translation, expr({(read(s, follows, C::Property, 0, P::Value) + t * double(k)).id, one.id, zero.id}));
    s.base(n, P::FillOpacity, constant({1}));
  }
  domains = 3;
  for (const std::uint32_t n : all) {
    if (below(3)) continue;
    ++domains;
    const std::uint32_t how = below(says.empty() ? 7 : 10);
    if (how <= 2 || how == 6) hold(s, n, double(2 + below(3)));
    if (how == 2 || how == 3) own_time(s, n, t - real(-0.3, 0.5));
    if (how == 4) own_time(s, n, t * real(0.2, 2.5));
    if (how == 5) own_time(s, n, t - floor(t / 0.25) * 0.25);
    if (how == 6) own_time(s, n, read(s, seed % 2 ? last : trackers[0], C::Property, 0, P::Value));  // outside every group
    if (how >= 7) own_time(s, n, read(s, says[how == 7], C::Property, 0, P::Value) + t * (how == 9 ? 0.4 : 0.0));
  }
  if (seed % 2 == 0 && below(2)) s.pkg->composition->nodes[trackers[below(trackers.size())]]->at_opening = true;
  span.finish(frames);
  ir::Diagnostics d;
  auto built = ir::build_package(s.wire(), d);
  if (!built) {
    EXPECT_TRUE(d.contains("BAKE_INPUT_UNAVAILABLE")) << seed << ": " << messages(d);
    return nullptr;
  }
  auto out = std::make_unique<Built>();
  out->file = std::move(built->file);
  out->container = ir::parse_container(out->file, ir::Verify::Full, d);
  EXPECT_TRUE(out->container) << messages(d);
  return out;
}

void compare_random_scenes(bool painted) {
  const std::uint64_t seeds = kSanitized ? 6 : 80;
  int with = 0, compared = 0;
  std::uint64_t shortcut = 0;
  for (std::uint64_t seed = 1; seed <= seeds; ++seed) {
    int domains = 0;
    const auto built = any_scene(seed, 20, domains, painted);
    if (!built) continue;
    ++compared;
    with += domains;
    for (const VerifyResult& r : expect_same("own-times-" + std::to_string(seed), *built)) shortcut += r.shortcut;
    if (::testing::Test::HasFailure()) return;
  }
  std::printf("own times: %d scenes, %d domains, %llu frames by the shortcut\n", compared, with, (unsigned long long)shortcut);
  EXPECT_GT(compared, int(seeds) - 8);
}
TEST(SceneOwnTimes, RandomScenesAreAsProductionHasThem) { compare_random_scenes(false); }
/// No snapshot holds these paints: each frame is compared with one written of a full evaluation (Worker::describe_oracle).
TEST(SceneOwnTimes, RandomScenesByEveryPaintAreAsAFullEvaluationHasThem) { compare_random_scenes(true); }

struct Opened {
  std::unique_ptr<Built> built;
  std::shared_ptr<const OpenedScene> scene;
};
Opened opened(Package& s, Spans& span, std::int64_t frames) {
  span.finish(frames);
  Opened o;
  o.built = build(s);
  ir::Diagnostics d;
  if (o.built) o.scene = OpenedScene::open(o.built->file, d);
  EXPECT_TRUE(o.scene) << messages(d);
  return o;
}
std::vector<OpenedScene::Run> runs(const Opened& o, std::int64_t frames, std::uint32_t steps = 1) {
  return o.scene->runs(0, frames, {steps, 360});
}

/// A walker on twos: a leg that swings and one that bends a curve, in a body.
std::uint32_t walker(Package& s, std::uint32_t parent) {
  const auto body = s.group(parent);
  const auto leg = s.path(body, unit_square());
  styled(s, leg);
  s.base(leg, P::Angle, expr({sin(s.b.time() * 6.0).id}));
  const auto arm = s.curve(body, s.b.param(0), sin(s.b.param(0) + s.b.time() * 5.0), 0, 2);
  styled(s, arm, 0.05, 0);
  return body;
}

TEST(SceneOwnTimes, AHeldFrameIsOneWithTheFrameBeforeIt) {
  Package s(24);
  Spans span{s, {}};
  const auto body = walker(s, 0);
  hold(s, body, 2);
  const auto o = opened(s, span, 12);
  ASSERT_TRUE(o.scene);
  for (const std::uint32_t steps : {1u, 8u}) {
    const auto got = runs(o, 12, steps);
    ASSERT_EQ(got.size(), 6u) << steps;
    for (std::size_t k = 0; k < got.size(); ++k) EXPECT_EQ(got[k], (OpenedScene::Run{std::int64_t(2 * k), 2}));
  }
  Worker w(o.scene);
  ir::Diagnostics d;
  std::uint64_t before = 0;
  for (std::int64_t f = 0; f < 12; ++f) {
    ASSERT_TRUE(w.describe(f, {8}, d)) << messages(d);
    const std::uint64_t now = w.counts().steps_run;
    if (f % 2) EXPECT_EQ(now, before) << f;
    before = now;
  }
}

TEST(SceneOwnTimes, AFormulaSeesWhatStandsAtItsOwnInstant) {
  // Many instants at a time (eval/formulas.h): a square outside that follows one held inside, one inside that follows a
  // value outside and one beside it, and one further in that follows both.
  Package s(24);
  Spans span{s, {}};
  const E t = s.b.time(), zero = s.b.constant(0);
  const auto at_x = [&](std::uint32_t n, E x) { s.base(n, P::Translation, expr({x.id, zero.id, zero.id})); };
  const auto x_of = [&](std::uint32_t n) { return read(s, n, C::Property, 0, P::Translation); };
  const auto square = [&](std::uint32_t up) {
    const auto n = s.path(up, unit_square());
    styled(s, n);
    return n;
  };
  const auto lead = square(s.group()), held = s.group(), inside = square(held), beside = square(held);
  const auto late = s.group(held), further = square(late), after = square(s.group());
  at_x(lead, sin(t * 3.0));
  hold(s, held, 3);
  own_time(s, held, t * 0.7);
  at_x(inside, x_of(lead) + t);
  at_x(beside, x_of(inside) * 2.0 + t);
  own_time(s, late, t - 0.25);
  at_x(further, x_of(lead) + x_of(beside));
  at_x(after, x_of(beside) + x_of(further) * t);
  const auto o = opened(s, span, 48);
  ASSERT_TRUE(o.scene);
  expect_same("formulas of many times", *o.built);
  EXPECT_EQ(o.scene->formula_counts().formulas, 3u) << "all but the two that follow a thing at another time";
}

TEST(SceneOwnTimes, CopiesInALayerHaveTheirRowsAtItsTime) {
  // Meshes for the rows of a table that stands outside, whose samples go on with the time, whose sizes follow a tracker
  // outside and whose colours the time itself: in a layer that is late by fifteen frames, and in none. Where the table stands
  // along its samples goes on with the time, is moved by a clip, and is that of a table in the layer.
  struct Made {
    std::shared_ptr<const FrameDescription> at;
    const Draw3& draw() const { return at->scene3->draw(0); }
  };
  enum class Table { Goes, Moved, Inside };
  const auto rows = [](const Made& m) { return std::array{m.draw().copied->places->hash, m.draw().copied->looks->hash}; };
  const auto frames_of = [&](double late, Table table, bool only_table = false) {
    std::vector<Made> frames;
    eval::test::Rows s;
    s.camera(), s.light();
    const auto out = tracker(s);
    Spans span{s, {}};
    s.tween(out, P::Value, span(5, 9), constant({1, 0}), constant({2, 0}));
    const auto layer = s.group();
    if (late != 0) own_time(s, layer, s.b.time() - late);
    const auto rocks = s.table(3);
    if (table == Table::Inside || only_table) s.pkg->composition->nodes[rocks]->parent = layer;
    s.column(rocks, "at", eval::test::Kind::Place, 3, S::ColumnSource::Sampled);
    for (int k = 0; k < 12; ++k) s.samples(rocks, {{0, 0, 0, 1, double(k), 0, 2, 0, 0}});
    s.formula(rocks, "size", {read(s, out, C::Property, 0, P::Value) * s.b.constant(0.5)});
    s.formula(rocks, "tint", {s.b.time() * s.b.param(0), s.b.constant(0), s.b.constant(1)}, eval::test::Kind::Color);
    if (table != Table::Goes) {
      s.along(rocks, s.b.constant(0));
      s.tween(rocks, P::SampleTime, span(3, 14), constant({0}), constant({9.3 / 24}));
    }
    S::CopiesT c;
    c.table = rocks, c.place = 0, c.size = 1;
    S::NodeKindUnion u;
    u.Set(std::move(c));
    const auto copies = s.add(std::move(u), only_table ? 0 : layer, "Copies"), rock = s.mesh(copies);
    s.base(rock, P::BaseColor, expr({s.b.column(s.reads(rocks, 2, 0)).id, s.b.column(s.reads(rocks, 2, 1)).id, s.b.column(s.reads(rocks, 2, 2)).id}));
    const auto o = opened(s, span, 40);
    EXPECT_TRUE(o.scene);
    if (!o.scene) return frames;
    expect_same("copies in a layer", *o.built);
    Worker w(o.scene);
    for (std::int64_t f = 0; f < 40; ++f) {
      ir::Diagnostics d;
      frames.push_back({w.describe(f, {4}, d)});
      EXPECT_TRUE(frames.back().at) << messages(d);
      if (!frames.back().at || !frames.back().draw().copied || !frames.back().draw().copied->looks) return std::vector<Made>{};
    }
    return frames;
  };
  for (const Table table : {Table::Goes, Table::Moved, Table::Inside}) {
    const auto at_once = frames_of(0, table), late = frames_of(0.25, table);
    ASSERT_EQ(at_once.size() + late.size(), 80u) << int(table);
    for (std::size_t f = 15; f < 40; ++f) EXPECT_EQ(rows(late[f]), rows(at_once[f - 15])) << int(table) << " at " << f;
    EXPECT_NE(rows(at_once[3]), rows(at_once[9])) << int(table);
    if (table != Table::Moved) continue;
    // Copies outside of a table in the layer have it where the layer shows it. What else their rows follow stands from frame 14 on.
    const auto of_it = frames_of(0.25, table, true);
    ASSERT_EQ(of_it.size(), 40u);
    for (std::size_t f = 29; f < 40; ++f) EXPECT_EQ(rows(of_it[f])[0], rows(at_once[f - 15])[0]) << f;
    EXPECT_NE(rows(of_it[29])[0], rows(of_it[30])[0]);
  }
}

TEST(SceneOwnTimes, CopiesShadeByTheirRowsAtTheirOwnTime) {
  // Three meshes of one Copies wear one shader, whose number a row says: with the time itself in it, a tracker outside or
  // samples of the table. The last two are late by six frames, of times of their own. Where they all stand goes by the Copies.
  enum class By { Clock, Tracker, Samples };
  struct Made {
    std::shared_ptr<const FrameDescription> each, middle;
    static const Copied& of(const FrameDescription& d, std::uint32_t k) { return *d.scene3->draw(k).copied; }
  };
  const auto frames_of = [&](double late, By by) {
    std::vector<Made> frames;
    eval::test::Rows s;
    s.camera(), s.light();
    const auto out = tracker(s);
    Spans span{s, {}};
    s.tween(out, P::Value, span(5, 9), constant({1, 0}), constant({2, 0}));
    const auto rocks = s.table(3);
    s.column(rocks, "at", eval::test::Kind::Place, 3, S::ColumnSource::Sampled);
    s.column(rocks, "heat", eval::test::Kind::Number, 1, S::ColumnSource::Sampled);
    for (int k = 0; k < 24; ++k) s.samples(rocks, {{0, 0, 0, 1, double(k), 0, 2, 0, 0}, {1. + k, 2. * k, 3.}});
    s.constants(rocks, "gain", eval::test::Kind::Number, 1, {1, 2, 3});
    s.constants(rocks, "kind", eval::test::Kind::Whole, 1, {0, 1, 2});
    S::CopiesT c;
    c.table = rocks, c.place = 0, c.which = 3;
    S::NodeKindUnion u;
    u.Set(std::move(c));
    const auto copies = s.add(std::move(u), 0, "Copies");
    const auto stone = s.shader(S::ShaderPoint::SurfaceMaterial, "Stone", "stone"), v = s.shader_value(stone, "amount", {0});
    s.pkg->composition->nodes[v]->properties.clear();
    const auto zero = s.b.constant(0), gain = s.b.column(s.reads(rocks, 2, 0));
    const auto amount = by == By::Clock ? gain * s.b.time() : by == By::Tracker ? gain * read(s, out, C::Property, 0, P::Value) : s.b.column(s.reads(rocks, 1, 0));
    s.base(v, P::ShaderElement, expr({amount.id, zero.id, zero.id, zero.id}));
    for (int k = 0; k < 3; ++k) {
      const auto rock = s.mesh(copies);
      s.pkg->composition->nodes[rock]->kind.AsSurface()->shader = stone;
      s.base(rock, P::Roughness, expr({(gain * s.b.time() * 0.1).id}));
      if (k > 0 && late != 0) own_time(s, rock, s.b.time() - late);
    }
    span.finish(40);
    const auto built = build(s, [](ir::PackageBuild& pb) { eval::test::add_shaders(pb, {{"Stone", {eval::test::shader_field("amount", S::ShaderFieldType::Float)}}}); });
    EXPECT_TRUE(built);
    if (!built) return frames;
    ir::Diagnostics d;
    const auto o = OpenedScene::open(built->file, d);
    EXPECT_TRUE(o) << messages(d);
    if (!o) return frames;
    expect_same("copies that shade at times of their own", *built);
    Worker w(o);
    for (std::int64_t f = 0; f < 40; ++f) {
      frames.push_back({w.describe(f, {4}, d), w.describe(f, {2}, d, false, false, {}, Worker::Shade::AtMiddle)});
      EXPECT_TRUE(frames.back().each && frames.back().middle) << messages(d);
      if (!frames.back().each || !frames.back().middle) return std::vector<Made>{};
    }
    return frames;
  };
  for (const By by : {By::Clock, By::Tracker, By::Samples}) {
    SCOPED_TRACE(int(by));
    const auto at_once = frames_of(0, by), late = frames_of(0.25, by);
    ASSERT_EQ(at_once.size() + late.size(), 80u);
    for (std::size_t f = 15; f < 40; ++f)
      for (const auto view : {&Made::each, &Made::middle}) {
        const FrameDescription &now = *(late[f].*view), &same = *(at_once[f].*view), &before = *(at_once[f - 15].*view);
        ASSERT_EQ(now.scene3->draw_count, 3u);
        for (std::uint32_t k = 0; k < 3; ++k) {
          const Copied &is = Made::of(now, k), &was = Made::of(same, k);
          ASSERT_TRUE(is.numbers && is.looks && is.places);
          EXPECT_EQ(is.places->hash, was.places->hash) << f << ", " << k;
          EXPECT_EQ(is.looks->hash, was.looks->hash) << f << ", " << k << ": what a copy looks like it has as the Copies' shutter opens";
          EXPECT_EQ(is.numbers->hash, Made::of(k == 0 ? same : before, k).numbers->hash) << f << ", " << k;
        }
      }
    const auto told = [&](std::size_t f, std::uint32_t k) { return Made::of(*late[f].each, k).numbers->hash; };
    EXPECT_NE(told(22, 0), told(22, 1));
    if (by == By::Tracker) {  // the first has come to rest while the others still change
      EXPECT_EQ(told(24, 0), told(25, 0));
      EXPECT_NE(told(24, 1), told(25, 1));
      EXPECT_EQ(told(31, 1), told(32, 1));
    }
  }
}

TEST(SceneOwnTimes, LinesInALayerHaveTheirRowsAtItsTime) {
  // Their places are samples that go on with the time, their widths follow a tracker outside and their colours the time itself.
  std::vector<std::vector<Lines>> seen;
  for (const double late : {0.0, 0.25}) {
    eval::test::Rows s;
    s.camera();
    const auto out = tracker(s);
    Spans span{s, {}};
    s.tween(out, P::Value, span(5, 9), constant({1, 0}), constant({2, 0}));
    const auto path = s.table(3);
    s.column(path, "at", eval::test::Kind::Place, 3, S::ColumnSource::Sampled);
    for (int k = 0; k < 12; ++k) s.samples(path, {{0, 0, 0, 1, double(k), 0, 2, 0, 0}});
    s.formula(path, "wide", {read(s, out, C::Property, 0, P::Value) * s.b.constant(0.5)});
    s.formula(path, "tint", {s.b.time() * s.b.param(0), s.b.constant(0), s.b.constant(1)}, eval::test::Kind::Color);
    const auto layer = s.group();
    if (late != 0) own_time(s, layer, s.b.time() - late);
    const auto line = s.lines(path, 0, layer);
    s.of_lines(line).width = 1, s.of_lines(line).color = 2;
    s.base(line, P::Emission, constant({1, 1, 1}));
    s.base(line, P::StrokeWidth, constant({.02}));
    const auto o = opened(s, span, 40);
    ASSERT_TRUE(o.scene);
    expect_same("lines in a layer", *o.built);
    Worker w(o.scene);
    auto& frames = seen.emplace_back();
    for (std::int64_t f = 0; f < 40; ++f) {
      ir::Diagnostics d;
      const auto at = w.describe(f, {4}, d);
      ASSERT_TRUE(at) << messages(d);
      ASSERT_EQ(at->scene3->lines.size(), 1u) << f;
      frames.push_back(at->scene3->lines[0]);
      ASSERT_TRUE(frames.back().looks);
    }
  }
  const auto rows = [](const Lines& l) { return std::array{l.places->hash, l.looks->hash}; };
  for (std::size_t f = 15; f < 40; ++f) EXPECT_EQ(rows(seen[1][f]), rows(seen[0][f - 15])) << f;
  EXPECT_NE(rows(seen[0][3]), rows(seen[0][9]));
}

TEST(SceneOwnTimes, LinesInALayerFollowWhereTheirTableStands) {
  // The same threads in a layer that is late by fifteen frames, and in none, of a table that a clip takes along its samples.
  const auto frames_of = [&](double late) {
    std::vector<ir::Hash> frames;
    eval::test::Rows s;
    s.camera();
    const auto layer = s.group();
    if (late != 0) own_time(s, layer, s.b.time() - late);
    const auto table = s.table(3);
    s.column(table, "at", eval::test::Kind::Place, 3, S::ColumnSource::Sampled);
    for (int k = 0; k < 12; ++k) s.samples(table, {{0, 0, 0, 1, double(k), 0, 2, 0, 0}});
    s.along(table, s.b.constant(0));
    Spans span{s, {}};
    s.tween(table, P::SampleTime, span(3, 14), constant({0}), constant({9.3 / 24}));
    const auto line = s.lines(table, 0, layer);
    s.base(line, P::Emission, constant({4, 2, 1}));
    s.base(line, P::StrokeWidth, constant({.02}));
    const auto o = opened(s, span, 40);
    EXPECT_TRUE(o.scene);
    if (!o.scene) return frames;
    expect_same("lines in a layer", *o.built);
    Worker w(o.scene);
    for (std::int64_t f = 0; f < 40; ++f) {
      ir::Diagnostics d;
      const auto at = w.describe(f, {4}, d);
      EXPECT_TRUE(at && at->scene3->lines.size() == 1) << messages(d);
      if (!at || at->scene3->lines.size() != 1) return frames;
      frames.push_back(at->scene3->lines[0].places->hash);
    }
    return frames;
  };
  const auto at_once = frames_of(0), late = frames_of(0.25);
  ASSERT_EQ(at_once.size() + late.size(), 80u);
  for (std::size_t f = 15; f < 40; ++f) EXPECT_EQ(late[f], at_once[f - 15]) << f;
  EXPECT_NE(at_once[4], at_once[9]);
}

TEST(SceneOwnTimes, AGlowInALayerIsAsAtTheLayersTime) {
  // It grows by the time, and its strength follows a tracker outside.
  std::vector<std::vector<Density>> seen;
  for (const double late : {0.0, 0.25}) {
    Package s;
    s.camera();
    const auto out = tracker(s);
    s.base(out, P::Value, constant({1, 0}));
    Spans span{s, {}};
    s.tween(out, P::Value, span(5, 9), constant({1, 0}), constant({2, 0}));
    const auto layer = s.group();
    if (late != 0) own_time(s, layer, s.b.time() - late);
    const auto glow = s.density(S::DensityKind::Halo, false, layer);
    s.pkg->composition->nodes[glow]->kind.AsDensity()->core = 0.25;
    s.base(glow, P::Scale, expr({(s.b.time() + 2.0).id, s.b.constant(2).id, s.b.constant(2).id}));
    s.base(glow, P::LightColor, constant({4, 2, 1}));
    s.base(glow, P::Strength, expr({read(s, out, C::Property, 0, P::Value).id}));
    const auto o = opened(s, span, 40);
    ASSERT_TRUE(o.scene);
    expect_same("a glow in a layer", *o.built);
    Worker w(o.scene);
    auto& frames = seen.emplace_back();
    for (std::int64_t f = 0; f < 40; ++f) {
      ir::Diagnostics d;
      const auto at = w.describe(f, {4}, d);
      ASSERT_TRUE(at) << messages(d);
      ASSERT_EQ(at->scene3->densities.size(), 1u) << f;
      frames.push_back(at->scene3->densities[0]);
    }
  }
  for (std::size_t f = 15; f < 40; ++f) {
    EXPECT_EQ(seen[1][f].amount, seen[0][f - 15].amount) << f;
    ASSERT_EQ(seen[1][f].pose.size(), 4u);
    EXPECT_TRUE(seen[1][f].pose == seen[0][f - 15].pose) << f;
  }
  EXPECT_NE(seen[0][3].amount, seen[0][9].amount);
}

TEST(SceneOwnTimes, ALayerSeesAnotherThroughAValueOfTheScenesAtItsOwnTime) {
  // X moves for half a second of its own time and is a second ahead: what the scene shows of it stands. A layer that is a
  // second behind shows the scene as it was, with X on its way there.
  for (const bool with_time : {false, true}) {
    Package s(24);
    Spans span{s, {}};
    const E t = s.b.time(), zero = s.b.constant(0);
    const auto ahead = s.group(), behind = s.group();
    own_time(s, ahead, t + 1.0), own_time(s, behind, t - 1.0);
    const auto x = s.path(ahead, unit_square());
    s.tween(x, P::Translation, span(0, 12), constant({0, 0, 0}), constant({3, 0, 0}));
    const auto of_the_scene = s.path(0, unit_square());
    const E twice = read(s, x, C::Property, 0) * 2.0;
    s.base(of_the_scene, P::Translation, expr({(with_time ? twice + t : twice).id, zero.id, zero.id}));
    const auto follows = s.path(behind, unit_square());
    s.base(follows, P::Translation, expr({(read(s, of_the_scene, C::Property, 0) + t).id, zero.id, zero.id}));
    for (const auto n : {x, of_the_scene, follows}) s.base(n, P::FillOpacity, constant({1}));
    const auto o = opened(s, span, 50);
    ASSERT_TRUE(o.scene);
    expect_same(with_time ? "through a value and the time" : "through a value", *o.built);
  }
}

TEST(SceneOwnTimes, UnderAMovingCameraAHeldThingRunsNothing) {
  // Beside a square on ones: the walker's steps run on every other frame, and what a frame runs besides is the square's
  // and the camera's.
  Package s(24);
  Spans span{s, {}};
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  s.tween(view, P::Translation, span(0, 12), constant({0, 0, 0}), constant({2, 1, 0}));
  const auto body = walker(s, view);
  hold(s, body, 2);
  const auto other = s.path(view, unit_square());
  styled(s, other);
  s.base(other, P::Translation, expr({s.b.time().id, s.b.constant(0).id, s.b.constant(0).id}));
  const auto o = opened(s, span, 12);
  ASSERT_TRUE(o.scene);
  EXPECT_EQ(runs(o, 12).size(), 12u);
  Worker w(o.scene);
  ir::Diagnostics d;
  std::vector<std::uint64_t> ran, made;
  WorkerCounts before = w.counts();
  for (std::int64_t f = 0; f < 12; ++f) {
    ASSERT_TRUE(w.describe(f, {1}, d)) << messages(d);
    const WorkerCounts now = w.counts();
    ran.push_back(now.steps_run - before.steps_run), made.push_back(now.records_made - before.records_made);
    before = now;
  }
  for (std::size_t f = 3; f < 12; f += 2) {
    EXPECT_EQ(ran[f], ran[3]);
    EXPECT_GT(ran[f - 1], ran[f]) << "the frame that shows the next drawing";
    EXPECT_LT(made[f], made[f - 1]);
  }
}

TEST(SceneOwnTimes, PresenceIsOfTheTimeShown) {
  // On screen for frames 4 to 10 of its own time, half a second late, and in one that goes round three times.
  Package s(24);
  Spans span{s, {}};
  const auto shown = [&](std::uint32_t n) {
    s.base(n, P::Visible, constant({0}));
    s.tween(n, P::Visible, span(4, 0), constant({1}), constant({1}));
    s.tween(n, P::Visible, span(10, 0), constant({0}), constant({0}));
  };
  const auto late = s.group(), round = s.group(), held = s.group();
  own_time(s, late, s.b.time() - 0.5);
  own_time(s, round, s.b.time() - floor(s.b.time() / 0.5) * 0.5);
  hold(s, held, 3);
  std::vector<std::uint32_t> n;
  for (const auto g : {late, round, held}) {
    n.push_back(s.path(g, unit_square()));
    styled(s, n.back());
    s.base(n.back(), P::Angle, expr({s.b.time().id}));
    shown(n.back());
  }
  const auto o = opened(s, span, 36);
  ASSERT_TRUE(o.scene);
  const detail::Varies& v = *o.scene->impl().varies;
  ASSERT_TRUE(v.presence()) << v.presence_off();
  for (std::int64_t f = 0; f < 36; ++f) {
    EXPECT_EQ(v.present_at(n[0], f), f >= 16 && f < 22) << f;
    EXPECT_EQ(v.present_at(n[1], f), f % 12 >= 4 && f % 12 < 10) << f;
    EXPECT_EQ(v.present_at(n[2], f), f >= 6 && f < 12) << f;  // shown at 6 and at 9, for three frames each
  }
  expect_same("present in its own time", *o.built);
}

TEST(SceneOwnTimes, WhatStandsStillBetweenTwoDrawingsIsOnePicture) {
  Package s(24);
  Spans span{s, {}};
  const auto body = walker(s, 0);
  hold(s, body, 4);
  const auto o = opened(s, span, 16);
  ASSERT_TRUE(o.scene);
  const auto& e = *o.scene->impl().e;
  detail::StillFinder finder(e, *o.scene->impl().varies);
  const std::vector<std::uint32_t> nodes{body + 1, body + 2};
  const auto times = finder.find(nodes, 0);
  for (std::int64_t f = 0; f < 16; ++f) {
    const auto got = times.about(f, {8}, 100);
    EXPECT_EQ(std::max<std::int64_t>(got.first, 0), f / 4 * 4) << f;
    EXPECT_EQ(std::min<std::int64_t>(got.end, 16), f / 4 * 4 + 4) << f;
  }
}

TEST(SceneOwnTimes, AHeldThingUnderAMovingLampIsOnePictureForItsFrames) {
  // A form, a field and a net outside the held thing move on every frame, and it has them as they were at its own instant.
  for (const bool lit : {true, false}) {
    Package s(24);
    Spans span{s, {}};
    const E t = s.b.time(), zero = s.b.constant(0), one = s.b.constant(1);
    const auto held = s.group();
    hold(s, held, 3);
    const auto stops = s.stop_list({{0, {1, 1, 0}}, {1, {1, 0, 0}, 0}});
    std::vector<std::uint32_t> nodes;
    const auto shape = [&](std::uint32_t paint, S::PaintUnit unit = S::PaintUnit::User) {
      nodes.push_back(s.path(held, unit_square()));
      styled(s, nodes.back());
      s.paint_with(nodes.back(), true, paint, unit);
    };
    if (lit) {
      const auto carried = s.group(), lamp = s.form_lamp({0, 1, 2}, carried);
      s.base(carried, P::Translation, expr({(t * 4.0).id, zero.id, zero.id}));
      const auto paint = s.form_paint(s.form({zero.id, zero.id, zero.id, (t + 1.0).id}, {S::FormPieceT{}}), {0, 0, 1});
      s.form_light(paint, lamp, stops);
      shape(paint);
    } else {
      const auto field = s.field_paint(stops, {4, 4});
      s.field_set(field, eval::test::line_data(8, 4, 1), {-100, 100});
      s.base(field, P::FieldOffset, expr({t.id}));
      shape(field);
      s.lies_on(nodes[0], s.rest_mesh({-1, -1, 1, -1, 1, 1}, {0, 1, 2}, {{eval::test::linear_data(3, {-1, 1, 1}), {t + 1.0, zero}}, {eval::test::linear_data(3, {-1, -1, 1}), {zero, one}}}));
      s.paint_with(nodes[0], true, field, S::PaintUnit::Rest);
    }
    const auto o = opened(s, span, 12);
    ASSERT_TRUE(o.scene);
    for (const std::uint32_t steps : {1u, 8u}) {
      const auto got = runs(o, 12, steps);
      ASSERT_EQ(got.size(), 4u) << steps;
      for (std::size_t k = 0; k < got.size(); ++k) EXPECT_EQ(got[k], (OpenedScene::Run{std::int64_t(3 * k), 3}));
    }
    detail::StillFinder finder(*o.scene->impl().e, *o.scene->impl().varies);
    const auto times = finder.find(nodes, 0);
    for (std::int64_t f = 0; f < 12; ++f) {
      const auto got = times.about(f, {8}, 100);
      EXPECT_EQ(std::max<std::int64_t>(got.first, 0), f / 3 * 3) << f;
      EXPECT_EQ(std::min<std::int64_t>(got.end, 12), f / 3 * 3 + 3) << f;
    }
    Worker w(o.scene);
    ir::Diagnostics d;
    std::vector<ir::Hash> shown;
    std::uint64_t before = 0;
    for (std::int64_t f = 0; f < 12; ++f) {
      const auto got = w.describe(f, {8}, d);
      ASSERT_TRUE(got) << messages(d);
      ASSERT_EQ(got->overlay.size(), 1u);
      const Draw2& x = *got->overlay[0]->draws[0];
      ASSERT_TRUE(lit ? bool(x.form) : bool(x.field) && bool(x.rest));
      shown.push_back(lit ? x.form->hash : x.field->hash);
      const std::uint64_t now = w.counts().steps_run;
      if (f % 3) EXPECT_EQ(now, before) << f;
      before = now;
    }
    for (std::size_t f = 1; f < shown.size(); ++f) EXPECT_EQ(shown[f] == shown[f - 1], f % 3 != 0) << f;
    expect_same("held in a moving light", *o.built);
  }
}

TEST(SceneOwnTimes, AFormInALayerOfTheWorldIsLitByALampInAnotherAtItsTime) {
  // Three layers before a camera that moves, two of them with lamps that move by clips and by the time and with forms lit by
  // both, by the sun of one and by a lamp that is flat: with times of their own as layers, by what holds them or inside.
  for (int way = 0; way < 6; ++way) {
    World w;
    Package& s = w.s;
    const E t = s.b.time(), zero = s.b.constant(0), one = s.b.constant(1);
    s.tween(w.camera, P::Translation, w.span(0, 16), constant({0, 0, 20}), constant({3, 1, 17}));
    s.tween(w.camera, P::Angle, w.span(5, 8), constant({0}), constant({0.2}));
    s.tween(w.view, P::Translation, w.span(2, 9), constant({0, 0, 0}), constant({1, -1, 0}));
    const auto stops = s.stop_list({{0, {1, 1, 0}}, {1, {1, 0, 0}, 0}});
    std::vector<std::uint32_t> inside, lamps{s.form_lamp({2, 1, 3}, w.view)};
    for (int k = 0; k < 3; ++k) {
      const auto around = s.group(w.view), layer = w.layer(8 + 6 * k, around), in = inside.emplace_back(s.group(layer));
      const std::uint32_t keeps = std::array{layer, around, in}[std::size_t((way + k) % 3)];
      if (k != way % 3) own_time(s, keeps, k == 1 ? t * 0.5 + 0.1 : t - 0.25);
      if (k == 0 || way > 2) hold(s, keeps, k + 2);
      s.tween(layer, P::Distance, w.span(3 + k, 9), constant({8.0 + 6 * k}), constant({14.0 - 2 * k}));
      if (k == 1) {  // flat for a while
        w.choose(layer, 7, 0), w.choose(layer, 12, 1);
      }
      s.base(in, P::Translation, expr({(t * (k - 1.0)).id, zero.id, zero.id}));
      if (k == 2) continue;
      lamps.push_back(s.form_lamp({1, 0.5, 2}, in)), lamps.push_back(s.form_lamp({3, 0, 4}, in, S::FormLampKind::Far));
      s.base(lamps[lamps.size() - 2], P::LampReach, constant({2}));
      s.tween(lamps[lamps.size() - 2], P::Translation, w.span(4, 6), constant({1, 0.5, 2}), constant({-2, 0, 1}));
    }
    for (const auto in : inside) {
      const auto paint = s.form_paint(s.form({zero.id, zero.id, zero.id, one.id}, {S::FormPieceT{}}), {0, 0, 1});
      for (const auto lamp : lamps) s.form_light(paint, lamp, stops);
      s.paint_with(w.square(in), true, paint);
    }
    w.span.finish(20);
    const auto b = build(s);
    ASSERT_TRUE(b);
    expect_same("lamps in layers of the world, way " + std::to_string(way), *b, true);
    if (HasFailure()) return;
  }
}

TEST(SceneOwnTimes, ABackgroundInALayerGoesByTheLayersTime) {
  // The scene's background is the fill of a shape that is never shown, in a layer on threes, or in one without a time.
  for (const std::int64_t n : {3, 1}) {
    Package s(24);
    Spans span{s, {}};
    const auto held = s.group();
    if (n > 1) hold(s, held, double(n));
    const auto ground = s.path(held, unit_square());
    s.base(ground, P::Visible, constant({0}));
    s.base(ground, P::FillColor, expr({s.b.time().id, s.b.constant(0.5).id, s.b.constant(0).id}));
    s.pkg->composition->background_of = ground;
    const auto over = s.path(0, unit_square());
    styled(s, over);
    const auto o = opened(s, span, 12);
    ASSERT_TRUE(o.scene);
    EXPECT_EQ(runs(o, 12).size(), std::size_t(12 / n));
    Worker w(o.scene);
    ir::Diagnostics d;
    for (std::int64_t f = 0; f < 12; ++f) {
      const auto got = w.describe(f, {4}, d);
      ASSERT_TRUE(got) << messages(d);
      const double first = n > 1 ? double(f / n * n) : double(f) + 0.125;  // of the shutter's steps
      EXPECT_FLOAT_EQ(got->view->background[0], float(first / 24)) << f;
    }
    expect_same("a background in a layer", *o.built);
  }
}

TEST(SceneOwnTimes, WhatAFrameHasOnceIsOfItsOpeningInTheThingsOwnTime) {
  // What lies on cards and what solids are made of is read as the shutter opens; the steps stand after that. In layers half
  // as fast, late and on twos, with a step clip that a layer at twice the speed passes several samples of in one frame.
  Package s(24);
  Spans span{s, {}};
  const auto cam = s.camera();
  s.tween(cam, P::Translation, span(0, 12), constant({0, -6, 0}), constant({2, -6, 1}));
  s.light();
  const E t = s.b.time(), one = s.b.constant(1), zero = s.b.constant(0);
  const std::vector<std::function<void(std::uint32_t)>> times = {[&](std::uint32_t n) { own_time(s, n, t * 0.5); }, [&](std::uint32_t n) { own_time(s, n, t - 0.2); },
                                                                 [&](std::uint32_t n) { hold(s, n, 2); }, [&](std::uint32_t n) { own_time(s, n, t * 2.0); }};
  for (const auto& give : times) {
    const auto g = s.group();
    give(g);
    const auto solid = s.mesh(g);
    s.base(solid, P::BaseColor, expr({t.id, one.id, zero.id}));
    s.base(solid, P::Angle, expr({t.id}));
    const auto card = s.group(g, S::Embedding::PlanarInWorld);
    s.base(card, P::Angle, expr({(t * 2.0).id}));
    const auto on = s.path(card, unit_square());
    styled(s, on);
    s.base(on, P::Translation, expr({t.id, zero.id, zero.id}));
    s.step(on, P::Visible, span(1, 14), {select(lt(s.b.param(1), s.b.constant(0.5)), one, zero).id});
    s.base(s.path(card, unit_square()), P::FillColor, expr({t.id, zero.id, one.id}));
  }
  const auto o = opened(s, span, 16);
  ASSERT_TRUE(o.scene);
  expect_same("opened in their own time", *o.built);
}

/// Which of a frame's eight moments show what the moment before does not; of a held frame, one moment is described.
std::array<bool, 8> changing(const Opened& o, std::int64_t frame) {
  Worker w(o.scene);
  ir::Diagnostics d;
  const auto got = w.describe(frame, {8}, d);
  std::array<bool, 8> out{};
  EXPECT_TRUE(got && (got->overlay.size() == 8 || got->overlay.size() == 1)) << messages(d);
  if (!got || got->overlay.size() != 8) return out;
  const auto drawn = [&](std::size_t k) {
    std::vector<std::uint8_t> bytes;
    for (const Draw2* r : got->overlay[k]->draws) {
      const auto one = draw2_encoding(*r);
      bytes.insert(bytes.end(), one.begin(), one.end());
    }
    return bytes;
  };
  for (std::size_t k = 1; k < 8; ++k) out[k] = drawn(k) != drawn(k - 1);
  return out;
}

TEST(SceneOwnTimes, AMoveThatStartsOrEndsWhileTheShutterIsOpen) {
  // A square moves over [3, 7) of its own frames and its time is late by two frames and a half, so it sets off in the middle
  // of frame 5 and stops in the middle of frame 9.
  Package s(24);
  Spans span{s, {}};
  const auto late = s.group();
  own_time(s, late, s.b.time() - s.b.constant(2.5 / 24));
  const auto moves = s.path(late, unit_square());
  styled(s, moves);
  s.tween(moves, P::Translation, span(3, 4), constant({0, 0, 0}), constant({3, 0, 0}));
  const auto alone = opened(s, span, 12);
  ASSERT_TRUE(alone.scene);
  expect_same("a move while the shutter is open", *alone.built);
  EXPECT_EQ(changing(alone, 4), (std::array<bool, 8>{}));
  EXPECT_EQ(changing(alone, 5), (std::array<bool, 8>{0, 0, 0, 0, 1, 1, 1, 1}));
  EXPECT_EQ(changing(alone, 7), (std::array<bool, 8>{0, 1, 1, 1, 1, 1, 1, 1}));
  EXPECT_EQ(changing(alone, 9), (std::array<bool, 8>{0, 1, 1, 1, 1, 0, 0, 0}));
  EXPECT_EQ(changing(alone, 10), (std::array<bool, 8>{}));
}

TEST(SceneOwnTimes, AMoveCutByAScenesEdge) {
  // What moves over [2, 10) is shown over [4, 8), and again at the end: its scene opens and closes while it moves. A worker
  // that goes from any of the frames to any other has at each what a new one has.
  Package s(24);
  Spans span{s, {}};
  const auto scene = s.group(), n = s.path(scene, unit_square()), other = s.path(0, unit_square());
  styled(s, n), styled(s, other);
  s.tween(n, P::Translation, span(2, 8), constant({0, 0, 0}), constant({3, 1, 0}));
  s.tween(n, P::FillOpacity, span(7, 3), constant({1}), constant({0.2}));
  s.base(other, P::Angle, expr({s.b.time().id}));
  for (const auto& [at, on] : {std::pair{0, 0.0}, {4, 1.0}, {8, 0.0}, {11, 1.0}})
    s.tween(scene, P::Visible, span(at, 0), constant({on}), constant({on}));
  const auto o = opened(s, span, 14);
  ASSERT_TRUE(o.scene);
  expect_same("a move cut by a scene's edge", *o.built);
  Worker goes(o.scene);
  ir::Diagnostics d;
  for (std::int64_t from = 0; from < 14; ++from)
    for (std::int64_t to = 0; to < 14; ++to)
      for (const std::uint32_t angle : {360u, 180u}) {
        ASSERT_TRUE(goes.describe(from, {8, angle}, d)) << messages(d);
        Worker fresh(o.scene);
        const auto a = goes.describe(to, {8, angle}, d), b = fresh.describe(to, {8, angle}, d);
        ASSERT_TRUE(a && b) << messages(d);
        ASSERT_EQ(a->digest, b->digest) << from << " to " << to << " at " << angle;
      }
}

TEST(SceneOwnTimes, AThingStoppedAtAnInstantNeverVaries) {
  Package s(24);
  Spans span{s, {}};
  const auto body = walker(s, 0);
  own_time(s, body, s.b.constant(0.4));
  const auto o = opened(s, span, 12);
  ASSERT_TRUE(o.scene);
  EXPECT_EQ(o.scene->counts().varying_steps, 0u);
  EXPECT_EQ(runs(o, 12).size(), 1u);
  expect_same("stopped", *o.built);
}

TEST(SceneOwnTimes, AHeldSolidIsSharedByTheFramesThatShowIt) {
  // Two surfaces, one of the time and one that turns, held for three frames under a camera that moves on every one.
  Package s(24);
  Spans span{s, {}};
  const auto cam = s.camera();
  s.tween(cam, P::Translation, span(0, 12), constant({0, -6, 0}), constant({2, -6, 1}));
  s.light();
  const auto g = s.group();
  hold(s, g, 3);
  const E u = s.b.param(0), v = s.b.param(1);
  s.surface(g, u, v, sin(u * 3.0 + s.b.time() * 4.0));
  const auto solid = s.mesh(g);
  s.base(solid, P::Angle, expr({s.b.time().id}));
  const auto o = opened(s, span, 12);
  ASSERT_TRUE(o.scene);
  Worker w(o.scene);
  ir::Diagnostics d;
  std::vector<std::uint64_t> serials;
  for (std::int64_t f = 0; f < 12; ++f) {
    const auto got = w.describe(f, {4}, d);
    ASSERT_TRUE(got) << messages(d);
    ASSERT_EQ(got->scene3->runs.size(), 1u);
    serials.push_back(got->scene3->runs[0].run->serial);
    EXPECT_EQ(got->scene3->runs[0].run->steps, 1u) << "no step of the shutter moves it";
  }
  for (std::size_t f = 1; f < serials.size(); ++f) EXPECT_EQ(serials[f] == serials[f - 1], f % 3 != 0) << f;
  expect_same("a held solid", *o.built);
}

TEST(SceneOwnTimes, LayoutPosesAndTravelsGoByTheNodesOwnTime) {
  Package s(24);
  const auto held = s.group();
  hold(s, held, 3);
  own_time(s, held, s.b.time() * 0.8);
  const auto row = s.group(held);
  const auto sq = s.path(row, unit_square()), moved = s.path(held, unit_square());
  const auto reader = s.path(0, unit_square());
  for (const auto n : {sq, moved, reader}) styled(s, n);
  s.base(reader, P::Translation, expr({read(s, sq, C::World, 12, P::Translation, false, held).id, read(s, moved, C::PointsBox, 1).id,
                                       s.b.constant(0).id}));
  s.t().root = s.frames(24);
  auto built = build(s, [&](ir::PackageBuild& pb) {
    for (auto [frame, x] : {std::pair{0, 1.0}, std::pair{8, 2.5}, std::pair{15, -1.0}}) {
      auto box = std::make_unique<S::LayoutBoxT>();
      box->node = sq;
      box->frame = frame;
      box->origin = std::make_unique<S::Vec2>(x, 0);
      box->min = std::make_unique<S::Vec2>(x - 0.5, -0.5);
      box->max = std::make_unique<S::Vec2>(x + 0.5, 0.5);
      pb.object().baked->layout.push_back(std::move(box));
    }
    auto travel = std::make_unique<S::LayoutTravelT>();
    travel->node = moved;
    travel->start = 4;
    travel->end = 12;
    travel->until = 12;
    travel->from = std::make_unique<S::Vec2>(0, 0);
    travel->to = std::make_unique<S::Vec2>(2, 1);
    pb.object().baked->layout_travel.push_back(std::move(travel));
  });
  ASSERT_TRUE(built);
  expect_same("a held layout", *built);
}

TEST(SceneOwnTimes, ATrailAndAStepClipInSlowMotion) {
  // A trail of a held thing, seen from outside, one inside at a third of the speed, and drawings chosen frame by frame.
  Package s(24);
  Spans span{s, {}};
  const auto slow = s.group();
  own_time(s, slow, s.b.time() * 0.3);
  const auto held = s.group();
  hold(s, held, 4);
  std::vector<std::uint32_t> holders;
  for (const auto g : {slow, held}) {
    const auto holder = tracker(s, g);
    s.base(holder, P::Value, constant({0.25, -0.5}));
    s.step(holder, P::Value, span(1, 16), {(s.b.param(1) + s.b.param(4)).id, (s.b.param(2) * 0.5 + s.b.param(0)).id});
    holders.push_back(holder);
  }
  const auto trail = [&](std::uint32_t parent, std::uint32_t holder) {
    S::StepTrailT st;
    for (std::uint32_t t = 0; t < s.pkg->composition->tracks.size(); ++t)
      if (s.pkg->composition->tracks[t]->node == holder) st.track = t;
    S::PathSourceUnion u;
    u.Set(std::move(st));
    styled(s, s.path2d(parent, std::move(u), "TracedPath"), 0.04, 0);
  };
  trail(slow, holders[0]);
  trail(0, holders[1]);
  trail(held, holders[0]);
  const auto blink = s.path(slow, unit_square());
  styled(s, blink);
  s.step(blink, P::Visible, span(0, 16), {select(lt(s.b.param(1), s.b.constant(0.5)), s.b.constant(1), s.b.constant(0)).id});
  const auto o = opened(s, span, 24);
  ASSERT_TRUE(o.scene);
  expect_same("trails in slow motion", *o.built);
}

}  // namespace
}  // namespace palladion::scene::test
