// K5.d's clipped-plot fixtures (C3 V7): three scenes whose cut plots sit at K5.d's switch, for any
// writer that decides it from the clip's bounds (frame_snapshot.cpp, and C12's N1 writer's corpus,
// which includes this header from here). Each is one SampledCurve-free traced curve under the
// marked view group, with the default frame (8 units high): the clip's box is 2^7 frames each way,
// so its y edge is 1024 frame units, kRebaseM0 exactly. No libm function, so the same bits on every
// IEEE host.
#pragma once
#include <cstdint>

#include "scene_build.h"

namespace palladion::eval::test {

struct K5dClipFixture {
  std::uint32_t view = 0, plot = 0;
  std::uint32_t frames = 0;
};

namespace k5d_clip_detail {
inline void stroke(Package& s, std::uint32_t n) {
  using P = S::PropertyId;
  s.base(n, P::StrokeWidth, constant({0.04}));
  s.base(n, P::StrokeOpacity, constant({1}));
  s.base(n, P::StrokeColor, constant({1, 1, 0}));
}
}  // namespace k5d_clip_detail

/// The y-edge tie: a still, centred view (the identity) and a steep plot, x = t/2, y = 3000 t over
/// t in [-1, 1], cut at both y edges. Its cut's magnitude is |y| at the placed ends: 1024, the
/// switch's threshold, to the clip's rounding, so rounding alone decides the form, at every frame
/// the same way.
inline K5dClipFixture k5d_y_edge_tie(Package& s) {
  K5dClipFixture f;
  f.view = s.group();
  s.pkg->composition->view_group = f.view;
  f.frames = 4;
  s.t().root = s.frames(f.frames);
  const E t = s.b.param(0);
  f.plot = s.curve(f.view, t * 0.5, t * 3000.0, -1, 1);
  k5d_clip_detail::stroke(s, f.plot);
  return f;
}

/// The panned crossing: a plot x = t/2, y = 500 t over t in [-1, 1], under a view panned up by f
/// from 0 to 1000 over 20 frames. Its magnitude is 500 + f: whole and plain while f < 524, then cut
/// at the top edge (its local bounds' bottom, -500, still sets the row) and re-based once
/// 500 + f > 1024, about frame 11.
inline K5dClipFixture k5d_panned_crossing(Package& s) {
  using P = S::PropertyId;
  K5dClipFixture f;
  f.view = s.group();
  s.pkg->composition->view_group = f.view;
  f.frames = 21;
  const std::uint32_t pan = s.frames(20);
  s.t().root = s.seq({pan, s.frames(1)});
  s.tween(f.view, P::Translation, pan, constant({0, 0, 0}), constant({0, 1000, 0}));
  const E t = s.b.param(0);
  f.plot = s.curve(f.view, t * 0.5, t * 500.0, -1, 1);
  k5d_clip_detail::stroke(s, f.plot);
  return f;
}

/// The turned world: the tie's plot under axes (a group under the still view) turned about z by the
/// quaternion (0, 0, 0.6, 0.8) (cos 0.28, sin 0.96: not a quarter turn; the view group itself may
/// not carry a Rotation). Cut across the box's edges at an angle.
inline K5dClipFixture k5d_turned_world(Package& s) {
  using P = S::PropertyId;
  K5dClipFixture f;
  f.view = s.group();
  s.pkg->composition->view_group = f.view;
  const std::uint32_t axes = s.group(f.view);
  s.base(axes, P::Rotation, constant({0, 0, 0.6, 0.8}));
  f.frames = 4;
  s.t().root = s.frames(f.frames);
  const E t = s.b.param(0);
  f.plot = s.curve(axes, t * 0.5, t * 3000.0, -1, 1);
  k5d_clip_detail::stroke(s, f.plot);
  return f;
}

}  // namespace palladion::eval::test
