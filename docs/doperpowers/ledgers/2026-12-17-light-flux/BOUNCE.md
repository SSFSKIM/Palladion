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

## What survived the edit

**Keep the joint visibility, not the two averages.** [Measured rows](bounce.txt)
at 5238207fc, jobs `bounce-build`, `stale` (expected exit 1), `bounce`.
Packed values use AgX and sRGB on a single receiver, as in the direct
light study. Adjacent RMS is the change of signed packed error across
successive frames of a fixed receiver, including the transition out of
complete shadow. A packed RGB of zero need not mean zero geometric area.

| Packed RMS / adjacent RMS | Initial | Move light | Move second opening | Repaint |
|---|---:|---:|---:|---:|
| smear | 52.38/23.67 | 74.32/23.81 | 51.98/22.04 | 54.66/24.62 |
| one64 | 3.34/4.70 | 5.40/7.73 | 3.15/4.50 | 3.41/4.82 |
| both16 | .292/.415 | .214/.303 | .311/.432 | .280/.397 |
| joint1 | .573/.527 | .423/.428 | .587/.488 | .571/.495 |
| joint6 | 0/0 | 0/0 | 0/0 | 0/0 |

Both oracle resolutions gave the same packed codes. **joint6 is not
exact**: scene-linear RMS .00000222/.00000065/.00000267/.00000200,
vs oracle differences ≤.00000005. The common panel was geometrically
dark at 55/75/65/55 sites and reopened in motion 7/11/8/7 times.
After the lamp move, multiplying the marginal fractions lit 79 sites
whose reference packed black. Sampling one opening at 64 draws instead
gave false black on 131 of 3,456 estimates. Sampling the joint region
at 16 gave none on these tracks.

**Cold and revision work.** Capture 18 source polygons and 216 scalar
transfers in 6,192 bytes including spare vertices. No production hash,
allocator or directory accounting. Every joint6 result matched a fresh
solve in linear bits and packed codes. A deliberately stale geometric
transfer first failed at frame 0 site 7 of the lamp move (30.36 codes).
It would change 176 and 164 of 216 packed results respectively on the
lamp and screen edits. Both edits pay for **every** receiver; observed
equality does not certify a hit.

- Initial joint6: 234 aperture projections, 441 half-plane clips
  inspecting 2,058 vertices, 347 triangles and 2,082 density calls.
  The one64 arm projects each opening separately (431 clips inspecting
  1,753 vertices on the receiver side **plus** the shared source), then
  13,760 shadow queries and ~3,215 density calls per scramble. Both16
  needs the same joint aperture as joint6 and 2,576 density calls.
- Lamp move: 234 projections, 403 clips, 1,662 joint6 density calls.
  Moving the receiver screen only: 216 projections, 384 clips, 2,070
  density calls. Repaint: no new projection or density call in joint6,
  still 216 reads, colour evaluations and output transforms. The other
  arms and the fresh audit still execute on the repaint.

This does not establish CPU or GPU speed. The two planar convex openings
and smooth Lambertian response are why a tiny fan rule suffices. A
textured reflector, changing receiver normal or another bounce requires
different support and potentially a different integration strategy.
