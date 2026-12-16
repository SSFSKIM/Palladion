# A diffuse relay with two moving visibility tests

[Probe](relay_diffuse.cpp). An upward cosine-emitting point light shines through one moving
opening onto the underside of a matte ceiling panel. A matte receiver sees it
through a second moving opening. Measure just this one-bounce contribution.
The holes are intervals along two different rotating axes in a screen plane.
Their two sets of rays pass through disjoint halves of that plane, checked
by bounds at each frame. The light and receivers are at z=0, the screens
at 2.14, the square panel at 5.4. No multiple scattering, environment,
camera reconstruction or spatial filtering.

At a panel point q, with r the distance to one endpoint, each leg contributes
H²/r⁴: both cosines and inverse-square. Integrate the product where **both**
are open. Multiply by on-axis key intensity, panel albedo, receiver albedo and
1/π². For each frame, first clip the panel to the light's opening once,
then clip that result separately by each receiver's opening. Integrate the
remaining smooth product over the resulting convex fan. The comparison
oracle scans the panel in both directions, clipping the actual rays at the
physical screen plane; integrate by eight-point Gauss on each interval.

- **joint6**: degree-four six-point symmetric triangle rule per fan triangle.
  **joint1**: one centroid evaluation per triangle.
- **smear**: integrate smooth transport over the full panel, then multiply
  by both marginal open fractions. This deliberately loses positional
  correlation, even with accurate marginal areas.
- **one64**: sample the smaller of the two separately projected openings,
  weighted by its area, then test the other leg. **both16**: sample the
  exact intersection with its own area weight. Fan inversion with scrambled
  Hammersley draws, 16 scrambles held per receiver through motion.
- **refDelta**: 4,096 horizontal vs 8,192 vertical lines, not an error bound.

18 frames, 12 receiver sites. Each edit compares against the **same**
initial capture, not the preceding edit. (1) Move and brighten the light:
recompute both the source polygon and the receiver integrals. (2) Move
the receiver-side screen: retain the common source polygon only. (3) Repaint
the reflector: use the scalar geometric transfer directly. These are
known edits, not a key discovery scheme. Check the replay at every
point against a fresh joint6 solve and final packed channels. The other
arms are controls, never implicitly selected by hit or miss.
