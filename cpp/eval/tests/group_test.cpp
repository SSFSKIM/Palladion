// Groups that show as one (C2; package.fbs Node.part, isolate, blend, mask_kind, LayerOpacity) from a package to a
// frame's snapshot: which run of the draws each is, what reaches a clip and a mask, what a hidden or an empty one
// leaves, and what is refused by name.
#include <gtest/gtest.h>

#include <functional>
#include <string>
#include <vector>

#include "palladion/ir/snapshot.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using V = S::PathVerb;
using Bytes = std::vector<std::uint8_t>;

std::uint32_t square(Package& s, std::uint32_t parent, double fill = 1, double width = 0) {
  const std::uint32_t n = s.path(parent, unit_square());
  s.base(n, P::FillOpacity, constant({fill}));
  s.base(n, P::StrokeOpacity, constant({width > 0 ? 1.0 : 0.0}));
  s.base(n, P::StrokeWidth, constant({width}));
  return n;
}
S::NodeT& node(Package& s, std::uint32_t n) { return *s.pkg->composition->nodes[n]; }
std::uint32_t part(Package& s, std::uint32_t n, S::Part p) {
  node(s, n).part = p;
  return n;
}

const S::FrameSnapshot& root(const Bytes& b) { return *flatbuffers::GetRoot<S::FrameSnapshot>(b.data()); }

std::vector<Bytes> snapshots(Package& s, std::int64_t frames = 1) {
  if (s.t().intervals.empty()) s.t().root = s.frames(frames);
  std::vector<Bytes> out;
  const auto b = build(s);
  if (!b) return std::vector<Bytes>(std::size_t(frames));
  const auto e = evaluator(*b);
  for (std::int64_t f = 0; e && f < frames; ++f) {
    ir::Diagnostics d;
    auto bytes = e->snapshot(f, {1}, d);
    EXPECT_TRUE(bytes) << messages(d);
    if (!bytes) return out;
    EXPECT_TRUE(ir::validate_snapshot(root(*bytes), 1).items().empty()) << messages(ir::validate_snapshot(root(*bytes), 1));
    out.push_back(std::move(*bytes));
  }
  return out;
}

const S::OverlayStep& step(const Bytes& b) { return *root(b).overlay()->steps()->Get(0); }
std::uint32_t entity(const Bytes& b, unsigned k) { return step(b).draws()->Get(k)->entity(); }

/// A step's groups in words: "[first,last) clip mask@m isolate Mode opacity".
std::string groups(const Bytes& b) {
  std::string out;
  const auto* v = step(b).groups();
  for (unsigned k = 0; v && k < v->size(); ++k) {
    const S::DrawGroup& g = *v->Get(k);
    out += (k ? "; " : "") + std::to_string(g.first()) + "-" + std::to_string(g.last());
    if (g.clipped()) out += " clip";
    if (g.mask() != S::MaskKind::None) out += std::string(" ") + S::EnumNameMaskKind(g.mask()) + "@" + std::to_string(g.mask_first());
    if (g.isolate()) out += " isolate";
    if (g.blend() != S::BlendMode::Normal) out += std::string(" ") + S::EnumNameBlendMode(g.blend());
    if (g.opacity() != 1) out += " " + std::to_string(int(g.opacity() * 100));
  }
  return out;
}

TEST(Groups, AClipIsFirstAndAMaskLastWhateverTheirZ) {
  Package s;
  square(s, 0);
  const auto g = s.group();
  const auto mask = part(s, s.group(g), S::Part::Mask);  // the node before its siblings, and below them by z
  s.base(mask, P::ZIndex, constant({-5}));
  const auto in_mask = square(s, mask), second = square(s, mask);
  const auto a = square(s, g), b = square(s, g, 1, 0.1);
  s.base(a, P::ZIndex, constant({3}));
  const auto clip = part(s, square(s, g), S::Part::Clip);
  s.base(clip, P::ZIndex, constant({9}));
  node(s, g).mask_kind = S::MaskKind::Luminance;
  square(s, 0);
  const Bytes f = snapshots(s)[0];
  ASSERT_EQ(step(f).draws()->size(), 8u);  // before, clip, b's two, a, the mask's two, after
  EXPECT_EQ(groups(f), "1-7 clip Luminance@5 isolate");
  const auto of = [&](std::uint32_t n) { return entity(f, n); };
  EXPECT_EQ(of(2), of(3));
  std::vector<std::uint32_t> order;
  for (unsigned k = 0; k < 8; ++k) order.push_back(of(k));
  // Entities follow the nodes: as far apart as they are.
  EXPECT_EQ(std::int64_t(order[1]) - std::int64_t(order[2]), std::int64_t(clip) - std::int64_t(b));
  EXPECT_EQ(std::int64_t(order[4]) - std::int64_t(order[2]), std::int64_t(a) - std::int64_t(b));
  EXPECT_EQ(std::int64_t(order[5]) - std::int64_t(order[2]), std::int64_t(in_mask) - std::int64_t(b));
  EXPECT_EQ(std::int64_t(order[6]) - std::int64_t(order[2]), std::int64_t(second) - std::int64_t(b));
}

TEST(Groups, GroupsNestAndOneWithoutEffectIsAbsent) {
  Package s;
  const auto outer = s.group(), plain = s.group(outer), inner = s.group(plain);
  s.base(outer, P::LayerOpacity, constant({0.5}));
  s.base(plain, P::LayerOpacity, constant({1}));
  node(s, inner).isolate = true;
  square(s, inner), square(s, inner);
  EXPECT_EQ(groups(snapshots(s)[0]), "0-2 50");  // nothing blends in the inner one, so that it isolates shows nowhere
  node(s, square(s, inner)).blend = S::BlendMode::Multiply;
  EXPECT_EQ(groups(snapshots(s)[0]), "0-3 50; 0-3 isolate");
  Package none;
  square(none, none.group());
  EXPECT_EQ(step(snapshots(none)[0]).groups(), nullptr);
}

TEST(Groups, ABlendIsTheDrawsWhereThereIsOneAndAGroupsElsewhere) {
  Package s;
  node(s, square(s, 0)).blend = S::BlendMode::Screen;
  node(s, square(s, 0, 1, 0.1)).blend = S::BlendMode::Multiply;
  const auto g = s.group();
  node(s, g).blend = S::BlendMode::Darken;
  square(s, g), square(s, g);
  const Bytes f = snapshots(s)[0];
  EXPECT_EQ(groups(f), "1-3 Multiply; 3-5 Darken");
  EXPECT_EQ(step(f).draws()->Get(0)->blend(), S::BlendMode::Screen);
  for (unsigned k = 1; k < 5; ++k) EXPECT_FALSE(step(f).draws()->Get(k)->blend());
  EXPECT_TRUE(step(f).base());
}

TEST(Groups, WhatBlendsInsideAnIsolatedGroupNeedsNoGround) {
  const auto based = [](bool isolate) {
    Package s;
    const auto g = s.group();
    node(s, g).isolate = isolate;
    square(s, g);
    node(s, square(s, g)).blend = S::BlendMode::Multiply;
    return step(snapshots(s)[0]).base() != nullptr;
  };
  EXPECT_TRUE(based(false));
  EXPECT_FALSE(based(true));
}

TEST(Groups, OpacityFromAboveReachesNeitherAClipNorAMask) {
  Package s;
  const auto g = s.group();
  s.base(g, P::Opacity, constant({0.5}));
  const auto clip = part(s, square(s, g, 0, 0.2), S::Part::Clip);  // no fill of its own, a stroke, and faded
  s.base(clip, P::Opacity, constant({0.25}));
  s.base(clip, P::FillColor, constant({1, 0, 0}));
  square(s, g);
  const auto mask = part(s, square(s, g), S::Part::Mask);
  s.base(mask, P::Opacity, constant({0.75}));
  const Bytes f = snapshots(s)[0];
  EXPECT_EQ(groups(f), "0-3 clip Alpha@2 isolate 50");  // the whole picture's, which the mask has cut
  const auto& d = *step(f).draws();
  EXPECT_EQ(d[0]->opacity(), 1.0f);
  EXPECT_FALSE(d[0]->stroke());
  const S::Vec4f& c = *d[0]->paint_as_SolidPaint()->color();
  EXPECT_TRUE(c.x() == 0 && c.y() == 0 && c.z() == 0 && c.w() == 1);
  EXPECT_EQ(d[1]->opacity(), 1.0f);
  EXPECT_EQ(d[2]->opacity(), 0.75f);
}

TEST(Groups, AnEmptyClipHidesAHiddenOneDoesNotAct) {
  const auto frame = [](bool points, bool shown) {
    Package s;
    const auto g = s.group();
    const auto clip = part(s, points ? s.path(g, unit_square()) : s.path(g, path_data({}, {})), S::Part::Clip);
    if (!shown) s.base(clip, P::Visible, constant({0}));
    square(s, g);
    return snapshots(s)[0];
  };
  EXPECT_EQ(groups(frame(true, true)), "0-2 clip");
  EXPECT_EQ(groups(frame(false, true)), "0-2 clip");
  EXPECT_EQ(groups(frame(false, false)), "");
  EXPECT_EQ(step(frame(false, false)).draws()->size(), 1u);
}

TEST(Groups, AMaskThatDrawsNothingHidesAHiddenOneDoesNotAct) {
  const auto frame = [](double opacity, bool shown) {
    Package s;
    const auto g = s.group();
    square(s, g);
    const auto mask = part(s, square(s, g), S::Part::Mask);
    s.base(mask, P::Opacity, constant({opacity}));
    if (!shown) s.base(mask, P::Visible, constant({0}));
    return snapshots(s)[0];
  };
  EXPECT_EQ(groups(frame(1, true)), "0-2 Alpha@1");
  EXPECT_EQ(groups(frame(0, true)), "0-1 Alpha@1");  // from its last draw on: none
  EXPECT_EQ(groups(frame(1, false)), "");
}

TEST(Groups, AFadeIsolatesThroughout) {
  Package s;
  const auto g = s.group();
  square(s, g);
  s.t().root = s.frames(4);
  s.tween(g, P::LayerOpacity, s.t().root, constant({1}), constant({0}));
  const auto f = snapshots(s, 4);
  ASSERT_EQ(f.size(), 4u);
  EXPECT_EQ(groups(f[0]), "");
  EXPECT_EQ(groups(f[2]), "0-1 50");
  node(s, square(s, g, 1)).blend = S::BlendMode::Multiply;
  EXPECT_EQ(groups(snapshots(s, 4)[0]), "0-2 isolate");  // at 1 too: a fade changes nothing about what they meet
}

TEST(Groups, OpacityFadesAGroupThatIsolatesAsOne) {
  Package s;
  const auto around = s.group(), g = s.group(around), plain = s.group(g);
  s.base(around, P::Opacity, constant({0.5}));
  s.base(g, P::Opacity, constant({0.5}));
  s.base(g, P::LayerOpacity, constant({0.5}));
  s.base(plain, P::Opacity, constant({0.25}));
  square(s, plain), square(s, plain), square(s, around, 1);
  const Bytes f = snapshots(s)[0];
  EXPECT_EQ(groups(f), "0-2 12");
  EXPECT_EQ(step(f).draws()->Get(0)->opacity(), 0.25f);
  EXPECT_EQ(step(f).draws()->Get(2)->opacity(), 0.5f);
  node(s, plain).isolate = true;
  const Bytes inside = snapshots(s)[0];
  EXPECT_EQ(groups(inside), "0-2 12; 0-2 25");
  EXPECT_EQ(step(inside).draws()->Get(0)->opacity(), 1.0f);
}

TEST(Groups, OpacityFadesAGroupThatBlendsAsOne) {
  Package s;
  const auto g = s.group();
  node(s, g).blend = S::BlendMode::Multiply;
  s.base(g, P::Opacity, constant({0.5}));
  square(s, g), square(s, g);
  const Bytes f = snapshots(s)[0];
  EXPECT_EQ(groups(f), "0-2 Multiply 50");
  EXPECT_EQ(step(f).draws()->Get(0)->opacity(), 1.0f);
}

TEST(Groups, AClipAndAMaskMayFollowTheBoxOfTheirGroup) {
  for (const bool world : {true, false}) {
    Package s;
    const auto g = s.group();
    const auto shape = square(s, g);
    const auto clip = part(s, square(s, g), S::Part::Clip);
    const auto mask = part(s, s.group(g), S::Part::Mask);
    square(s, mask);
    const auto edge = [&] {  // the largest x of what the group shows
      auto r = std::make_unique<S::ReadT>();
      r->node = g;
      r->channel = S::ReadChannel::PointsBox;
      r->component = 3;
      if (!world) r->frame = g;
      s.pkg->composition->reads.push_back(std::move(r));
      return s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1));
    };
    for (const auto n : {clip, mask}) s.base(n, P::Translation, expr({edge().id, s.b.constant(0).id, s.b.constant(0).id}));
    s.t().root = s.frames(4);
    s.tween(shape, P::Translation, s.t().root, constant({0, 0, 0}), constant({4, 0, 0}));
    const auto b = build(s);
    ASSERT_TRUE(b);
    const auto e = evaluator(*b);
    ASSERT_TRUE(e);
    for (std::int64_t f = 0; f < 4; ++f) {
      const EvaluatedScene at = e->evaluate(e->grid().frame_start(f));
      const double right = at.nodes[shape].bounds.max[0];
      EXPECT_EQ(at.nodes[clip].world[12], right) << f;
      EXPECT_EQ(at.nodes[mask].world[12], right) << f;
    }
  }
}

// A group whose content only a picture shows keeps that content's box; the picture painted in its place has none.
TEST(Groups, ASourceCountsInItsGroupsBoxAndAWholePictureDoesNot) {
  Package s;
  const auto g = s.group();
  const auto ink = part(s, square(s, g), S::Part::Source);
  s.base(ink, P::Translation, constant({5, 0, 0}));
  s.base(s.whole_picture(g, s.soft_picture(ink, {1, 1})), P::Translation, constant({-20, 0, 0}));
  auto r = std::make_unique<S::ReadT>();
  r->node = g;
  r->channel = S::ReadChannel::PointsBox;
  s.pkg->composition->reads.push_back(std::move(r));
  const auto follower = square(s, 0);
  s.base(follower, P::Translation, expr({s.b.read(0).id, s.b.constant(0).id, s.b.constant(0).id}));
  s.t().root = s.frames(1);
  const auto b = build(s);
  ASSERT_TRUE(b);
  const auto e = evaluator(*b);
  ASSERT_TRUE(e);
  EXPECT_EQ(e->evaluate(0).nodes[follower].world[12], 4);  // the ink's lowest x
}

TEST(Groups, WhatCannotBeIsRefusedByName) {
  struct Case {
    const char* name;
    const char* code;
    const char* says;
    std::function<void(Package&)> make;
  };
  const std::vector<Case> cases = {
      {"a clip at the root of a path", "GROUP_INVALID", "it acts on the Group",
       [](Package& s) { part(s, square(s, square(s, 0)), S::Part::Clip); }},
      {"two clips", "GROUP_INVALID", "a group has one of each",
       [](Package& s) { const auto g = s.group(); part(s, square(s, g), S::Part::Clip), part(s, square(s, g), S::Part::Clip); }},
      {"a clip that is a group", "GROUP_INVALID", "is no one path",
       [](Package& s) { part(s, s.group(s.group()), S::Part::Clip); }},
      {"a clip that holds something", "GROUP_INVALID", "which holds nothing",
       [](Package& s) { square(s, part(s, square(s, s.group()), S::Part::Clip)); }},
      {"a mask that blends", "GROUP_INVALID", "lies on nothing",
       [](Package& s) { node(s, part(s, square(s, s.group()), S::Part::Mask)).blend = S::BlendMode::Plus; }},
      {"a mask of no kind", "GROUP_INVALID", "mask_kind of None", [](Package& s) { node(s, s.group()).mask_kind = S::MaskKind::None; }},
      {"a clip over a card on a card", "GROUP_UNSUPPORTED", "holds 3D content",
       [](Package& s) {
         const auto g = s.group(0, S::Embedding::PlanarInWorld);
         part(s, square(s, g), S::Part::Clip), square(s, s.group(g, S::Embedding::PlanarInWorld));
       }},
      {"a card with a mask on the screen", "GROUP_UNSUPPORTED", "is drawn on the screen and not on its card",
       [](Package& s) {
         const auto g = s.group(0, S::Embedding::PlanarInWorld), mask = part(s, s.group(g), S::Part::Mask);
         square(s, g), square(s, mask), node(s, mask).embedding = S::Embedding::Screen;
       }},
      {"a card with a clip on the screen", "GROUP_UNSUPPORTED", "is drawn on the screen and not on its card",
       [](Package& s) {
         const auto g = s.group(s.group(0, S::Embedding::PlanarInWorld));
         square(s, g), node(s, part(s, square(s, g), S::Part::Clip)).embedding = S::Embedding::Screen;
       }},
      {"a clip on a card over what goes to the screen", "GROUP_UNSUPPORTED", "is drawn on the screen and not on its card",
       [](Package& s) {
         const auto g = s.group(0, S::Embedding::PlanarInWorld);
         part(s, square(s, g), S::Part::Clip), square(s, s.group(s.group(g), S::Embedding::Screen));
       }},
      {"a blend on a card over what goes to the screen", "BLEND_UNSUPPORTED", "is drawn on the screen and not on its card",
       [](Package& s) {
         const auto g = s.group(s.group(0, S::Embedding::PlanarInWorld));
         node(s, g).blend = S::BlendMode::Multiply, square(s, g), square(s, s.group(g, S::Embedding::Screen));
       }},
      {"a fade over 3D", "GROUP_UNSUPPORTED", "holds 3D content",
       [](Package& s) { const auto g = s.group(); s.base(g, P::LayerOpacity, constant({0.5})); s.mesh(g); }},
      {"a blend over 3D", "BLEND_UNSUPPORTED", "holds 3D content",
       [](Package& s) { const auto g = s.group(); node(s, g).blend = S::BlendMode::Plus; s.mesh(g); }},
      {"a fade of a camera", "PACKAGE_INVALID", "draws nothing there",
       [](Package& s) { s.base(s.camera(), P::LayerOpacity, constant({0.5})); }},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.name);
    Package s;
    c.make(s);
    s.t().root = s.frames(1);
    ir::Diagnostics d;
    EXPECT_FALSE(ir::build_package(s.wire(), d));
    EXPECT_TRUE(d.contains(c.code)) << messages(d);
    EXPECT_NE(messages(d).find(c.says), std::string::npos) << messages(d);
  }
  // Beside 3D content a mode that meets it is refused, and one inside an isolated group is not.
  Package s;
  s.mesh(0);
  s.base(s.camera(), P::Translation, constant({0, -5, 0}));
  const auto g = s.group();
  node(s, g).isolate = true;
  square(s, g);
  node(s, square(s, g)).blend = S::BlendMode::Multiply;
  EXPECT_EQ(groups(snapshots(s)[0]), "0-2 isolate");
  // On a card a group that is none itself may hold what goes to the screen, and one that acts a source shown there.
  Package t;
  t.base(t.camera(), P::Translation, constant({0, -5, 0}));
  const auto card = t.group(0, S::Embedding::PlanarInWorld), cut = t.group(card);
  part(t, square(t, cut), S::Part::Clip), square(t, cut), square(t, t.group(card, S::Embedding::Screen));
  square(t, part(t, t.group(cut, S::Embedding::Screen), S::Part::Source));
  const auto f = snapshots(t);
  const auto* cards = root(f[0]).tier1()->cards();
  ASSERT_TRUE(cards && cards->size() == 1 && cards->Get(0)->groups());
  EXPECT_EQ(cards->Get(0)->draws()->size(), 2u);
  EXPECT_EQ(cards->Get(0)->groups()->size(), 1u);
}

}  // namespace
}  // namespace palladion::eval::test
