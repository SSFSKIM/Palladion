// Gradients and blend modes (C2; package.fbs LinearGradient, PaintUse, Node.blend) from a package to a frame's
// snapshot: what a use resolves to at an instant, SVG 2's degenerate gradients, what an animation of a definition
// changes, what a definition is invisible to, and what is refused by name.
#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

#include "../src/scene_impl.h"
#include "palladion/ir/snapshot.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using C = S::ReadChannel;
using V = S::PathVerb;
using Three = std::array<double, 3>;
using Six = std::array<double, 6>;
using Linear = S::LinearGradientT;
using Radial = S::RadialGradientT;

constexpr Three kRed{1, 0, 0}, kBlue{0, 0, 1};

std::vector<Package::Stop> red_to_blue() { return {{0, kRed}, {1, kBlue}}; }

/// A path showing a fill of this opacity, and a stroke where `width` is not 0.
void shown(Package& s, std::uint32_t n, double fill = 1, double width = 0) {
  s.base(n, P::FillColor, constant({0.2, 0.4, 0.8}));
  s.base(n, P::FillOpacity, constant({fill}));
  s.base(n, P::StrokeColor, constant({0.9, 0.8, 0.7}));
  s.base(n, P::StrokeOpacity, constant({width > 0 ? 1.0 : 0.0}));
  s.base(n, P::StrokeWidth, constant({width}));
}

std::uint32_t square(Package& s, std::uint32_t parent = 0, double fill = 1, double width = 0) {
  const std::uint32_t n = s.path(parent, unit_square());
  shown(s, n, fill, width);
  return n;
}

void with_mesh(Package& s) {
  s.mesh(0);
  s.base(s.camera(), P::Translation, constant({0, -5, 0}));
}

using Bytes = std::vector<std::uint8_t>;

/// The snapshots of frames [0, frames) of a package of that many.
std::vector<Bytes> snapshots(Package& s, std::int64_t frames = 1) {
  if (s.t().intervals.empty()) s.t().root = s.frames(frames);
  std::vector<Bytes> out;
  const auto b = build(s);
  if (!b) return std::vector<Bytes>(std::size_t(frames));
  const auto e = evaluator(*b);
  for (std::int64_t f = 0; e && f < frames; ++f) {
    out.push_back(snapshot_of(*e, f));
    EXPECT_EQ(messages(ir::validate_snapshot(out.back(), 1)), "") << "frame " << f;
  }
  out.resize(std::size_t(frames));
  return out;
}

std::vector<const S::Draw2D*> draws(const Bytes& snapshot) {
  std::vector<const S::Draw2D*> out;
  const auto* steps = snapshot.empty() || !root(snapshot).overlay() ? nullptr : root(snapshot).overlay()->steps();
  if (steps && steps->size() && steps->Get(0)->draws())
    for (const S::Draw2D* d : *steps->Get(0)->draws()) out.push_back(d);
  return out;
}
const S::GradientPaint* gradient_in(const S::Draw2D* d) {
  if (const auto* l = d->paint_as_LinearPaint()) return l->gradient();
  if (const auto* r = d->paint_as_RadialPaint()) return r->gradient();
  ADD_FAILURE() << "the draw is painted by no gradient";
  return nullptr;
}
Six place_of(const S::GradientPaint& g) {
  Six m;
  std::copy_n(g.place()->m()->data(), 6, m.begin());
  return m;
}
std::array<double, 2> at(const Six& m, double x, double y) {
  return {m[0] * x + m[2] * y + m[4], m[1] * x + m[3] * y + m[5]};
}
std::vector<float> places(const S::GradientPaint& g) {
  return {g.stops()->places()->begin(), g.stops()->places()->end()};
}

TEST(Paints, AGradientPaintsItsUserAndItsDefinitionDrawsNothing) {
  Package s;
  const auto n = square(s, 0, 0.5, 0.25);
  const auto stops = s.stop_list({{0.25, kRed}, {0.75, kBlue, 0.5}});
  const auto axis = s.gradient<Linear>(stops, {-1, 0, 9}, {1, 0.5, 9}, S::Spread::Reflect);
  const auto rings = s.gradient<Radial>(stops, {0, 0, 0.125}, {0.5, 0, 2}, S::Spread::Repeat);
  auto& g = *s.pkg->composition->nodes[rings]->kind.AsRadialGradient();
  g.interpolation = S::Interpolation::OkLab;
  g.premultiplied = true;
  s.paint_with(n, true, axis, S::PaintUnit::User, Six{2, 0, 0, 3, 0.5, -0.5});
  s.paint_with(n, false, rings);
  const auto f = snapshots(s);
  const auto d = draws(f[0]);
  ASSERT_EQ(d.size(), 2u);
  ASSERT_EQ(d[0]->paint_type(), S::Paint2D::LinearPaint);
  const S::GradientPaint& fill = *gradient_in(d[0]);
  EXPECT_EQ(places(fill), (std::vector<float>{0.25f, 0.75f}));
  EXPECT_EQ(fill.stops()->colors()->Get(0)->x(), 1.0f);
  EXPECT_EQ(fill.stops()->colors()->Get(1)->w(), 0.5f);  // the stop's own, not the user's
  EXPECT_EQ(fill.stops()->interpolation(), S::Interpolation::Encoded);
  EXPECT_FALSE(fill.stops()->premultiplied());
  EXPECT_EQ(fill.spread(), S::Spread::Reflect);
  EXPECT_EQ(place_of(fill), (Six{2, 0, 0, 3, 0.5, -0.5}));
  EXPECT_EQ(fill.from()->x(), -1.0);
  EXPECT_EQ(fill.to()->y(), 0.5);
  EXPECT_EQ(fill.to_radius(), 0.0);  // a LinearGradient's third component is read by nothing
  EXPECT_EQ(fill.alpha(), 0.5f);     // fill_opacity
  ASSERT_EQ(d[1]->paint_type(), S::Paint2D::RadialPaint);
  const S::GradientPaint& stroke = *gradient_in(d[1]);
  EXPECT_EQ(stroke.from_radius(), 0.125);
  EXPECT_EQ(stroke.to_radius(), 2.0);
  EXPECT_EQ(stroke.stops()->interpolation(), S::Interpolation::OkLab);
  EXPECT_TRUE(stroke.stops()->premultiplied());
  EXPECT_EQ(stroke.alpha(), 1.0f);
}

/// What the build says of a package with one square that `with` paints; its group is node 0.
std::string said_of(const std::function<void(Package&, std::uint32_t)>& with) {
  Package s;
  const auto n = square(s);
  with(s, n);
  if (s.t().intervals.empty()) s.t().root = s.frames(1);
  ir::Diagnostics d;
  ir::build_package(s.wire(), d);
  return messages(d);
}

TEST(Pictures, WhatAPictureCannotBeOfIsRefusedByName) {
  const auto says = [](const std::string& what, const std::function<void(Package&, std::uint32_t)>& with) {
    const std::string said = said_of(with);
    if (what.empty())
      EXPECT_EQ(said, "");
    else
      EXPECT_NE(said.find(what), std::string::npos) << what << "\nsaid: " << said;
  };
  using Pkg = Package;
  const auto of = [](Pkg& s, std::uint32_t user, std::uint32_t source, bool tinted = false, bool inverse = false) {
    const auto p = s.soft_picture(source, {0.1, 0.1}, tinted, inverse);
    s.paint_with(user, true, p);
    return p;
  };
  says("", [&](Pkg& s, std::uint32_t n) { of(s, n, square(s)); });
  says("which holds a path painted with it", [&](Pkg& s, std::uint32_t n) { of(s, n, n); });
  says("which holds a path painted with it", [&](Pkg& s, std::uint32_t) {
    const auto g = s.group(), h = s.group();
    of(s, square(s, g), h), of(s, square(s, h), g);
  });
  says("", [&](Pkg& s, std::uint32_t n) { of(s, n, square(s, n)); });  // the user may hold its source
  says("draws nothing in 2D", [&](Pkg& s, std::uint32_t n) { of(s, n, 99); });
  says("a clip, which shows nowhere", [&](Pkg& s, std::uint32_t n) {
    const auto clip = square(s, s.group());
    s.pkg->composition->nodes[clip]->part = S::Part::Clip;
    of(s, n, clip);
  });
  says("holds 3D content", [&](Pkg& s, std::uint32_t n) {
    const auto g = s.group();
    s.mesh(g);
    s.base(s.camera(), P::Translation, constant({0, -5, 0}));
    of(s, n, g);
  });
  says("is drawn on the screen and not on its card", [&](Pkg& s, std::uint32_t n) {
    const auto g = s.group(0, S::Embedding::PlanarInWorld);
    square(s, g), square(s, s.group(g, S::Embedding::Screen));
    s.base(s.camera(), P::Translation, constant({0, -5, 0}));
    of(s, n, g);
  });
  says("an inverse that is not tinted", [&](Pkg& s, std::uint32_t n) { of(s, n, square(s), false, true); });
  says("is blurred in OkLab", [&](Pkg& s, std::uint32_t n) {
    s.pkg->composition->nodes[of(s, n, square(s))]->kind.AsSoftPicture()->interpolation = S::Interpolation::OkLab;
  });
  says("a blur_sigma below 0", [&](Pkg& s, std::uint32_t n) { s.paint_with(n, true, s.soft_picture(square(s), {-1, 0})); });
  says("its unit is User", [&](Pkg& s, std::uint32_t n) { s.paint_with(n, true, s.soft_picture(square(s), {1, 0}), S::PaintUnit::Box); });
  says("a Path2D with no source", [&](Pkg& s, std::uint32_t) { s.whole_picture(0, s.soft_picture(square(s), {1, 1}, true, true)); });
  says("", [&](Pkg& s, std::uint32_t) { s.whole_picture(0, s.soft_picture(square(s), {1, 1})); });
  says("has no path to paint", [&](Pkg& s, std::uint32_t) {
    const auto p = s.soft_picture(square(s), {1, 1});
    s.paint_with(s.whole_picture(0, p), false, p);
  });
  says("", [&](Pkg& s, std::uint32_t) {
    const auto card = s.path(0, unit_square(), S::FillRule::NonZero, S::Embedding::PlanarInWorld);
    s.base(s.camera(), P::Translation, constant({0, -5, 0}));
    s.paint_with(card, true, s.soft_picture(square(s), {1, 1}));
  });
  for (const bool moves : {false, true})
    for (const bool soft : {false, true})
      says("has a Skew other than a constant 0; of its own place it takes", [&](Pkg& s, std::uint32_t n) {
        const auto paint = soft ? of(s, n, square(s)) : s.image_paint(image_data(2, 1, std::vector<std::uint8_t>(8, 200)));
        s.paint_with(n, true, paint);
        if (moves)
          s.tween(paint, P::Skew, s.t().root, constant({0, 0, 0}), constant({0.5, 0, 0}));
        else
          s.base(paint, P::Skew, constant({0.5, 0, 0}));
      });
  says("", [&](Pkg& s, std::uint32_t n) {  // what it paints may be skewed
    const auto image = s.image_paint(image_data(2, 1, std::vector<std::uint8_t>(8, 200)));
    s.paint_with(n, true, image);
    s.base(image, P::Skew, constant({0, 0, 0})), s.base(n, P::Skew, constant({0.5, 0, 0}));
  });
  says("is 0 x 1 pixels of a file", [&](Pkg& s, std::uint32_t n) { s.blob("picture"), s.paint_with(n, true, s.image_paint(image_file(0, 1, 1, true))); });
  says("its picture's file is not in the package's blob table", [&](Pkg& s, std::uint32_t n) { s.blob("picture"), s.paint_with(n, true, s.image_paint(image_file(2, 1, 2, true))); });
  says("", [&](Pkg& s, std::uint32_t n) { s.blob("picture"), s.blob("sound"), s.blob("picture"), s.paint_with(n, true, s.image_paint(image_file(2, 1, 2, false))); });
  says("4 bytes for 2 x 1 pixels", [&](Pkg& s, std::uint32_t n) { s.paint_with(n, true, s.image_paint(image_data(2, 1, {1, 2, 3, 4}))); });
  says("draws nothing in 2D", [&](Pkg& s, std::uint32_t) {
    const auto stops = s.stop_list({{0, kRed}});
    s.pkg->composition->nodes[stops]->part = S::Part::Source;
  });
  says("a source for pictures, holds 3D content", [&](Pkg& s, std::uint32_t) {
    const auto g = s.group();
    s.pkg->composition->nodes[g]->part = S::Part::Source;
    s.mesh(g);
    s.base(s.camera(), P::Translation, constant({0, -5, 0}));
  });
  says("is no one path", [&](Pkg& s, std::uint32_t) {
    const auto g = s.group();
    s.pkg->composition->nodes[s.whole_picture(g, s.soft_picture(square(s), {1, 1}))]->part = S::Part::Clip;
  });
  says("it is a root, or a child of a Group", [&](Pkg& s, std::uint32_t n) {
    s.pkg->composition->nodes[square(s, n)]->part = S::Part::Source;
  });
}

TEST(Fields, WhatDoesNotFitTogetherIsRefusedByName) {
  const auto says = [](const std::string& what, const std::function<void(Package&, std::uint32_t, std::uint32_t)>& with) {
    const std::string said = said_of([&](Package& s, std::uint32_t n) {
      const auto f = s.field_paint(s.stop_list({{0, kRed}, {1, kBlue}}), {4, 4});
      s.paint_with(n, true, f);
      with(s, n, f);
    });
    if (what.empty()) EXPECT_EQ(said, "");
    else EXPECT_NE(said.find(what), std::string::npos) << what << "\nsaid: " << said;
  };
  using Pkg = Package;
  const auto field = [](Pkg& s, std::uint32_t f) -> S::FieldPaintT& { return *s.pkg->composition->nodes[f]->kind.AsFieldPaint(); };
  const auto set = [](Pkg& s, std::uint32_t i) -> S::FieldSetT& { return *s.pkg->composition->nodes[i]->kind.AsFieldSet(); };
  const auto grain = [&](Pkg& s, std::uint32_t f, std::uint32_t of, double strength) -> S::PaintUseT& {
    field(s, f).grain = std::make_unique<S::PaintUseT>();
    field(s, f).grain->node = of;
    field(s, f).grain_strength = strength;
    return *field(s, f).grain;
  };
  const std::array<double, 2> ends{-100, 100};
  const auto photo = [](Pkg& s) { return s.image_paint(image_data(1, 1, {1, 2, 3, 255})); };
  says("", [&](Pkg& s, std::uint32_t, std::uint32_t f) { s.field_set(f, line_data(8, 4, 2), ends), grain(s, f, photo(s), 1); });
  says("", [](Pkg&, std::uint32_t, std::uint32_t) {});
  says("lies under no FieldPaint", [&](Pkg& s, std::uint32_t n, std::uint32_t) { s.field_set(n, line_data(8, 4, 2), ends); });
  says("holds its FieldSets and a StopList alone", [&](Pkg& s, std::uint32_t, std::uint32_t f) { square(s, f); });
  says("which holds nothing", [&](Pkg& s, std::uint32_t, std::uint32_t f) { square(s, s.field_set(f, line_data(8, 4, 2), ends)); });
  says("a gradient's stops are a StopList", [&](Pkg& s, std::uint32_t n, std::uint32_t f) { field(s, f).stops = n; });
  says("`from` not below `to`", [&](Pkg& s, std::uint32_t, std::uint32_t f) { field(s, f).to = -1; });
  says("a space without an area", [&](Pkg& s, std::uint32_t, std::uint32_t f) { field(s, f).width = 0; });
  says("an end that is not finite", [&](Pkg& s, std::uint32_t, std::uint32_t f) { set(s, s.field_set(f, line_data(8, 4, 2), ends)).distance_high = NAN; });
  says("a strength without a grain", [&](Pkg& s, std::uint32_t, std::uint32_t f) { field(s, f).grain_strength = 1; });
  says("which is no ImagePaint", [&](Pkg& s, std::uint32_t n, std::uint32_t f) { grain(s, f, n, 1); });
  says("its unit is User", [&](Pkg& s, std::uint32_t, std::uint32_t f) { grain(s, f, photo(s), 1).unit = S::PaintUnit::Box; });
  says("its grain's image has alpha", [&](Pkg& s, std::uint32_t, std::uint32_t f) { grain(s, f, s.image_paint(image_data(1, 1, {1, 2, 3, 254})), 1); });
  says("its grain's image has alpha", [&](Pkg& s, std::uint32_t, std::uint32_t f) { s.blob("picture"), grain(s, f, s.image_paint(image_file(1, 1, 1, false)), 1); });
  says("holds colours, where numbers are read", [&](Pkg& s, std::uint32_t, std::uint32_t f) { s.field_set(f, image_data(1, 1, {1, 2, 3, 4}), ends); });
  says("holds numbers, which are no colours", [&](Pkg& s, std::uint32_t n, std::uint32_t) { s.paint_with(n, true, s.image_paint(line_data(8, 4, 2))); });
  says("8 numbers for 3 x 3 of 1", [&](Pkg& s, std::uint32_t, std::uint32_t f) { s.field_set(f, number_data(3, 3, 1, std::vector<std::uint16_t>(8)), ends); });
  says("not the one it names", [&](Pkg& s, std::uint32_t, std::uint32_t f) { set(s, s.field_set(f, line_data(8, 4, 2), ends)).softness = 1; });
  says("3 to 65535 a side", [&](Pkg& s, std::uint32_t, std::uint32_t f) { s.field_set(f, line_data(2, 4, 2), ends); });
  says("is a FieldSet's", [](Pkg& s, std::uint32_t, std::uint32_t f) { s.base(f, P::FieldWeight, constant({1})); });
  says("is a FieldPaint's", [](Pkg& s, std::uint32_t n, std::uint32_t) { s.base(n, P::FieldOffset, constant({1})); });
}

TEST(Edges, WhatDoesNotFitTogetherIsRefusedByName) {
  using Pkg = Package;
  const auto says = [](const std::string& what, const std::function<void(Pkg&, std::uint32_t, std::uint32_t, S::EdgeT&)>& with) {
    const std::string said = said_of([&](Pkg& s, std::uint32_t n) {
      const auto e = s.edge(0.2, {{0, 0, 1}, {1, 0, 0.5}}), stops = s.stop_list({{0, kRed}, {1, kBlue}}), photo = s.image_paint(image_data(1, 1, {1, 2, 3, 4}));
      S::EdgeT& edge = s.edge_with(n, e);
      edge.stops = stops;
      edge.grain = std::make_unique<S::PaintUseT>();
      edge.grain->node = photo;
      with(s, n, e, edge);
    });
    if (what.empty()) EXPECT_EQ(said, "");
    else EXPECT_NE(said.find(what), std::string::npos) << what << "\nsaid: " << said;
  };
  says("", [](Pkg&, std::uint32_t, std::uint32_t, S::EdgeT&) {});
  says("which is no Edge", [](Pkg& s, std::uint32_t n, std::uint32_t, S::EdgeT&) { s.pkg->composition->nodes[n]->kind.AsPath2D()->edge = n; });
  says("lies under no Edge", [](Pkg& s, std::uint32_t, std::uint32_t e, S::EdgeT&) { s.pkg->composition->nodes[e + 1]->parent = 0; });
  says("holds its EdgePlaces and a StopList alone", [](Pkg& s, std::uint32_t, std::uint32_t e, S::EdgeT&) { square(s, e); });
  says("lies under an EdgePlace, which holds nothing", [](Pkg& s, std::uint32_t, std::uint32_t e, S::EdgeT&) { square(s, e + 1); });
  says("a gradient's stops are a StopList", [](Pkg&, std::uint32_t n, std::uint32_t, S::EdgeT& edge) { edge.stops = n; });
  for (const bool image : {true, false})
    says(image ? "" : "'s grain", [&](Pkg& s, std::uint32_t n, std::uint32_t, S::EdgeT& edge) {
      const auto g = s.gradient<S::RadialGradientT>(edge.stops, {0, 0, 0}, {0, 0, 1});
      auto& grain = s.pkg->composition->nodes[g]->kind.AsRadialGradient()->grain;
      grain = std::make_unique<S::PaintUseT>(*edge.grain);
      if (!image) grain->node = n;
      s.base(g, P::Grain, constant({1})), s.paint_with(n, true, g);
    });
  says("`from` not below `to`", [](Pkg&, std::uint32_t, std::uint32_t, S::EdgeT& edge) { edge.to = -1; });
  says("which is no ImagePaint", [](Pkg&, std::uint32_t n, std::uint32_t, S::EdgeT& edge) { edge.grain->node = n; });
  says("its unit is User", [](Pkg&, std::uint32_t, std::uint32_t, S::EdgeT& edge) { edge.grain->unit = S::PaintUnit::Rest; });
  says("is an Edge's or an EdgePlace's", [](Pkg& s, std::uint32_t n, std::uint32_t, S::EdgeT&) { s.base(n, P::EdgeSoftness, constant({1})); });
  says("is an Edge's, a", [](Pkg& s, std::uint32_t, std::uint32_t e, S::EdgeT&) { s.base(e + 1, P::Grain, constant({1})); });
  says("has no outline to lie on", [](Pkg& s, std::uint32_t, std::uint32_t e, S::EdgeT&) { s.edge_with(s.whole_picture(0, s.soft_picture(square(s), {1, 1})), e); });
  says("a mask can be soft", [](Pkg& s, std::uint32_t, std::uint32_t e, S::EdgeT&) {
    const auto clip = square(s, s.group());
    s.pkg->composition->nodes[clip]->part = S::Part::Clip;
    s.edge_with(clip, e);
  });
}

// Facing the picture: where a form stands, or with the three rows that draw it and the edge of its shadow, a caster's sheet.
std::uint32_t plane(Package& s, bool sheet, std::uint32_t parent = 0) {
  const auto z = s.b.constant(0).id, one = s.b.constant(1).id;
  S::FormPieceT piece;
  piece.shape = S::FormShape::Plane, piece.to = 1;
  std::vector<std::uint32_t> marks{z, z, one, s.b.time().id};
  if (sheet) marks.insert(marks.end(), {one, z, z, z, z, one, z, z, z, z, z, one, one, z, z, z});
  else marks.insert(marks.end(), {z, z, s.b.constant(0.125).id, z});
  return s.form(std::move(marks), {piece}, parent);
}

TEST(WideLight, ADefinitionMayIncludeItsUserButMustNameRealSheetsAndValues) {
  const auto says = [](std::string what, auto change) {
    const std::string said = said_of([&](Package& s, std::uint32_t n) {
      const auto form = plane(s, false), paint = s.form_paint(form, kRed), sheet = plane(s, true);
      s.paint_with(n, true, paint);
      S::WideLightT w;
      w.values = std::make_unique<S::ExprRefT>();
      w.values->outputs = {s.b.constant(1).id, s.b.constant(4).id};
      S::WideSurfaceT floor;
      floor.nodes = {n}, floor.gives = {0};
      auto& giver = *w.gives.emplace_back(std::make_unique<S::WideGiverT>());
      giver.kind.Set(std::move(floor)), giver.stands = sheet;
      w.factor = 1;
      change(w, giver, form);
      S::NodeKindUnion k;
      k.Set(std::move(w));
      const auto room = s.add(std::move(k), 0, "WideLight");
      s.pkg->composition->nodes[paint]->kind.AsFormPaint()->wide = room;
    });
    if (what.empty()) EXPECT_EQ(said, "");
    else EXPECT_NE(said.find(what), std::string::npos) << said;
  };
  says("", [](auto&, auto&, auto) {});
  says("on_layer", [](auto&, auto& g, auto) { g.on_layer = 0; });
  says("WideSky.light", [](auto&, auto& g, auto) {
    S::WideSkyT sky;
    sky.light = 1;
    g.kind.Set(std::move(sky)), g.stands = 0xFFFFFFFFu;
  });
  says("four marks", [](auto&, auto& g, auto form) { g.stands = form; });
  says("factor", [](auto& w, auto&, auto) { w.factor = 2; });
  says("gives", [](auto&, auto& g, auto) { g.kind.AsWideSurface()->gives[0] = 2; });
  says("closed", [](auto& w, auto&, auto) { w.closed = 1.5; });
  says("nodes", [](auto&, auto& g, auto) { g.kind.AsWideSurface()->nodes.clear(); });
  says("way", [](auto&, auto& g, auto) {
    S::WideSkyT sky;
    sky.ways = {0};
    g.kind.Set(std::move(sky)), g.stands = 0xFFFFFFFFu;
  });
}

TEST(Forms, WhatDoesNotFitTogetherIsRefusedByName) {
  struct Made {
    std::uint32_t user, form, lamp, paint, light;
  };
  using Pkg = Package;
  const auto says = [](const std::string& what, const std::function<void(Pkg&, const Made&)>& with) {
    const std::string said = said_of([&](Pkg& s, std::uint32_t n) {
      const E v = s.b.constant(1);
      S::FormPieceT limb;
      limb.to = 1;
      const auto form = s.form(std::vector<std::uint32_t>(8, v.id), {limb}), lamp = s.form_lamp({1, 1, 1});
      const auto paint = s.form_paint(form, {1, 0, 0});
      const auto light = s.form_light(paint, lamp, s.stop_list({{0, kRed}, {1, kBlue}}));
      s.paint_with(n, true, paint);
      with(s, {n, form, lamp, paint, light});
    });
    if (what.empty()) EXPECT_EQ(said, "");
    else EXPECT_NE(said.find(what), std::string::npos) << what << "\nsaid: " << said;
  };
  const auto piece = [](Pkg& s, const Made& m) -> S::FormPieceT& { return *s.pkg->composition->nodes[m.form]->kind.AsForm()->pieces[0]; };
  const auto paint = [](Pkg& s, const Made& m) -> S::FormPaintT& { return *s.pkg->composition->nodes[m.paint]->kind.AsFormPaint(); };
  const auto light = [](Pkg& s, const Made& m) -> S::FormLightT& { return *s.pkg->composition->nodes[m.light]->kind.AsFormLight(); };
  const auto strokes = [&](Pkg& s, const Made& m, std::uint8_t alpha) -> S::PaintUseT& {
    paint(s, m).strokes = std::make_unique<S::PaintUseT>();
    paint(s, m).strokes->node = s.image_paint(image_data(1, 1, {1, 2, 3, alpha}));
    paint(s, m).stroke_reach = 1;
    return *paint(s, m).strokes;
  };
  const auto heights = [&](Pkg& s, const Made& m, std::vector<std::uint8_t> data) {
    piece(s, m).shape = S::FormShape::Picture, piece(s, m).picture = std::make_unique<S::ResourceRef>(s.ref(std::move(data)));
  };
  says("", [&](Pkg& s, const Made& m) { strokes(s, m, 255), heights(s, m, line_data(8, 4, 2)); });
  says("not four a mark", [&](Pkg& s, const Made& m) { s.pkg->composition->nodes[m.form]->kind.AsForm()->values->outputs.pop_back(); });
  says("has no pieces", [&](Pkg& s, const Made& m) { s.pkg->composition->nodes[m.form]->kind.AsForm()->pieces.clear(); });
  says("they give 2", [&](Pkg& s, const Made& m) { piece(s, m).to = 2; });
  says("`flat` is not above 0", [&](Pkg& s, const Made& m) { piece(s, m).flat = 0; });
  says("without the picture it is", [&](Pkg& s, const Made& m) { piece(s, m).shape = S::FormShape::Picture; });
  says("holds colours, where numbers are read", [&](Pkg& s, const Made& m) { heights(s, m, image_data(1, 1, {1, 2, 3, 4})); });
  says("not the one it names", [&](Pkg& s, const Made& m) { heights(s, m, line_data(8, 4, 2)), piece(s, m).channel = 1; });
  says("whose picture has no area", [&](Pkg& s, const Made& m) {
    heights(s, m, line_data(8, 4, 2));
    static constexpr std::array<double, 6> kFlat{1, 2, 2, 4, 0, 0};
    piece(s, m).place = std::make_unique<S::Affine2d>(flatbuffers::span<const double, 6>(kFlat));
  });
  says("has a grain, which is its FormPaint's strokes'", [&](Pkg& s, const Made& m) { light(s, m).grain = 0.5; });
  says("", [&](Pkg& s, const Made& m) { strokes(s, m, 255), light(s, m).grain = 0.5; });
  says("which is no Form", [&](Pkg& s, const Made& m) { paint(s, m).form = m.lamp; });
  says("which is no FormLamp", [&](Pkg& s, const Made& m) { light(s, m).lamp = m.form; });
  says("has no StopList", [&](Pkg& s, const Made& m) { light(s, m).stops = 0xFFFFFFFFu; });
  says("a gradient's stops are a StopList", [&](Pkg& s, const Made& m) { light(s, m).stops = m.user; });
  says("`from` not below `to`", [&](Pkg& s, const Made& m) { light(s, m).to = -1; });
  says("`rim_from` not below `rim_to`", [&](Pkg& s, const Made& m) { light(s, m).rim_from = 1; });
  says("strokes without a reach", [&](Pkg& s, const Made& m) { strokes(s, m, 255), paint(s, m).stroke_reach = 0; });
  says("", [&](Pkg& s, const Made& m) { strokes(s, m, 255), paint(s, m).torn = 1; });
  says("torn by a number outside 0 to 1", [&](Pkg& s, const Made& m) { strokes(s, m, 255), paint(s, m).torn = 1.5; });
  says("torn by a number outside 0 to 1, or without strokes", [&](Pkg& s, const Made& m) { paint(s, m).torn = 1; });
  says("has alpha", [&](Pkg& s, const Made& m) { strokes(s, m, 254); });
  says("its unit is User", [&](Pkg& s, const Made& m) { strokes(s, m, 255).unit = S::PaintUnit::Box; });
  says("in no box; its unit is User", [&](Pkg& s, const Made& m) { s.paint_with(m.user, true, m.paint, S::PaintUnit::Box); });
  says("lies under no FormPaint", [&](Pkg& s, const Made& m) { s.form_light(m.user, m.lamp, light(s, m).stops); });
  says("holds its FormLights and StopLists alone", [&](Pkg& s, const Made& m) { square(s, m.paint); });
  says("is a FormLamp's or a FormLight's", [&](Pkg& s, const Made& m) { s.base(m.user, P::LightGain, constant({1})); });
  says("is a Form's", [&](Pkg& s, const Made& m) { s.base(m.lamp, P::FormMelt, constant({1})); });
  const auto over = [&](Pkg& s, const Made& m, std::uint32_t node, S::PaintUnit unit = S::PaintUnit::User) {
    paint(s, m).base = std::make_unique<S::PaintUseT>();
    paint(s, m).base->node = node, paint(s, m).base->unit = unit;
  };
  const auto gradient = [](Pkg& s) { return s.gradient<Linear>(s.stop_list(red_to_blue()), {0, 0, 0}, {1, 0, 0}); };
  says("", [&](Pkg& s, const Made& m) { over(s, m, gradient(s), S::PaintUnit::Box), light(s, m).on_base = true; });
  says("", [&](Pkg& s, const Made& m) { over(s, m, s.image_paint(image_data(1, 1, {1, 2, 3, 4}))); });
  says("which is no gradient, ImagePaint, FieldPaint or Shader", [&](Pkg& s, const Made& m) { over(s, m, m.paint); });
  says("which is no gradient, ImagePaint, FieldPaint or Shader", [&](Pkg& s, const Made& m) { over(s, m, 9999); });
  says("is a shader that no stage of this build compiled", [&](Pkg& s, const Made& m) { over(s, m, s.shader(S::ShaderPoint::Paint, "Hatch")), light(s, m).on_base = true; });
  says("which is no IPaint but a FrameEffect", [&](Pkg& s, const Made& m) { over(s, m, s.shader(S::ShaderPoint::FrameEffect, "Look")); });
  says("in the shape and in its box; its unit is User", [&](Pkg& s, const Made& m) { over(s, m, s.shader(S::ShaderPoint::Paint, "Hatch"), S::PaintUnit::Box); });
  says("is painted by a shader, and", [&](Pkg& s, const Made& m) {
    over(s, m, s.shader(S::ShaderPoint::Paint, "Hatch")), s.paint_with(square(s), true, s.soft_picture(m.user, {0.1, 0.1}));
  });
  says("lights a blurred picture", [&](Pkg& s, const Made& m) { over(s, m, s.soft_picture(square(s, 0), {0.5, 0})); });
  says("its unit is Rest too", [&](Pkg& s, const Made& m) { over(s, m, gradient(s), S::PaintUnit::Rest); });
  says("below 0 or not finite", [&](Pkg& s, const Made& m) { light(s, m).power = -1; });
  says("a sheen that is below 0", [&](Pkg& s, const Made& m) { paint(s, m).shade_sheen = -1; });
  says("is a FormPaint's", [&](Pkg& s, const Made& m) { s.base(m.light, P::Shade, constant({1, 1, 1})); });
  const auto by = [&](Pkg& s, const Made& m, std::uint32_t node, std::uint32_t form = 0xFFFFFFFFu) -> S::FormCasterT& { return s.cast(m.paint, node, form); };
  says("", [&](Pkg& s, const Made& m) { by(s, m, square(s, s.group()), m.form), by(s, m, m.user), by(s, m, 0, m.form); });
  says("which draws nothing in 2D", [&](Pkg& s, const Made& m) { by(s, m, m.lamp, m.form); });
  says("which draws nothing in 2D", [&](Pkg& s, const Made& m) { by(s, m, 9999, m.form); });
  says("which is no Form", [&](Pkg& s, const Made& m) { by(s, m, m.user, m.paint); });
  says("which no form paints", [&](Pkg& s, const Made& m) { by(s, m, square(s, s.group())); });
  says("as far as its fill is there, and that is no path", [&](Pkg& s, const Made& m) { by(s, m, 0, m.form).filled = true; });
  says("raised by a number that is not finite", [&](Pkg& s, const Made& m) { by(s, m, m.user).raise = std::nan(""); });
  const auto flat = [&](Pkg& s, const Made& m, std::uint32_t node, bool tinted = true, bool inverse = false) -> S::FormCasterT& {
    auto& c = by(s, m, node);
    c.picture = s.soft_picture(m.user, {0.1, 0.1}, tinted, inverse), c.height = 0.5;
    return c;
  };
  says("", [&](Pkg& s, const Made& m) {
    const auto leaf = square(s, s.group());
    by(s, m, leaf).picture = s.soft_picture(leaf, {0.1, 0.1}, true);
  });
  says("", [&](Pkg& s, const Made& m) { flat(s, m, m.user); });  // itself, by what it covers
  says("", [&](Pkg& s, const Made& m) { flat(s, m, m.user).inverse = true; });
  says("", [&](Pkg& s, const Made& m) { flat(s, m, m.user).lamp = m.lamp; });
  says("which is no FormLamp", [&](Pkg& s, const Made& m) { flat(s, m, m.user).lamp = m.form; });
  says("whose picture holds a path painted with a picture that the shadow is in", [&](Pkg& s, const Made& m) {
    const auto all = s.group(), mirror = square(s, all);  // the leaf's picture has a mirror in it, that shows what the leaf shades
    s.paint_with(mirror, true, s.soft_picture(m.user, {0.1, 0.1}));
    by(s, m, all).picture = s.soft_picture(all, {0.1, 0.1}, true);
  });
  says("as an inverse or from one lamp, and with no picture", [&](Pkg& s, const Made& m) { by(s, m, m.user).inverse = true; });
  says("as an inverse or from one lamp, and with no picture", [&](Pkg& s, const Made& m) { by(s, m, m.user).lamp = m.lamp; });
  says("as an inverse or from one lamp, and with no picture", [&](Pkg& s, const Made& m) { by(s, m, m.user).height = 1; });
  says("as an inverse or from one lamp, and with no picture", [&](Pkg& s, const Made& m) { by(s, m, m.user).far = 1; });
  says("as far as its fill is there, and that is in the picture", [&](Pkg& s, const Made& m) { flat(s, m, m.user).filled = true; });
  says("which is no SoftPicture of it", [&](Pkg& s, const Made& m) { flat(s, m, square(s, s.group())); });
  says("whose colours are not tinted, and that no one lamp shines through", [&](Pkg& s, const Made& m) { flat(s, m, m.user, false); });
  says("whose colours are not tinted, and that no one lamp shines through", [&](Pkg& s, const Made& m) { flat(s, m, m.user, false).lamp = m.lamp; });
  says("whose colours are not tinted, and that no one lamp shines through", [&](Pkg& s, const Made& m) { flat(s, m, m.user, false).inverse = true; });
  says("", [&](Pkg& s, const Made& m) { auto& c = flat(s, m, m.user, false); c.inverse = true, c.lamp = m.lamp; });  // glass
  says("which is no SoftPicture of it", [&](Pkg& s, const Made& m) { flat(s, m, m.user, true, true); });
  says("which is no SoftPicture of it", [&](Pkg& s, const Made& m) { by(s, m, m.user).picture = m.form; });
  says("with a form and with a picture", [&](Pkg& s, const Made& m) { flat(s, m, m.user).form = m.form; });
  says("whose blur grows", [&](Pkg& s, const Made& m) { s.base(flat(s, m, m.user).picture, P::BlurGrowth, constant({0, 1, 0})); });
  says("whose blur grows", [&](Pkg& s, const Made& m) { s.tween(flat(s, m, m.user).picture, P::BlurHorizon, s.frames(1), constant({0, 0}), constant({0, 0.1})); });
  says("raised by a number that is not finite", [&](Pkg& s, const Made& m) { flat(s, m, m.user).height = std::nan(""); });
  says("no farther than a length below 0", [&](Pkg& s, const Made& m) { flat(s, m, m.user).far = -1; });
  says("for its ground, which is no Form", [&](Pkg& s, const Made& m) { paint(s, m).ground = m.lamp; });
  says("", [&](Pkg& s, const Made& m) { paint(s, m).form = plane(s, false); });
  says("they give 2", [&](Pkg& s, const Made& m) { piece(s, m).shape = S::FormShape::Plane, piece(s, m).to = 2; });
  says("Plane must be alone", [&](Pkg& s, const Made& m) {
    piece(s, m).shape = S::FormShape::Plane;
    s.pkg->composition->nodes[m.form]->kind.AsForm()->pieces.push_back(std::make_unique<S::FormPieceT>());
  });
  says("which is no Plane", [&](Pkg& s, const Made& m) { paint(s, m).stands = m.form; });
  for (bool own : {false, true})
    says("use a sheet", [&](Pkg& s, const Made& m) {
      (own ? paint(s, m).ground : paint(s, m).form) = plane(s, false);
      by(s, m, square(s), m.form).lies = true;
    });
  says("already a Plane", [&](Pkg& s, const Made& m) { paint(s, m).form = plane(s, false), paint(s, m).stands = plane(s, false); });
  says("which is no Plane", [&](Pkg& s, const Made& m) { flat(s, m, m.user).stands = 9999; });
  says("four marks", [&](Pkg& s, const Made& m) { by(s, m, square(s), m.form).stands = plane(s, false); });
  says("four marks", [&](Pkg& s, const Made& m) {
    const auto sheet = plane(s, true);
    s.pkg->composition->nodes[sheet]->kind.AsForm()->pieces[0]->to = 0xFFFFFFFFu;
    flat(s, m, m.user).stands = sheet;
  });
  const auto on_sheet = [&](Pkg& s, const Made& m, bool tinted = true) -> S::FormCasterT& {
    auto& c = flat(s, m, m.user, tinted);
    c.stands = plane(s, true), c.lamp = m.lamp;
    return c;
  };
  says("", [&](Pkg& s, const Made& m) { on_sheet(s, m, false).softer = {s.soft_picture(m.user, {0.2, 0.2})}; });  // coloured shadow
  says("as a shadow", [&](Pkg& s, const Made& m) { flat(s, m, m.user).shadow = true; });
  says("as a shadow", [&](Pkg& s, const Made& m) { on_sheet(s, m, false).shadow = true; });
  says("as a shadow", [&](Pkg& s, const Made& m) { auto& c = on_sheet(s, m); c.shadow = c.inverse = true; });
  says("as a shadow", [&](Pkg& s, const Made& m) { auto& c = on_sheet(s, m); c.shadow = true, c.lamp = 0xFFFFFFFFu; });
  says("softer", [&](Pkg& s, const Made& m) { flat(s, m, m.user).softer = {s.soft_picture(m.user, {0.2, 0.2}, true)}; });
  says("softer", [&](Pkg& s, const Made& m) { by(s, m, m.user).softer = {m.paint}; });
  says("softer", [&](Pkg& s, const Made& m) { on_sheet(s, m).softer = {s.soft_picture(m.user, {0.2, 0.2}, true), 9999}; });
  says("softer", [&](Pkg& s, const Made& m) { on_sheet(s, m).softer = {s.soft_picture(square(s), {0.2, 0.2}, true)}; });
  says("softer", [&](Pkg& s, const Made& m) { on_sheet(s, m).softer = {s.soft_picture(m.user, {0.2, 0.2}, true, true)}; });
  says("softer", [&](Pkg& s, const Made& m) { on_sheet(s, m).softer = {s.soft_picture(m.user, {0.2, 0.2})}; });
  says("a shadow whose reach, softness or spread is below 0", [&](Pkg& s, const Made& m) { paint(s, m).shadow_reach = -1; });
  says("is a FormLight's", [&](Pkg& s, const Made& m) { s.base(m.lamp, P::LightShadowed, constant({1})); });
}

// The light follows both planes and each blur, even where the picture showing what it covers is the user's own.
TEST(Forms, LightWaitsForWhereThingsStandAndForTheSoftestPicture) {
  Package s;
  const auto n = square(s), z = s.b.constant(0).id, one = s.b.constant(1).id;
  const auto paint = s.form_paint(s.form({z, z, z, one}, {S::FormPieceT{}}), kRed), lamp = s.form_lamp({0, 0, 2});
  s.paint_with(n, true, paint);
  s.base(s.form_light(paint, lamp, s.stop_list(red_to_blue())), P::LightShadowed, constant({1}));
  const auto held = s.group(), stood = plane(s, false), sheet = plane(s, true, held);
  s.base(held, P::Translation, expr({s.b.time().id, z, z}));
  s.pkg->composition->nodes[paint]->kind.AsFormPaint()->stands = stood;
  auto& c = s.cast(paint, n);
  c.stands = sheet, c.lamp = lamp, c.shadow = true;
  c.picture = s.soft_picture(n, {0.1, 0.1}, true);
  c.softer = {s.soft_picture(n, {0.2, 0.2}, true), s.soft_picture(n, {0.4, 0.4}, true)};
  s.t().root = s.frames(120);
  const auto b = build(s);
  ASSERT_TRUE(b);
  const auto& pkg = *b->container->package();
  ir::Diagnostics d;
  const auto graph = read_graph(pkg, from_schema(pkg.composition()->expr()), d);
  ASSERT_TRUE(graph) << messages(d);
  using K = EvalStep::Kind;
  const auto waits = graph->waits[graph->position.at(step_index(n, K::Gradient))];
  const auto takes = [&](std::uint32_t node, K kind, P p = P::Translation) {
    return std::ranges::find(waits, graph->position.at(step_index(node, kind, p))) != waits.end();
  };
  EXPECT_TRUE(takes(stood, K::Geometry));
  EXPECT_TRUE(takes(sheet, K::Geometry));
  EXPECT_TRUE(takes(held, K::Property));
  for (const auto soft : c.softer) {
    EXPECT_TRUE(takes(soft, K::Property, P::BlurSigma));
    EXPECT_TRUE(takes(soft, K::Content));
  }

  // A fixed lamp two units in front of the picture as the form goes a unit behind it: the form's unit grows to 9/8.
  const auto e = evaluator(*b);
  ASSERT_TRUE(e);
  for (const std::int64_t frame : {60, 0, 60}) {
    const auto sc = e->evaluate(frame * s.frame);
    const auto& lights = sc.nodes[n].paints->fill->form->lights;
    ASSERT_EQ(lights.size(), 1u);
    EXPECT_NEAR(lights[0].lamp[2], frame ? 3.0 / 1.125 : 2.0, 1e-12) << frame;
  }
}

// One sheet, upright two units behind the drawing. What is drawn at (2,1) stands on
// the ray from (0,0,8) through it, at (2.5,1.25,-2). The limbs and the picture of it
// must agree there after the drawing is moved, doubled and turned a right angle.
TEST(Forms, TheLimbsStandWhereTheSheetIsDrawn) {
  Package s;
  const auto z = s.b.constant(0).id, one = s.b.constant(1).id, two = s.b.constant(2).id;
  const auto room = s.group(), arm = square(s, room), wall = square(s);
  s.base(room, P::Translation, constant({3, 4, 0}));
  s.base(room, P::Scale, constant({2, 2, 1}));
  s.base(room, P::Angle, constant({1.5707963267948966}));
  S::FormPieceT piece;
  piece.shape = S::FormShape::Plane, piece.to = 1;
  const auto sheet = s.form({z, z, one, two,
                             one, z, z, z, z, one, z, z, z, z, s.b.constant(-.125).id, one,
                             s.b.constant(.75).id, one, z, z}, {piece}, room);
  const auto lamp = s.form_lamp({1, 1, 2}), paint = s.form_paint(plane(s, false), kRed);
  s.base(s.form_light(paint, lamp, s.stop_list(red_to_blue())), P::LightShadowed, constant({1}));
  s.paint_with(wall, true, paint);
  S::FormPieceT capsule;
  capsule.flat = .8;  // the height profile used on the drawing itself
  const auto limb = s.form({two, one, s.b.constant(.25).id, one}, {capsule}, room);
  const auto gone = s.form({z, z, one, two,
                            one, z, z, z, z, one, z, z, z, z, z, one,
                            z, one, z, z}, {piece}, room);
  s.cast(paint, arm, limb).stands = gone;
  s.cast(paint, arm, limb).stands = sheet;
  auto& c = s.cast(paint, arm);
  c.stands = sheet, c.picture = s.soft_picture(arm, {.1, .1}, true);
  auto& shut = s.cast(paint, arm);
  shut.stands = sheet, shut.picture = s.soft_picture(arm, {.1, .1}, true), shut.inverse = true;
  s.base(shut.picture, P::Scale, constant({0, 1, 1}));
  s.t().root = s.frames(1);
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const auto frame = e->evaluate(0);
  const auto& casts = frame.nodes[wall].paints->fill->form->casters;
  ASSERT_EQ(casts.size(), 3u);
  ASSERT_TRUE(casts.back().picture);
  EXPECT_EQ(casts.back().picture->source, EvaluatedPaint::kNone);
  const auto& mark = casts.front().marks->points;
  const std::array expected{.5, 9., -4. + .625, 2.5};
  for (std::size_t k = 0; k < 4; ++k) EXPECT_NEAR(mark[k], expected[k], 1e-10);
  EXPECT_EQ(casts[0].alpha, .75);
  EXPECT_EQ(casts[0].pieces->front().flat, 1.);  // when lifted into the room, round
  ASSERT_TRUE(casts[1].stands);
  const auto& m = *casts[1].stands;
  const auto row = [&](std::size_t k) { return m[k] * mark[0] + m[k + 1] * mark[1] - 4 * m[k + 2] + m[k + 3]; };
  EXPECT_NEAR(row(0), 0, 1e-10);
  EXPECT_NEAR(row(4) / row(12), 1, 1e-10);
  EXPECT_NEAR(row(8) / row(12), 8, 1e-10);
  EXPECT_NEAR(m[17], 2, 1e-10);
}

// What shades a form: where its form lies and stands there, and how much there is of it.
TEST(Forms, WhatShadesThemIsTakenAsItStands) {
  Package s;
  const E zero = s.b.constant(0), one = s.b.constant(1);
  const auto part = s.group(), body = s.group(), limb = s.group(body);
  s.base(part, P::Scale, constant({2, 2, 1})), s.base(part, P::Opacity, constant({0.25}));
  s.base(body, P::Translation, constant({3, 1, 0.5})), s.base(body, P::Opacity, constant({0.5}));
  s.base(limb, P::Opacity, constant({0.5})), s.base(limb, P::LayerOpacity, constant({0.75}));
  const auto n = square(s, part), arm = square(s, limb, 0.6), hidden = square(s, limb), late = square(s, limb), plain = square(s, limb, 0.6);
  s.base(hidden, P::Visible, constant({0}));
  const auto ball = [&](std::uint32_t r) { return s.form({zero.id, zero.id, zero.id, r}, {S::FormPieceT{}}); };
  const auto lamp = s.form_lamp({1, 1, 1}), lit = ball(one.id), casts = ball(one.id), gone = ball(s.b.constant(-1).id);
  const auto never = s.form({sqrt(s.b.time() - 9.0).id, zero.id, zero.id, one.id}, {S::FormPieceT{}});
  const auto lights = s.stop_list(red_to_blue());
  const auto paint = s.form_paint(lit, {1, 0, 0}), own = s.form_paint(casts, {0, 1, 0});
  s.base(s.form_light(paint, lamp, lights), P::LightShadowed, constant({0.6})), s.form_light(paint, lamp, lights), s.form_light(own, lamp, lights);
  auto& to = *s.pkg->composition->nodes[paint]->kind.AsFormPaint();
  to.shadow_reach = 2, to.shadow_softness = 0.5, to.shadow_lift = 0.125, to.shadow_spread = 0.25;
  s.paint_with(n, true, paint, S::PaintUnit::User, std::array<double, 6>{0.5, 0, 0, 0.5, 0.1, 0});
  for (const auto x : {arm, hidden, late, plain}) s.paint_with(x, true, x == plain ? s.gradient<Linear>(lights, {0, 0, 0}, {1, 0, 0}) : own);
  s.cast(paint, arm, 0xFFFFFFFFu, 0.25).filled = true, s.cast(paint, hidden), s.cast(paint, late, never), s.cast(paint, late, gone), s.cast(paint, n, casts), s.cast(paint, plain, lit), s.cast(paint, plain, casts);
  s.t().root = s.frames(1);
  const auto b = build(s);
  ASSERT_TRUE(b);
  const auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const auto sc = e->evaluate(0);
  const auto& f = *sc.nodes[n].paints->fill->form;
  ASSERT_EQ(f.casters.size(), 2u);  // not one that is hidden, not one with what is no number or is not there, not itself, and nothing with the form that it lights
  for (std::size_t k = 0; k < 6; ++k) EXPECT_NEAR(f.casters[0].place[k], (std::array<double, 6>{1, 0, 0, 1, 2.8, 1}[k]), 1e-12) << k;
  EXPECT_NEAR(f.casters[0].rise, 0.75, 1e-12);
  EXPECT_NEAR(f.casters[1].rise, 0.5, 1e-12);
  EXPECT_NEAR(f.casters[0].alpha, 0.5 * 0.5 * 0.75 * 0.6, 1e-12);
  EXPECT_EQ(f.casters[0].marks->points, (std::vector<double>{0, 0, 0, 1}));
  EXPECT_EQ(f.lights[0].shadowed, 0.6);
  EXPECT_EQ(f.lights[1].shadowed, 0);
  EXPECT_EQ((std::array{f.shadow_reach, f.shadow_softness, f.shadow_lift, f.shadow_spread}), (std::array{2., 0.5, 0.125, 0.25}));
  EXPECT_TRUE(sc.nodes[arm].paints->fill->form->casters.empty());
}

// What is flat lies at a height of its own, in its own units, as wide and as blurred as it is there, and swings with what holds it.
TEST(Forms, WhatIsFlatShadesThemByItsPicture) {
  Package s;
  const E zero = s.b.constant(0), one = s.b.constant(1);
  const auto part = s.group(), hair = s.group();
  s.base(part, P::Scale, constant({2, 2, 1})), s.base(hair, P::Translation, expr({(s.b.time() * 3.0).id, one.id, zero.id})), s.base(hair, P::Opacity, constant({0.5}));
  const auto n = square(s, part), lock = square(s, hair, 0.6);
  s.base(lock, P::Scale, constant({3, 3, 1}));
  const auto paint = s.form_paint(s.form({zero.id, zero.id, zero.id, one.id}, {S::FormPieceT{}}), {1, 0, 0}), soft = s.soft_picture(lock, {0.1, 0.2}, true);
  s.base(soft, P::Translation, constant({0.5, 0, 0}));
  s.base(s.form_light(paint, s.form_lamp({1, 1, 1}), s.stop_list(red_to_blue())), P::LightShadowed, constant({1}));
  for (const bool lies : {false, true}) {
    auto& c = s.cast(paint, lock, 0xFFFFFFFFu, 0.25);
    c.picture = soft, c.height = 0.5, c.lies = lies, c.far = lies ? 0.2 : 0;
  }
  s.paint_with(n, true, paint, S::PaintUnit::User, std::array<double, 6>{0.5, 0, 0, 0.5, 0.1, 0});
  s.t().root = s.frames(120);
  const auto b = build(s);
  ASSERT_TRUE(b);
  const auto e = evaluator(*b);
  ASSERT_TRUE(e);
  for (const std::int64_t frame : {0, 60}) {
    const auto sc = e->evaluate(frame * s.frame);
    const auto& f = *sc.nodes[n].paints->fill->form;
    ASSERT_EQ(f.casters.size(), 2u);
    for (std::size_t k = 0; k < 2; ++k) {
      const auto& c = f.casters[k];
      ASSERT_TRUE(c.picture);
      EXPECT_EQ(c.picture->sigma, (std::array<double, 2>{0.1, 0.2}));
      EXPECT_EQ(c.picture->source, lock);
      // 3 of the lock's to a unit of the scene, half of one of the part's and as much of the form's again
      const std::array<double, 6> want{3, 0, 0, 3, 1.5 + 3. * double(frame) / 60 - 0.2, 1};
      for (std::size_t i = 0; i < 6; ++i) EXPECT_NEAR(c.place[i], want[i], 1e-12) << frame << ' ' << i;
      EXPECT_NEAR(c.rise, 0.25 + 0.5, 1e-12);  // of the group's that the lock hangs in, whatever its own scale
      EXPECT_NEAR(c.alpha, 0.5, 1e-12);
      EXPECT_EQ(c.lies, k == 1);
      EXPECT_NEAR(c.far, k ? 0.2 : 0, 1e-12);
    }
  }
}

// What is painted, and what holds it, shade it by what they cover, wherever they stand and whatever fades both; one that takes a lamp
// alone does so without a shadow of the light's; and an opening that shuts stays as high as it was and then lets nothing by.
TEST(Forms, WhatIsPaintedMayStandInItsOwnLight) {
  Package s;
  const E zero = s.b.constant(0), one = s.b.constant(1);
  const auto face = s.group(), mouth = s.group(face), n = square(s, mouth), window = square(s, s.group());
  s.base(face, P::Translation, constant({3, 1, 0})), s.base(mouth, P::Scale, constant({2, 2, 1})), s.base(mouth, P::Opacity, constant({0.5}));
  s.base(n, P::Angle, constant({0.5})), s.base(n, P::Opacity, constant({0.25}));
  const auto shuts = s.frames(60);
  const auto room = s.group(), all = square(s, room), drawn = square(s, room);  // the one shuts as a whole; the other is drawn as large as it stands at half the time
  s.tween(window, P::Scale, shuts, constant({1, 1, 1}), constant({1, 0, 1}));
  s.tween(all, P::Scale, shuts, constant({1, 1, 1}), constant({0, 0, 1})), s.base(room, P::Scale, constant({3, 3, 1}));
  s.base(room, P::Translation, constant({0, 0, 0.25}));
  const auto paint = s.form_paint(s.form({zero.id, zero.id, zero.id, one.id}, {S::FormPieceT{}}), {1, 0, 0});
  const auto moon = s.form_lamp({1, 1, 1}), candle = s.form_lamp({-1, 1, 1}), other = s.form_lamp({0, 1, 1}), stops = s.stop_list(red_to_blue());
  s.form_light(paint, moon, stops), s.form_light(paint, candle, stops);
  for (const auto& [node, lamp] : {std::pair{n, moon}, std::pair{mouth, candle}, std::pair{window, moon}, std::pair{all, moon}, std::pair{drawn, moon}, std::pair{window, other}, std::pair{window, 0xFFFFFFFFu}}) {
    auto& c = s.cast(paint, node);
    c.picture = s.soft_picture(node, {0.1, 0.1}, true), c.height = 0.5, c.inverse = true, c.lamp = lamp;
  }
  s.paint_with(n, true, paint);
  s.t().root = s.seq({shuts, s.frames(60)});
  const auto b = build(s);
  ASSERT_TRUE(b);
  const auto e = evaluator(*b);
  ASSERT_TRUE(e);
  for (const std::int64_t frame : {30, 90}) {
    const auto sc = e->evaluate(frame * s.frame);
    const auto& f = *sc.nodes[n].paints->fill->form;
    ASSERT_EQ(f.casters.size(), 5u);  // no light is of the other lamp, and none has a shadow
    const auto &own = f.casters[0], &holder = f.casters[1], &shut = f.casters[2];
    EXPECT_EQ(own.lamp, moon);
    for (const auto& c : f.casters) EXPECT_TRUE(c.over_all);
    EXPECT_EQ(holder.lamp, candle);
    EXPECT_EQ(f.lights[0].node, moon);
    EXPECT_EQ(f.lights[1].node, candle);
    for (const auto* c : {&own, &holder}) EXPECT_TRUE(c->inverse && c->alpha == 1);  // what fades it fades its light too
    EXPECT_EQ(own.picture->source, n);
    EXPECT_NE(own.picture->shades, EvaluatedPaint::kNone);
    const std::array<double, 6> back{std::cos(0.5), -std::sin(0.5), std::sin(0.5), std::cos(0.5), 0, 0};
    for (std::size_t i = 0; i < 6; ++i) {
      EXPECT_NEAR(own.place[i], i % 3 ? 0. : 1., 1e-12);
      EXPECT_NEAR(holder.place[i], back[i], 1e-12);
    }
    EXPECT_NEAR(own.rise, 0.5, 1e-12);
    EXPECT_NEAR(holder.rise, 0.25, 1e-12);  // in the face's units, of which the painted has two
    EXPECT_NEAR(shut.rise, 0.25, 1e-12);
    for (const std::size_t k : {3u, 4u}) EXPECT_NEAR(f.casters[k].rise, (0.25 + 0.5 * 3) / 2, 1e-12) << k;
    EXPECT_EQ(shut.picture->source, frame == 90 ? EvaluatedPaint::kNone : window);
    EXPECT_EQ(f.casters[3].picture->source, frame == 90 ? EvaluatedPaint::kNone : all);
  }
}

// A limb whose shadow ends before what is painted counts as far as a stroke looks for it, the whole way to its middle where it is torn.
TEST(Forms, TornStrokesLookFartherForShadows) {
  for (const double torn : {0., 1.}) {
    Package s;
    const E zero = s.b.constant(0), small = s.b.constant(0.1);
    const auto n = square(s), arm = s.group();  // from 0 to 1
    s.base(arm, P::Translation, constant({2, 0, 0}));
    S::FormPieceT bone;
    const auto body = s.form({zero.id, zero.id, zero.id, s.b.constant(1).id}, {bone}), bones = s.form({zero.id, zero.id, zero.id, small.id}, {bone});
    const auto paint = s.form_paint(body, {1, 0, 0});
    s.base(s.form_light(paint, s.form_lamp({1, 1, 1}), s.stop_list(red_to_blue())), P::LightShadowed, constant({1}));
    auto& to = *s.pkg->composition->nodes[paint]->kind.AsFormPaint();
    to.strokes = std::make_unique<S::PaintUseT>();
    to.strokes->node = s.image_paint(image_data(1, 1, {1, 2, 3, 255}));
    to.stroke_reach = 1, to.stroke_share = 0.25, to.torn = torn, to.shadow_reach = 0.25;  // it ends at 1.65: .25 is too short a way, 1 is enough
    s.cast(paint, arm, bones);
    s.paint_with(n, true, paint);
    s.t().root = s.frames(1);
    const auto b = build(s);
    ASSERT_TRUE(b);
    const auto e = evaluator(*b);
    ASSERT_TRUE(e);
    EXPECT_EQ(e->evaluate(0).nodes[n].paints->fill->form->casters.size(), torn > 0 ? 1u : 0u) << torn;
  }
}

// What lies on a form goes over it wherever it is moved, as stiff as a rod.
TEST(Forms, WhatShadesThemLiesOnThem) {
  Package s;
  const E zero = s.b.constant(0), one = s.b.constant(1), high = s.b.constant(0.1), thin = s.b.constant(0.2);
  const auto n = square(s), arm = s.group(), big = s.group();
  s.base(arm, P::Translation, expr({zero.id, (s.b.time() * 10.0).id, zero.id})), s.base(big, P::Scale, constant({2, 2, 1}));
  S::FormPieceT dome, limb, tip;
  dome.flat = 0.5, limb.to = 1, tip.from = tip.to = 2;
  const auto body = s.form({zero.id, zero.id, zero.id, one.id}, {dome}), flat = s.form({zero.id, zero.id, s.b.constant(-9).id, one.id}, {dome});
  const auto bones = s.form({s.b.constant(-2).id, zero.id, high.id, thin.id, s.b.constant(2).id, zero.id, high.id, thin.id, s.b.constant(0.6).id, zero.id, high.id, thin.id}, {limb, tip});
  const auto paint = s.form_paint(body, {1, 0, 0}), low = s.form_paint(body, {1, 0, 0});
  for (const auto p : {paint, low}) {
    s.base(s.form_light(p, s.form_lamp({1, 1, 1}), s.stop_list(red_to_blue())), P::LightShadowed, constant({1}));
    s.cast(p, arm, bones).lies = true, s.cast(p, big, bones).lies = true, s.cast(p, arm, bones);
  }
  s.pkg->composition->nodes[low]->kind.AsFormPaint()->ground = flat;
  const auto other = square(s);
  s.paint_with(n, true, paint), s.paint_with(other, true, low);
  s.t().root = s.frames(60);
  const auto b = build(s);
  ASSERT_TRUE(b);
  const auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const auto heights = [&](double t, std::uint32_t node, std::size_t caster) {
    const auto& m = e->evaluate(std::int64_t(t * 60) * s.frame).nodes[node].paints->fill->form->casters.at(caster).marks->points;
    return std::array{m[2], m[6], m[10]};
  };
  const auto near = [](const std::array<double, 3>& a, const std::array<double, 3>& b) { for (std::size_t k = 0; k < 3; ++k) EXPECT_NEAR(a[k], b[k], 1e-12) << k; };
  near(heights(0, n, 0), {0.6, 0.6, 0.1 + 0.5 * std::sqrt(1 - 0.16)});  // the rod lies over the middle, .5 high, and the ball .2 from its own
  near(heights(0, n, 1), {0.35, 0.35, 0.1 + 0.25 * 0.6});              // twice as large, at 1.2 past the rim: a height of its own counts twice
  near(heights(0, n, 2), {0.1, 0.1, 0.1});
  near(heights(0.5, n, 0), {0.1, 0.1, 0.1});  // it has gone
  near(heights(0, other, 0), {0.1, 0.1, 0.1});
}

// The colours of lights `on_base`: worked out here where the surface is one colour, and left to each place where it isn't.
TEST(Forms, LightsTakeTheSurfacesColour) {
  const auto light_of = [](double c) { return c <= .04045 ? c / 12.92 : std::pow((c + .055) / 1.055, 2.4); };
  const auto code_of = [](double v) { return v <= .0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - .055; };
  const std::array<double, 3> own{0.1, 0.3, 0.05}, lamp_colour{1, 0.8, 0.6}, shade{0.3, 0.25, 0.45};
  for (const int kind : {0, 1, 2, 3}) {  // one colour, one that lets through, a gradient, the same with a mark that is no number
    Package s;
    const auto n = square(s, 0);
    const E zero = s.b.constant(0), one = s.b.constant(1);
    const auto lamp = s.form_lamp({1, 1, 1});
    s.base(lamp, P::FillColor, constant({lamp_colour[0], lamp_colour[1], lamp_colour[2]}));
    const auto paint = s.form_paint(s.form({(kind == 3 ? sqrt(s.b.time() - 1.0) : zero).id, zero.id, zero.id, one.id}, {S::FormPieceT{}}), own);
    s.base(paint, P::Shade, constant({shade[0], shade[1], shade[2]}));
    if (kind == 1) s.base(paint, P::Opacity, constant({0.5}));
    const auto light = s.form_light(paint, lamp, s.stop_list({{0, {1, 1, 1}, 0.75}, {1, {1, 1, 1}, 0}}));
    auto& l = *s.pkg->composition->nodes[light]->kind.AsFormLight();
    l.on_base = true, l.strength = 2, l.power = 1.5, l.sheen = 0.1;
    auto& p = *s.pkg->composition->nodes[paint]->kind.AsFormPaint();
    p.shade_sheen = 0.2;
    if (kind >= 2) {
      p.base = std::make_unique<S::PaintUseT>();
      p.base->node = s.gradient<Linear>(s.stop_list(red_to_blue()), {0, 0, 0}, {1, 0, 0});
      p.base->unit = S::PaintUnit::Box;
    }
    s.paint_with(n, true, paint);
    s.t().root = s.frames(1);
    const auto b = build(s);
    ASSERT_TRUE(b);
    const auto e = evaluator(*b);
    ASSERT_TRUE(e);
    const EvaluatedPaint g = *e->evaluate(0).nodes[n].paints->fill;
    ASSERT_EQ(g.kind, EvaluatedPaint::Kind::Form);
    if (kind == 3) {  // the surface as no light reaches it, and not FillColor
      EXPECT_TRUE(g.form->lights.empty() && g.form->pieces->empty() && g.form->marks);
      ASSERT_TRUE(g.form->base);
      EXPECT_EQ(g.form->base->kind, EvaluatedPaint::Kind::Linear);
      EXPECT_NEAR(g.form->shade[0], light_of(shade[0]), 1e-12);
      continue;
    }
    const EvaluatedPaint::FormLight& got = g.form->lights.at(0);
    std::array<double, 3> c, factor;
    for (std::size_t k = 0; k < 3; ++k) c[k] = light_of(own[k]), factor[k] = 2 * std::pow(light_of(lamp_colour[k]), 1.5);
    const double y = std::min(1.0, 20 * (.2126 * c[0] + .7152 * c[1] + .0722 * c[2]));
    if (kind == 0) {
      EXPECT_FALSE(g.form->base || got.on_base);
      for (std::size_t k = 0; k < 3; ++k) {
        EXPECT_NEAR(g.color[k], code_of(light_of(shade[k]) * (c[k] + 0.2 * y * y)), 1e-12);
        for (const auto& stop : got.stops) EXPECT_NEAR(stop.color[k], code_of(std::min(1.0, factor[k] * (c[k] + 0.1 * y * y))), 1e-12);
      }
      EXPECT_EQ(got.stops[0].color[3], 0.75);
      continue;
    }
    ASSERT_TRUE(g.form->base);
    EXPECT_EQ(g.form->base->kind, kind == 1 ? EvaluatedPaint::Kind::Solid : EvaluatedPaint::Kind::Linear);
    EXPECT_EQ(g.color[3], kind == 1 ? 0.5 : 1);
    EXPECT_TRUE(got.on_base);
    EXPECT_EQ(got.sheen, 0.1);
    EXPECT_EQ(g.form->shade_sheen, 0.2);
    for (std::size_t k = 0; k < 3; ++k) {
      EXPECT_NEAR(got.factor[k], factor[k], 1e-12);
      EXPECT_NEAR(g.form->shade[k], light_of(shade[k]), 1e-12);
    }
  }
}

// What the unit square's net has at rest, and its corners now: moved by `more` along x at the two upper ones.
std::uint32_t square_net(Package& s, const E& more) {
  const E zero = s.b.constant(0), one = s.b.constant(1);
  return s.rest_mesh({-1, -1, 1, -1, 1, 1, -1, 1}, {0, 1, 2, 0, 2, 3},
                     {{linear_data(4, {-1, 1, 1, -1, -1, -1, 1, 1}), {one, zero, zero, one}}, {linear_data(4, {0, 0, 1, 1}, true), {more, zero}}});
}

TEST(AtRest, WhatDoesNotFitTogetherIsRefusedByName) {
  using Pkg = Package;
  const auto says = [](const std::string& what, const std::function<void(Pkg&, std::uint32_t, std::uint32_t)>& with) {
    const std::string said = said_of([&](Pkg& s, std::uint32_t n) {
      const auto net = square_net(s, s.b.constant(1));
      s.lies_on(n, net);
      s.paint_with(n, true, s.gradient<Linear>(s.stop_list(red_to_blue()), {0, 0, 0}, {1, 0, 0}), S::PaintUnit::Rest);
      with(s, n, net);
    });
    if (what.empty()) EXPECT_EQ(said, "");
    else EXPECT_NE(said.find(what), std::string::npos) << what << "\nsaid: " << said;
  };
  const auto mesh = [](Pkg& s, std::uint32_t net) -> S::RestMeshT& { return *s.pkg->composition->nodes[net]->kind.AsRestMesh(); };
  const auto places = [&](std::vector<float> at, std::vector<std::uint32_t> triangles) {
    return [=](Pkg& s, std::uint32_t n, std::uint32_t) {
      const E one = s.b.constant(1);
      s.lies_on(n, s.rest_mesh(at, triangles, {{linear_data(std::uint32_t(at.size() / 2), std::vector<double>(at.size() / 2)), {one, one}}}));
    };
  };
  const std::vector<float> square{-1, -1, 1, -1, 1, 1, -1, 1};
  says("", [](Pkg&, std::uint32_t, std::uint32_t) {});
  says("names no RestMesh", [](Pkg& s, std::uint32_t n, std::uint32_t) { s.lies_on(n, 0xFFFFFFFFu); });
  says("which is no RestMesh", [](Pkg& s, std::uint32_t n, std::uint32_t) { s.lies_on(n, 0); });
  says("which the composition does not have", [](Pkg& s, std::uint32_t n, std::uint32_t) { s.lies_on(n, 99); });
  says("a WarpClip moves its points and not its net's", [](Pkg& s, std::uint32_t n, std::uint32_t) {
    const auto iv = s.frames(4);
    s.t().root = iv;
    S::WarpClipT w;
    w.map = std::make_unique<S::ExprRefT>();
    w.map->outputs = {s.b.param(1).id, s.b.param(2).id};
    S::ClipContentUnion u;
    u.Set(std::move(w));
    s.clip(n, P::Geometry, iv, std::move(u));
  });
  says("a change of shape moves its points and not its net's", [](Pkg& s, std::uint32_t n, std::uint32_t) {
    const auto during = s.frames(4);
    s.become(n, {s.path(0, unit_square())}, during);
    s.t().root = during;
  });
  says("lies under a RestMesh, which holds nothing", [](Pkg& s, std::uint32_t, std::uint32_t net) { s.path(net, unit_square()); });
  says("", [](Pkg& s, std::uint32_t n, std::uint32_t) { s.paint_with(n, true, s.soft_picture(s.path(0, unit_square()), {1, 1}), S::PaintUnit::Rest); });
  says("its mesh is missing", [&](Pkg& s, std::uint32_t, std::uint32_t net) { mesh(s, net).mesh = nullptr; });
  says("it has no term to give its corners", [&](Pkg& s, std::uint32_t, std::uint32_t net) { mesh(s, net).terms.clear(); });
  says("its term 1 has 3 rows, and its mesh has 4 corners", [&](Pkg& s, std::uint32_t, std::uint32_t net) {
    mesh(s, net).terms[1]->data = std::make_unique<S::ResourceRef>(s.ref(linear_data(3, {1, 2, 3})));
  });
  says("5 numbers of places, not two a corner", places({0, 0, 1, 0, 1}, {0, 1, 1}));
  says("names 4 corners of triangles; it is three each", places(square, {0, 1, 2, 3}));
  says("names 0 corners of triangles; it is three each", places(square, {}));
  says("its mesh's triangle 1 names corner 4; it has 4", places(square, {0, 1, 2, 1, 2, 4}));
  says("its mesh's corner 3 has a place that is not finite", places({-1, -1, 1, -1, 1, 1, NAN, 1}, {0, 1, 2}));
  says("is not a RestPlaces buffer", [&](Pkg& s, std::uint32_t, std::uint32_t net) { mesh(s, net).mesh = std::make_unique<S::ResourceRef>(s.ref({1, 2, 3, 4, 5, 6, 7, 8})); });
}

// The corners follow the time while the net at rest stands; a colour that is one everywhere lies on none.
TEST(AtRest, ThePaintHasTheNetAsItStandsNow) {
  Package s;
  const auto n = square(s), other = square(s);
  const auto net = square_net(s, s.b.time());
  const auto paint = s.gradient<Linear>(s.stop_list(red_to_blue()), {0, 0, 0}, {1, 0, 0}), plain = s.gradient<Linear>(s.stop_list({{0, kRed}}), {0, 0, 0}, {1, 0, 0});
  for (const auto i : {n, other}) s.lies_on(i, net), s.paint_with(i, true, paint, i == n ? S::PaintUnit::Rest : S::PaintUnit::User, Six{2, 0, 0, 2, 1, 0});
  s.paint_with(n, false, plain, S::PaintUnit::Rest);
  s.base(net, P::Translation, constant({7, 7, 7}));  // which counts nowhere
  const auto view = s.group();
  s.pkg->composition->nodes[view]->parent = -1;
  s.t().root = s.frames(60);
  const auto b = build(s);
  ASSERT_TRUE(b);
  const auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const EvaluatedScene late = e->evaluate(30 * s.frame);
  const EvaluatedPaint fill = *late.nodes[n].paints->fill, stroke = *late.nodes[n].paints->stroke, user = *late.nodes[other].paints->fill;
  ASSERT_TRUE(fill.net && fill.corners);
  EXPECT_EQ(fill.net->places()->size(), 8u);
  EXPECT_EQ(fill.corners->points, (std::vector<double>{-1, -1, 1, -1, 1.5, 1, -0.5, 1}));
  EXPECT_EQ(fill.place, (Six{2, 0, 0, 2, 1, 0}));
  EXPECT_EQ(stroke.kind, EvaluatedPaint::Kind::Solid);
  EXPECT_FALSE(stroke.net || user.net);
  EXPECT_EQ(late.nodes[net].bounds.empty(), true);
  ir::Diagnostics d;
  EXPECT_FALSE(e->snapshot(0, {1}, d));
  EXPECT_NE(messages(d).find("paint at rest"), std::string::npos) << messages(d);
}

// Of a form's paint at rest the strokes and the pictures of heights lie there, the pictures through the use's place too.
TEST(AtRest, AFormsHeightsLieThereAndItsMarksDoNot) {
  Package s;
  const auto n = square(s);
  S::FormPieceT ball, heights;
  heights.shape = S::FormShape::Picture, heights.picture = std::make_unique<S::ResourceRef>(s.ref(line_data(8, 2, 1)));
  heights.place = std::make_unique<S::Affine2d>(flatbuffers::span<const double, 6>(std::array<double, 6>{1, 0, 0, 1, 3, 4}));
  const auto paint = s.form_paint(s.form({s.b.constant(0).id, s.b.constant(0).id, s.b.constant(0).id, s.b.constant(1).id}, {ball, heights}), {1, 0, 0});
  s.lies_on(n, square_net(s, s.b.constant(1)));
  s.paint_with(n, true, paint, S::PaintUnit::Rest, Six{2, 0, 0, 2, 1, 0});
  s.t().root = s.frames(1);
  const auto b = build(s);
  ASSERT_TRUE(b);
  const auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const EvaluatedPaint g = *e->evaluate(0).nodes[n].paints->fill;
  ASSERT_EQ(g.kind, EvaluatedPaint::Kind::Form);
  ASSERT_TRUE(g.net);
  EXPECT_EQ(g.place, (Six{2, 0, 0, 2, 1, 0}));
  EXPECT_EQ((*g.form->pieces)[1].place, (Six{2, 0, 0, 2, 7, 8}));
}

// What lies on a drawing that is bent stands as high as that is, at rest, where it now is.
TEST(AtRest, WhatShadesAFormLiesOnItsHeightsWhereTheyHaveGone) {
  Package s;
  const auto n = square(s), arm = s.group();
  const E zero = s.b.constant(0), tenth = s.b.constant(0.1);
  S::FormPieceT ball, heights;
  heights.shape = S::FormShape::Picture, heights.low = 1, heights.high = 3, heights.width = heights.height = 2;
  heights.picture = std::make_unique<S::ResourceRef>(s.ref(number_data(3, 3, 1, {0, 32768, 65535, 0, 32768, 65535, 0, 32768, 65535})));
  heights.place = std::make_unique<S::Affine2d>(flatbuffers::span<const double, 6>(std::array<double, 6>{1, 0, 0, 1, -1, -1}));
  const auto paint = s.form_paint(s.form({zero.id, zero.id, zero.id, zero.id}, {heights}), {1, 0, 0});
  s.base(s.form_light(paint, s.form_lamp({1, 1, 1}), s.stop_list(red_to_blue())), P::LightShadowed, constant({1}));
  s.cast(paint, arm, s.form({s.b.constant(0.25).id, zero.id, zero.id, tenth.id}, {ball})).lies = true;
  s.cast(paint, arm, s.form({s.b.constant(5).id, zero.id, zero.id, tenth.id}, {ball})).lies = true;
  s.lies_on(n, square_net(s, s.b.time()));
  s.paint_with(n, true, paint, S::PaintUnit::Rest);
  s.t().root = s.frames(60);
  const auto b = build(s);
  ASSERT_TRUE(b);
  const auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const auto height = [&](std::int64_t frame, std::size_t caster) { return e->evaluate(frame * s.frame).nodes[n].paints->fill->form->casters.at(caster).marks->points[2]; };
  EXPECT_NEAR(height(0, 0), 2 + 0.35 * 1.5, 1e-4);  // a picture's cells are 2/3 apart, and it is a tenth wide
  EXPECT_NEAR(height(30, 0), 2 + 0.1 * 1.5, 1e-4);  // the drawing leans by then, its middle a quarter to the right
  EXPECT_EQ(height(0, 1), 0);
}

// A shader of the package is told its user's own coordinates, through the use's place, and the user's box as it is now.
TEST(Paints, AShaderIsGivenTheBoxOfWhatItPaints) {
  Package s;
  const auto n = square(s), line = s.path(0, path_data({V::MoveTo, V::LineTo}, {0, 1, 4, 1}));
  s.base(n, P::Scale, constant({3, 3, 3}));
  const auto hatch = s.shader(S::ShaderPoint::Paint, "Hatch");
  s.paint_with(n, true, hatch, S::PaintUnit::User, Six{2, 0, 0, 2, 1, 0});
  s.paint_with(line, false, hatch);
  s.base(line, P::StrokeWidth, constant({0.2}));
  s.t().root = s.frames(1);
  ir::Diagnostics d;
  const Bytes wire = s.wire();
  auto pb = ir::PackageBuild::from_wire(wire, d);
  ASSERT_TRUE(pb) << messages(d);
  ASSERT_TRUE(ir::validate_stage(*pb, d) && ir::solve_stage(*pb, d) && ir::resolve_stage(*pb, d) && ir::bake_stage(*pb, d) && ir::entity_stage(*pb, d)) << messages(d);
  add_shaders(*pb, {{"Hatch", {}}});
  const auto done = pb->finish(d);
  ASSERT_TRUE(done) << messages(d);
  const auto file = ir::parse_container(done->file, ir::Verify::Full, d);
  ASSERT_TRUE(file) << messages(d);
  const auto e = SceneEvaluator::create(*file, d);
  ASSERT_TRUE(e) << messages(d);
  const EvaluatedScene now = e->evaluate(0);
  const EvaluatedPaint fill = *now.nodes[n].paints->fill, stroke = *now.nodes[line].paints->stroke;
  EXPECT_EQ(fill.kind, EvaluatedPaint::Kind::Shader);
  EXPECT_EQ(fill.source, hatch);
  EXPECT_EQ(fill.place, (Six{2, 0, 0, 2, 1, 0}));
  EXPECT_EQ(fill.box, (std::array<double, 4>{-1, -1, 1, 1}));
  EXPECT_EQ(stroke.box, (std::array<double, 4>{0, -1, 4, 3}));  // a level line's is as high as it is long, about it
}

// The picture lies where its source lies, whatever turns and scales either of them, and a frame of it is no snapshot.
TEST(Pictures, APictureIsCarriedFromItsSourceToItsUser) {
  Package s;
  const auto stage = s.group(), left = s.group(stage), right = s.group(stage);
  s.base(stage, P::Scale, constant({7, 7, 1}));  // above both: no part of it
  const auto of = square(s, left), user = square(s, right);
  s.base(left, P::Translation, constant({3, 1, 0}));
  s.base(of, P::Scale, constant({2, 4, 1}));
  s.base(of, P::Opacity, constant({0.5}));
  s.base(left, P::LayerOpacity, constant({0.5}));
  s.base(stage, P::Opacity, constant({0.25}));
  s.base(right, P::Angle, constant({std::acos(-1.0) / 2}));
  const auto blur = s.soft_picture(of, {0.5, 0});
  s.base(blur, P::BlurGrowth, constant({0.5, 2, -1})), s.base(blur, P::BlurHorizon, constant({0, 0.25}));
  s.paint_with(user, true, blur, S::PaintUnit::User, Six{1, 0, 0, 1, 10, 0});
  s.t().root = s.frames(1);
  const auto b = build(s);
  ASSERT_TRUE(b);
  const auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const EvaluatedPaint p = *e->evaluate(0).nodes[user].paints->fill;
  EXPECT_EQ(p.kind, EvaluatedPaint::Kind::Soft);
  EXPECT_EQ(p.source, of);
  EXPECT_EQ(p.alpha, 0.25);
  EXPECT_EQ(p.sigma, (std::array<double, 2>{0.5, 0}));
  EXPECT_EQ(p.growth, (ir::Growth{{0.5, 2, -1}, {0, 0.25}}));
  // (1, 1) of the source is (5, 5) on the stage, which the user, turned a quarter, has at (5, -5); then ten to the right.
  const auto x = at(p.place, 1, 1);
  EXPECT_NEAR(x[0], 15, 1e-12);
  EXPECT_NEAR(x[1], -5, 1e-12);
  ir::Diagnostics d;
  EXPECT_FALSE(e->snapshot(0, {1}, d));
  EXPECT_NE(messages(d).find("holds no SoftPicture"), std::string::npos);
}

E read(Package& s, std::uint32_t node, C channel, std::uint32_t component) {
  auto r = std::make_unique<S::ReadT>();
  r->node = node;
  r->channel = channel;
  r->component = component;
  s.pkg->composition->reads.push_back(std::move(r));
  return s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1));
}

// A card is a sheet of its own: its content's place is that on the card, and what stands off it has its place in the scene,
// with all that is above both of them. That may be known last, as where it reads another node.
TEST(Pictures, OnACardAPictureOfWhatStandsOffItHasItsPlaceInTheScene) {
  Package s;
  const auto stage = s.group(), card = s.group(stage, S::Embedding::PlanarInWorld);
  const auto of = square(s, stage), user = square(s, card), late = square(s);
  s.base(s.camera(), P::Translation, constant({0, -5, 0}));
  s.base(card, P::Translation, constant({50, 60, 0}));  // no part of it
  s.base(of, P::Translation, constant({0, 2, 0}));
  s.base(user, P::Translation, constant({1, 0, 0}));
  s.pkg->composition->nodes[stage]->properties.clear();
  s.base(stage, P::Translation, expr({read(s, late, C::AnchorBox, 3).id, s.b.constant(0).id, s.b.constant(0).id}));
  s.paint_with(user, true, s.soft_picture(of, {0, 0}), S::PaintUnit::User);
  s.t().root = s.frames(2);
  s.tween(late, P::Translation, s.frames(1), constant({0, 0, 0}), constant({7, 0, 0}));
  const auto b = build(s);
  ASSERT_TRUE(b);
  const auto e = evaluator(*b);
  ASSERT_TRUE(e);
  for (const int frame : {0, 1}) {
    const auto x = at(e->evaluate(frame * s.frame).nodes[user].paints->fill->place, 0, 0);
    EXPECT_NEAR(x[0], (frame ? 8 : 1) - 1, 1e-12) << frame;
    EXPECT_NEAR(x[1], 2, 1e-12) << frame;
  }
}

// So with what lights a form there and what shades it, off the card or on another one, which has its place on that.
TEST(Forms, OnACardWhatStandsOffItHasItsPlaceInTheScene) {
  Package s;
  const auto stage = s.group(), card = s.group(stage, S::Embedding::PlanarInWorld), other = s.group(stage, S::Embedding::PlanarInWorld);
  const E zero = s.b.constant(0), one = s.b.constant(1);
  const auto user = square(s, card), off = s.group(stage), there = s.group(other), late = square(s);
  s.base(s.camera(), P::Translation, constant({0, -5, 0}));
  s.base(card, P::Translation, constant({50, 60, 7})), s.base(other, P::Translation, constant({-50, 60, 9}));  // no part of it
  s.base(user, P::Translation, constant({1, 0, 0})), s.base(user, P::Scale, constant({2, 2, 1}));
  s.base(off, P::Translation, constant({0, 2, 0.5})), s.base(there, P::Translation, constant({3, 1, 0.25}));
  s.pkg->composition->nodes[stage]->properties.clear();
  s.base(stage, P::Translation, expr({read(s, late, C::AnchorBox, 3).id, zero.id, zero.id}));
  const auto bones = s.form({zero.id, zero.id, zero.id, one.id}, {S::FormPieceT{}});
  const auto paint = s.form_paint(s.form({zero.id, zero.id, zero.id, one.id}, {S::FormPieceT{}}), {1, 0, 0});
  for (const auto by : {off, there}) {
    s.base(s.form_light(paint, s.form_lamp({0, 0, 2}, by), s.stop_list(red_to_blue())), P::LightShadowed, constant({1}));
    s.cast(paint, by, bones);
  }
  s.paint_with(user, true, paint);
  s.t().root = s.frames(2);
  s.tween(late, P::Translation, s.frames(1), constant({0, 0, 0}), constant({7, 0, 0}));
  const auto b = build(s);
  ASSERT_TRUE(b);
  const auto e = evaluator(*b);
  ASSERT_TRUE(e);
  for (const int frame : {0, 1}) {
    const auto scene = e->evaluate(frame * s.frame);
    const auto& f = *scene.nodes[user].paints->fill->form;
    ASSERT_TRUE(f.casters.size() == 2 && f.lights.size() == 2) << frame;
    const std::array<std::array<double, 3>, 2> want{{{((frame ? 8 : 1) - 1) / 2., 1, 0.25}, {1, 0.5, 0.125}}};
    for (std::size_t k = 0; k < 2; ++k) {
      EXPECT_NEAR(f.casters[k].place[4], want[k][0], 1e-12) << frame << ", " << k;
      EXPECT_NEAR(f.casters[k].place[5], want[k][1], 1e-12) << frame << ", " << k;
      EXPECT_NEAR(f.casters[k].rise, want[k][2], 1e-12) << frame << ", " << k;
      for (std::size_t c = 0; c < 3; ++c) EXPECT_NEAR(f.lights[k].lamp[c], want[k][c] + (c == 2 ? 1 : 0), 1e-12) << frame << ", " << k;
    }
  }
}

// A far lamp that is a card of its own has no place there, but a direction all the same, which may follow anything.
TEST(Forms, AFarLampThatIsACardGivesItsDirection) {
  Package s;
  const E zero = s.b.constant(0), one = s.b.constant(1);
  const auto card = s.group(0, S::Embedding::PlanarInWorld), user = square(s, card), lamp = s.form_lamp({0, 0, 2}, 0, S::FormLampKind::Far);
  s.base(s.camera(), P::Translation, constant({0, -5, 0}));
  s.pkg->composition->nodes[lamp]->embedding = S::Embedding::PlanarInWorld;
  s.pkg->composition->nodes[lamp]->properties.clear();
  const auto paint = s.form_paint(s.form({zero.id, zero.id, zero.id, one.id}, {S::FormPieceT{}}), {1, 0, 0});
  s.form_light(paint, lamp, s.stop_list(red_to_blue()));
  s.paint_with(user, true, paint);
  const auto late = square(s);  // after all that the paint waits for otherwise
  s.base(lamp, P::Translation, expr({read(s, late, C::AnchorBox, 3).id, zero.id, one.id}));
  s.t().root = s.frames(2);
  s.tween(late, P::Translation, s.frames(1), constant({0, 0, 0}), constant({7, 0, 0}));
  const auto b = build(s);
  ASSERT_TRUE(b);
  const auto e = evaluator(*b);
  ASSERT_TRUE(e);
  for (const int frame : {0, 1}) {
    const auto scene = e->evaluate(frame * s.frame);
    const auto& to = scene.nodes[user].paints->fill->form->lights.at(0).lamp;
    EXPECT_NEAR(to[0] / to[2], frame ? 8 : 1, 1e-12) << frame;
    EXPECT_NEAR(to[1] / to[2], 0, 1e-12) << frame;
  }
}

// Its own transform moves it from there in the user's coordinates, and may change while neither of them does: a shadow
// that grows as the lamp comes nearer.
TEST(Pictures, APictureMovesByItself) {
  Package s;
  const auto of = square(s, 0), user = square(s, 0);
  s.base(user, P::Translation, constant({2, 0, 0}));
  const auto paint = s.soft_picture(of, {0, 0});
  s.paint_with(user, true, paint, S::PaintUnit::User, Six{1, 0, 0, 1, 10, 0});
  s.base(paint, P::Angle, constant({std::acos(-1.0) / 2}));
  s.base(paint, P::Translation, constant({0, 1, 0}));
  s.t().root = s.frames(2);
  s.tween(paint, P::Scale, s.frames(1), constant({1, 1, 1}), constant({3, 2, 1}));
  const auto b = build(s);
  ASSERT_TRUE(b);
  const auto e = evaluator(*b);
  ASSERT_TRUE(e);
  for (const int frame : {0, 1}) {
    const EvaluatedPaint p = *e->evaluate(frame * s.frame).nodes[user].paints->fill;
    // (1, 1) of the source is (-1, 1) to the user; scaled, turned a quarter, one up, then ten to the right.
    const auto x = at(p.place, 1, 1);
    EXPECT_NEAR(x[0], 10 - (frame ? 2 : 1), 1e-12) << frame;
    EXPECT_NEAR(x[1], 1 - (frame ? 3 : 1), 1e-12) << frame;
  }
}

TEST(Paints, StopsOutOfOrderOrOutsideAreClamped) {
  Package s;
  const auto n = square(s);
  s.paint_with(n, true, s.gradient<Linear>(s.stop_list({{-1, kRed}, {0.6, kBlue}, {0.2, kRed}, {7, kBlue, 3}}),
                                           {0, 0, 0}, {1, 0, 0}));
  const auto f = snapshots(s);
  ASSERT_EQ(draws(f[0]).size(), 1u);
  const S::GradientPaint* g = gradient_in(draws(f[0])[0]);
  ASSERT_TRUE(g);
  EXPECT_EQ(places(*g), (std::vector<float>{0, 0.6f, 0.6f, 1}));
  EXPECT_EQ(g->stops()->colors()->Get(3)->w(), 1.0f);
}

// A rate that overshoots takes a colour past its range: it is painted as far as the range goes.
TEST(Paints, AColourPastItsRangeIsHeld) {
  Package s;
  const auto a = square(s, 0, 1, 0.1);
  const auto in = s.frames(4);
  s.t().root = in;
  s.tween(a, P::FillColor, in, constant({0.5, 0.5, 0.5}), constant({3, -2, 0.5}));
  s.tween(a, P::StrokeColor, in, constant({0.5, 0.5, 0.5}), constant({-2, 0.5, 3}));
  const auto f = snapshots(s, 4);
  const auto d = draws(f[3]);
  ASSERT_EQ(d.size(), 2u);
  const auto& fill = *d[0]->paint_as_SolidPaint()->color();
  const auto& stroke = *d[1]->paint_as_SolidPaint()->color();
  EXPECT_EQ((Three{fill.x(), fill.y(), fill.z()}), (Three{1, 0, 0.5}));
  EXPECT_EQ((Three{stroke.x(), stroke.y(), stroke.z()}), (Three{0, 0.5, 1}));
}

// SVG 2, 14.2: one stop, a vector of no length or a circle of no radius paints the last stop's colour; no stop, or
// two circles that are one, paints nothing. One colour at every point is written as the plain colour is, byte for byte.
TEST(Paints, ADegenerateGradientIsAPlainColourOrNothing) {
  using Make = std::function<std::uint32_t(Package&)>;
  const auto frame = [](const Make& gradient, S::PaintUnit unit, bool flat, std::optional<Six> place = std::nullopt) {
    Package s;
    const auto n = flat ? s.path(0, path_data({V::MoveTo, V::LineTo}, {-1, 0, 1, 0})) : s.path(0, unit_square());
    s.base(n, P::FillOpacity, constant({flat ? 0.0 : 0.5}));
    s.base(n, P::StrokeOpacity, constant({flat ? 1.0 : 0.0}));
    s.base(n, P::StrokeWidth, constant({flat ? 0.25 : 0.0}));
    s.base(n, P::FillColor, constant({0, 0, 1}));
    s.base(n, P::StrokeColor, constant({0, 0, 1}));
    if (gradient) s.paint_with(n, !flat, gradient(s), unit, place);
    return snapshots(s)[0];
  };
  const auto user = S::PaintUnit::User, box = S::PaintUnit::Box;
  const Bytes blue = frame(nullptr, user, false), blue_line = frame(nullptr, user, true);
  ASSERT_EQ(draws(blue).size(), 1u);
  ASSERT_EQ(draws(blue_line).size(), 1u);
  const auto linear = [](std::vector<Package::Stop> stops, Three to) -> Make {
    return [=](Package& s) { return s.gradient<Linear>(s.stop_list(stops), {0, 0, 0}, to); };
  };
  const auto radial = [](std::vector<Package::Stop> stops, Three from, Three to) -> Make {
    return [=](Package& s) { return s.gradient<Radial>(s.stop_list(stops), from, to); };
  };
  EXPECT_EQ(frame(linear({{0.5, kBlue}}, {1, 0, 0}), user, false), blue) << "one stop";
  EXPECT_EQ(frame(linear(red_to_blue(), {0, 0, 0}), user, false), blue) << "a vector of no length";
  EXPECT_EQ(frame(radial(red_to_blue(), {0, 0, 0}, {1, 0, 0}), user, false), blue) << "a circle of no radius";
  EXPECT_TRUE(draws(frame(radial(red_to_blue(), {0, 0, 1}, {0, 0, 1}), user, false)).empty()) << "two equal circles";
  EXPECT_EQ(frame(radial({{0.5, kBlue}}, {0, 0, 1}, {0, 0, 1}), user, false), blue) << "one stop on them";
  EXPECT_EQ(frame(linear({{0, kBlue}, {1, kBlue}}, {1, 0, 0}), box, false), blue) << "stops that agree";
  EXPECT_EQ(frame(radial({{0, kBlue}, {1, kBlue}}, {0, 0, 0}, {0, 0, 1}), user, false), blue) << "stops that agree";
  EXPECT_EQ(frame(linear(red_to_blue(), {0, 0, 0}), user, true), blue_line);
  // Circles beside one another reach no point outside their cone, whatever the colours.
  const Bytes cone = frame(radial({{0, kBlue}, {1, kBlue}}, {-1, 0, 0.1}, {1, 0, 0.1}), user, false);
  ASSERT_EQ(draws(cone).size(), 1u);
  EXPECT_EQ(draws(cone)[0]->paint_type(), S::Paint2D::RadialPaint);
  EXPECT_TRUE(draws(frame(linear({}, {1, 0, 0}), user, false)).empty()) << "no stops";
  EXPECT_FALSE(draws(frame(linear({{0, kBlue}}, {1, 0, 0}), box, true)).empty()) << "a box without height is as high as wide";
  EXPECT_TRUE(draws(frame(linear(red_to_blue(), {1, 0, 0}), user, false, Six{1, 0, 0, 0, 0, 0})).empty())
      << "a place without an inverse";
}

TEST(Paints, ABoxFollowsItsUsersShapeAndTwoUsersShareOneDefinition) {
  constexpr std::int64_t kFrames = 11;
  Package s;
  const auto small = square(s), still = square(s);
  const auto wide = s.path(0, path_data({V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close}, {2, 1, 8, 1, 8, 3, 2, 3}));
  shown(s, wide);
  const auto run = s.frames(kFrames - 1);
  s.t().root = s.seq({run, s.frames(1)});
  const auto m = s.mixture(0, small, wide, run);
  shown(s, m);
  s.tween(m, P::Value, run, constant({0, 0}), constant({1, 0}));
  const auto shared = s.gradient<Linear>(s.stop_list(red_to_blue()), {0, 0, 0}, {1, 0, 0});
  for (const auto n : {small, wide}) s.base(n, P::Visible, constant({0}));
  s.paint_with(m, true, shared, S::PaintUnit::Box);
  s.paint_with(still, true, shared, S::PaintUnit::Box);
  const auto frames = snapshots(s, kFrames);
  for (std::int64_t f = 0; f < kFrames; ++f) {
    SCOPED_TRACE(f);
    const auto d = draws(frames[std::size_t(f)]);
    ASSERT_EQ(d.size(), 2u);
    const S::GradientPaint &a = *gradient_in(d[0]), &b = *gradient_in(d[1]);
    EXPECT_EQ(place_of(a), (Six{2, 0, 0, 2, -1, -1}));  // the still user's box
    // The changing one's box is the box of the points it draws in this frame.
    const auto* path = d[1]->geometry_as_InlinePath();
    if (path) {
      float lo[2] = {1e9f, 1e9f}, hi[2] = {-1e9f, -1e9f};
      for (const S::Vec2f* q : *path->points()) {
        lo[0] = std::min(lo[0], q->x()), hi[0] = std::max(hi[0], q->x());
        lo[1] = std::min(lo[1], q->y()), hi[1] = std::max(hi[1], q->y());
      }
      const auto low = at(place_of(b), 0, 0), high = at(place_of(b), 1, 1);
      EXPECT_NEAR(low[0], lo[0], 1e-6);
      EXPECT_NEAR(low[1], lo[1], 1e-6);
      EXPECT_NEAR(high[0], hi[0], 1e-6);
      EXPECT_NEAR(high[1], hi[1], 1e-6);
    }
    EXPECT_EQ(places(a), places(b));
  }
  const auto width = [&](std::int64_t f) { return place_of(*gradient_in(draws(frames[std::size_t(f)])[1]))[0]; };
  EXPECT_NEAR(width(0), 2, 1e-9);
  EXPECT_GT(width(5), 3);
  EXPECT_NEAR(width(kFrames - 1), 6, 1e-9);
}

TEST(Paints, ABoxIsTheCurvesOwnAndNotItsHandles) {
  Package s;  // a cubic whose handles stand at y = 1 and whose curve rises to 0.75
  const auto n = s.path(0, path_data({V::MoveTo, V::CubicTo, V::Close}, {0, 0, 0, 1, 1, 1, 1, 0}));
  shown(s, n);
  s.paint_with(n, true, s.gradient<Linear>(s.stop_list(red_to_blue()), {0, 0, 0}, {0, 1, 0}), S::PaintUnit::Box);
  const auto f = snapshots(s);
  ASSERT_EQ(draws(f[0]).size(), 1u);
  const Six m = place_of(*gradient_in(draws(f[0])[0]));
  EXPECT_NEAR(m[0], 1, 1e-12);
  EXPECT_NEAR(m[3], 0.75, 1e-12);
}

TEST(Paints, ABoxGoesOnFromTheStartOfAClosedSubpath) {
  Package s;  // the second curve starts at (0, 0), where the triangle did, and turns back at x = -0.5
  const auto n = s.path(0, path_data({V::MoveTo, V::LineTo, V::LineTo, V::Close, V::QuadTo}, {0, 0, 1, 0, 1, 1, -1, 0.5, 0, 1}));
  shown(s, n);
  s.paint_with(n, true, s.gradient<Linear>(s.stop_list(red_to_blue()), {0, 0, 0}, {1, 0, 0}), S::PaintUnit::Box);
  const auto f = snapshots(s);
  ASSERT_EQ(draws(f[0]).size(), 1u);
  const Six m = place_of(*gradient_in(draws(f[0])[0]));
  EXPECT_NEAR(m[4], -0.5, 1e-12);
  EXPECT_NEAR(m[0], 1.5, 1e-12);
}

TEST(Paints, DrawingAPathOnMovesNoGradient) {
  constexpr std::int64_t kFrames = 8;
  Package s;
  const auto n = square(s, 0, 0, 0.25);
  const auto run = s.frames(kFrames);
  s.t().root = run;
  s.tween(n, P::TrimEnd, run, constant({0.2}), constant({1}));
  s.paint_with(n, false, s.gradient<Linear>(s.stop_list(red_to_blue()), {0, 0, 0}, {1, 0, 0}), S::PaintUnit::Box);
  const auto frames = snapshots(s, kFrames);
  for (const Bytes& f : frames) {
    ASSERT_EQ(draws(f).size(), 1u);
    EXPECT_EQ(place_of(*gradient_in(draws(f)[0])), (Six{2, 0, 0, 2, -1, -1}));
  }
}

// Every number of a gradient animates; what changes is its users' draws, and a definition whose animation holds one
// value gives the bytes of a definition that states it.
TEST(Paints, AnAnimatedDefinitionChangesItsUsersDraws) {
  constexpr std::int64_t kFrames = 6;
  struct Case {
    const char* name;
    P property;
    std::size_t node;  // 0 the gradient, 1 its second stop
    std::vector<double> from, to;
  };
  const std::vector<Case> cases = {{"an end", P::GradientFrom, 0, {-1, 0, 0}, {0, 0.5, 0.25}},
                                   {"the other", P::GradientTo, 0, {1, 0, 3}, {2, 1, 2}},
                                   {"a stop's place", P::StopOffset, 1, {0.25}, {0.75}},
                                   {"a stop's colour", P::FillColor, 1, {0, 0, 1}, {0, 1, 0}},
                                   {"a stop's alpha", P::Opacity, 1, {1}, {0.25}}};
  for (const Case& c : cases) {
    SCOPED_TRACE(c.name);
    const auto run = [&](const std::vector<double>& to, bool animated) {
      Package s;
      const auto n = square(s);
      square(s);  // it uses no gradient
      const auto stops = s.stop_list({{0, kRed}, {0.5, kBlue}, {1, {1, 1, 1}}});
      const auto g = s.gradient<Radial>(stops, {0, 0, 0}, {0, 0, 3});
      s.paint_with(n, true, g);
      const std::uint32_t of = c.node == 0 ? g : stops + 2;
      auto& own = s.pkg->composition->nodes[of]->properties;
      std::erase_if(own, [&](const auto& p) { return p->id == c.property; });
      s.base(of, c.property, constant(std::vector<double>(c.from)));
      s.t().root = s.frames(kFrames);
      if (animated)
        s.tween(of, c.property, s.t().root, constant(std::vector<double>(c.from)), constant(std::vector<double>(to)));
      return snapshots(s, kFrames);
    };
    const auto moving = run(c.to, true), held = run(c.from, true), constant_ = run(c.from, false);
    EXPECT_EQ(held, constant_);
    for (std::size_t f = 1; f < moving.size(); ++f) {
      ASSERT_EQ(draws(moving[f]).size(), 2u);
      EXPECT_NE(ir::frame_key(root(moving[f])), ir::frame_key(root(moving[f - 1]))) << "frame " << f;
      EXPECT_EQ(constant_[f], constant_[0]);
      // Nothing else moves: with the gradients taken out, the two frames are one.
      const auto without = [&](const Bytes& b) {
        std::unique_ptr<S::FrameSnapshotT> x(root(b).UnPack());
        x->overlay->steps[0]->draws[0]->paint.Reset();
        flatbuffers::FlatBufferBuilder fbb;
        fbb.Finish(S::FrameSnapshot::Pack(fbb, x.get()));
        return Bytes(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
      };
      EXPECT_EQ(without(moving[f]), without(moving[0]));
    }
  }
}

TEST(Footage, WhatCannotBeShownIsRefusedByName) {
  const auto says = [](const char* what, const std::function<void(Package&, std::uint32_t)>& make) {
    const std::string said = said_of(make);
    EXPECT_NE(said.find(what), std::string::npos) << what << "\nsaid: " << said;
  };
  const auto with = [&](const char* what, std::function<void(S::FootageT&)> change) {
    says(what, [&](Package& s, std::uint32_t n) { s.paint_with(n, true, s.video_paint(s.footage(0, change))); });
  };
  EXPECT_EQ(said_of([](Package& s, std::uint32_t n) { s.paint_with(n, true, s.video_paint(s.footage())); }), "");
  with("one of the three", [](S::FootageT& f) { f.clip = 0; });
  with("there is no generated clip 0", [](S::FootageT& f) { f.file.reset(), f.clip = 0; });
  with("its file has no frames", [](S::FootageT& f) { f.file->frames = 0; });
  with("frame rate is not positive", [](S::FootageT& f) { f.file->rate = std::make_unique<S::Rational>(0, 1); });
  with("colour is not specified", [](S::FootageT& f) { f.file->matrix = 2; });
  with("1 to 16384 pixels a side", [](S::FootageT& f) { f.file->width = 20000; });
  with("not in the package's blob table", [](S::FootageT& f) { f.file->blob = 7; });
  // A cut-out: a matte is a second file of the same shape, and only its brightness counts.
  const auto matted = [](S::FootageT& f) {
    f.file->alpha = S::ClipAlpha::Straight;
    f.file->matte = std::make_unique<S::ClipFileT>(*f.file);
    f.file->matte->alpha = S::ClipAlpha::None;
  };
  EXPECT_EQ(said_of([&](Package& s, std::uint32_t n) { s.paint_with(n, true, s.video_paint(s.footage(0, matted))); }), "");
  with("both are alike", [&](S::FootageT& f) { matted(f), f.file->matte->width = 32; });
  with("says that it has no alpha", [&](S::FootageT& f) { matted(f), f.file->alpha = S::ClipAlpha::None; });
  with("a matte of its own", [&](S::FootageT& f) { matted(f), f.file->matte->alpha = S::ClipAlpha::Straight; });
  with("its matte has no frames", [&](S::FootageT& f) { matted(f), f.file->matte->frames = 0; });
  says("which is no Footage", [](Package& s, std::uint32_t n) { s.paint_with(n, true, s.video_paint(n)); });
  says("an image or a video, one of the two", [](Package& s, std::uint32_t n) {
    const auto image = s.image_paint(image_data(1, 1, {1, 2, 3, 4}));
    s.pkg->composition->nodes[image]->kind.AsImagePaint()->footage = s.footage();
    s.paint_with(n, true, image);
  });
  says("is a Table's, a SampledField's, a Footage's, or a Surface's whose points are given over time", [](Package& s, std::uint32_t n) { s.base(n, P::SampleTime, constant({1})); });
}

TEST(Paints, ADefinitionIsInTheBoxOfNothing) {
  const auto frame = [](bool defined) {
    Package s;
    const auto g = s.group();
    square(s, g);
    if (defined) {  // under the group, with a transform and stops of their own
      const auto of = s.gradient<Linear>(s.stop_list(red_to_blue(), g), {50, 50, 0}, {90, 90, 0}, S::Spread::Pad, g);
      s.base(of, P::Translation, constant({40, 0, 0}));
    }
    const auto dot = square(s);
    s.base(dot, P::Translation, expr({read(s, g, C::AnchorBox, 0).id, read(s, g, C::PointsBox, 4).id,
                                      s.b.constant(0).id}));
    return snapshots(s)[0];
  };
  const Bytes with = frame(true), plain = frame(false);
  EXPECT_EQ(ir::frame_key(root(with)), ir::frame_key(root(plain)));
  EXPECT_EQ(draws(with).size(), 2u);
}

// A gradient whose end reads its user's box is no cycle: the gradient is taken after the geometry it paints.
TEST(Paints, AGradientMayReadItsUser) {
  Package s;
  const auto n = square(s);
  s.base(n, P::Translation, constant({3, 0, 0}));
  const auto g = s.gradient<Linear>(s.stop_list(red_to_blue()), {0, 0, 0}, {1, 0, 0});
  s.pkg->composition->nodes[g]->properties.clear();
  s.base(g, P::GradientFrom, constant({0, 0, 0}));
  s.base(g, P::GradientTo, expr({read(s, n, C::AnchorBox, 3).id, s.b.constant(0).id, s.b.constant(0).id}));
  s.paint_with(n, true, g);
  const auto f = snapshots(s);
  ASSERT_EQ(draws(f[0]).size(), 1u);
  EXPECT_EQ(gradient_in(draws(f[0])[0])->to()->x(), 4.0);
}

// K5.d: a draw past the switch is written about a point of its own, and its gradient with it, so the colour of each
// point of the shape stays.
TEST(Paints, ARebasedDrawKeepsTheColourOfItsPoints) {
  Package s;
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  s.base(view, P::Scale, constant({2000, 2000, 1}));
  s.base(view, P::Translation, constant({-2000 * 5.0, -2000 * 7.0, 0}));
  const auto n = s.path(view, path_data({V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close},
                                        {4.999, 6.999, 5.001, 6.999, 5.001, 7.001, 4.999, 7.001}));
  shown(s, n);
  const Six place{0.5, 0.25, -0.25, 0.5, 5, 7};
  s.paint_with(n, true, s.gradient<Radial>(s.stop_list(red_to_blue()), {0, 0, 0}, {0, 0, 0.001}), S::PaintUnit::User, place);
  s.t().root = s.frames(1);
  const auto b = build(s);
  ASSERT_TRUE(b);
  const auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const Bytes f = snapshot_of(*e, 0);
  ASSERT_GT(switched_draws(*e), 0u) << "the frame is not past the switch";
  ASSERT_EQ(draws(f).size(), 1u);
  const auto* path = draws(f)[0]->geometry_as_InlinePath();
  ASSERT_TRUE(path);
  const Six m = place_of(*gradient_in(draws(f)[0]));
  EXPECT_EQ((std::array<double, 4>{m[0], m[1], m[2], m[3]}), (std::array<double, 4>{0.5, 0.25, -0.25, 0.5}));
  // The path's first point, (4.999, 6.999), less the gradient's own (5, 7): the same way apart as before.
  EXPECT_NEAR(path->points()->Get(0)->x() - m[4], -0.001, 1e-9);
  EXPECT_NEAR(path->points()->Get(0)->y() - m[5], -0.001, 1e-9);
}

TEST(Paints, AFrameThatBlendsLiesOnItsBackground) {
  const auto frame = [](S::BlendMode mode, bool solid) {
    Package s;
    s.pkg->composition->background = std::make_unique<S::Vec3>(0.125, 0.25, 0.5);
    square(s);
    const auto n = square(s);
    s.pkg->composition->nodes[n]->blend = mode;
    if (solid) with_mesh(s);
    return snapshots(s)[0];
  };
  const auto step = [](const Bytes& b) { return root(b).overlay()->steps()->Get(0); };
  const Bytes normal = frame(S::BlendMode::Normal, false), multiply = frame(S::BlendMode::Multiply, false);
  EXPECT_FALSE(step(normal)->base());
  EXPECT_FALSE(draws(normal)[1]->blend());
  EXPECT_EQ(draws(multiply)[1]->blend(), S::BlendMode::Multiply);
  EXPECT_FALSE(draws(multiply)[0]->blend());
  ASSERT_TRUE(step(multiply)->base());
  EXPECT_EQ(step(multiply)->base()->y(), 0.25f);
  // Beside 3D content a Plus draw has no background to lie on: what is below it is the picture of the 3D.
  const Bytes over = frame(S::BlendMode::Plus, true);
  EXPECT_EQ(draws(over)[1]->blend(), S::BlendMode::Plus);
  EXPECT_FALSE(step(over)->base());
  // The base is in the frame's key (scene_test.cpp's flips every other stored byte).
  std::unique_ptr<S::FrameSnapshotT> x(root(multiply).UnPack());
  x->overlay->steps[0]->base = std::make_unique<S::Vec3f>(0.125f, 0.25f, 0.75f);
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  fbb.Finish(S::FrameSnapshot::Pack(fbb, x.get()));
  const Bytes moved(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
  EXPECT_NE(ir::frame_key(root(moved)), ir::frame_key(root(multiply)));
}

TEST(Paints, WhatCannotBeDrawnIsRefusedByName) {
  struct Case {
    const char* name;
    const char* code;
    const char* says;  // a part of the message
    std::function<void(Package&)> make;
  };
  const auto blend = [](Package& s, std::uint32_t n, S::BlendMode m) { s.pkg->composition->nodes[n]->blend = m; };
  const auto linear = [](Package& s, std::uint32_t parent = 0) {
    return s.gradient<Linear>(s.stop_list(red_to_blue(), parent), {0, 0, 0}, {1, 0, 0}, S::Spread::Pad, parent);
  };
  const std::vector<Case> cases = {
      {"a use of a path", "PAINT_INVALID", "which is no gradient",
       [&](Package& s) { const auto a = square(s), b = square(s); s.paint_with(a, true, b); }},
      {"a use of itself", "PAINT_INVALID", "which is no gradient",
       [&](Package& s) { const auto a = square(s); s.paint_with(a, false, a); }},
      {"a use of nothing", "PAINT_INVALID", "which the composition does not have",
       [&](Package& s) { s.paint_with(square(s), true, 99); }},
      {"stops from a gradient", "PAINT_INVALID", "a gradient's stops are a StopList",
       [&](Package& s) { s.gradient<Linear>(linear(s), {0, 0, 0}, {1, 0, 0}); }},
      {"a stop outside a list", "PAINT_INVALID", "lies under no StopList",
       [&](Package& s) { S::NodeKindUnion k; k.Set(S::GradientStopT{}); s.add(std::move(k), 0, "GradientStop"); }},
      {"a path in a list", "PAINT_INVALID", "which holds GradientStops alone",
       [&](Package& s) { square(s, s.stop_list({})); }},
      {"a place that is no number", "PAINT_INVALID", "not finite",
       [&](Package& s) {
         const auto a = square(s);
         s.paint_with(a, true, linear(s), S::PaintUnit::User, Six{1, 0, 0, 1, std::nan(""), 0});
       }},
      {"a shader of the frame", "PAINT_INVALID", "which is no IPaint but a FrameEffect",
       [&](Package& s) { s.paint_with(square(s), true, s.shader(S::ShaderPoint::FrameEffect, "Look")); }},
      {"a shader in the box", "PAINT_INVALID", "its unit is User",
       [&](Package& s) { s.paint_with(square(s), false, s.shader(S::ShaderPoint::Paint, "Hatch"), S::PaintUnit::Box); }},
      {"a shader's under a blur", "PAINT_UNSUPPORTED", "is shown as a picture by a SoftPicture",
       [&](Package& s) {
         const auto g = s.group(), a = square(s, g), b = square(s);
         s.paint_with(a, true, s.shader(S::ShaderPoint::Paint, "Hatch")), s.paint_with(b, true, s.soft_picture(g, {0.1, 0.1}));
       }},
      {"a shader's on a card", "PAINT_UNSUPPORTED", "in-world card",
       [&](Package& s) { const auto a = square(s, s.group(0, S::Embedding::PlanarInWorld)); s.paint_with(a, true, s.shader(S::ShaderPoint::Paint, "Hatch")); }},
      {"a blend of a stop list", "BLEND_UNSUPPORTED", "draws nothing in 2D",
       [&](Package& s) { blend(s, s.stop_list({}), S::BlendMode::Screen); }},
      {"a blend over a surface on a card", "BLEND_UNSUPPORTED", "holds 3D content",
       [&](Package& s) {
         const auto g = s.group(s.group(0, S::Embedding::PlanarInWorld));
         blend(s, g, S::BlendMode::Plus), square(s, g), s.mesh(g);
       }},
      {"a card that blends", "BLEND_UNSUPPORTED", "is a card in the world",
       [&](Package& s) { const auto g = s.group(0, S::Embedding::PlanarInWorld); blend(s, g, S::BlendMode::Multiply), square(s, g); }},
      {"a blend beside 3D", "BLEND_UNSUPPORTED", "3D content",
       [&](Package& s) { s.mesh(0); blend(s, square(s), S::BlendMode::Screen); }},
      {"a stop's place on a path", "PACKAGE_INVALID", "a GradientStop's place",
       [&](Package& s) { s.base(square(s), P::StopOffset, constant({0.5})); }},
      {"an end on a stop list", "PACKAGE_INVALID", "an end of a LinearGradient",
       [&](Package& s) { s.base(s.stop_list({}), P::GradientTo, constant({1, 0, 0})); }},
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
  // What the rules above leave: a gradient and a blend on one path that shows a fill alone, Plus beside 3D.
  Package s;
  const auto n = square(s);
  with_mesh(s);
  s.paint_with(n, true, linear(s));
  blend(s, n, S::BlendMode::Plus);
  EXPECT_EQ(draws(snapshots(s)[0]).size(), 1u);
}

}  // namespace
}  // namespace palladion::eval::test
