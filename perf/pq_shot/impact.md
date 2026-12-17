# How much of a phase change actually reaches a pixel?

**Keep a lone drawing's eligible analytic coverage even when the
neighbouring pixel is complex. Do not switch estimators merely because a
tile cut moves.** This is a candidate quality change requiring its own
comparison, not a behaviour-preserving patch. A common mask estimate
removed the observed phase error at +1, but throws away analytic
accuracy. The geometric issue and the choice of algorithm are separate.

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

## Measured changes under integer panning

Private `69a2c1bf6`, runner `24a90a1e3` argument `ranked` (includes the
impact control), [raw results](impact.txt). **Correction:** supersedes
the RGB results at `67b314bd0`. That version resolved the original
colours at the edge draw before collecting the subsequent translucent
fills. Comparing against a freshly recomputed [ranked](ranked.md)
alternative exposed the error. Both now see the full paint stack, with
an assertion that the unchanged branches agree. F51 has 6,488 such
suffix blends on surviving single-edge pixels. This is a subset of
the 6,632 after the last reset while waiting for a possible second
edge: some of those get that second edge. No change to classification,
coverage or synthetic examples.
Linux GCC 11.4, standalone untimed numerical test, no production code
or device runs. Load initially refused; admitted on the next granted
turn. All checks passed, including both earlier 11 and 50 code witnesses
and exact independent lane replay of the two-population result. The
tabulated pixel statistic is the maximum **absolute** RGB channel
difference at corresponding coordinates after shifting the snapped
lines. No interpolation, final Y5 storage, tone mapping or video.

| W-illus-flat position | +1 x: pixels, >1, peak | +4 x: pixels, >1, peak | +(7,9): pixels, >1, peak |
|---|---:|---:|---:|
| 0 | 151, 19, 4 | 448, 52, 6 | 753, 80, 6 |
| 30 | 167, 19, 5 | 512, 63, 5 | 883, 92, 5 |
| 51 | 92, 11, 4 | 422, 55, 4 | 888, 97, 4 |

F51 +1 is the revealing negative. Of 2,532 classification changes,
only 277 are in the one-surviving-edge domain. Of those, only 92 made
a different RGB code. Expanded closed bins, half-open contact and open
contact with the original cut still produced 91 each. The pixel cut
gave zero by construction and changes the original f51 image at 2,935
pixels before any movement (237 by more than one code). It therefore
cannot inherit an existing key. Math f51 showed no RGB phase changes.

The requested mask-only control uses population as a Q16 alpha in
simple cells and the same mask in complex cells. All +1 x cases matched
exactly. Other tested shifts had at most one code of error, not a global
bound: the two arithmetic orders still differ. Forcing the comparison
at **all** 77,766 surviving one-edge pixels at f51, not just changed
classes, gave 18 one-code differences between simple and complex with
the same mask. Replacing the eligible open arc's area by population
instead would change 34,653 pixels against the simple-mask control,
5,537 by more than one code, max 8. Those numbers concern coverage
estimator choice, not pan artifacts.

The speculative single-pass classifier has a real cost. On f51 art
before any tile cut, 401,197 draw-pixels enter the provisional state.
127,009 are discarded directly on a later uniform opaque reset,
196,422 commit to complex (83,847 of these later reset), 77,766 remain
simple. There are 13,250 uniform translucent blends while pending. Even
if the provisional masked branch is cheap, **do not assume** these
additional evaluations beat a prepass. The 14,679,649 uniform
draw-pixels occurred in 224,616 horizontal runs; count masks and
runs separately. No additional eligibility pass was timed.

## Size of a per-pixel change inside a 4×4 mask tile

[lone.h](lone.h) approximates the **current** 4×4 multi-draw choice,
not G2's per-pixel choice. As in `cpp/render/tier0/src/strips.cpp`
at `9c77bf928`, mark a nonhorizontal segment's rows floor(top) to
ceil(bottom)−1 with x extents padded by 0.01 px; for a horizontal
segment mark floor(y) without padding. Once two distinct draws touch a
tile, count its pixels in which exactly one draw's boundary enters the
open interior, **before any cut**. This deliberately excludes a
single-draw tile using a mask only for self-overlap. Use the probe's
snapped tessellation and strict orientation, not the stock float
piece builder. Eligibility means the single open chain test above,
not the CPU builder's entire 4×4 analytic proof. An exact production
count may differ.

| Shot | Multi-draw tiles | Lone pixels | Eligible | One segment | Hidden eligible |
|---|---:|---:|---:|---:|---:|
| Math 51 | 330 | 381 | 360 | 319 | 83 |
| Flat 0 | 41,221 | 97,885 | 96,235 | 75,233 | 58,873 |
| Flat 30 | 40,948 | 97,287 | 95,655 | 74,909 | 59,654 |
| Flat 51 | 41,240 | 97,464 | 95,829 | 74,940 | 59,787 |

Histograms below include all eligible pixels. **Area** is the absolute
difference between rounded 8-bit coverage codes (Q16 area vs 64-lane
population). **RGB** replaces the special drawing's mask by Q16 area,
applied to the same uniform base and suffix. **Byte** rounds that
coverage to 8 bits and uses (fixed × byte + 127) / 255 in the same
calculation, as a candidate for a complex cell's ALPHA command. Hidden
eligible pixels have zero final RGB impact but still count for raw
coverage. These compare estimators, not against an independent vector
area oracle.

| Shot | Quantity | 0 | 1 | 2–4 | 5–8 | 9–16 | ≥17 | Peak |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| Math 51 | Area | 23 | 167 | 154 | 16 | 0 | 0 | 8 |
| | RGB | 132 | 116 | 102 | 10 | 0 | 0 | 7 |
| | Byte | 135 | 113 | 104 | 8 | 0 | 0 | 7 |
| Flat 0 | Area | 17,161 | 24,765 | 40,841 | 12,980 | 488 | 0 | 11 |
| | RGB | 79,489 | 14,445 | 2,252 | 49 | 0 | 0 | 8 |
| | Byte | 79,674 | 14,273 | 2,234 | 54 | 0 | 0 | 8 |
| Flat 30 | Area | 16,492 | 26,018 | 40,102 | 12,529 | 514 | 0 | 12 |
| | RGB | 79,540 | 14,030 | 2,015 | 70 | 0 | 0 | 8 |
| | Byte | 79,636 | 13,884 | 2,061 | 74 | 0 | 0 | 7 |
| Flat 51 | Area | 16,403 | 26,909 | 39,500 | 12,559 | 458 | 0 | 13 |
| | RGB | 79,946 | 13,718 | 2,111 | 54 | 0 | 0 | 7 |
| | Byte | 79,947 | 13,675 | 2,151 | 56 | 0 | 0 | 7 |

Of the eligible f51 art coverage comparisons 40,089 move up and 39,337
down. The bias is not one-sided. Keep the 64-lane point tests where
needed; analytic **area** is not a substitute for the labelled bits.
The current per-command opcode spans all four pixel rows, so this
count alone does not establish an encoding or a throughput win.

Raw log convention for RGB errors: nonzero / >1 / >4 / peak @ original
x,y. The five `err` groups are G2, expanded, half, open, pixel.
`vsPixel` compares G2 with the pixel alternative at the same shift;
`pop` compares corresponding pixels under G2 phase but with coverage
fixed to mask population on the simple path. `late` counts the
single-pass classification; `four` gives the histograms above.
