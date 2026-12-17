# How much of a phase change actually reaches a pixel?

[The class census](cut.md) measured binary decisions, not colour. A hidden
edge can make a pixel complex, but after an opaque overwrite the visible
result may be a uniform interior under both classifications. Count the
differences in the resulting opaque RGB on the same translated inputs.

## Restrict the comparison without using output as a witness

For a fixed pixel consider the latest draw that is opaque, covers the
centre by the path's fill rule, and has **no** boundary segment in the
open interior. It is uniformly opaque there. By construction every
tested tile cut is no later. Blending this draw resets the colour,
including the entire fragment state. Even if a boundary-only segment
touches the pixel, area and every interior sample give the same full
coverage. When there is no such draw, begin at transparent.

Only one case requires a comparison of colours:

* After the reset, if no drawing's boundary enters the interior, all
  survivors are uniform. A full-mask sequence over one colour is the
  same as the corresponding simple fixed-point sequence.
* With at least two **different** interior-edge drawings every tested
  classifier requires a complex pixel, and every phase sees the same
  samples and order. This reasoning does not require that all samples
  have the same colour or that the six-slot approximation never merges.
* With exactly one such drawing, all earlier and later survivors are
  uniform. Compute the earlier base, the special drawing's mask by
  directed winding on all 64 lanes and the later paints in order.
  Complex resolve has at most two surviving populations. Compare the
  weighted mean to a direct 64-lane loop. Separately compute the simple
  mask branch (mean coverage before blending) and the analytic one.
  Determine the actual branch at **each phase**, including changes in
  whether the same drawing's segments still make a single eligible arc.
  This is not restricted to a preselected list of class flips.

[impact.cpp](impact.cpp) uses each contact rule from the census for both
touching-entry counts and the single-arc eligibility check. The latter
tracks chain order, head, shared joints, collinear foldback and weak
monotonicity as in `5bbf22547:spikes/tier0n/g2/src/model.cpp`. Area and
winding always use the **entire** polygon. Clip each segment in y, use
G2's nearer-endpoint float32 area convention with contraction off, sum
signed Q16 parts, then apply the fill rule. Full left-of-pixel parts are
integer multiples of 1/1024, so this direct polygon calculation requires
no tile backdrop or corner repair. All 64 sample offsets are interior.
Premultiplied Q24 source-over, original paint order, encoded background
and rounded RGB codes; no Y5, colour management, IDs or encoder.

Use W-illus-flat and W-math f51 at 1080 and translate **the already
snapped geometry** and the crop together. The flattener, transforms,
clipping domain and PDL simplification remain the private experiment's,
not actual renderer byte captures. This is a numerical test of the
mechanism and candidate alternative contracts; it cannot establish
current production image quality. The two synthetic witnesses reuse
the independent straight and monotone examples in [phase.md](phase.md).
