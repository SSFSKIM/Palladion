// When what some nodes draw stays as it is (still.h, the plan's D23). The judge is the description's oracle: it writes a
// card's content in the card's own space at every frame, so over a stretch that is told still its hash is one, and each
// case also names the stretches, which a rule that called everything moving would miss. Then what is made of it (D24):
// over such a stretch every frame holds one object, whoever describes it.
#include <algorithm>
#include <map>
#include <random>
#include <set>

#include "corpus.h"
#include "layers.h"
#include "palladion/scene/hashes.h"
#include "still.h"

namespace palladion::scene::test {
namespace {

using detail::StillFinder;
using detail::StillTimes;
using detail::Stretch;

constexpr std::int64_t kFrames = 40;

struct Opened {
  std::unique_ptr<Built> built;
  std::shared_ptr<const OpenedScene> scene;
  StillTimes find(std::vector<std::uint32_t> nodes, std::uint32_t space) const {
    return StillFinder(*scene->impl().e, *scene->impl().varies).find(nodes, space);
  }
};
Opened opened(Package& s, Spans& span, std::int64_t frames = kFrames) {
  span.finish(frames);
  Opened o;
  o.built = build(s);
  ir::Diagnostics d;
  if (o.built) o.scene = OpenedScene::open(o.built->file, d);
  EXPECT_TRUE(o.scene) << messages(d);
  return o;
}

/// The stretches one after the other over frames [0, kFrames).
std::vector<Stretch> stretches(const StillTimes& t, const eval::Shutter& shutter = {1}) {
  std::vector<Stretch> out;
  for (std::int64_t f = 0; f < kFrames;) {
    Stretch s = t.about(f, shutter, 2 * kFrames);
    s.first = std::max<std::int64_t>(s.first, 0);
    s.end = std::min(s.end, kFrames);
    out.push_back(s);
    f = std::max(s.end, f + 1);
  }
  return out;
}
/// A change in every frame of [from, to]: each a stretch of its own, but for the first, which the one before it may end.
std::vector<Stretch> each(std::int64_t from, std::int64_t to) {
  std::vector<Stretch> out;
  for (std::int64_t f = from; f < to; ++f) out.push_back({f, f + 1});
  return out;
}
std::vector<Stretch> operator+(std::vector<Stretch> a, const std::vector<Stretch>& b) {
  a.insert(a.end(), b.begin(), b.end());
  return a;
}

/// Per frame the hash of what the scene's one card shows, written for that frame.
std::vector<Hash> contents(const Opened& o, std::int64_t frames = kFrames) {
  Worker w(o.scene);
  std::vector<Hash> out;
  for (std::int64_t f = 0; f < frames; ++f) {
    const auto got = w.describe_oracle(f, {1});
    EXPECT_TRUE(got) << "frame " << f;
    out.push_back(got && got->scene3 && !got->scene3->cards.empty() ? got->scene3->cards[0].content->hash : Hash{});
  }
  return out;
}
/// Over every stretch the content is one.
void holds(const StillTimes& t, const std::vector<Hash>& shown) {
  for (const Stretch& s : stretches(t))
    for (std::int64_t f = s.first + 1; f < s.end; ++f)
      ASSERT_EQ(shown[std::size_t(f)], shown[std::size_t(s.first)]) << "frames " << s.first << " and " << f;
}

struct Card {
  Package s;
  Spans span{s, {}};
  std::uint32_t above, root;  // a group in the scene that holds the card, and the card
  Card() {
    const auto camera = s.camera();
    s.tween(camera, P::Translation, span(0, kFrames), constant({0, -9, 0}), constant({3, -8, 1}));
    above = s.group();
    root = s.group(above, S::Embedding::PlanarInWorld);
  }
  /// Its place is the caller's to set.
  std::uint32_t loose(std::uint32_t parent) {
    const auto n = s.path(parent, unit_square());
    styled(s, n);
    return n;
  }
  std::uint32_t square(std::uint32_t parent, double x = 0) {
    const auto n = loose(parent);
    s.base(n, P::Translation, constant({x, 0, 0}));
    return n;
  }
};

TEST(SceneStill, ACardThatFliesHoldsWhatItShows) {
  Card c;
  c.s.tween(c.above, P::Translation, c.span(0, kFrames), constant({0, 0, 0}), constant({4, 0, 1}));
  c.s.tween(c.root, P::Angle, c.span(5, 20), constant({0}), constant({2}));
  c.s.tween(c.root, P::Scale, c.span(3, 9), constant({1, 1, 1}), constant({2, 2, 1}));
  const auto inner = c.s.group(c.root);
  const auto a = c.square(c.root), b = c.square(inner, 1);
  const Opened o = opened(c.s, c.span);
  ASSERT_TRUE(o.scene);
  const StillTimes t = o.find({a, b}, c.root);
  EXPECT_TRUE(t.never_changes());
  holds(t, contents(o));
  // Seen from the scene, or from the group that flies, the same draws move.
  EXPECT_EQ(o.find({a, b}, eval::kWorldFrame).about(20, {1}, 9), (Stretch{20, 21}));
  EXPECT_EQ(o.find({a, b}, c.above).about(35, {1}, 5), (Stretch{30, 41}));
}

// What the frames say of a card (Card::still) goes by its own content, and only where they are asked for kept layers.
TEST(SceneStill, AFrameSaysWhichOfItsCardsStandStill) {
  Card c;
  c.s.tween(c.above, P::Translation, c.span(0, kFrames), constant({0, 0, 0}), constant({4, 0, 1}));
  const auto a = c.square(c.root);
  c.s.tween(a, P::FillColor, c.span(20, 2), constant({0, 0, 0}), constant({1, 0, 0}));
  const Opened o = opened(c.s, c.span);
  ASSERT_TRUE(o.scene);
  const auto stretches = test::stretches(o.find({a}, c.root));
  Worker w(o.scene), plain(o.scene);
  std::set<bool> seen;
  for (std::int64_t f = kFrames; f-- > 0;) {
    ir::Diagnostics d;
    const auto got = w.describe(f, {1}, d, true), without = plain.describe(f, {1}, d);
    ASSERT_TRUE(got && without) << messages(d);
    ASSERT_EQ(got->scene3->cards.size(), 1u);
    // The first and the last frame's stretch go on past the video.
    const auto in = std::ranges::find_if(stretches, [&](const Stretch& s) { return s.first <= f && f < s.end; });
    const bool long_enough = in->first == 0 || in->end == kFrames || in->length() > detail::LayerRule::kReach;
    EXPECT_EQ(got->scene3->cards[0].still, long_enough) << f;
    EXPECT_FALSE(without->scene3->cards[0].still);
    EXPECT_EQ(got->scene3->hash == without->scene3->hash, !long_enough);
    EXPECT_EQ(got->digest == without->digest, !long_enough);
    EXPECT_FALSE(validate_description(*got, 1).has_errors());
    seen.insert(got->scene3->cards[0].still);
  }
  EXPECT_EQ(seen.size(), 2u);
}

TEST(SceneStill, WhatACardShowsIsOneObjectWhileItStands) {
  Card c;  // the camera and the card move all through
  c.s.tween(c.above, P::Translation, c.span(0, kFrames), constant({0, 0, 0}), constant({4, 0, 1}));
  const auto a = c.square(c.root);
  c.square(c.root, 1);
  c.s.tween(a, P::FillColor, c.span(20, 2), constant({0, 0, 0}), constant({1, 0, 0}));
  c.s.tween(c.root, P::Visible, c.span(30, 0), constant({1}), constant({0}));
  c.s.tween(c.root, P::Visible, c.span(33, 0), constant({0}), constant({1}));
  const Opened o = opened(c.s, c.span);
  ASSERT_TRUE(o.scene);
  Worker one(o.scene), other(o.scene);
  for (const std::uint32_t steps : {1u, 8u}) {
    std::map<const CardContent*, std::set<std::int64_t>> shown;
    std::vector<std::shared_ptr<const FrameDescription>> held;
    for (std::int64_t f = 0; f < kFrames; ++f) {
      ir::Diagnostics d;
      held.push_back((f % 3 ? one : other).describe(f, {steps}, d));
      ASSERT_TRUE(held.back()) << messages(d);
      EXPECT_EQ(held.back()->digest, one.describe_oracle(f, {steps})->digest) << "frame " << f;
      const auto& cards = held.back()->scene3->cards;
      ASSERT_EQ(cards.size(), f >= 30 && f < 33 ? 0u : 1u) << "frame " << f;
      if (!cards.empty()) shown[cards[0].content.get()].insert(f);
      if (f == 10) o.scene->empty_slots();  // what frames hold stays, and the next one makes it anew
    }
    std::multiset<std::size_t> frames;
    for (const auto& [at, of] : shown) frames.insert(of.size());
    // Up to frame 10, from there to 19, the change's two, up to where it hides, and from where it is back.
    EXPECT_EQ(frames, (std::multiset<std::size_t>{11, 9, 1, 1, 8, 7})) << steps;
    for (const auto& d : held)
      for (const auto& card : d->scene3->cards) EXPECT_EQ(card.content->hash, card_content_hash(card.content->draws));
  }
  const WorkerCounts x = one.counts(), y = other.counts();
  EXPECT_EQ(x.cards.written + y.cards.written, 4u);  // the change's two frames, at 1 step and at 8
  EXPECT_LE(x.cards.made + y.cards.made, 10u);
  EXPECT_GT(x.cards.found + y.cards.found, 0u);
  EXPECT_GT(x.cards.kept, 30u);
}

TEST(SceneStill, WhatADrawTakesFromTheNodesOverItCounts) {
  struct Case {
    const char* name;
    std::function<void(Card&, std::uint32_t inner, std::uint32_t leaf, std::uint32_t interval)> change;
  };
  const Case cases[] = {
      {"its place", [](Card& c, auto, auto leaf, auto i) { c.s.tween(leaf, P::Translation, i, constant({0, 0, 0}), constant({1, 0, 0})); }},
      {"a group's place inside", [](Card& c, auto inner, auto, auto i) { c.s.tween(inner, P::Angle, i, constant({0}), constant({1})); }},
      {"its colour", [](Card& c, auto, auto leaf, auto i) { c.s.tween(leaf, P::FillColor, i, constant({0, 0, 0}), constant({1, 0, 0})); }},
      {"its trim", [](Card& c, auto, auto leaf, auto i) { c.s.tween(leaf, P::TrimEnd, i, constant({0}), constant({1})); }},
      {"a group's rank inside", [](Card& c, auto inner, auto, auto i) { c.s.tween(inner, P::ZIndex, i, constant({0}), constant({3})); }},
      {"the card's opacity", [](Card& c, auto, auto, auto i) { c.s.tween(c.root, P::Opacity, i, constant({1}), constant({0.5})); }},
      {"the opacity over the card", [](Card& c, auto, auto, auto i) { c.s.tween(c.above, P::Opacity, i, constant({1}), constant({0.5})); }},
      {"a brightness over the card", [](Card& c, auto, auto, auto i) { c.s.tween(c.above, P::Brightness, i, constant({1}), constant({0.5})); }},
      {"what a group stands beside", [](Card& c, auto inner, auto, auto i) { c.s.pkg->composition->nodes[inner]->order_by.emplace_back(inner + 1, S::OrderSide::Behind), c.s.tween(inner, P::Order, i, constant({0}), constant({1})); }},
      {"the card's stroke scale", [](Card& c, auto, auto, auto i) { c.s.tween(c.root, P::StrokeScale, i, constant({1}), constant({2})); }},
  };
  for (const Case& k : cases) {
    SCOPED_TRACE(k.name);
    Card c;
    c.s.tween(c.root, P::Translation, c.span(0, kFrames), constant({0, 0, 0}), constant({4, 0, 1}));
    const auto inner = c.s.group(c.root);
    const auto still = c.square(c.root), leaf = c.square(inner, 1);
    k.change(c, inner, leaf, c.span(10, 5));
    const Opened o = opened(c.s, c.span);
    ASSERT_TRUE(o.scene);
    const StillTimes t = o.find({still, leaf}, c.root);
    // A clip runs over [10, 15): frame 10 may differ from 9, and 15 from 14, and from there it holds.
    EXPECT_EQ(stretches(t), (std::vector<Stretch>{{0, 10}} + each(10, 15) + std::vector<Stretch>{{15, kFrames}}));
    holds(t, contents(o));
  }
}

TEST(SceneStill, WhatIsReadOutsideCounts) {
  // A square that takes its place from a tracker, and one from where a node flies in the scene.
  Card c;
  const auto free = tracker(c.s);
  c.s.tween(free, P::Value, c.span(10, 5), constant({0, 0}), constant({1, 0}));
  const auto flies = c.s.group();
  c.s.tween(flies, P::Translation, c.span(20, 5), constant({0, 0, 0}), constant({1, 0, 0}));
  const auto a = c.loose(c.root), b = c.loose(c.root);
  const auto place = [&](std::uint32_t n, E x) { c.s.base(n, P::Translation, expr({x.id, c.s.b.constant(0.0).id, c.s.b.constant(0.0).id})); };
  place(a, read(c.s, free, C::Property, 0, P::Value));
  place(b, read(c.s, flies, C::World, 0));
  const Opened o = opened(c.s, c.span);
  ASSERT_TRUE(o.scene);
  EXPECT_EQ(stretches(o.find({a}, c.root)), (std::vector<Stretch>{{0, 10}} + each(10, 15) + std::vector<Stretch>{{15, kFrames}}));
  EXPECT_EQ(stretches(o.find({b}, c.root)), (std::vector<Stretch>{{0, 20}} + each(20, 25) + std::vector<Stretch>{{25, kFrames}}));
  holds(o.find({a, b}, c.root), contents(o));
}

// A form's marks count as what they read counts: at every instant only while that moves, or where they follow the time.
TEST(SceneStill, LightFromAFormStandsWithItsMarksAndItsLamp) {
  Package s;
  Spans span{s, {}};
  const auto root = s.group(), joint = tracker(s);
  s.tween(joint, P::Value, span(10, 5), constant({0, 0}), constant({1, 0}));
  const E zero = s.b.constant(0), one = s.b.constant(1);
  const auto lamp = s.form_lamp({1, 1, 2}), moon = s.form_lamp({1, 1, 2}, 0, S::FormLampKind::Far);
  s.tween(lamp, P::Translation, span(20, 5), constant({1, 1, 2}), constant({-1, 1, 2}));
  const auto stops = s.stop_list({{0, {1, 1, 0}}, {1, {1, 0, 0}, 0}});
  const auto lit = [&](E x, std::uint32_t by) {
    const auto n = s.path(root, unit_square()), paint = s.form_paint(s.form({x.id, zero.id, zero.id, one.id}, {S::FormPieceT{}}), {0, 0, 1});
    styled(s, n);
    s.form_light(paint, by, stops);
    s.paint_with(n, true, paint);
    return n;
  };
  const auto follows = lit(read(s, joint, C::Property, 0, P::Value), moon), stands = lit(zero, lamp), runs = lit(s.b.time(), moon);
  const Opened o = opened(s, span);
  ASSERT_TRUE(o.scene);
  const std::vector<Stretch> marks = std::vector<Stretch>{{0, 10}} + each(10, 15) + std::vector<Stretch>{{15, kFrames}},
                             lamps = std::vector<Stretch>{{0, 20}} + each(20, 25) + std::vector<Stretch>{{25, kFrames}};
  EXPECT_EQ(stretches(o.find({follows}, root)), marks);
  EXPECT_EQ(stretches(o.find({stands}, root)), lamps);
  EXPECT_EQ(stretches(o.find({runs}, root)), each(0, kFrames));
  Worker w(o.scene);
  std::vector<std::array<Hash, 2>> shown;
  for (std::int64_t f = 0; f < kFrames; ++f) {
    ir::Diagnostics d;
    const auto got = w.describe(f, {1}, d);
    ASSERT_TRUE(got) << messages(d);
    std::vector<Hash> forms;
    for (const Draw2* x : got->overlay[0]->draws)
      if (x->form) forms.push_back(x->form->hash);
    ASSERT_EQ(forms.size(), 3u);
    shown.push_back({forms[0], forms[1]});
  }
  for (const auto& [k, of] : {std::pair{0, &marks}, std::pair{1, &lamps}})
    for (const Stretch& x : *of)
      for (std::int64_t f = x.first + 1; f < x.end; ++f) ASSERT_EQ(shown[std::size_t(f)][std::size_t(k)], shown[std::size_t(x.first)][std::size_t(k)]) << k << " at " << f;
}

// A paint at rest stands with its net, whose corners count as what their values read counts; and with the alternate drawn.
TEST(SceneStill, APaintAtRestStandsWithItsNet) {
  Package s;
  Spans span{s, {}};
  const auto root = s.group(), joint = tracker(s);
  s.tween(joint, P::Value, span(10, 5), constant({0, 0}), constant({1, 0}));
  const E zero = s.b.constant(0), one = s.b.constant(1);
  const auto stops = s.stop_list({{0, {1, 1, 0}}, {1, {1, 0, 0}, 0}});
  const auto shade = s.gradient<S::LinearGradientT>(stops, {0, 0, 0}, {1, 0, 0});
  const auto bent = [&](E x) {
    const auto n = s.path(root, unit_square());
    styled(s, n);
    s.lies_on(n, s.rest_mesh({-1, -1, 1, -1, 1, 1, -1, 1}, {0, 1, 2, 0, 2, 3},
                             {{eval::test::linear_data(4, {-1, 1, 1, -1, -1, -1, 1, 1}), {one, zero, zero, one}}, {eval::test::linear_data(4, {0, 0, 1, 1}), {x, zero}}}));
    s.paint_with(n, true, shade, S::PaintUnit::Rest);
    return n;
  };
  const auto follows = bent(read(s, joint, C::Property, 0, P::Value)), stands = bent(one), runs = bent(s.b.time());
  std::vector<S::PathSourceUnion> k(2);
  for (auto& u : k) {
    S::PathResourceT r;
    r.data = std::make_unique<S::ResourceRef>(s.ref(unit_square()));
    u.Set(std::move(r));
  }
  const auto head = s.path_switch(root, std::move(k));
  styled(s, head);
  auto& second = *s.pkg->composition->nodes[head]->kind.AsPath2D()->source.AsPathSwitch()->alternates[1];
  second.fill_paint = std::make_unique<S::PaintUseT>();
  second.fill_paint->node = shade;
  s.base(head, P::Choice, constant({1}));
  span.choose(head, 20, 2);
  const Opened o = opened(s, span);
  ASSERT_TRUE(o.scene);
  EXPECT_EQ(stretches(o.find({follows}, root)), (std::vector<Stretch>{{0, 10}} + each(10, 15) + std::vector<Stretch>{{15, kFrames}}));
  EXPECT_TRUE(o.find({stands}, root).never_changes());
  EXPECT_EQ(stretches(o.find({runs}, root)), each(0, kFrames));
  EXPECT_EQ(stretches(o.find({head}, root)), (std::vector<Stretch>{{0, 20}, {20, kFrames}}));
}

/// The curve (x, y) and the one with the two exchanged, for a switch.
std::vector<S::PathSourceUnion> two_curves(E x, E y) {
  std::vector<S::PathSourceUnion> out(2);
  for (std::size_t k = 0; k < 2; ++k) {
    S::ParametricCurveT c;
    c.x = (k ? y : x).id, c.y = (k ? x : y).id;
    c.t_max = 1;
    out[k].Set(std::move(c));
  }
  return out;
}

TEST(SceneStill, ACurveIsSampledByTheScaleItStandsAt) {
  Card c;
  c.s.tween(c.above, P::Translation, c.span(0, kFrames), constant({0, 0, 0}), constant({4, 0, 1}));
  c.s.tween(c.root, P::Scale, c.span(10, 5), constant({1, 1, 1}), constant({9, 9, 1}));
  const auto t = c.s.b.param(0);
  const auto curve = c.s.curve(c.root, t, sin(t), 0, 3);
  styled(c.s, curve);
  const auto beside = c.square(c.root);
  const Opened o = opened(c.s, c.span);
  ASSERT_TRUE(o.scene);
  EXPECT_TRUE(o.find({beside}, c.root).never_changes());
  const StillTimes times = o.find({curve, beside}, c.root);
  EXPECT_EQ(stretches(times), (std::vector<Stretch>{{0, 10}} + each(10, 15) + std::vector<Stretch>{{15, kFrames}}));
  const auto shown = contents(o);
  EXPECT_NE(shown[9], shown[15]);
  holds(times, shown);
}

/// So is one that a switch picks; and what a frame's opening shows of it, where the first step stands at another scale.
TEST(SceneStill, ASwitchedCurveIsSampledByTheScaleItStandsAt) {
  Card c;
  c.s.tween(c.root, P::Scale, c.span(10, 5), constant({1, 1, 1}), constant({200, 200, 1}));
  const auto t = c.s.b.param(0);
  const auto curve = c.s.path_switch(c.root, two_curves(t, sin(3 * t)));
  c.s.base(curve, P::Choice, constant({2}));
  styled(c.s, curve);
  const Opened o = opened(c.s, c.span);
  ASSERT_TRUE(o.scene);
  const StillTimes times = o.find({curve}, c.root);
  EXPECT_EQ(stretches(times), (std::vector<Stretch>{{0, 10}} + each(10, 15) + std::vector<Stretch>{{15, kFrames}}));
  const auto shown = contents(o);
  EXPECT_NE(shown[9], shown[15]);
  holds(times, shown);
  for (std::int64_t f = 0; f < kFrames; ++f) {
    ir::Diagnostics d;
    Worker one(o.scene);
    const auto got = one.describe(f, {2, 360}, d);
    ASSERT_TRUE(got) << messages(d);
    EXPECT_EQ(got->digest, one.describe_oracle(f, {2, 360})->digest) << f;
  }
}

/// The scale a lean gives along one of the two directions counts as any does.
TEST(SceneStill, ACurveIsSampledByTheLeanItStandsAt) {
  Card c;
  c.s.tween(c.root, P::Skew, c.span(10, 5), constant({0, 0, 0}), constant({9, 0, 0}));
  const auto t = c.s.b.param(0);
  const auto curve = c.s.curve(c.root, t, sin(t), 0, 3);
  styled(c.s, curve);
  const Opened o = opened(c.s, c.span);
  ASSERT_TRUE(o.scene);
  const StillTimes times = o.find({curve}, c.root);
  EXPECT_EQ(stretches(times), (std::vector<Stretch>{{0, 10}} + each(10, 15) + std::vector<Stretch>{{15, kFrames}}));
  const auto shown = contents(o);
  EXPECT_NE(shown[9], shown[15]);
  holds(times, shown);
}

/// A picture's own place, which moves it before the place of its use, counts for whoever paints with it.
TEST(SceneStill, APictureThatTurnsByItselfMovesWhatItPaints) {
  Card c;
  const auto view = c.s.group(), dot = c.square(view), blur = c.s.soft_picture(dot, {0.1, 0.1}, false, false);
  const auto user = c.s.whole_picture(view, blur);
  c.s.tween(blur, P::Angle, c.span(10, 5), constant({0}), constant({1}));
  const Opened o = opened(c.s, c.span);
  ASSERT_TRUE(o.scene);
  EXPECT_EQ(stretches(o.find({user}, view)), (std::vector<Stretch>{{0, 10}} + each(10, 15) + std::vector<Stretch>{{15, kFrames}}));
  EXPECT_TRUE(o.find({dot}, view).never_changes());
}

/// D19 leaves a node under a view group without a step of its own where only the group moves.
TEST(SceneStill, AViewGroupMovesWhatStandsUnderIt) {
  Package s;
  Spans span{s, {}};
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  s.tween(view, P::Translation, span(10, 5), constant({0, 0, 0}), constant({1, 0, 0}));
  s.tween(view, P::StrokeScale, span(20, 5), constant({1}), constant({2}));
  const auto inner = s.group(view);
  const auto label = s.path(inner, unit_square()), other = s.path(inner, unit_square());
  styled(s, label), styled(s, other);
  s.tween(other, P::Angle, span(30, 5), constant({0}), constant({1}));
  const Opened o = opened(s, span);
  ASSERT_TRUE(o.scene);
  const std::vector<Stretch> wide = each(20, 25), moved = each(10, 15), turned = each(30, 35);
  EXPECT_EQ(stretches(o.find({label}, view)), (std::vector<Stretch>{{0, 20}} + wide + std::vector<Stretch>{{25, kFrames}}));
  EXPECT_EQ(stretches(o.find({label}, eval::kWorldFrame)), (std::vector<Stretch>{{0, 10}} + moved + std::vector<Stretch>{{15, 20}} + wide + std::vector<Stretch>{{25, kFrames}}));
  EXPECT_EQ(stretches(o.find({label, other}, eval::kWorldFrame)),
            (std::vector<Stretch>{{0, 10}} + moved + std::vector<Stretch>{{15, 20}} + wide + std::vector<Stretch>{{25, 30}} + turned + std::vector<Stretch>{{35, kFrames}}));
}

/// What a shape is painted with moves in it while the shape stands: a gradient's stop and end, a picture, a blurred one.
TEST(SceneStill, WhatPaintsAShapeCounts) {
  Package s;
  Spans span{s, {}};
  std::array<std::uint32_t, 5> shapes;
  for (std::uint32_t& n : shapes) n = s.path(0, unit_square()), styled(s, n);
  std::array<std::uint32_t, 2> stops, ways, images;
  for (std::size_t k = 0; k < 2; ++k) {
    stops[k] = s.stop_list({{0, {1, 0, 0}}, {1, {0, 0, 1}}});
    ways[k] = s.gradient<S::LinearGradientT>(stops[k], {0, 0, 0}, {1, 0, 0});
    images[k] = s.image_paint(eval::test::image_data(2, 1, std::vector<std::uint8_t>(8, 200)));
    s.paint_with(shapes[k], k == 0, ways[k]);
    s.paint_with(shapes[2 + k], k == 0, images[k]);
  }
  s.tween(stops[0] + 1, P::StopOffset, span(5, 4), constant({0}), constant({0.5}));
  s.tween(ways[1], P::GradientTo, span(15, 4), constant({1, 0, 0}), constant({2, 1, 0}));
  s.tween(images[0], P::Translation, span(25, 4), constant({0, 0, 0}), constant({1, 0.5, 0}));
  s.tween(images[1], P::Angle, span(33, 4), constant({0}), constant({1}));
  const auto ink = s.group();
  s.pkg->composition->nodes[ink]->part = S::Part::Source;
  styled(s, s.path(ink, unit_square()));
  const auto blurred = s.soft_picture(ink, {0.1, 0.1});
  s.paint_with(shapes[4], true, blurred);
  s.tween(blurred, P::Translation, span(20, 4), constant({0, 0, 0}), constant({1, 0.5, 0}));
  const Opened o = opened(s, span);
  ASSERT_TRUE(o.scene);
  for (std::size_t k = 0; k < shapes.size(); ++k) {
    const std::int64_t at = std::array{5, 15, 25, 33, 20}[k];
    EXPECT_EQ(stretches(o.find({shapes[k]}, eval::kWorldFrame)), (std::vector<Stretch>{{0, at}} + each(at, at + 4) + std::vector<Stretch>{{at + 4, kFrames}})) << k;
  }
}

/// A mask that is shown and draws nothing hides its group: its coming counts, and not its shape's alone.
TEST(SceneStill, AMaskThatIsShownHidesItsGroup) {
  Package s;
  Spans span{s, {}};
  const auto space = s.group(), picture = s.group(space);
  const auto shape = s.path(picture, unit_square());
  styled(s, shape);
  const auto mask = s.group(picture);
  s.pkg->composition->nodes[mask]->part = S::Part::Mask;
  const auto hole = s.path(mask, unit_square());
  styled(s, hole);
  const auto from = [&](std::uint32_t n, std::int64_t at) {
    s.base(n, P::Visible, constant({0}));
    s.tween(n, P::Visible, span(at, 0), constant({1}), constant({1}));
  };
  from(mask, 10), from(hole, 15);
  const Opened o = opened(s, span);
  ASSERT_TRUE(o.scene);
  EXPECT_EQ(stretches(o.find({shape, hole}, space)), (std::vector<Stretch>{{0, 10}, {10, 15}, {15, kFrames}}));
}

TEST(SceneStill, WhatIsHiddenDoesNotMove) {
  // One that reads the clock over frames [0, 10) only, and one that is there from frame 20 on and moves before.
  Card c;
  const auto show = [&](std::uint32_t n, std::int64_t from, std::int64_t to) {
    c.s.base(n, P::Visible, constant({0}));
    c.s.tween(n, P::Visible, c.span(from, 0), constant({1}), constant({1}));
    if (to < kFrames) c.s.tween(n, P::Visible, c.span(to, 0), constant({0}), constant({0}));
  };
  const auto clock = c.loose(c.root), late = c.square(c.root), always = c.square(c.root);
  c.s.base(clock, P::Translation, expr({c.s.b.time().id, c.s.b.constant(0.0).id, c.s.b.constant(0.0).id}));
  show(clock, 0, 10);
  c.s.tween(late, P::Translation, c.span(12, 5), constant({0, 0, 0}), constant({1, 0, 0}));
  show(late, 20, kFrames);
  const Opened o = opened(c.s, c.span);
  ASSERT_TRUE(o.scene);
  ASSERT_TRUE(o.scene->counts().presence) << o.scene->counts().presence_off;
  const StillTimes t = o.find({clock, late, always}, c.root);
  EXPECT_EQ(stretches(t), (each(0, 10) + std::vector<Stretch>{{10, 20}, {20, kFrames}}));
  holds(t, contents(o));
}

TEST(SceneStill, AnEditFarOffChangesNoAnswer) {
  constexpr std::int64_t kReach = 8;
  const auto made = [](bool later) {
    Card c;
    const auto n = c.square(c.root);
    c.s.tween(n, P::Translation, c.span(5, 3), constant({0, 0, 0}), constant({1, 0, 0}));
    if (later) c.s.tween(n, P::Translation, c.span(30, 3), constant({1, 0, 0}), constant({2, 0, 0}));
    const Opened o = opened(c.s, c.span);
    std::vector<Stretch> out;
    for (std::int64_t f = 0; f < kFrames; ++f) out.push_back(o.find({n}, c.root).about(f, {1}, kReach));
    return out;
  };
  const auto before = made(false), after = made(true);
  for (std::int64_t f = 0; f < kFrames; ++f)
    EXPECT_EQ(before[std::size_t(f)] == after[std::size_t(f)], f < 30 - kReach) << "frame " << f;
  // And a stretch is long in all of its frames or in none; the first is as long as one likes before the scene.
  for (std::int64_t f = 0; f < kFrames; ++f)
    EXPECT_EQ(after[std::size_t(f)].length() > kReach, f < 5 || (f >= 8 && f < 30) || f >= 33) << "frame " << f;
}

TEST(SceneStill, AShutterSeesWhatChangesWhileItIsOpen) {
  Card c;
  const auto n = c.square(c.root);
  c.s.tween(n, P::Opacity, c.span(10, 5), constant({1}), constant({0}));
  const Opened o = opened(c.s, c.span);
  ASSERT_TRUE(o.scene);
  const StillTimes t = o.find({n}, c.root);
  const eval::Shutter blur{8, 180};
  EXPECT_EQ(t.about(9, blur, 3), (Stretch{6, 10}));
  EXPECT_EQ(t.about(10, blur, 3), (Stretch{10, 10}));
  EXPECT_EQ(t.about(14, blur, 3), (Stretch{14, 14}));
  EXPECT_EQ(t.about(15, blur, 3), (Stretch{15, 19}));
}

/// Cards made at random of all of the above, one in another: what is told still is.
TEST(SceneStill, RandomCardsHoldOverTheirStretches) {
  constexpr std::int64_t kShort = 24;
  std::uint64_t longest = 0, changes = 0, kept = 0, written = 0;
  for (std::uint32_t seed = 0; seed < 60; ++seed) {
    SCOPED_TRACE(seed);
    std::mt19937_64 random(seed);
    const auto pick = [&](std::uint64_t n) { return std::uint32_t(random() % n); };
    Card c;
    std::vector<std::uint32_t> groups{c.root}, drawn, switches;
    std::vector<std::uint32_t> trackers{tracker(c.s), tracker(c.s)};
    std::map<std::pair<std::uint32_t, P>, std::int64_t> free_from;
    const auto tween = [&](std::uint32_t n, P p, std::vector<double> a, std::vector<double> b) {
      std::int64_t& at = free_from[{n, p}];
      const std::int64_t from = at + pick(10), length = pick(6);
      if (from + length > kShort) return;
      at = from + length;
      c.s.tween(n, p, c.span(from, length), constant(a), constant(b));
    };
    const auto value = [&] { return double(pick(8)) / 4 + 0.25; };
    for (int k = 0; k < 2; ++k) groups.push_back(c.s.group(groups[pick(groups.size())]));
    const E u = c.s.b.param(0), high = u * u * u * u * u;  // no cubic has it: its pieces follow the scale it stands at
    for (int k = 0; k < 5; ++k) {
      const auto parent = groups[pick(groups.size())];
      const auto kind = pick(6);
      const auto n = kind == 0   ? c.s.curve(parent, u, high, 0, 1)
                     : kind == 1 ? c.s.path_switch(parent, two_curves(u, high))
                                 : c.s.path(parent, unit_square());
      if (kind == 1) c.s.base(n, P::Choice, constant({1})), switches.push_back(n);
      styled(c.s, n);
      if (pick(3) == 0)
        c.s.base(n, P::Translation, expr({read(c.s, trackers[pick(2)], C::Property, 0, P::Value).id, c.s.b.constant(0.0).id, c.s.b.constant(0.0).id}));
      else if (pick(4) == 0 && !drawn.empty())
        c.s.base(n, P::Translation, expr({read(c.s, drawn[pick(drawn.size())], C::World, pick(2)).id, c.s.b.constant(0.0).id, c.s.b.constant(0.0).id}));
      drawn.push_back(n);
    }
    std::vector<std::uint32_t> any = groups;
    any.insert(any.end(), drawn.begin(), drawn.end());
    any.push_back(c.above);
    for (int k = 0; k < 7; ++k) {
      const auto n = any[pick(any.size())];
      switch (pick(9)) {
        case 7: tween(n, P::Skew, {value() - 1, 0, 0}, {value() - 1, 0, 0}); break;
        case 8:
          if (!switches.empty()) c.span.choose(switches[pick(switches.size())], 16 + k, pick(3));
          break;
        case 0: tween(n, P::Scale, {value(), value(), 1}, {value(), value(), 1}); break;
        case 1: tween(n, P::Angle, {value()}, {value()}); break;
        case 2: tween(n, P::Opacity, {value() / 4}, {value() / 4}); break;
        case 3: tween(n, P::ZIndex, {double(pick(3))}, {double(pick(3))}); break;
        case 4: tween(n, P::Visible, {double(pick(2))}, {double(pick(2))}); break;
        case 5: tween(drawn[pick(drawn.size())], P::TrimEnd, {value() / 4}, {value() / 4}); break;
        default: tween(trackers[pick(2)], P::Value, {value(), 0}, {value(), 0}); break;
      }
    }
    const Opened o = opened(c.s, c.span, kShort);
    ASSERT_TRUE(o.scene);
    auto shown = contents(o, kShort);
    Worker one(o.scene), other(o.scene);
    for (std::uint32_t k = 0; k < 2 * kShort; ++k) {
      const std::int64_t f = pick(kShort);
      const std::uint32_t steps = pick(3) ? 1 : 8;
      ir::Diagnostics d;
      const auto got = (pick(2) ? one : other).describe(f, {steps}, d);
      ASSERT_TRUE(got) << messages(d);
      ASSERT_EQ(got->digest, one.describe_oracle(f, {steps})->digest) << "frame " << f << " at " << steps;
      kept += !got->scene3->cards.empty();
    }
    for (const Worker* w : {&one, &other}) written += w->counts().cards.written;
    const StillTimes t = o.find(drawn, c.root);
    for (std::int64_t f = 0; f < kShort; ++f) {
      const Stretch s = t.about(f, {1}, kShort);
      ASSERT_TRUE(s.first <= f && f < s.end);
      longest = std::max(longest, std::uint64_t(s.length()));
      for (std::int64_t g = std::max<std::int64_t>(s.first, 0); g < std::min(s.end, kShort); ++g)
        ASSERT_EQ(shown[std::size_t(g)], shown[std::size_t(f)]) << "frames " << f << " and " << g;
    }
    for (std::int64_t f = 1; f < kShort; ++f) changes += shown[std::size_t(f)] != shown[std::size_t(f - 1)];
  }
  EXPECT_GT(changes, 200u);  // the cards do change
  EXPECT_LT(written, kept) << "some are shared";
  EXPECT_GT(longest, 8u);
}

}  // namespace
}  // namespace palladion::scene::test
