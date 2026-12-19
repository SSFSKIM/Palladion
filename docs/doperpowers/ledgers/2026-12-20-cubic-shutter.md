# Which math animation can use a small shutter accumulator?

**Use resource bounds for the package trial.** Two workloads called
W-math have 2,337 paths apiece and different geometry ownership. The
archive exercise below is real CPU replay, but applying its numbers
to the N1 benchmark would predict savings where this code selects
the dense path. Keep both the input representation and the timing
of the eight positions in any comparison.

## What ran: generated outlines from the archive

Private controls on the line-only `4b3e49ad7` branch, separate from
the two native comparisons. At `54fd71e60`, release
`pld_motion_composite_test` passed 11 tests and failed all three new
ones: no local plan, e.g. zero instead of 480 row tiles for the first
blink. At `1ba06193f` the same target passed 16/16 including
[all five hull tests](../../../cpp/render/regions/tests/hull_test.cpp).
For the optional fifth test set `PLD_CUBIC_PDL` to a temporary copy
of `5197ba019:spikes/s1/data/W-math.pdl` (git blob
`9e1b17a5d48f3a7ee86a677a65faf3f1c14768b7`).
An ordinary test invocation without that file **skips** this result.

The [fixture](../../../cpp/render/regions/tests/cubic_lift.h) uses
eight consecutive recorded animation positions as one artificial
exposure at 1920×1080, dropping only zero-opacity draws. In 15 groups,
all 120 strip buffers from the serialized N1 descriptions matched
independent PDL playback via `StripBuffer::same_content`, including paints
and entities. No changed pixel outside the proposed tiles in any of
the 105 opening/later comparisons of the CPU mirror's four colour and
four sample-alpha floats. This checks inputs to the fold, not device
rounding, the final folded image, picking on device or elapsed time.

| Per group, eight positions | Active 8×8 tiles, sum over 15 | Mean run slot + maps, bytes |
|---|---:|---:|
| Full (also the old fallback) | 486,000 | 132,710,404 |
| Whole rows, all transformed controls | 309,600 | 84,753,600 |
| Guarded 64-wide columns × rows | 73,440 | 20,203,200 |

A nonempty local map costs 4 × (32,400 + active) bytes plus 4,096
bytes of storage per active group. These are logical sizes without
rounding, not peak residency. The actual changing tiles **before**
half packing by group were 490, 454, 426, 453, 392, 370, 323, 314, 334,
344, 379, 401, 440, 441, 468 (6,029). The 6,025 reported at
`3d86ba169:perf/c11/pq_incremental/mixed.md` are **after** half packing.
Neither oracle is available at planning time.

The [horizontal proof](../../../cpp/render/regions/src/composite.cpp#L27)
needs **both** Tier0Standard64 and Hybrid64, raster width ≤4096
and transformed controls within ±4096. The last two restrictions
bound the bit shifts and floating error, respectively. Other supported
Tier 0 cases retain full-width rows; unknown producers and changed
strokes, resources, header-relative draws or missing view bounds
take the full path. The map accounts for every pose, including a
transient returning to the opening value. It never suppresses strip
preparation, output writes, validation, opening picks or retries.

## What the package benchmark needs instead

[The N1 driver](../../../cpp/scene/tools/d19/chain.sh#L166) builds
[a synthetic scene](../../../cpp/ir/tests/py/bench_builder.py#L26).
Its opacity changes, not the path coordinates. The SDK writes PathData
resources and [the writer](../../../cpp/scene/src/writer.cpp#L387)
retains those references for whole untrimmed paths. These are Direct
fills with no view group and zero stroke width. A changing middle with
even one such resource fails the generated-path guard.

A comparison can use the [existing N1 open traversal](../../../cpp/scene/src/open.cpp#L103):
for Path2D nodes prepared as PathResource, match the **resource hash**
against the package-pinned path and its [local control extrema](../../../cpp/eval/src/scene.cpp#L735).
No change in eval, package format, draw hashes, or renderer access to
eval internals is necessary. Never bind a box by label, draw rank,
or the bounds of a node's subtree. Do not use the original path box
for a trimmed, displaced or newly generated replacement. A miss,
unverified association, non-finite conversion or stroke is not a proof
of absence. The index is an additional cost: a flat 32-byte digest
and four float extrema for each distinct path would cost up to
112,176 bytes here before indexing overhead. Compare with the cold
open and full execution without the index; don't parse resources or
build strips speculatively on a hit.

Narrow the extrema to binary32 **before** placement, as the path
reader narrows each control. With no contraction, each output coordinate
of the placed affine is monotone in each input separately (direction
set by its coefficient). Thus the four narrowed box corners evaluated
by the same float map enclose every mapped control, including under a
flip or shear. Applying a double world transform and rounding only the
result is a different operation. For changing paths include both old
and new boxes. Compare unmodified dense production and the plan at
`Worker::describe`'s actual instants, including frames where the live
list changes length; the archive cannot stand in for these.

**Source envelope, not a replay.** At 1080p the default eight-unit
height gives 135 pixels per unit. Even granting every outline in all
47 groups a change at once, the six baseline Y coordinates are
135, 270, 405, 540, 675 and 810. Radius ≤.07 plus .01 pixel of
rounding allowance gives half-open 8-row ranges [15,19), [32,35),
[49,52), [66,69), [83,86), [100,103). The extra .01 dominates
roundoff of the local coordinates (magnitude <6), exact integer
translations and float pixel scale in this unrotated fixture. That is
≤19 × 240 tiles or **18,825,600 bytes**. Even with the one-pixel X
guard, the leftmost possible edge is at least 409.54, after the first
six 64-wide columns. The farthest control is below 2170; the guarded
XY arm would need ≤19 × 192 tiles or **15,086,400 bytes**. These
bounds concern varying exposures if admitted; a held step already has
a different fast path. Neither says how often the arm wins.

## The stronger control changes what is worth optimizing

For **no view** and all eight overlay products already live, compare
a single ordered gather with the *same* locality proof, not a smaller
run against an intentionally dense gather. The [older dense experiment](2026-12-14-c12-execution-ceiling.md)
at `48ad0dd03` supplied the addresses. It did not use the cubic guard.
A gather needs no rank or inverse: a 32-bit word per eight rows covers
30 wide columns at 1080p. With no view the sample pointer is unused;
charge the mask as a declared read. Do not omit absent steps from
exposure time or deduplicate repeated positions. Opening IDs still
come from opening, regardless of colour reuse.

At A active pixels among P, each arm reads 16(P+7A) logical overlay
bytes. Seven run stores and seven reads add 14 × stride × A. On
the **archive** A averages 313,344. Per group this gives 349,028,352 B
at 64 bytes, 208,650,240 B at 32, or **68,272,128 B** with direct
consumption. This excludes mask traffic, production, admission, output,
and picking. A dense direct gather already costs only 265,420,800 B.
This is why reducing the run alone can lose. Do not manufacture
simultaneous residency: eight distinct 1080p products cost 265,420,800 B
vs 33,177,600 B for one genuinely recyclable product. A serial arm may
win on live memory instead. The [recycling rule](../../../cpp/graph/include/palladion/graph/exec.h#L411)
requires a whole write and actual last-use evidence; the overlay node
at `822ddea49` does not declare that property.

Keep **all four words** in the run equality test even with no view.
`a01804a2a:perf/pq_shot/overlay_fold.md` gives a discriminating
nonblack-background control: switching only the sample alphas between
two equal-colour records splits a 7-step run into 2 and 5 before an
opaque last step. The resulting binary32 rounding difference sends the
red code to 4 instead of 5 in the scalar model. Not a device result.
The 32-byte alternative stores raw, closed RGB and run length; the
fixed background comes from half precision, so at ≤8 equal additions
the original sum is representable in float. Preserve the division and
close order, not just the real-number mean.

## The archive's remaining gap: where a contour actually fills

**Refine large changing outlines only.** Archive geometry counts at
`1e7157b9c:perf/c11/pq_incremental/bands.tsv`, same 15 groups.
Going from 64 to 8 columns alone still reserves 59,404 groups. The
larger error is treating each long curved outline as one box.
Using per-primitive boxes and a winding test only on draws spanning
≥256 tiles in the ordinary 8×8 box gives 15,460 groups (4.36 MB mean
run + maps; 40.57 MB mean overlay reads). Applying it to every draw
saves just another 724 groups across the whole capture while raising
crossing events from 25,108 to 76,550. These smaller masks have
**not** passed the fresh exterior test. There is no reason to buy
a geometric clipping pass here either: intersecting control hulls
rather than control boxes with a row saved only 259 groups across
all 15 groups of the simple contour-envelope comparison.

A sufficient argument for the proposed gap test:

- Use a width-8 program or a producer with the standing width-neutral
  contract (D11 at `c16551c37`, [the CPU control](../../../cpp/render/tier0/tests/determinism_test.cpp#L58)).
  Apply that equivalence *per pose*. A 64-wide tile can switch between
  simple and complex kernels on a change far from this pixel. The fact
  that both contain a similar float expression isn't proof for arbitrary
  producer binaries. Without neutrality use the real dispatch width.
- For each changed fill mark the full control box of each primitive,
  start included, padded one pixel on **both** axes within the whole
  draw's bucket rows. Include implicit closing lines. At an unmarked
  column in a band, divide primitives into those whose padded X box
  lies entirely left and the rest. Any of the rest that intersects
  this band must lie entirely right. Thus every contributing chord of
  the first set has already supplied its winding delta; no delta of
  the second set can have reached this gap.
- At a fixed sample Y, the first set contributes the signed sum of
  `[end.y > Y] - [start.y > Y]` per primitive: the intermediate chord
  endpoints cancel, even on reversals, by the same half-open threshold
  on both incident pieces. In that sum all shared vertices cancel
  except transitions into or out of the left set. Such a vertex cannot
  be in the band: its incident non-left primitive shares its X, so
  cannot be entirely right, and would mark this column. Its Y is
  outside the band by the guard. The net is therefore constant at
  both bit-zero gap samples. One threshold inside the band suffices.
- Apply each such delta at the first column *after* the padded box,
  including column zero for off-left edges. Never combine windings
  across draws. Retain any gap with nonzero winding (odd for EvenOdd);
  a zero signed sum is zero in the bit-sliced counters as well.
  This relies on Hybrid64 gap selection, not floating area accumulation.
  Render retained regions with their full original input, not a crop.

A necessary negative: isolate node 915 at position 1 between blank
steps. Column 79 of band 111 is filled despite no edge there. All
186 such fill incidences in the archive are masked by other marks in
the aggregate union, so even a matching total would miss this bug.
Conversely node 963 at position 119 leaves columns [86,154) of band
83 empty. These distinguish a safe gap test from both an edge-only
shortcut and a full contour interval.
