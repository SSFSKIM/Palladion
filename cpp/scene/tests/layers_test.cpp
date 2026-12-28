// Which draws of a frame become a kept picture (layers.h). The judge is the frame described without them: each picture
// laid out again, draw by draw where it stands, gives that frame's list, its places, widths, colours and groups. Each case
// also names what is kept and when, which a rule that kept nothing would miss.
#include <algorithm>
#include <cmath>
#include <map>
#include <random>
#include <set>

#include "corpus.h"
#include "table_build.h"
#include "layers.h"
#include "palladion/scene/compose.h"

namespace palladion::scene::test {
namespace {

struct Told {
  std::unique_ptr<Built> built;
  std::shared_ptr<const OpenedScene> scene;
};
Told told(Package& s, Spans& span, std::int64_t frames) {
  span.finish(frames);
  Told out;
  out.built = build(s);
  ir::Diagnostics d;
  if (out.built) out.scene = OpenedScene::open(out.built->file, d);
  EXPECT_TRUE(out.scene) << messages(d);
  return out;
}
std::shared_ptr<const FrameDescription> described(Worker& w, std::int64_t frame, bool layers, std::uint32_t steps = 1) {
  ir::Diagnostics d;
  auto out = w.describe(frame, {steps}, d, layers);
  EXPECT_TRUE(out) << "frame " << frame << ": " << messages(d);
  return out;
}

bool kept(const Draw2& d) { return d.picture && d.picture->soft && d.picture->kept > 0; }

/// How many draws each kept picture of the step stands for, in paint order.
std::vector<std::size_t> layers_of(const OverlayStep& s) {
  std::vector<std::size_t> out;
  for (const Draw2* d : s.draws)
    if (kept(*d)) out.push_back(d->picture->soft->content->draws.size());
  return out;
}

/// Whether a draw of this mode shows over nothing as a normal one does.
bool alone_is_itself(S::BlendMode m) { return m == S::BlendMode::Normal || m == S::BlendMode::Multiply || m == S::BlendMode::Screen; }

struct Laid {
  std::vector<Draw2> draws;  // composed
  std::vector<DrawGroup> groups;
};
Laid laid_out(const OverlayStep& s) {
  Laid out;
  std::vector<std::uint32_t> at;  // where each of its draws begins
  struct Picture {
    std::uint32_t first;
    const PictureContent* content;
    float opacity;
    S::BlendMode blend;
  };
  std::vector<Picture> pictures;
  for (const Draw2* d : s.draws) {
    at.push_back(std::uint32_t(out.draws.size()));
    if (!kept(*d)) {
      if (auto c = composed_draw(*d, s.header)) out.draws.push_back(*std::move(c));
      continue;
    }
    const PictureUse& use = *d->picture;
    const Affine2d to = composed_affine(
        d->place == Place::InView ? composed_affine(s.header->transform, d->placement) : Affine2d{1, 0, 0, 1, 0, 0}, use.place);
    pictures.push_back({at.back(), use.soft->content.get(), d->opacity, d->blend});
    const PictureContent& of = *use.soft->content;
    for (std::size_t n = 0; n < of.draws.size(); ++n) {
      Draw2 c = of.draws[n];
      const Affine2d own{c.transform[0], c.transform[1], c.transform[2], c.transform[3], c.transform[4], c.transform[5]};
      const Affine2d m = composed_affine(to, own);
      for (std::size_t k = 0; k < 6; ++k) c.transform[k] = float(m[k]);
      if (c.stroke) c.stroke->width *= float(std::hypot(to[0], to[1]));
      const bool light = std::ranges::any_of(of.groups, [&](const DrawGroup& g) { return g.mask == MaskKind::Luminance && g.mask_first <= n && n < g.last; });
      if (use.tinted && !light) c.color = {d->color[0], d->color[1], d->color[2], c.color[3]};
      out.draws.push_back(std::move(c));
    }
    if (of.draws.size() == 1 && of.groups.empty() && alone_is_itself(of.draws[0].blend)) out.draws.back().blend = d->blend, pictures.back().blend = S::BlendMode::Normal;
  }
  at.push_back(std::uint32_t(out.draws.size()));
  for (DrawGroup g : s.groups) {
    g.first = at[g.first], g.last = at[g.last], g.mask_first = at[g.mask_first];
    out.groups.push_back(g);
  }
  for (const auto& [first, c, opacity, blend] : pictures) {
    const bool whole = !c->groups.empty() && c->groups[0].first == 0 && c->groups[0].last == c->draws.size() && c->groups[0].blend == S::BlendMode::Normal;
    if ((opacity != 1 || blend != S::BlendMode::Normal) && !whole) out.groups.push_back({.first = first, .last = first + std::uint32_t(c->draws.size()), .blend = blend, .opacity = opacity});
    for (std::size_t n = 0; n < c->groups.size(); ++n) {
      DrawGroup g = c->groups[n];
      if (n == 0 && whole) g.opacity *= opacity, g.blend = blend;
      g.first += first, g.last += first, g.mask_first += g.mask == MaskKind::None ? 0 : first;
      out.groups.push_back(g);
    }
  }
  std::ranges::stable_sort(out.groups, [](const DrawGroup& a, const DrawGroup& b) { return std::tuple(a.first, ~a.last) < std::tuple(b.first, ~b.last); });
  // One about another over the same draws, of which one only fades it, is one.
  const auto fades = [](const DrawGroup& g) { return !g.clipped && g.mask == MaskKind::None && g.blend == S::BlendMode::Normal; };
  std::vector<DrawGroup> one;
  for (const DrawGroup& g : out.groups) {
    if (one.empty() || one.back().first != g.first || one.back().last != g.last || !(fades(g) || fades(one.back()))) {
      one.push_back(g);
      continue;
    }
    DrawGroup both = fades(g) ? one.back() : g;
    both.opacity = one.back().opacity * g.opacity, both.isolate = one.back().isolate || g.isolate;
    one.back() = both;
  }
  out.groups.clear();
  // Of one draw it is what the draw does.
  const std::vector<Draw2> own = out.draws;
  const auto of_one = [&](const DrawGroup& g) { return g.last - g.first == 1 && !g.clipped && g.mask == MaskKind::None && alone_is_itself(own[g.first].blend); };
  for (std::size_t n = one.size(); n-- > 0;) {
    const DrawGroup& g = one[n];
    if (!of_one(g)) continue;
    Draw2& d = out.draws[g.first];
    d.opacity *= g.opacity, d.blend = g.isolated() ? g.blend : d.blend;
  }
  std::ranges::copy_if(one, std::back_inserter(out.groups), [&](const DrawGroup& g) { return !of_one(g); });
  return out;
}

void expect_laid(const OverlayStep& layered, const OverlayStep& plain, const std::string& what) {
  const Laid a = laid_out(layered), b = laid_out(plain);
  ASSERT_EQ(a.draws.size(), b.draws.size()) << what;
  std::set<std::size_t> unseen;  // their colour shows nowhere: a clip's, a mask's by alpha, and of what is transparent
  for (const DrawGroup& g : b.groups) {
    if (g.clipped) unseen.insert(g.first);
    if (g.mask == MaskKind::Alpha)
      for (std::size_t n = g.mask_first; n < g.last; ++n) unseen.insert(n);
  }
  for (const DrawGroup& g : b.groups)  // but one by luminance shows its own, wherever it lies
    if (g.mask == MaskKind::Luminance)
      for (std::size_t n = g.mask_first; n < g.last; ++n) unseen.erase(n);
  for (std::size_t n = 0; n < b.draws.size(); ++n)
    if (b.draws[n].color[3] == 0 || b.draws[n].opacity == 0) unseen.insert(n);
  for (std::size_t n = 0; n < a.draws.size(); ++n) {
    const Draw2 &x = a.draws[n], &y = b.draws[n];
    ASSERT_EQ(x.geometry.hash, y.geometry.hash) << what << ", draw " << n;
    ASSERT_EQ(x.stroke.has_value(), y.stroke.has_value()) << what << ", draw " << n;
    ASSERT_EQ(x.blend, y.blend) << what << ", draw " << n;
    ASSERT_FLOAT_EQ(x.opacity, y.opacity) << what << ", draw " << n;
    for (std::size_t k = 0; k < 6; ++k) ASSERT_NEAR(x.transform[k], y.transform[k], 1e-5 * std::max(1.f, std::fabs(y.transform[k]))) << what << ", draw " << n << ", " << k;
    for (std::size_t k = 0; k < 4; ++k)
      if (k == 3 || !unseen.contains(n)) ASSERT_FLOAT_EQ(x.color[k], y.color[k]) << what << ", draw " << n;
    ASSERT_EQ(bool(x.picture), bool(y.picture)) << what << ", draw " << n;
    if (x.picture) ASSERT_EQ(x.picture->soft ? x.picture->soft->hash : x.picture->image, y.picture->soft ? y.picture->soft->hash : y.picture->image) << what << ", draw " << n;
    if (x.picture) ASSERT_EQ(x.picture->place, y.picture->place) << what << ", draw " << n;
    if (x.stroke) ASSERT_NEAR(x.stroke->width, y.stroke->width, 1e-5 * y.stroke->width) << what << ", draw " << n;
  }
  ASSERT_EQ(a.groups.size(), b.groups.size()) << what;
  for (std::size_t n = 0; n < a.groups.size(); ++n) {
    DrawGroup x = a.groups[n], y = b.groups[n];
    if (x.mask == MaskKind::None) x.mask_first = y.mask_first = 0;
    if (std::fabs(x.opacity - y.opacity) < 1e-6f) x.opacity = y.opacity;
    if (x.blend != S::BlendMode::Normal) x.isolate = y.isolate;  // it is apart either way
    ASSERT_TRUE(x == y) << what << ", group " << n;
  }
}

/// Every frame against the one without layers, and drawn by a worker of its own; per frame what was kept.
std::vector<std::vector<std::size_t>> frames_of(const Told& t, const std::string& name, std::uint32_t steps = 1) {
  std::vector<std::vector<std::size_t>> out;
  if (!t.scene) return out;
  Worker w(t.scene, {.layer_least = 1.2}), plain(t.scene);
  for (std::int64_t f = 0; f < t.scene->duration(); ++f) {
    const std::string what = name + ", frame " + std::to_string(f);
    const auto a = described(w, f, true, steps), b = described(plain, f, false, steps);
    if (!a || !b) return out;
    ir::Diagnostics d;
    const auto again = OpenedScene::open(t.built->file, d);
    Worker alone(again, {.layer_least = 1.2});
    EXPECT_EQ(described(alone, f, true, steps)->digest, a->digest) << what << ": a frame described alone is another";
    for (std::size_t k = 0; k < std::max(a->overlay.size(), b->overlay.size()); ++k)
      expect_laid(*a->overlay[std::min(k, a->overlay.size() - 1)], *b->overlay[std::min(k, b->overlay.size() - 1)], what);
    if (testing::Test::HasFatalFailure()) return out;
    out.push_back(layers_of(*a->overlay[0]));
    EXPECT_EQ(a->digest == b->digest, out.back().empty()) << what;
  }
  return out;
}
using Sizes = std::vector<std::size_t>;

/// A square that covers the frame.
std::uint32_t sheet(Package& s, std::uint32_t parent, double width = 0, double size = 1) {
  const auto n = s.path(parent, unit_square());
  styled(s, n, width);
  s.base(n, P::Scale, constant({9 * size, 5 * size, 1}));
  return n;
}

TEST(SceneLayers, WhatSlidesTogetherIsOnePictureAndRestsDrawn) {
  Package s;
  Spans span{s, {}};
  sheet(s, 0);
  const auto hills = s.group();
  sheet(s, hills), sheet(s, hills), sheet(s, hills);
  s.tween(hills, P::Translation, span(5, 30), constant({0, 0, 0}), constant({3, 1, 0}));
  sheet(s, 0);
  const Told t = told(s, span, 80);
  const auto got = frames_of(t, "hills");
  ASSERT_EQ(got.size(), 80u);
  for (std::int64_t f = 0; f < 5; ++f) EXPECT_EQ(got[std::size_t(f)], Sizes{}) << f;
  for (std::int64_t f = 5; f < 35; ++f) EXPECT_EQ(got[std::size_t(f)], Sizes{3}) << f;
  for (std::int64_t f = 35; f < 80; ++f) EXPECT_EQ(got[std::size_t(f)], Sizes{}) << f;

  Worker w(t.scene, {.layer_least = 1.2});
  std::set<Hash> pictures;
  for (const std::int64_t f : {5, 7, 20, 34})
    for (const Draw2* d : described(w, f, true)->overlay[0]->draws)
      if (kept(*d)) pictures.insert(d->picture->soft->hash);
  EXPECT_EQ(pictures.size(), 1u) << "one picture for the whole move";
}

// A frame's records go with the frame, and a kept picture stays: it holds what its draws are painted with.
TEST(SceneLayers, ItHoldsThePaintsOfItsDraws) {
  Package s;
  Spans span{s, {}};
  const auto hills = s.group();
  const auto zero = s.b.constant(0), one = s.b.constant(1);
  const auto field = s.field_paint(s.stop_list({{0, {1, 0, 0}}, {1, {0, 0, 1}, 0}}), {1, 1});
  s.field_set(field, eval::test::line_data(8, 4, 1), {-1, 1});
  s.paint_with(sheet(s, hills), true, field);
  s.paint_with(sheet(s, hills), true, s.form_paint(s.form({zero.id, zero.id, zero.id, one.id}, {S::FormPieceT{}}), {0, 0, 1}));
  s.edge_with(sheet(s, hills), s.edge(0.4, {{-1, 0, 0}, {1, 0, 1}}));
  s.tween(hills, P::Translation, span(5, 30), constant({0, 0, 0}), constant({3, 1, 0}));
  const Told t = told(s, span, 40);
  std::size_t fields = 0, forms = 0, edges = 0;
  Worker w(t.scene, {.layer_least = 1.2});
  for (const Draw2* d : described(w, 10, true)->overlay[0]->draws)
    if (kept(*d))
      for (const Draw2& c : d->picture->soft->content->draws) {
        fields += bool(c.field), forms += bool(c.form), edges += bool(c.edge);
        EXPECT_FALSE(holds_nothing(c.field) || holds_nothing(c.form) || holds_nothing(c.edge));
      }
  EXPECT_EQ(fields, 1u);
  EXPECT_EQ(forms, 1u);
  EXPECT_EQ(edges, 1u);
}

TEST(SceneLayers, WhatChangesInsideStaysDrawnAndPartsTheRest) {
  Package s;
  Spans span{s, {}};
  const auto world = s.group();
  s.tween(world, P::Translation, span(0, 100), constant({0, 0, 0}), constant({3, 1, 0}));
  sheet(s, world), sheet(s, world), sheet(s, world);
  const auto flag = sheet(s, world);
  s.tween(flag, P::Translation, span(30, 10), constant({0, 0, 0}), constant({1, 0, 0}));
  s.tween(flag, P::Translation, span(45, 5), constant({1, 0, 0}), constant({2, 0, 0}));  // too short a rest between
  sheet(s, world), sheet(s, world), sheet(s, world);
  const auto got = frames_of(told(s, span, 100), "a flag");
  ASSERT_EQ(got.size(), 100u);
  EXPECT_EQ(got[10], Sizes{7});
  EXPECT_EQ(got[35], (Sizes{3, 3}));
  EXPECT_EQ(got[42], (Sizes{3, 3}));
  EXPECT_EQ(got[60], Sizes{7});
}

TEST(SceneLayers, ACameraZoomsItsStrokesAndAGroupDoesNot) {
  for (const bool camera : {true, false}) {
    Package s;
    Spans span{s, {}};
    const auto view = s.group();
    const auto at = span(0, 40);
    if (camera) {
      s.pkg->composition->view_group = view;
      s.tween(view, P::StrokeScale, at, constant({1}), constant({3}));
    }
    s.tween(view, P::Scale, at, constant({1, 1, 1}), constant({3, 3, 1}));
    s.tween(view, P::Angle, at, constant({0}), constant({0.5}));
    for (int k = 0; k < 3; ++k) sheet(s, view, 0.05);
    const auto far = s.group(view);  // a layer of its own, held in the camera
    s.base(far, P::Scale, constant({0.5, 0.5, 1}));
    for (int k = 0; k < 9; ++k) sheet(s, far, 0.05);
    const auto got = frames_of(told(s, span, 40), camera ? "a camera" : "a group");
    ASSERT_EQ(got.size(), 40u);
    for (const Sizes& f : got) EXPECT_EQ(f, camera ? Sizes{24} : Sizes{});
  }
}

TEST(SceneLayers, WholeGroupsGoAndWhatBlendsWithTheGroundStays) {
  Package s;
  Spans span{s, {}};
  auto& nodes = s.pkg->composition->nodes;
  const auto world = s.group();
  s.tween(world, P::Translation, span(0, 60), constant({0, 0, 0}), constant({3, 1, 0}));
  const auto person = [&] {
    const auto cut = s.group(world);
    sheet(s, cut), sheet(s, cut);
    nodes[s.path(cut, unit_square())]->part = S::Part::Clip;
    const auto inner = s.group(cut);
    s.base(inner, P::LayerOpacity, constant({0.5}));
    nodes[inner]->isolate = true;
    nodes[sheet(s, inner)]->blend = S::BlendMode::Multiply;
    return inner;
  };
  sheet(s, world);
  person();
  const auto inner = person();
  nodes[sheet(s, world)]->blend = S::BlendMode::Multiply;
  sheet(s, world), sheet(s, world);
  s.tween(inner, P::LayerOpacity, span(30, 5), constant({0.5}), constant({0.1}));
  const auto got = frames_of(told(s, span, 60), "groups");
  ASSERT_EQ(got.size(), 60u);
  EXPECT_EQ(got[10], (Sizes{9, 1, 2}));
  EXPECT_EQ(got[32], (Sizes{5, 1, 2})) << "the person whose arm fades is drawn, all of it, as the cut is of each draw";
}

// A shadow that multiplies and a light that screens are layers of their own, whose draws do that, whether the group that does
// it is what moves, or lies in what does. Of two draws that do one after the other neither is part of the other's.
TEST(SceneLayers, WhatMultipliesOrScreensIsALayerThatDoes) {
  Package s;
  Spans span{s, {}};
  auto& nodes = s.pkg->composition->nodes;
  const auto ground = s.group(), shade = s.group(), world = s.group(), light = s.group(world);
  s.tween(ground, P::Translation, span(0, 60), constant({0, 0, 0}), constant({1, 0, 0}));
  s.tween(shade, P::Translation, span(0, 60), constant({0, 0, 0}), constant({3, 1, 0}));
  s.tween(world, P::Translation, span(0, 60), constant({0, 0, 0}), constant({-3, 1, 0}));
  for (int k = 0; k < 4; ++k) sheet(s, ground), sheet(s, shade);
  nodes[shade]->blend = S::BlendMode::Multiply;
  s.tween(shade, P::LayerOpacity, span(20, 20), constant({1}), constant({0.4}));
  sheet(s, light), sheet(s, light), sheet(s, light);
  nodes[light]->blend = S::BlendMode::Screen;
  s.base(light, P::LayerOpacity, constant({0.5}));
  for (int k = 0; k < 2; ++k) nodes[sheet(s, world)]->blend = S::BlendMode::Multiply;
  nodes[sheet(s, world)]->blend = S::BlendMode::Darken;
  const auto t = told(s, span, 60);
  const auto got = frames_of(t, "shades");
  ASSERT_EQ(got.size(), 60u);
  for (const Sizes& f : got) EXPECT_EQ(f, (Sizes{4, 4, 3, 1, 1}));
  Worker w(t.scene, {.layer_least = 1.2});
  std::vector<S::BlendMode> modes;
  for (const Draw2* d : described(w, 30, true)->overlay[0]->draws) modes.push_back(d->blend);
  using enum S::BlendMode;
  EXPECT_EQ(modes, (std::vector{Normal, Multiply, Screen, Multiply, Multiply, Darken}));
}

// Of a group that multiplies and moves only its own mode is its layer's: a draw or a group in it that blends otherwise with
// what is in the group does so in the picture.
TEST(SceneLayers, WhatBlendsInsideAShadeStaysInItsPicture) {
  for (const int which : {0, 1, 2}) {  // the shade moves; so, with a group inside; what holds it moves
    Package s;
    Spans span{s, {}};
    auto& nodes = s.pkg->composition->nodes;
    const auto world = s.group(), shade = s.group(world);
    s.tween(which == 2 ? world : shade, P::Translation, span(0, 40), constant({0, 0, 0}), constant({3, 1, 0}));
    nodes[shade]->blend = S::BlendMode::Multiply;
    const auto inner = which == 1 ? s.group(shade) : shade;
    if (which == 1) nodes[inner]->blend = S::BlendMode::Atop, sheet(s, inner);
    const auto d = sheet(s, inner);
    if (which != 1) nodes[d]->blend = S::BlendMode::Atop;
    const auto got = frames_of(told(s, span, 40), "inside a shade " + std::to_string(which));
    ASSERT_EQ(got.size(), 40u);
  }
}

// A cloud with a soft edge that drifts by itself is a layer in its own space for as long as it only moves; a plain shape that
// does is drawn, and so is one whose edge changes.
TEST(SceneLayers, ASoftShapeThatMovesByItselfIsOne) {
  Package s;
  Spans span{s, {}};
  std::vector<std::uint32_t> made;
  for (int k = 0; k < 4; ++k) {
    made.push_back(s.path(0, unit_square()));
    styled(s, made.back(), k == 3 ? .05 : 0);
    s.base(made.back(), P::Scale, constant({12, 12, 1}));
    s.tween(made.back(), P::Translation, span(0, 60), constant({0, 0, 0}), constant({1. + k, 1, 0}));
    s.tween(made.back(), P::Angle, span(0, 60), constant({0}), constant({.5}));
  }
  for (const int k : {0, 2, 3}) s.edge_with(made[std::size_t(k)], s.edge(3));
  s.pkg->composition->nodes[made[0]]->blend = S::BlendMode::Multiply;
  s.tween(made[2], P::FillOpacity, span(30, 30), constant({1}), constant({.5}));
  const auto got = frames_of(told(s, span, 60), "clouds");
  ASSERT_EQ(got.size(), 60u);
  EXPECT_EQ(got[5], (Sizes{1, 1, 2}));
  EXPECT_EQ(got[45], (Sizes{1, 2}));
}

// A picture that is cut, faded or masked as one and moves as one, as an imported drawing's page does, with what is blurred
// in it.
TEST(SceneLayers, AGroupThatMovesItselfIsOneWithItsEffects) {
  Package s;
  Spans span{s, {}};
  auto& nodes = s.pkg->composition->nodes;
  const auto page = s.group(), inner = s.group(page);
  s.tween(page, P::Translation, span(0, 90), constant({0, 0, 0}), constant({3, 1, 0}));
  s.base(page, P::LayerOpacity, constant({0.5}));
  nodes[s.path(page, unit_square())]->part = S::Part::Clip;
  sheet(s, inner), sheet(s, inner);
  const auto shape = sheet(s, inner, 0, .3);
  nodes[shape]->part = S::Part::Source;
  s.whole_picture(inner, s.soft_picture(shape, {0.1, 0.1}));
  sheet(s, inner);
  const auto mask = s.group(page);
  nodes[mask]->part = S::Part::Mask, nodes[page]->mask_kind = S::MaskKind::Alpha;
  sheet(s, mask);
  s.tween(page, P::LayerOpacity, span(30, 10), constant({0.5}), constant({1}));
  const auto got = frames_of(told(s, span, 90), "a page");
  ASSERT_EQ(got.size(), 90u);
  for (const Sizes& f : got) EXPECT_EQ(f, Sizes{6});
}

// A scene goes over into the next while the camera moves on: each is one picture all the while, faded by its one draw,
// whether what fades is the layer itself or what is above it.
TEST(SceneLayers, AGroupThatFadesIsOnePictureThatFades) {
  for (const P by : {P::LayerOpacity, P::Opacity}) {
    Package s;
    Spans span{s, {}};
    const auto view = s.group(), above = s.group(view), first = s.group(above), second = s.group(above), plain = s.group(above);
    s.pkg->composition->nodes[first]->isolate = s.pkg->composition->nodes[second]->isolate = true;
    s.tween(view, P::Translation, span(0, 60), constant({0, 0, 0}), constant({3, 1, 0}));
    for (int k = 0; k < 3; ++k) sheet(s, first), sheet(s, second);
    const auto inner = s.group(second);
    s.pkg->composition->nodes[inner]->isolate = true;
    s.base(inner, P::Opacity, constant({.7}));
    sheet(s, inner), sheet(s, plain), sheet(s, plain);
    s.tween(first, by, span(20, 20), constant({1}), constant({0}));
    if (by == P::Opacity) s.tween(above, by, span(25, 10), constant({1}), constant({0.5}));  // and all of it
    s.tween(second, by, span(20, 20), constant({0}), constant({1}));
    const auto got = frames_of(told(s, span, 60), by == P::Opacity ? "opacity" : "layer opacity");
    ASSERT_EQ(got.size(), 60u);
    EXPECT_EQ(got[10], Sizes{9});
    EXPECT_EQ(got[22], (Sizes{3, 4, 2}));
    EXPECT_EQ(got[30], (by == P::Opacity ? Sizes{3, 4} : Sizes{3, 4, 2})) << "two draws that lie over each other don't fade as one";
    EXPECT_EQ(got[50], (by == P::Opacity ? Sizes{6} : Sizes{9})) << "what an opacity of 0 hides is not drawn";
  }
}

// A mask by alpha that is masked by light itself keeps that light, though all that shows has one colour.
TEST(SceneLayers, AMaskInAMaskKeepsItsLight) {
  Package s;
  Spans span{s, {}};
  auto& nodes = s.pkg->composition->nodes;
  const auto page = s.group();
  s.tween(page, P::Translation, span(0, 30), constant({0, 0, 0}), constant({3, 1, 0}));
  s.tween(page, P::LayerOpacity, span(0, 30), constant({1}), constant({0.2}));
  for (int k = 0; k < 4; ++k) sheet(s, page);
  const auto mask = s.group(page), light = s.group(mask);
  nodes[mask]->part = S::Part::Mask, nodes[page]->mask_kind = S::MaskKind::Alpha;
  nodes[light]->part = S::Part::Mask, nodes[mask]->mask_kind = S::MaskKind::Luminance;
  sheet(s, mask);
  const auto lamp = s.path(light, unit_square());
  s.base(lamp, P::Scale, constant({9, 5, 1}));
  s.base(lamp, P::FillColor, constant({1, 0.5, 0.25}));
  s.base(lamp, P::FillOpacity, constant({1}));
  const auto got = frames_of(told(s, span, 30), "a mask in a mask");
  ASSERT_EQ(got.size(), 30u);
  for (const Sizes& f : got) EXPECT_EQ(f, Sizes{7}) << "four sheets, the mask, and the lamp with its line";
}

// A shot of several planes, each with its own speed, that an iris opens on and that fades: its planes are kept, and are
// cut and faded with what is drawn between them.
TEST(SceneLayers, WhatMovesInsideAGroupIsKeptInIt) {
  Package s;
  Spans span{s, {}};
  auto& nodes = s.pkg->composition->nodes;
  const auto shot = s.group();
  nodes[shot]->isolate = true;
  const auto iris = s.path(shot, unit_square());
  nodes[iris]->part = S::Part::Clip;
  s.tween(iris, P::Scale, span(0, 30), constant({1, 1, 1}), constant({12, 8, 1}));
  const auto plane = [&](double by) {
    const auto g = s.group(shot);
    s.tween(g, P::Translation, span(0, 60), constant({0, 0, 0}), constant({by, 0, 0}));
    for (int k = 0; k < 4; ++k) sheet(s, g);
    return g;
  };
  plane(1);
  const auto figure = sheet(s, shot, 0, .2);
  s.tween(figure, P::Angle, span(0, 60), constant({0}), constant({3}));
  plane(2);
  const auto mask = s.group(shot);
  nodes[mask]->part = S::Part::Mask, nodes[shot]->mask_kind = S::MaskKind::Luminance;
  s.tween(mask, P::Translation, span(0, 60), constant({-1, 0, 0}), constant({1, 0, 0}));
  for (int k = 0; k < 3; ++k) sheet(s, mask);
  s.tween(shot, P::LayerOpacity, span(30, 30), constant({1}), constant({0}));
  const auto t = told(s, span, 60);
  const auto got = frames_of(t, "a shot");
  ASSERT_EQ(got.size(), 60u);
  for (const Sizes& f : got) EXPECT_EQ(f, (Sizes{4, 4}));
  Worker w(t.scene, {.layer_least = 1.2});
  const auto step = described(w, 45, true)->overlay[0];
  ASSERT_EQ(step->draws.size(), 7u) << "the iris, two planes about the figure, and the mask's three";
  ASSERT_EQ(step->groups.size(), 1u);
  const DrawGroup& a = step->groups[0];
  EXPECT_EQ(std::tuple(a.first, a.last, a.mask_first, a.clipped), std::tuple(0u, 7u, 4u, true));
  EXPECT_NEAR(a.opacity, .5, .02);
}

// Whoever draws the frame lays a group that cuts, masks and fades. In one that blends, or holds what does, all is drawn.
TEST(SceneLayers, InAGroupThatBlendsAllIsDrawn) {
  for (const int which : {0, 1, 2}) {
    Package s;
    Spans span{s, {}};
    auto& nodes = s.pkg->composition->nodes;
    const auto shot = s.group(), plane = s.group(shot);
    nodes[shot]->isolate = true;
    s.tween(plane, P::Translation, span(0, 30), constant({0, 0, 0}), constant({1, 0, 0}));
    for (int k = 0; k < 4; ++k) sheet(s, plane);
    const auto figure = sheet(s, shot, 0, .2);
    s.tween(figure, P::Angle, span(0, 30), constant({0}), constant({3}));
    if (which) nodes[which == 1 ? shot : figure]->blend = S::BlendMode::Screen;
    const auto got = frames_of(told(s, span, 30), "blends " + std::to_string(which));
    ASSERT_EQ(got.size(), 30u);
    for (const Sizes& f : got) EXPECT_EQ(f, which ? Sizes{} : Sizes{4});
  }
}

// A camera that zooms scales the strokes of a masked page too, which its header says beside the picture.
TEST(SceneLayers, AMaskedGroupIsKeptWhileTheCameraZooms) {
  Package s;
  Spans span{s, {}};
  auto& nodes = s.pkg->composition->nodes;
  const auto view = s.group(), page = s.group(view), mask = s.group(page);
  const auto at = span(0, 40);
  s.pkg->composition->view_group = view;
  s.tween(view, P::StrokeScale, at, constant({1}), constant({3}));
  s.tween(view, P::Scale, at, constant({1, 1, 1}), constant({3, 3, 1}));
  s.tween(page, P::Translation, at, constant({0, 0, 0}), constant({3, 1, 0}));
  nodes[mask]->part = S::Part::Mask, nodes[page]->mask_kind = S::MaskKind::Luminance;
  for (int k = 0; k < 4; ++k) sheet(s, page);
  sheet(s, mask);
  const auto got = frames_of(told(s, span, 40), "a masked page");
  ASSERT_EQ(got.size(), 40u);
  for (const Sizes& f : got) EXPECT_EQ(f, Sizes{5});
}

// A blurred picture has no outline: it covers what it is of and its blur's reach.
TEST(SceneLayers, BlurredPicturesCountByWhatTheyCover) {
  for (const auto& [angle, size, count, want] : {std::tuple{0., 1., 3, Sizes{3}}, {0., 1., 60, Sizes{48, 12}}, {0.3, .02, 30, Sizes{}}}) {
    Package s;
    Spans span{s, {}};
    const auto world = s.group(), shape = sheet(s, world, 0, size);
    s.pkg->composition->nodes[shape]->part = S::Part::Source;
    s.base(world, P::Angle, constant({angle}));
    s.tween(world, P::Translation, span(0, 40), constant({0, 0, 0}), constant({3, 1, 0}));
    const auto picture = s.soft_picture(shape, {0.05, 0.05});
    for (int k = 0; k < count; ++k) s.whole_picture(world, picture);
    const auto got = frames_of(told(s, span, 40), "glows");
    ASSERT_EQ(got.size(), 40u);
    EXPECT_EQ(got[10], want) << size;
  }
}

// Reading a layer costs as much as drawing a few plain shapes, and a soft edge as much as many.
TEST(SceneLayers, OnlyWhatCostsMoreToDrawThanToReadIsKept) {
  for (const double soft : {0., .3}) {
    Package s;
    Spans span{s, {}};
    for (int k = 0; k < 5; ++k) {
      const auto plane = s.group();
      s.tween(plane, P::Translation, span(0, 40), constant({0, 0, 0}), constant({3. + k, 1, 0}));
      if (const auto n = sheet(s, plane); soft > 0) s.edge_with(n, s.edge(soft));
    }
    const Told t = told(s, span, 40);
    Worker w(t.scene);
    EXPECT_EQ(layers_of(*described(w, 20, true)->overlay[0]), soft > 0 ? (Sizes{1, 1, 1, 1, 1}) : Sizes{}) << soft;
  }
}

// A stretch of draws between two layers takes a pass of its own, so a plane that is light by itself is kept where that
// leaves none, and drawn with a figure that is drawn there anyway.
TEST(SceneLayers, ALightLayerIsKeptWhereNothingIsDrawnBesideIt) {
  for (const bool figure : {false, true}) {
    Package s;
    Spans span{s, {}};
    const auto plane = [&](int sheets, bool soft, double by) {
      const auto g = s.group();
      s.tween(g, P::Translation, span(0, 40), constant({0, 0, 0}), constant({by, 1, 0}));
      for (int k = 0; k < sheets; ++k)
        if (const auto n = sheet(s, g); soft) s.edge_with(n, s.edge(.3));
    };
    plane(5, true, 1), plane(1, false, 2);
    if (figure) s.tween(sheet(s, s.group(), 0, .2), P::Angle, span(0, 40), constant({0}), constant({3}));
    plane(5, true, 3);
    const Told t = told(s, span, 40);
    Worker w(t.scene);
    EXPECT_EQ(layers_of(*described(w, 20, true)->overlay[0]), figure ? (Sizes{5, 5}) : (Sizes{5, 1, 5}));
  }
}

// A few small soft shapes would have a run for themselves alone, which takes more than reading them does.
TEST(SceneLayers, SmallSoftShapesOverALayerAreKeptToo) {
  Package s;
  Spans span{s, {}};
  const auto world = s.group();
  s.tween(world, P::Translation, span(0, 40), constant({0, 0, 0}), constant({1, 1, 0}));
  for (int k = 0; k < 5; ++k) s.edge_with(sheet(s, world), s.edge(.3));
  for (int k = 0; k < 3; ++k) {
    const auto shaft = s.path(0, unit_square());
    styled(s, shaft, 0);
    s.edge_with(shaft, s.edge(3));
    s.base(shaft, P::Scale, constant({2, 2, 1}));
    s.tween(shaft, P::Angle, span(0, 40), constant({0}), constant({.5 + k}));
  }
  const Told t = told(s, span, 40);
  Worker w(t.scene);
  EXPECT_EQ(layers_of(*described(w, 20, true)->overlay[0]), (Sizes{5, 1, 1, 1}));
}

// A blur of less than a pixel is drawn anew on every frame that moves it, a wider one once.
TEST(SceneLayers, OneNarrowBlurIsWorthKeepingAndAWideOneIsNot) {
  for (const double sigma : {.001, .3}) {
    Package s;
    Spans span{s, {}};
    const auto world = s.group(), shape = sheet(s, world);
    s.pkg->composition->nodes[shape]->part = S::Part::Source;
    s.tween(world, P::Translation, span(0, 40), constant({0, 0, 0}), constant({3, 1, 0}));
    s.whole_picture(world, s.soft_picture(shape, {sigma, sigma}));
    const Told t = told(s, span, 40);
    Worker w(t.scene);
    EXPECT_EQ(layers_of(*described(w, 20, true)->overlay[0]), sigma < .1 ? Sizes{1} : Sizes{}) << sigma;
  }
}

// Copies stand where their rows say, and not where what is copied does: things made far apart may all be copied to one place.
TEST(SceneLayers, ABlurredPictureOfCopiesReachesWhereTheyStand) {
  eval::test::Rows s;
  Spans span{s, {}};
  const auto world = s.group();
  s.tween(world, P::Translation, span(0, 40), constant({0, 0, 0}), constant({3, 1, 0}));
  for (int k = 0; k < 60; ++k) {
    const auto table = s.table(1);
    s.constants(table, "at", eval::test::Kind::Place, 2, {-20.f * float(k), 0});
    S::CopiesT c;
    c.table = table, c.place = 0;
    S::NodeKindUnion u;
    u.Set(std::move(c));
    const auto copies = s.add(std::move(u), world, "Copies");
    s.pkg->composition->nodes[copies]->part = S::Part::Source;
    s.base(sheet(s, copies), P::Translation, constant({20. * k, 0, 0}));
    s.whole_picture(world, s.soft_picture(copies, {0.05, 0.05}));
  }
  const auto got = frames_of(told(s, span, 40), "glows of copies");
  ASSERT_EQ(got.size(), 40u);
  for (const std::size_t deep : got[10]) EXPECT_LE(deep, 48u) << "deeper than one picture may be";
}

TEST(SceneLayers, OneThatLiesTooDeepSomewhereIsSeveral) {
  Package s;
  Spans span{s, {}};
  const auto world = s.group();
  s.tween(world, P::Translation, span(0, 40), constant({0, 0, 0}), constant({3, 1, 0}));
  sheet(s, world, 0, 10);  // a wide ground, and what lies deep at one place of it
  for (int k = 0; k < 100; ++k) sheet(s, world);
  const auto got = frames_of(told(s, span, 40), "deep");
  ASSERT_EQ(got.size(), 40u);
  EXPECT_EQ(got[5], (Sizes{48, 48, 5}));
}

// A layer that nothing ever changes has no end to be named by: whichever frame a worker begins with, it finds what the first made.
TEST(SceneLayers, WorkersThatBeginAtOtherFramesShareOnePicture) {
  Package s;
  Spans span{s, {}};
  const auto world = s.group();
  s.tween(world, P::Translation, span(0, 40), constant({0, 0, 0}), constant({3, 1, 0}));
  for (int k = 0; k < 5; ++k) s.edge_with(sheet(s, world), s.edge(.3));
  const Told t = told(s, span, 40);
  Worker one(t.scene), other(t.scene);
  const auto a = described(one, 3, true), b = described(other, 29, true);
  ASSERT_EQ(layers_of(*a->overlay[0]), Sizes{5});
  ASSERT_EQ(layers_of(*b->overlay[0]), Sizes{5});
  EXPECT_EQ(a->overlay[0]->draws[0]->picture->soft->content.get(), b->overlay[0]->draws[0]->picture->soft->content.get());
}

// At two shutter steps the frame after a trim ends is written first as the one before it was, whose paths were cut.
TEST(SceneLayers, WhoeverDrawsAFrameNamesItsPathsAlike) {
  Package s;
  Spans span{s, {}};
  const auto world = s.group();
  s.tween(world, P::Translation, span(0, 60), constant({0, 0, 0}), constant({3, 1, 0}));
  const auto grow = span(0, 10);
  for (int k = 0; k < 3; ++k) s.tween(sheet(s, world, 0.05), P::TrimEnd, grow, constant({0.5}), constant({1}));
  const auto got = frames_of(told(s, span, 60), "a trim", 2);
  ASSERT_EQ(got.size(), 60u);
  EXPECT_EQ(got[5], Sizes{});
  EXPECT_EQ(got[20], Sizes{6});
}

// What lies off the plane of a group that turns out of the frame's shows beside where that plane's picture has it.
TEST(SceneLayers, ALeaningSpaceKeepsWhatLiesInItsPlane) {
  for (const double off : {0., 0.5}) {
    Package s;
    Spans span{s, {}};
    const auto card = s.group();
    s.tween(card, P::Rotation, span(0, 40), constant({0, 0.1, 0, 0.99498743710662}), constant({0, 0.38268343236508977, 0, 0.9238795325112867}));
    const auto inner = s.group(card);
    s.base(inner, P::Translation, constant({0, 0, off}));
    for (int k = 0; k < 6; ++k) sheet(s, inner);
    const auto got = frames_of(told(s, span, 40), "a card");
    ASSERT_EQ(got.size(), 40u);
    for (const Sizes& f : got) EXPECT_EQ(f, off == 0 ? Sizes{6} : Sizes{}) << off;
  }
}

TEST(SceneLayers, AChangeFartherOffThanTheReachChangesNoFrame) {
  const auto film = [](bool longer) {
    Package s;
    Spans span{s, {}};
    const auto world = s.group();
    s.tween(world, P::Translation, span(0, 90), constant({0, 0, 0}), constant({3, 1, 0}));
    sheet(s, world), sheet(s, world), sheet(s, world);
    if (longer) s.tween(sheet(s, world), P::Translation, span(60, 10), constant({0, 0, 0}), constant({1, 0, 0}));
    else sheet(s, world);
    return told(s, span, 90);
  };
  const Told a = film(false), b = film(true);
  ASSERT_TRUE(a.scene && b.scene);
  Worker x(a.scene, {.layer_least = 1.2}), y(b.scene, {.layer_least = 1.2});
  for (std::int64_t f = 0; f <= 60 - detail::LayerRule::kReach; ++f)
    EXPECT_EQ(described(x, f, true)->overlay[0]->list, described(y, f, true)->overlay[0]->list) << f;
  EXPECT_NE(described(x, 65, true)->overlay[0]->list, described(y, 65, true)->overlay[0]->list);
}

// Trees of groups and draws whose places, sizes, widths, opacities, order and groups move at any time, under a camera or
// not, at one shutter step and at two.
TEST(SceneLayers, AnyTreeIsLaidAsWithoutThem) {
  std::size_t some = 0, frames = 0;
  for (std::uint32_t seed = 0; seed < (kSanitized ? 6u : 40u); ++seed) {
    std::mt19937 rng(seed);
    const auto pick = [&](int n) { return int(rng() % std::uint32_t(n)); };
    const auto real = [&](double a, double b) { return a + (b - a) * double(rng() % 1000) / 1000; };
    Package s;
    Spans span{s, {}};
    const std::int64_t length = 50;
    const auto any = [&] {
      const std::int64_t from = pick(5) ? pick(40) : 0;
      return span(from, pick(6) == 0 ? 0 : 1 + pick(int(length - from)));
    };
    const auto view = s.group();
    if (pick(2)) s.pkg->composition->view_group = view;
    std::vector<std::uint32_t> groups{view};
    if (pick(4)) s.tween(view, P::Translation, span(0, length), constant({0, 0, 0}), constant({real(-2, 2), real(-2, 2), 0}));
    if (pick(2)) {
      const auto at = any();
      const double to = real(0.5, 2);
      s.tween(view, P::Scale, at, constant({1, 1, 1}), constant({to, to, 1}));
      if (pick(3)) s.tween(view, P::StrokeScale, at, constant({1}), constant({to}));
    }
    for (int n = 0; n < 30; ++n) {
      const std::uint32_t parent = groups[std::size_t(pick(int(groups.size())))];
      if (pick(5) == 0) {
        const auto g = s.group(parent);
        groups.push_back(g);
        if (pick(2)) s.tween(g, P::Translation, any(), constant({0, 0, 0}), constant({real(-2, 2), 1, 0}));
        if (pick(3) == 0) s.tween(g, P::Angle, any(), constant({0}), constant({real(-1, 1)}));
        if (pick(4) == 0) s.tween(g, P::Scale, any(), constant({1, 1, 1}), constant({real(0.5, 2), pick(2) ? 1.5 : 0.7, 1}));
        if (pick(5) == 0) s.tween(g, P::LayerOpacity, any(), constant({1}), constant({real(0, 1)}));
        if (pick(5) == 0) s.tween(g, P::Opacity, any(), constant({1}), constant({real(0, 1)}));
        if (pick(6) == 0) s.pkg->composition->nodes[g]->isolate = true;
        if (pick(6) == 0) s.pkg->composition->nodes[g]->blend = pick(2) ? S::BlendMode::Multiply : S::BlendMode::Screen;
        if (pick(6) == 0) s.pkg->composition->nodes[sheet(s, g)]->part = S::Part::Clip;
        if (pick(6) == 0) {
          const auto mask = s.group(g);
          s.pkg->composition->nodes[mask]->part = S::Part::Mask, s.pkg->composition->nodes[g]->mask_kind = pick(2) ? S::MaskKind::Alpha : S::MaskKind::Luminance;
          sheet(s, mask), sheet(s, mask, 0, .5);
          if (pick(3) == 0) s.base(mask, P::Visible, expr({select(lt(s.b.time(), s.b.constant(real(0, .8))), s.b.constant(1), s.b.constant(0)).id}));
          if (pick(3) == 0) s.tween(mask, P::Opacity, any(), constant({1}), constant({0.5}));
        }
        if (pick(4) == 0) {
          const auto shape = sheet(s, g, 0, .4);
          s.pkg->composition->nodes[shape]->part = S::Part::Source;
          if (pick(3) == 0) s.tween(shape, P::FillOpacity, any(), constant({1}), constant({0.3}));
          s.whole_picture(g, s.soft_picture(shape, {0.1, 0.2}));
        }
        continue;
      }
      const auto d = sheet(s, parent, pick(3) ? 0 : 0.05);
      if (pick(10) == 0) s.tween(d, P::Translation, any(), constant({0, 0, 0}), constant({1, 0, 0}));
      if (pick(14) == 0) s.tween(d, P::FillOpacity, any(), constant({1}), constant({0}));
      if (pick(14) == 0) s.tween(d, P::ZIndex, any(), constant({0}), constant({3}));
      if (pick(14) == 0) s.tween(d, P::StrokeWidth, any(), constant({0.05}), constant({0.1}));
      if (pick(20) == 0) s.pkg->composition->nodes[d]->blend = S::BlendMode::Multiply;
    }
    const auto got = frames_of(told(s, span, length), "seed " + std::to_string(seed), seed % 4 == 3 ? 2 : 1);
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_EQ(got.size(), std::size_t(length)) << seed;
    for (const Sizes& f : got) some += !f.empty(), ++frames;
  }
  EXPECT_GT(some, frames / 3) << "of " << frames;
}

// Trees whose nodes stand beside one another for a while: a frame where one does is drawn as it is, and the rest keep
// their layers.
TEST(SceneLayers, WhatStandsBesideAnotherIsDrawnAsWithoutThem) {
  std::size_t some = 0, beside = 0;
  for (std::uint32_t seed = 0; seed < (kSanitized ? 6u : 40u); ++seed) {
    OrderScene o = order_scene(5000 + seed, 10 + seed % 20, 50, false, false, seed % 2 == 0);
    Package& s = *o.package;  // it slides as a whole, and covers the frame
    const auto all = s.frames(o.frames);
    s.t().intervals[s.t().root]->children.push_back(all);
    s.tween(0, P::Translation, all, constant({0, 0, 0}), constant({1, 0.5, 0}));
    s.base(0, P::Scale, constant({9, 5, 1}));
    Told t;
    t.built = build(s);
    ASSERT_TRUE(t.built) << seed;
    ir::Diagnostics d;
    t.scene = OpenedScene::open(t.built->file, d);
    ASSERT_TRUE(t.scene) << messages(d);
    const auto got = frames_of(t, "seed " + std::to_string(seed), seed % 4 == 3 ? 2 : 1);
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_EQ(got.size(), std::size_t(o.frames)) << seed;
    for (std::size_t f = 0; f < got.size(); ++f) {
      bool any = false;
      for (std::uint32_t i = 0; i < o.nodes.size(); ++i) any = any || (o.beside(i, f) && o.shown(i, f));
      if (any) EXPECT_TRUE(got[f].empty()) << "seed " << seed << " frame " << f;
      some += !got[f].empty(), beside += any;
    }
  }
  EXPECT_GT(some, 50u);
  EXPECT_GT(beside, 200u / (kSanitized ? 4 : 1));  // fewer scenes in the reduced corpus
}

}  // namespace
}  // namespace palladion::scene::test
