# How much exposure can hide between empty poses?

**Look at the closing footprint, even though it has no sample weight.**
Given one rigid convex translation of projected area A, eight empty
left poses bound the missing pixel exposure by

    (1 + A − sqrt(1 + A²)) / 8.

If the close is empty too, the sharp area-only bound drops to

    A / (8(1 + A)).

For slower motion there is a much stronger direction-dependent bound.
In particular horizontal travel of at most one pixel per step cannot
hide any geometric exposure between two empty footprints. Diagonal
travel of just half a pixel on each axis can hide 1/192 of a shutter.
**Empty means zero area before occlusion**, not four empty lanes or
zero surviving winners.

These are continuous area-time integrals for a unit pixel, not frame
values, visibility at a particular instant or colour tolerances. Same
full shutter and left convention as the [translating owner](README.md).
Use real geometry; tangencies have zero area. No near clipping, shape
change, rotation, acceleration or per-pose resets. Motion may also
be measured relative to an identically translating unit window.

## One gap, not eight

Let P be the pixel and Q the initial owner. For fixed displacement v
per step, overlap at step coordinate z requires zv in P−Q (Minkowski
difference). With convex interiors, times of positive overlap form a
single interval. If every integer z=0,…,7 has zero area, all positive
mass lies in **one** gap, possibly (7,8]. A closing test distinguishes
a full traversal from an unfinished one. A visible hole punched in a
bigger silhouette need not have this property.

### Any direction and speed

Slice parallel to motion; at transverse coordinate y let the lengths
of P and Q be L and w. They integrate to 1 and A respectively. For
almost every slice the poses are disjoint in length. Let r be distance
travelled per step. Zero speed gives zero under the hypothesis.

- **Both ends empty.** A contributing slice must traverse the full
  L+w in the gap, hence r ≥ L+w. Its overlap integral averaged over
  that gap is Lw/r (each pixel point sees w of travel), at most
  Lw/(L+w). Integrate: ∫ Lw/(L+w) = 1 − ∫ L²/(L+w) ≤ 1 − 1/(1+A)
  by Cauchy–Schwarz. Take zero where both vanish.
- **Only the start empty.** Best case for a given r starts just
  touching the near side. Any delay removes nonnegative mass. Over
  travel q, overlap is the trapezoid that rises with unit slope,
  plateaus at min(L,w) then falls to zero at L+w. For the largest
  prefix average the endpoint height equals that average. It is on
  the falling edge: remaining area there is (L+w−r)²/2, so
  r(L+w−r) = Lw − (L+w−r)²/2. Thus r = sqrt(L²+w²) and the maximum
  average is L+w−sqrt(L²+w²). Zero-length slices contribute zero.
  Integrating and using ∫ ‖(L,w)‖ ≥ ‖(1,A)‖ gives the first bound.

Divide by eight for shutter units. Both maxima are attained by a
height-one, width-A band crossing horizontally: start flush in one
gap and move 1+A pixels to finish flush, or start flush at step 7
and move sqrt(1+A²) pixels. At A=3/4 these distances are 7/4 and
5/4; the answers are 3/56 and 1/16. A full pass at two pixels per
step gives 3/64, as in the fixture. A closing test that **finds**
overlap does not remove the tail or give it a new weight.

A speed-dependent cap, even without empty poses, is A D/(8r) where
D is the longest pixel chord parallel to travel (≤ sqrt(2)): each
material point spends at most D of travel inside. Use the smaller
valid bound. For r=2 horizontally this last cap is exact on the
fixture. An upper bound on area may replace A in these increasing
bounds; protect against underestimating the area or overestimating
speed. These are not finite-precision exclusion routines.

### Slow diagonal: a sharper exact bound with an empty close

Reflect axes so v=(a,b) with 0 ≤ a,b < 1. Use the owner's frame at
the start of the active gap. At fraction s of the gap the square is
P−sv, where P=[0,1]². Its area outside **both** endpoint squares lies
in just two corners:

    [−sa,0] × [1−b,1−sb]       and       [1−a,1−sa] × [−sb,0].

Each has area ab s(1−s). A convex owner disjoint in area from the
endpoints cannot occupy both. The segment joining interior points of
opposite corners lies inside [−a,1] × [−b,1] and crosses the open
vertical strip 0 < x < 1−a, which is filled from −b to 1 by the
interiors of the overlapping endpoint squares. That would give
positive endpoint area. Hence at most **ab/48** of a shutter can be
hidden. If either component is zero this vanishes (the axis-aligned
unit step follows by the full-chord argument too).

Sharp witness: Q=[−a,0] × [1−b,1] occupies the first entire corner
at each s. Take any one gap and extend that translation over the
shutter; all other poses are empty. For a=b=1/2 its peak is 1/16
and exposure 1/192. At a=b=7/8 it gives 49/3072. Arithmetic check:
with (8a,8b) = (1,1),(1,3),(2,4),(1,7),(3,6),(4,7),(6,7),(7,7),
directly intersected the moving rectangle with the square at s=j/8,
j=0…8. The composite Simpson weighted sum divided by 24 and then 8
matched ab/48 by integer cross multiplication in each case; the
overlap polynomial here is quadratic. This checks the witnesses,
not a numerical proof over other convex shapes.

## What can use this?

If swept candidates and a fixed linear translation are already known,
an axis-aligned enclosing box can certify the empty-pose premise cheaply:
intersect the two open step-coordinate intervals of positive box overlap,
handling a stationary axis directly. Four contact ratios for nonzero
components, a max/min intersection and an integer-in-interval check for
0…7; test 8 separately. A box hit at a sample makes this certificate
inconclusive, not evidence of a hit by the primitive. On the diagonal
rectangle above the box is exact. A looser box spanning both opposite
corners fails. No test of raster winners can replace this input:

- The static strip in [the control](README.md) has A=1/8 and four empty
  rays throughout, but exposure 1/8, larger than either empty-area cap.
- A white square filling the pixel behind a translating black comb
  of period one pixel, opaque width 1/8, translating one period per
  step, can hide **one fixed ray** at every step while revealing it
  for 7/8 of the shutter. For a whole pixel, use period 16, opaque
  width 2, aligned over the pixel at each pose and moving 16 per step.
  Every pixel point then sees white for 7/8. The square's geometric
  area was never zero. A depth winner list does not certify absence.

At a fixed lens coordinate the same reasoning applies to constant
depth with a fixed pupil shift. If *every* lens position satisfies
the empty-pose premise (e.g. a conservative footprint expanded by
the pupil offsets is disjoint), average the same bound over the pupil;
use A of the actual owner, not of the dilation. Pinhole emptiness is
not this premise; see [the off-axis witnesses](../lens_cover/README.md).

**Decision:** retain the caps for routing or error accounting where
motion and emptiness are already certified. For a flat unit contrast,
geometric exposure bounds missed linear signal. Multiply by a known
contrast bound for bounded shading; combine all candidates before
claiming a pixel budget. No threshold chosen. A small area alone
cannot justify pruning HDR glints, sharp occlusion changes, or any
work needed for the original point samples. No throughput inferred.
