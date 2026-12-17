# When a one-pixel pan can change the antialiasing rule

**An integer pan in the future G2 model can move a straight edge by
11 codes and an eight-segment monotone arc by 50 codes in corresponding
pixels.** These are constructed lower bounds with no sample ties. The
effect was rare in two real geometries: no pre-cut class change on one,
one or two on the other. This is not a measured production artifact.

This is about the proposed G2 pixel classifier, **not** the current
Hybrid64 4×4 implementation. The [cursor study](cursor.md) assumed all
masks. The missing hybrid condition cannot in general be restored from
sample counts or even from the complete 64-bit mask of every drawing
alone. Whether an edge touching a pixel participates also depends on
the position of the **16×16 tile grid**, before any rounding question.

## What the spike actually computes

Private source `5bbf22547:spikes/tier0n/g2/`, grid 2^-10. In
`src/model.cpp:486–498` and `shaders/g2_geom.slang:214–233` the first
tile row is floor(min_y / tile_height); for each intersected tile row
the first column is floor(min_x_in_closed_tile_band / tile_width).
The last indices are floors too. Thus the rectangle of **assigned**
tiles does not include a predecessor touched only at the lower-coordinate
end. A comment calling this all closed boxes overstates it. Once assigned,
the pixel contact test **is** closed, in `src/model.cpp:718–730` and
`shaders/g2_fine.slang:396–430`. Two distinct touching draw entries
after the opaque cut force masks even if one draw covers zero samples.
A simple lone arc instead integrates analytic area. The CPU and shader
sources agree on these conditions; this was not a run of either binary.

Consider two opaque, axis-aligned rectangles on black. The white one
covers x=1 to 15+249/1024 and the black one x=16 to 18. Both span y=1 to
14. Pixel (15,7) is in tile column 0. The black draw begins in tile
column 1 and does not affect the classification. Only the rightmost
edge of the white rectangle meets this pixel. Its area gives 249/1024
or code 62. Translate both drawings and the queried pixel by +1 in x.
The black edge now at x=17 is in tile column 1 **with** pixel (16,7),
so the same closed contact turns the pixel complex. The white draw
covers 16/64 samples, code 64. The black draw covers none. No occlusion,
fragment overflow, arithmetic precision switch or change to local
geometry is required. The four named bits are unchanged. With 263/1024
instead, all the sample bits are the same yet the analytic code is 65.

## What a different schedule would have to preserve

Given a global closed segment-pixel contact, there are just two ways
the pixel's tile may not contain that segment in its list, absent
additional clipping or culling:

* The pixel ends a tile row and the segment **begins** at its bottom y.
* The pixel ends a tile column and the minimum segment x within the
  **whole tile row** is its right boundary.

Those are the only possible failures because all other overlaps give
the same floor bin or an earlier one, and the upper end is inclusive.
In particular, a row-local test for the minimum x would be wrong on
a sloping line that just touches the pixel's top-right corner and
already passed through the tile in earlier rows.

The [probe](phase.cpp) enumerates closed pixel contacts row-first,
applying those two exceptions, then compares each segment's entire list
against tile-first floor binning and an independent separating-axis
intersection test. For the PDL rows use the first study's flattened
and snapped inputs, translated **after** snapping. Compare a moving
crop on an unbounded plane so clipping isn't a source of differences.
No opaque cut, no output-colour inference for those rows: these are
geometric incidence and **pre-cut** class counts. The isolated rectangle
and arc witnesses have no opaque uniform tile cut, and their colour
difference is computed analytically.

## Searching for a larger witness

[arc.h](arc.h) constructs a white contour bounded on the left by an
open chain in pixel-local grid units from y=−1 to 1025 with x strictly
inside (0,1024). Intermediate joints lie inside the pixel, y strictly
increases and the chain closes **outside** the pixel to the right at
x=2048. It therefore satisfies the open-chain, weak-monotonicity,
joint and no-fold checks at `src/model.cpp:755–817` and the shader's
`arc_lanes`. A second, black rectangle begins exactly at the pixel's
right boundary and ends two pixels farther right, spanning well past
the row above and below. The test checks the translated classification
for all 16 x phases and the return after +16. Sum right-of-edge area
parts with G2's float operations and Q16 rounding, reject any segment
more than one Q16 unit away from its double-precision trapezoid, and
compare with actual signed winding of both closed contours at all 64
samples. This isolates choice of antialiasing, not numerical instability.

The straight search visits all 1,023² interior x endpoint pairs at the
two fixed y levels. For up to eight segments the candidate joints are
pattern positions and their ±1 grid-unit neighbors; endpoint x values
are 1 mod 8. Dynamic programming maximizes signed area minus sample
population (and the reverse), with a second search forbidding all sample
ties. It optimizes the Q16 discrepancy, then reports rounded 8-bit codes.
An attained discrepancy is a **lower bound** on the largest constructible
error, not a universal bound on the classifier or a frequency prediction.

## Results

Private `9f3da3f51`, [runner](README.md) argument `phase`, GCC 11.4
single CPU process without engine sources. The initial load check
refused; on a new turn all comparisons passed. Reproduction coordinates
in **1/1024 px relative to pixel (15,7)** on a 32×16 canvas. Draw white
on black. For each example below close via (2048,1025), (2048,−1) to
the start. Then draw an opaque black rectangle x=1024..3072,
y=−2048..2048. Translate both by one pixel horizontally; compare the
pixel at (16,7) to the original at (15,7).

* Straight (144,−1) → (349,1025). Analytic area 49,760/65,536; 46/64
  white samples. Code **194 → 183**, no ties.
* Open monotone chain (937,−1), (71,200), (695,376), (183,440),
  (985,535), (231,584), (745,745), (199,872), (881,1025).
  Analytic area 34,200/65,536; 46/64 white samples. Code **133 → 183**,
  no ties. The symmetric sign of error is also attainable, **134 → 84**,
  last strict arc in the log.

With opaque white over black, Q24 scaling by Q16 area and taking an
integer population mean are exact, and the final 255 multiplication
is representable for these values, so this is not a float tie or a
tone-mapping difference. Phase 0 uses the simple rule, 1 through 15
use the complex rule, and 16 returns to the original. The short
rectangle variant checks both signs of a lateral shift in coverage
within one sampling gap. The independent slope fixture rules out
clipping by just the single scanline.

For W-math and W-illus-flat at f51, 1920×1080, the two segment-contact
algorithms agreed for each shift. The latter had 1,783,641 closed
contacts. At original phase 85 of those are omitted but only one
pixel's complexity flag differs from global closed classification.
Going from the original phase to +1 or +4 horizontally flips one
pre-cut class; (7,9) flips two. The +16,+16 comparison returned to the
original for both workloads. These results do **not** lower-bound the
frequency of final image errors: the opaque cut can hide the difference
or cause another, and a changed classifier needn't change a code.

The [post-cut study](cut.md) found that the rare pre-cut changes here
**understate** the number of affected class decisions in parallax by
orders of magnitude. Preserving the existing result requires both the contact rule and
the original opaque-cut semantics. A different policy should make
the picture independent of scheduling boundaries, not merely allow
one or two codes. Consider contacts with the pixel interior rather
than zero-area touches for **eligibility**, keeping any segments
needed for winding, and separate the decision from tile-local opaque
elision. A change requires a new contract decision and comparison,
not silent cache substitution or a relaxed tolerance.

```
edge=249 hits=16 point=4 analytic=62 mask=64 codes=62,64,64,64,64,64,64,64,64,64,64,64,64,64,64,64,62,
edge=263 hits=16 point=4 analytic=65 mask=64 codes=65,64,64,64,64,64,64,64,64,64,64,64,64,64,64,64,65,
straight area=49760 hits=46 ties=0 codes=194/183 delta=11 vertices=144:-1 349:1025
strict-straight area=49760 hits=46 ties=0 codes=194/183 delta=11 vertices=144:-1 349:1025
arc area=34200 hits=46 ties=0 codes=133/183 delta=50 vertices=937:-1 71:200 695:376 183:440 985:535 231:584 745:745 199:872 881:1025
arc area=34560 hits=21 ties=4 codes=134/84 delta=50 vertices=49:-1 792:168 71:201 952:328 103:503 840:664 119:775 760:856 289:1025
strict-arc area=34200 hits=46 ties=0 codes=133/183 delta=50 vertices=937:-1 71:200 695:376 183:440 985:535 231:584 745:745 199:872 881:1025
strict-arc area=34529 hits=21 ties=0 codes=134/84 delta=50 vertices=49:-1 793:168 71:201 953:328 103:503 841:664 119:775 761:856 289:1025
math shift=0,0 edges=5946 bins=6940 tests=220352 closed=21752 omittedY=0 omittedX=0 countDiff=0 closedClassDiff=0 complex=1582 changedClass=0
math shift=1,0 edges=5946 bins=6948 tests=220768 closed=21752 omittedY=0 omittedX=0 countDiff=0 closedClassDiff=0 complex=1582 changedClass=0
math shift=4,0 edges=5946 bins=6952 tests=220768 closed=21752 omittedY=0 omittedX=0 countDiff=0 closedClassDiff=0 complex=1582 changedClass=0
math shift=0,1 edges=5946 bins=6912 tests=220448 closed=21752 omittedY=0 omittedX=0 countDiff=0 closedClassDiff=0 complex=1582 changedClass=0
math shift=7,9 edges=5946 bins=6980 tests=221136 closed=21752 omittedY=2 omittedX=0 countDiff=0 closedClassDiff=0 complex=1582 changedClass=0
math shift=16,16 edges=5946 bins=6940 tests=220352 closed=21752 omittedY=0 omittedX=0 countDiff=0 closedClassDiff=0 complex=1582 changedClass=0
parallax shift=0,0 edges=674742 bins=683666 tests=20148288 closed=1783641 omittedY=54 omittedX=31 countDiff=1 closedClassDiff=1 complex=202723 changedClass=0
parallax shift=1,0 edges=674742 bins=685884 tests=20159470 closed=1783641 omittedY=54 omittedX=25 countDiff=0 closedClassDiff=0 complex=202724 changedClass=1
parallax shift=4,0 edges=674742 bins=686920 tests=20150736 closed=1783641 omittedY=54 omittedX=25 countDiff=0 closedClassDiff=0 complex=202724 changedClass=1
parallax shift=0,1 edges=674742 bins=683123 tests=20149984 closed=1783641 omittedY=33 omittedX=31 countDiff=3 closedClassDiff=1 complex=202723 changedClass=0
parallax shift=7,9 edges=674742 bins=687938 tests=20138778 closed=1783641 omittedY=36 omittedX=31 countDiff=2 closedClassDiff=1 complex=202723 changedClass=2
parallax shift=16,16 edges=674742 bins=683666 tests=20148288 closed=1783641 omittedY=54 omittedX=31 countDiff=1 closedClassDiff=1 complex=202723 changedClass=0
```
