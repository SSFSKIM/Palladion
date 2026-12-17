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

Use W-illus-flat f51 plus opening and midpoint controls f0 and f30,
and W-math f51 at 1080. Translate **the already
snapped geometry** and the crop together. The flattener, transforms,
clipping domain and PDL simplification remain the private experiment's,
not actual renderer byte captures. This is a numerical test of the
mechanism and candidate alternative contracts; it cannot establish
current production image quality. The two synthetic witnesses reuse
the independent straight and monotone examples in [phase.md](phase.md).

## An alternative contract that does not require knowing the future

The pixel rule has a streaming formulation. A draw is an **edge draw**
only when some nondegenerate boundary segment enters the pixel's open
interior. Otherwise the paint is uniform over that pixel; evaluate at
one interior point to decide whether it fills. A boundary-aligned edge
can make the top-left corner a poor witness. Do not infer uniformity
from the 64 lanes happening to agree.

Walk the paints once back to front. After every certified uniform opaque
fill reset to a single colour and zero edge draws. On the first edge
draw, carry two answers: the simple result (analytic area for a suitable
arc, otherwise mask population), and the state obtained by applying the
mask to the uniform base. The latter needs at most two slots at this
point. Apply any later uniform translucent fills to both branches,
keeping the original arithmetic. A second distinct edge draw discards
the simple alternative and commits to the original six-slot algorithm.
Every subsequent uniform opaque fill resets both. Select the simple
answer at the end if still undecided.

Inductively this chooses exactly the class determined by the number of
edge draws above the **last** uniform opaque fill. To preserve capped
merge behavior, the provisional slots need to keep their original
indices and equality-reuse decisions; do not regroup equal final
colours after a translucent blend. Keep the original four point
tests and ID rules separate. This is a hypothetical contract, **not**
an output-neutral lowering of G2. A changed opaque flag can alter the
selected branch, so kept coverage must support reevaluation or miss.

[late.h](late.h) checks the saturating 0/1/2 state at each pixel against
the independent last-two-draw census. It counts exposure to speculative
work; it does not execute a new shader or prove slot-by-slot equivalence.
The trial walks all drawing interiors without tile culling. An
implementation may keep a sound tile cut to skip guaranteed-hidden work
because any such cut is no later than the invariant pixel reset. A
strong competing design first determines the last two edge draws and
the last opaque reset, then chooses a single path. Do not assume that a
smaller count of complex pixels justifies paying for both branches on
every first edge.
