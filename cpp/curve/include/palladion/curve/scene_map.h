// The map from a 2D draw's path to scene units, for curve::stroke_draw's test of coincident
// ends (C1 K5.c). Header-only and outside pld_curve's sources, so pld_curve stays free of the
// schema: both callers that stroke a draw, Tier 0's overlay lists and K9's PDL converter, link
// pld_ir and take the map from here, so a change to where it comes from reaches both at once.
#pragma once
#include "palladion/curve/path.h"
#include "palladion/ir/schema.h"

namespace palladion::curve {

// Must return the map from the draw's path-local units to scene units, with any camera or view
// transform divided out: the units the pinned Manim tests a subpath's ends in, since its 2D camera
// changes only Cairo's matrix. Today that is Draw2D.transform itself (path-local to frame units),
// because no 2D camera is built. The interface ledger's row on `Draw2D.transform` as the map to
// scene units (docs/doperpowers/plans/phase1-interface-ledger.md, C1 K5.c) binds the head that
// puts a camera into that transform to divide it out here. Requires d.transform().
inline Affine scene_map(const schema::Draw2D& d) {
  const auto& m = *d.transform()->m();
  return {m.Get(0), m.Get(1), m.Get(2), m.Get(3), m.Get(4), m.Get(5)};
}

}  // namespace palladion::curve
