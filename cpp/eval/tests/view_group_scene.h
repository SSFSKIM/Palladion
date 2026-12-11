// C3 V1's view group tests (view_group_test.cpp): one scene's content of every kind a draw can
// take (a path resource, a trimmed and dashed path, a curve, a warp, a morph, glyphs with a trim
// and a box read in the content's own frame), hung under one group. Built by hand glyphs
// (hand_glyphs.h) and with no libm function (no turn, no sine, no arc length), so
// the same bits on every IEEE host.
#pragma once
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

#include "hand_glyphs.h"
#include "scene_build.h"

namespace palladion::eval::test {

/// The curve's y at t, as its expression computes it.
inline double curve_y(double t) { return 0.6 * (t - t * t * t * (1.0 / 6)) + 0.1 * t * t; }

struct ViewContent {
  std::uint32_t a = 0, b = 0;  // the scene's two intervals, in sequence: 20 frames each
  std::uint32_t holder = 0;  // the moving path's group
  std::uint32_t path = 0, dashed = 0, curve = 0, warped = 0, source = 0, target = 0, morph = 0, follower = 0;
  HandEquation glyphs;
};

/// The content under `group` (a node of `s`), with the scene's timing. The box read answers in
/// `frame`'s coordinates (Read.frame): `group`'s own for the view group, so that it reads scene units.
inline ViewContent view_content(Package& s, std::uint32_t group, std::uint32_t frame, bool with_morph = true) {
  using P = S::PropertyId;
  using V = S::PathVerb;
  ViewContent c;
  c.a = s.frames(20);
  c.b = s.frames(20);
  s.t().root = s.seq({c.a, c.b});
  auto style = [&](std::uint32_t n, double width, double fill = 0.5) {
    s.base(n, P::FillColor, constant({0.2, 0.6, 0.9}));
    s.base(n, P::FillOpacity, constant({fill}));
    s.base(n, P::StrokeColor, constant({0.9, 0.9, 0.9}));
    s.base(n, P::StrokeOpacity, constant({1}));
    s.base(n, P::StrokeWidth, constant({width}));
  };
  auto node = [&](S::NodeKindUnion kind, const char* type) { return s.add(std::move(kind), group, type); };
  // A path resource that moves, turns and scales under a group of its own.
  const std::uint32_t holder = c.holder = s.group(group);
  s.base(holder, P::Translation, constant({0.75, -0.5, 0}));
  s.base(holder, P::Scale, constant({1.25, 0.8, 1}));
  c.path = s.path(holder, path_data({V::MoveTo, V::LineTo, V::CubicTo, V::Close}, {0, 0, 1.5, 0.25, 1.7, 1, 0.4, 1.3, -0.3, 0.9}));
  style(c.path, 0.04);
  s.tween(c.path, P::Translation, c.a, constant({0, 0, 0}), constant({1.3, 0.7, 0}));
  s.tween(c.path, P::Scale, c.b, constant({1, 1, 1}), constant({0.7, 1.3, 1}));
  // Trimmed and dashed, by proportion, the trim moving.
  {
    S::PathResourceT r;
    r.data = std::make_unique<S::ResourceRef>(s.ref(path_data({V::MoveTo, V::LineTo, V::QuadTo}, {-2, -1, 0, -1.5, 1, -1.6, 2, 0.5})));
    S::Path2DT p;
    p.source.Set(std::move(r));
    p.dash = std::make_unique<S::DashT>();
    p.dash->count = 7;
    p.dash->ratio = 0.4;
    p.dash->equal_lengths = false;
    S::NodeKindUnion k;
    k.Set(std::move(p));
    c.dashed = node(std::move(k), "DashedLine");
    style(c.dashed, 0.03, 0);
    s.tween(c.dashed, P::TrimEnd, c.a, constant({0.1}), constant({1}));
    s.base(c.dashed, P::TrimStart, constant({0.05}));
  }
  // A curve: y = curve_y(t), stroked only.
  {
    E t = s.b.param(0);
    c.curve = s.curve(group, t, 0.6 * (t - t * t * t * (1.0 / 6)) + 0.1 * t * t, -2.5, 2.5);
    style(c.curve, 0.02, 0);
  }
  // A warp over the second interval: (x + p * 0.2 y^2, y + p * 0.15 x y), a node placed in a group.
  {
    const std::uint32_t at = s.group(group);
    s.base(at, P::Translation, constant({-1.5, 1.0, 0}));
    s.base(at, P::Scale, constant({0.9, 1.2, 1}));
    c.warped = s.path(at, path_data({V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close},
                                    {-0.5, -0.5, 0.5, -0.5, 0.5, 0.5, -0.5, 0.5}));
    style(c.warped, 0.03);
    const E p = s.b.param(0), x = s.b.param(1), y = s.b.param(2);
    S::WarpClipT w;
    w.map = std::make_unique<S::ExprRefT>();
    const E wx = x + p * 0.2 * y * y, wy = y + p * 0.15 * x * y;
    w.map->outputs = {wx.id, wy.id};
    S::ClipContentUnion u;
    u.Set(std::move(w));
    s.clip(c.warped, P::Geometry, c.b, std::move(u));
  }
  // A morph from a square to a triangle over the first interval; its endpoints hidden. Left out for
  // a caller whose evaluator does not take a morph (the range evaluator refuses its points).
  if (with_morph) {
    c.source = s.path(group, path_data({V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close},
                                       {1, 1, 2, 1, 2, 2, 1, 2}));
    c.target = s.path(group, path_data({V::MoveTo, V::LineTo, V::LineTo, V::Close}, {2.5, 1.5, 3.5, 1.2, 3, 2.4}));
    style(c.source, 0.03);
    style(c.target, 0.03);
    s.base(c.source, P::Visible, constant({0}));
    s.base(c.target, P::Visible, constant({0}));
    S::MorphT m;
    m.source = c.source;
    m.target = c.target;
    m.interval = c.a;
    S::Path2DT p;
    p.source.Set(std::move(m));
    S::NodeKindUnion k;
    k.Set(std::move(p));
    c.morph = node(std::move(k), "Morph");
    style(c.morph, 0.03);
  }
  // Glyphs, the first trimmed over the first interval.
  c.glyphs = three_items(s, true, group);
  s.base(c.glyphs.node, P::Translation, constant({0, -2.2, 0}));
  s.tween(c.glyphs.glyphs[0], P::TrimEnd, c.a, constant({0.2}), constant({1}));
  // A dot that follows the moving path's box, read in `frame`'s coordinates.
  {
    auto read = [&](std::uint32_t component) {
      auto r = std::make_unique<S::ReadT>();
      r->node = c.path;
      r->channel = S::ReadChannel::PointsBox;
      r->component = component;
      r->frame = frame;
      s.pkg->composition->reads.push_back(std::move(r));
      return s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1));
    };
    c.follower = s.path(group, unit_square());
    style(c.follower, 0.02);
    s.base(c.follower, P::Scale, constant({0.1, 0.1, 1}));
    const E x = read(3) + 0.2, y = read(1), z = s.b.constant(0.0);
    s.base(c.follower, P::Translation, expr({x.id, y.id, z.id}));
  }
  return c;
}

/// Every frame's snapshot bytes, and apart from them its frame key, at 1, 2 and 8 shutter steps,
/// concatenated.
struct EverySnapshot {
  std::vector<std::uint8_t> snapshots, keys;
};
inline EverySnapshot every_snapshot(const SceneEvaluator& e) {
  EverySnapshot all;
  for (std::uint32_t steps : {1u, 2u, 8u})
    for (std::int64_t f = 0; f < e.duration() + 2; ++f) {
      const auto snap = snapshot_of(e, f, steps);
      const ir::Hash k = ir::frame_key(root(snap));
      all.snapshots.insert(all.snapshots.end(), snap.begin(), snap.end());
      all.keys.insert(all.keys.end(), k.bytes.begin(), k.bytes.end());
    }
  return all;
}

}  // namespace palladion::eval::test
