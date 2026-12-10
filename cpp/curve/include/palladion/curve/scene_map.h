// The map from a 2D draw's path to scene units, for curve::stroke_draw's test of coincident
// ends (C1 K5.c). Header-only and outside pld_curve's sources, so pld_curve stays free of the
// schema: both callers that stroke a draw, Tier 0's overlay lists and K9's PDL converter, link
// pld_ir and take the map from here, so a change to where it comes from reaches both at once.
#pragma once
#include "palladion/curve/path.h"
#include "palladion/ir/schema.h"

namespace palladion::curve {

// The points the stroke's coincidence test reads are in scene units, whichever of the transform
// and the points carries the placement: the pinned Manim tests a subpath's ends before its camera,
// whose 2D form changes only Cairo's matrix. This returns the map from the draw's stored points to
// scene units with any camera or view transform left out: Draw2D.scene_map where the draw carries
// one (a Screen draw under the 2D camera's view group, Composition.view_group, at every frame,
// composed below the group with no inverse), else Draw2D.transform, which is then that map. It is
// the one place either carrier is read for the test, as the interface ledger's row "The stroke's
// coincidence test reads scene units" binds (docs/doperpowers/plans/phase1-interface-ledger.md,
// C1 K5.c). Requires d.transform().
inline Affine scene_map(const schema::Draw2D& d) {
  const auto& m = *(d.scene_map() ? d.scene_map() : d.transform())->m();
  return {m.Get(0), m.Get(1), m.Get(2), m.Get(3), m.Get(4), m.Get(5)};
}

}  // namespace palladion::curve
