// A number that counts is one number in a frame (python/palladion/tex/following.py): what reads its value is worked out at
// the opening of the film's frame (package.fbs Node.at_opening), and all that is drawn of it follows that. A worker gives
// every step of a frame the value at its start, in whatever order the frames come, runs what only follows it once a frame,
// and shows in the next frame what changed after this one opened.
#include <algorithm>
#include <functional>

#include "corpus.h"
#include "program.h"

namespace palladion::scene::test {
namespace {

constexpr eval::Shutter kEight{8, 180};

std::uint32_t held(Package& s, S::ValueUnion value) {
  const auto n = tracker(s);
  s.base(n, P::Value, std::move(value));
  s.pkg->composition->nodes[n]->at_opening = true;
  return n;
}
E value_of(Package& s, std::uint32_t node) { return read(s, node, C::Property, 0, P::Value); }

std::shared_ptr<const FrameDescription> described(Worker& w, std::int64_t frame, const eval::Shutter& shutter) {
  ir::Diagnostics d;
  auto out = w.describe(frame, shutter, d);
  EXPECT_TRUE(out) << "frame " << frame << ": " << messages(d);
  return out;
}

/// Held to every mode, and to itself with its frames in the other order.
std::shared_ptr<const OpenedScene> same_in_any_order(const std::string& name, const Built& b) {
  expect_same(name, b);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(b.file, d);
  EXPECT_TRUE(o) << messages(d);
  if (!o) return o;
  Worker forth(o), back(o), one(o);
  std::vector<Hash> digests;
  for (std::int64_t f = 0; f < o->duration(); ++f) digests.push_back(described(forth, f, kEight)->digest);
  for (std::int64_t f = o->duration() - 1; f >= 0; --f) {
    if (f % 3 == 0) described(back, f, {});  // a still between them
    EXPECT_EQ(described(back, f, kEight)->digest, digests[std::size_t(f)]) << name << " " << f;
  }
  return o;
}

TEST(SceneOneNumber, ANumberThatCountsWhileItMoves) {
  Package s;
  Spans span{s, {}};
  const auto value = tracker(s);
  s.tween(value, P::Value, span(2, 12), constant({0, 0}), constant({30, 0}));
  const auto number = held(s, expr({floor(value_of(s, value)).id, s.b.constant(0).id}));
  const auto tens = tracker(s);
  s.base(tens, P::Value, expr({floor(value_of(s, number) / 10.0).id, s.b.constant(0).id}));
  const auto whole = s.group();
  s.tween(whole, P::Translation, span(6, 6), constant({0, 0, 0}), constant({2, 0, 0}));
  // A digit's place, its opacity and its points are formulas of the number; a bar follows the value.
  const auto digit = s.path(whole, unit_square());
  styled(s, digit);
  s.base(digit, P::Translation, expr({value_of(s, tens).id, s.b.constant(0).id, s.b.constant(0).id}));
  s.base(digit, P::Opacity, expr({(value_of(s, number) / 40.0 + 0.1).id}));
  using V = S::PathVerb;
  const E n = value_of(s, number);
  styled(s, s.expr_path(whole, eval::test::path_verbs({V::MoveTo, V::LineTo, V::LineTo, V::Close}),
                        {s.b.constant(0), s.b.constant(0), n * 0.1, s.b.constant(0), n * 0.1, s.b.constant(1)}));
  const auto bar = s.path(0, unit_square());
  styled(s, bar);
  s.base(bar, P::Scale, expr({(value_of(s, value) * 0.1 + 0.1).id, s.b.constant(1).id, s.b.constant(1).id}));
  // One that shows only above a number, and a curve sampled between what the number says.
  const auto late = s.path(0, unit_square());
  styled(s, late);
  s.base(late, P::Visible, expr({select(lt(s.b.constant(7), value_of(s, number)), s.b.constant(1), s.b.constant(0)).id}));
  const auto graph = s.curve(0, s.b.param(0), s.b.param(0) * s.b.param(0) * value_of(s, number) * 0.05, -1, 1);
  styled(s, graph, 0.05, 0);
  span.finish(18);
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto o = same_in_any_order("counting", *built);
  ASSERT_TRUE(o);

  // Inside a frame nothing that follows the number runs again; the bar and what moves the number do.
  const auto& e = *o->impl().e;
  const auto& varies = *o->impl().varies;
  auto scratch = varies.scratch();
  std::vector<std::uint32_t> steps;
  const auto nodes = [&](std::int64_t t0, std::int64_t t1) {
    varies.steps(t0, t1, scratch, steps);
    std::set<std::pair<std::uint32_t, std::uint32_t>> out;  // node, property
    for (const std::uint32_t x : steps)
      if (e.order[x].kind == eval::EvalStep::Kind::Property) out.insert({e.order[x].node, std::uint32_t(e.order[x].property)});
    return out;
  };
  const auto at = [&](std::int64_t f, double share) { return e.grid.frame_start(f) + std::int64_t(share * double(s.frame)); };
  using Seen = std::set<std::pair<std::uint32_t, std::uint32_t>>;
  EXPECT_EQ(nodes(at(8, 1.0 / 32), at(8, 15.0 / 32)),
            (Seen{{value, std::uint32_t(P::Value)}, {whole, std::uint32_t(P::Translation)}, {bar, std::uint32_t(P::Scale)}}));
  EXPECT_TRUE(nodes(at(8, 15.0 / 32), at(9, 1.0 / 32)).contains({digit, std::uint32_t(P::Translation)}));
  // Nothing of the number is drawn at two values in a frame: with nothing else moving, a frame's steps are one.
  Worker w(o);
  for (std::int64_t f = 0; f < 18; ++f) {
    const auto still = described(w, f, {}), film = described(w, f, kEight);
    for (const auto& step : film->overlay) ASSERT_EQ(step->draws.size(), still->overlay[0]->draws.size()) << f;
  }
}

TEST(SceneOneNumber, AFrameInWhichOnlyANumberCountsIsOneOverlay) {
  Package s;
  Spans span{s, {}};
  const auto value = tracker(s);
  s.tween(value, P::Value, span(2, 12), constant({0, 0}), constant({30, 0}));
  const auto number = held(s, expr({floor(value_of(s, value)).id, s.b.constant(0).id}));
  const auto digit = s.path(0, unit_square());
  styled(s, digit);
  s.base(digit, P::Translation, expr({value_of(s, number).id, s.b.constant(0).id, s.b.constant(0).id}));
  span.finish(16);
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto o = same_in_any_order("only a number", *built);
  ASSERT_TRUE(o);
  Worker film(o), still(o);
  for (std::int64_t f = 0; f < 16; ++f) {
    const auto a = described(film, f, kEight), b = described(still, f, {});
    ASSERT_EQ(a->overlay.size(), 1u) << f;
    EXPECT_EQ(a->overlay[0]->hash, b->overlay[0]->hash) << f;
  }
}

TEST(SceneOneNumber, WhatChangesInsideAFrameShowsAtTheNext) {
  // Values that step, and that come to rest, between two shutter steps of a frame: the number has them a frame's start
  // later, where what it follows does not change any more.
  Package s(24);
  Spans span{s, {}};
  const auto frames = [&](double f) { return s.b.constant(f / 24); };
  const auto step = held(s, expr({select(lt(s.b.time(), frames(5.2)), s.b.constant(1), s.b.constant(2)).id, s.b.constant(0).id}));
  const E ramp = select(lt(s.b.time(), frames(9.3)), s.b.time() * 24.0, s.b.constant(9.3));
  const auto rest = held(s, expr({ramp.id, s.b.constant(0).id}));
  const auto after = held(s, expr({(value_of(s, rest) + value_of(s, step)).id, s.b.constant(0).id}));  // held, of two held
  std::vector<std::uint32_t> squares;
  for (const auto n : {step, rest, after}) {
    squares.push_back(s.path(0, unit_square()));
    styled(s, squares.back());
    s.base(squares.back(), P::Translation, expr({value_of(s, n).id, s.b.constant(0).id, s.b.constant(0).id}));
  }
  // And a card whose content follows it, whose frame has one content, beside one that moves.
  const auto cam = s.camera();
  s.tween(cam, P::Translation, span(0, 12), constant({0, 0, 9}), constant({1, 0, 9}));
  const auto card = s.group(0, S::Embedding::PlanarInWorld);
  const auto on = s.path(card, unit_square());
  styled(s, on);
  s.base(on, P::Translation, expr({(value_of(s, after) * 0.1).id, s.b.constant(0).id, s.b.constant(0).id}));
  span.finish(14);
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto o = same_in_any_order("inside a frame", *built);
  ASSERT_TRUE(o);
  const auto x = [&](std::int64_t f, std::uint32_t n) { return o->impl().e->evaluate(o->impl().e->grid.frame_start(f) + s.frame - 1).nodes[n].world[12]; };
  EXPECT_EQ(x(5, squares[0]), 1);
  EXPECT_EQ(x(6, squares[0]), 2);
  EXPECT_NEAR(x(9, squares[1]), 9, 1e-9);
  EXPECT_NEAR(x(10, squares[1]), 9.3, 1e-9);
  EXPECT_NEAR(x(10, squares[2]), 11.3, 1e-9);
  // Every step of a frame is at rest, but for the camera's: one overlay.
  Worker w(o);
  for (std::int64_t f = 0; f < 14; ++f) EXPECT_EQ(described(w, f, kEight)->overlay.size(), 1u) << f;
}

TEST(SceneOneNumber, InALayerOfAnyTime) {
  // One in each of a set of layers whose frames begin at other moments than the film's, one in another; read in the layer,
  // by the scene and by the next layer.
  Package s(24);
  Spans span{s, {}};
  const E t = s.b.time(), zero = s.b.constant(0);
  const auto says = [&](std::uint32_t n, E seconds) {
    s.pkg->composition->nodes[n]->own_time = std::make_unique<S::ExprRefT>();
    s.pkg->composition->nodes[n]->own_time->outputs = {seconds.id};
  };
  const std::vector<std::function<void(std::uint32_t)>> times = {
      [&](std::uint32_t n) { says(n, t - 0.31); }, [&](std::uint32_t n) { says(n, t * 0.8); },
      [&](std::uint32_t n) { says(n, t * 0.5); }, [&](std::uint32_t n) { says(n, t * 2.0); },
      [&](std::uint32_t n) { says(n, t - floor(t / 0.35) * 0.35); },
      [&](std::uint32_t n) { says(n, select(lt(t, s.b.constant(0.43)), t, s.b.constant(0.43))); },  // stops within a frame
      [&](std::uint32_t n) { times[0](n), s.pkg->composition->nodes[n]->shown_frame = std::make_unique<S::ExprRefT>(),
                             s.pkg->composition->nodes[n]->shown_frame->outputs = {(floor(s.b.param(0) / 2.0) * 2.0).id}; }};
  std::vector<std::uint32_t> digits;
  std::uint32_t last = held(s, expr({floor(t * 50.0).id, zero.id}));
  for (std::size_t k = 0; k < 2 * times.size(); ++k) {
    std::uint32_t around = 0;
    if (k >= times.size()) around = s.group(), times[1](around);
    const auto g = s.group(around);
    times[k % times.size()](g);
    const auto number = held(s, expr({floor(t * 50.0).id, zero.id}));
    s.pkg->composition->nodes[number]->parent = std::int32_t(g);
    for (const auto& [up, x] : {std::pair{g, value_of(s, number)}, {0u, value_of(s, number)}, {g, value_of(s, last)}}) {
      digits.push_back(s.path(up, unit_square()));
      styled(s, digits.back());
      s.base(digits.back(), P::Translation, expr({(x * 0.1).id, zero.id, zero.id}));
    }
    last = number;
  }
  span.finish(24);
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto o = same_in_any_order("in layers", *built);
  ASSERT_TRUE(o);
  Worker film(o), still(o);
  for (std::int64_t f = 0; f < 24; ++f) {
    const auto a = described(film, f, kEight), b = described(still, f, {});
    ASSERT_EQ(a->overlay.size(), 1u) << f;  // nothing else moves
    EXPECT_EQ(a->overlay[0]->hash, b->overlay[0]->hash) << f;
  }
}

TEST(SceneOneNumber, ALayersTimeThatANumberSays) {
  // A number that counts now and then within a frame says a layer's time, and by it all that is in the layer is one thing in
  // a frame; so is what a layer sees that comes to rest within a frame, another such layer among it. Frame by frame, in
  // whatever order, it is what a still shows, and that is what it was when the number went by the time around it.
  struct Case {
    const char* name;
    std::function<std::uint32_t(Package&, std::uint32_t number)> layer;  // where the thing that is drawn stands
    bool reads = false;                                                    // whether it follows the number, else its layer's time
  };
  const auto says = [](Package& s, std::uint32_t n, E seconds) {
    s.pkg->composition->nodes[n]->own_time = std::make_unique<S::ExprRefT>();
    s.pkg->composition->nodes[n]->own_time->outputs = {seconds.id};
  };
  const auto in = [&](Package& s, std::uint32_t up, E seconds) {
    const auto n = s.group(up);
    says(s, n, seconds);
    return n;
  };
  const auto stop = [](Package& s) { return select(lt(s.b.time(), s.b.constant(0.43)), s.b.time(), s.b.constant(0.43)); };
  const std::vector<Case> cases = {
      {"by a number", [&](Package& s, std::uint32_t n) { return in(s, 0, value_of(s, n)); }},
      {"through another value", [&](Package& s, std::uint32_t n) {
         const auto by = tracker(s);
         s.base(by, P::Value, expr({(value_of(s, n) * 0.5 + 0.1).id, s.b.constant(0).id}));
         return in(s, 0, value_of(s, by));
       }},
      {"in a slow layer", [&](Package& s, std::uint32_t n) { return in(s, in(s, 0, s.b.time() * 0.8), value_of(s, n)); }},
      {"in a late layer", [&](Package& s, std::uint32_t n) { return in(s, in(s, 0, s.b.time() - 0.31), value_of(s, n)); }},
      {"in a layer by another number", [&](Package& s, std::uint32_t n) { return in(s, in(s, 0, value_of(s, n) * 1.3), value_of(s, n)); }},
      {"around a layer", [&](Package& s, std::uint32_t n) { return in(s, in(s, 0, value_of(s, n)), s.b.time() * 0.8); }},
      {"on frames that a number says, in a slow layer", [&](Package& s, std::uint32_t n) {
         const auto g = s.group(in(s, 0, s.b.time() * 0.8));
         s.pkg->composition->nodes[g]->shown_frame = std::make_unique<S::ExprRefT>();
         s.pkg->composition->nodes[g]->shown_frame->outputs = {floor(value_of(s, n) * 24.0).id};
         return g;
       }},
      {"stops within a frame", [&](Package& s, std::uint32_t) { return in(s, 0, stop(s)); }, true},
      {"stops within a frame, seeing another", [&](Package& s, std::uint32_t n) {
         const auto there = tracker(s, in(s, 0, value_of(s, n)));
         s.base(there, P::Value, expr({s.b.time().id, s.b.constant(0).id}));
         const auto g = in(s, 0, stop(s)), on = s.path(g, unit_square());
         styled(s, on);
         s.base(on, P::Translation, expr({value_of(s, there).id, s.b.constant(1).id, s.b.constant(0).id}));
         return g;
       }, true},
  };
  const auto check = [&](const Case& c, double rate) {
    const auto package = [&](bool marked) {
      Package s(24);
      Spans span{s, {}};
      const auto number = held(s, expr({(floor(s.b.time() * rate) / rate).id, s.b.constant(0).id}));
      s.pkg->composition->nodes[number]->at_opening = marked;
      const auto g = c.layer(s, number), on = s.path(g, unit_square());
      styled(s, on);
      s.base(on, P::Translation, expr({(c.reads ? value_of(s, number) : s.b.time()).id, s.b.constant(0).id, s.b.constant(0).id}));
      span.finish(30);
      return build(s);
    };
    const std::string name = std::string(c.name) + ", " + std::to_string(int(rate));
    SCOPED_TRACE(name);
    const auto built = package(true), without = package(false);
    ASSERT_TRUE(built && without);
    const auto o = same_in_any_order(name, *built);
    ir::Diagnostics d;
    const auto was = OpenedScene::open(without->file, d);
    ASSERT_TRUE(o && was) << messages(d);
    Worker film(o), still(o), before(was);
    for (std::int64_t f = 0; f < 30; ++f) {
      const auto a = described(film, f, kEight), b = described(still, f, {});
      ASSERT_EQ(a->overlay.size(), 1u) << f;
      EXPECT_EQ(a->overlay[0]->hash, b->overlay[0]->hash) << f;
      EXPECT_EQ(b->overlay[0]->hash, described(before, f, {})->overlay[0]->hash) << f;
    }
  };
  for (const Case& c : cases)
    for (const double rate : {11.0, 50.0}) check(c, rate);
}

}  // namespace
}  // namespace palladion::scene::test
