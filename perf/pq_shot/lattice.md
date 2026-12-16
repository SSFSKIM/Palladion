# Compiling the sample lattice rather than the drawing

**The lookup is exact in the tested integer domain. The open question is
whether it pays to change the scheduling unit.** On heavy illustration at
1080p, the directed sample tests after y clipping fall from 50.84M to 3.08M.
That buys room for a very different executor; it is not a 16× speed claim.
The real costs include 1.59M table probes, 5.31M bit-plane updates, setup
and a long tail of crowded cells. Stop tuning the table in isolation.

[The actor field](actors.md) needed precompiled geometry and still had one
signed change stream per draw. Can we instead make a word, not a sample,
the unit of the inner loop? A reduced sample count alone isn't enough:
`5bbf22547:spikes/tier0n/notes/g2.md` describes a Metal probe where testing
16 instead of 64 saved less than 0.8 ms because the subgroup per pixel
still walked the segments. A word-at-a-time alternative should let a lane
walk its own pixel rather than having 32 lanes walk that pixel together.
It must pay for divergent walk lengths, full mask arithmetic and lookup
traffic. This is **not** a device benchmark.

## Domain

Standalone [lattice.cpp](lattice.cpp). Compare the **signed contributions**
of all incident snapped segments at the S1 pattern including all four named
locations. Match the predicates of `5bbf22547:spikes/tier0n/g2/shaders/`
(`g2_common.slang` right_of and in_rows; `g2_fine.slang` at_sample and
at_corner): strict positive cross product on the top-oriented edge in a
half-open y interval, plus corner corrections. Unlike the previous studies,
horizontal equality does **not** count here. Screen placement before
snapping to 2^-10. The tessellator is still the probe's. No substitution
for engine keys, and no claim about device execution.

Use every closed segment-pixel incidence before analytic shortcut selection
or visibility: enumerate the inclusive row span, clip x to the row as
integer numerators over dy, then enumerate the closed interval of pixel
columns. Horizontal and degenerate segments included. Sort by draw and
pixel. This is an overquery relative to a renderer that requests masks
only for complex or ambiguous cells. It is not measured G2 request volume.
No claim of matching another incidence generator, corner baseline, analytic
coverage, classification, full winding resolve, colour or video. All arms
share this list. The question is conditional on being given that list.

## One exact lookup with residual work

Write the signed predicate as
`C + (sx - 512) dy - (sy - 512) dx > 0`, C the cross product at pixel
centre in grid units. Let D = max(|dx|,dy) on a nonhorizontal edge.
Divide by D. One direction coefficient becomes ±1. Bin the other into
intervals of width 1/8 and C/D into intervals of width 32. Three charts:
y-dominant (16 direction bins), positive or negative x-dominant (8 each).
For every direction and centre cell retain two 64-bit masks: definitely
positive, and uncertain. Bounds are affine in both variables; take both
extrema, expanding the centre bin by one grid unit on each side. Exact
intersections cost one strict test per **uncertain lane in the edge's y
range**. All other bits are fixed. A 32 × 64 × 16-byte table (32 KiB);
131,072 interval classifications per pattern. No runtime construction
per actor or shutter sample.

For |C| ≥ 1024 D the centre alone settles the pattern. Otherwise form the
centre bin by multiply and shift with R = floor(2^p / D), p =
14 + bit_width(D). The pre-floor approximation is within
1024 D / 2^p < 1/16 grid unit, covered by the one-unit expansion. D < 2^26
in this model, so the product fits signed 64 bits. One reciprocal setup
and one minor-component division per nondegenerate segment (the model
also constructs entries it never queries). Dynamic pattern edits invalidate
the table, not just the current cell. No tolerance on boundary decisions.

Controls: independent directed-endpoint scalar determinants on every
lane, and binary search in the [angular table](directions.h) with the
same strict inequality. Add the row-masked side word with orientation
sign; subtract the top-left corner term and add endpoint terms on y
suffix masks. Check the bit planes of the aggregate against the signed
scalar sum for all lanes modulo a power of two larger than the maximum
magnitude 4m for m incidences. This checks the correction **delta**.
A full nonzero-fill implementation must include the baseline in its bit
budget, or test equality of the recovered signed delta to minus the
baseline. Even-odd needs only parity.

## Measurement

Private `7dd76d6cd`, Linux single-process GCC 11.4 numerical model, argument
`lattice` in the [first trial's runner](README.md). All comparisons passed,
including offsets −1, 0, +1 about lines through every pattern location at
chart boundaries, extreme slopes and coordinate differences (4,032 tests,
1,504 sample ties). On W-illus-flat f51 at 1080p alone, 9,292 active ties;
strictness is material. Earlier probes used “first column ≥ crossing”
inclusive of equality. The two conventions do not share a key.

The hard comparator isn't 64 scalar tests per incidence. Row clipping by
itself drops the 1080 illustration row from 114.64M to 50.84M. Exact
angular search needs 9.60M tests plus 6.91M comparisons to assign direction
IDs in this moving, newly snapped geometry. A native baseline would test
two lanes per invocation and may vectorize. For the field charge two
direction setup divisions per segment as above, the centre test and a
multiply-shift per nontrivial incidence, 25,366,224 logical table bytes
before caching at 1080, and signed mask updates (including their carry
dependencies). The largest observed retest population of eight is not a
hard limit: all uncertain bits are always checked. A change to pattern,
grid or precision needs its own coverage proof.

For equally ordered batches of 32 nonempty draw-pixels, charge the longest
segment walk in the batch, then at each ordinal the largest residual count
among active walkers. Those maxima cost 11,814,400 retest lane slots at
1080p, 2,695,584 on the 320-wide query and 21,456,288 at 4K, assuming
lockstep loops. Compaction and queuing are not free here: these are
contiguous batches across draw boundaries, not the actual G2 groupings.
At 320 wide one draw-pixel had 233 segments; a per-pixel word walker is
not a sensible unconditional path. The dispatch comparison should retain
subgroups on heavy cells and include the price of finding and separating
those cells. No dispatch, timing, allocator or end-to-end claim.

The counts below include the angular control's lookup setup and the field
diagnostics in one process. `cells` counts nonempty (draw,pixel) pairs;
`over8` is their crowded subset; `eligible` counts y-active lanes, `zero`
field requests with zero residual tests, `iterations` the sum of the
batch maxima and `carries` the number of 64-bit plane updates, not waves.

```
boundary=4032 exactTies=1504
w=1920 f=51 draws=68 segments=6003 cells=14894 incidences=21810 over8=0 maxEdges=6 full=1395840 eligible=585132 ties=597
fieldB=32768 lookups=16500 zero=2838 retests=34000 maxRetests=7 angular=99932 angleSetup=60076 adds=22720 carries=55484
waves=466 iterations=1290 retestIterations=4034 unoccupiedSlots=19470 retestSlots=129088
w=1920 f=51 draws=10055 segments=683083 cells=1092451 incidences=1791311 over8=14329 maxEdges=87 full=114643904 eligible=50843633 ties=9292
fieldB=32768 lookups=1585389 zero=333526 retests=3084455 maxRetests=8 angular=9599706 angleSetup=6914344 adds=1949509 carries=5311332
waves=34140 iterations=119860 retestIterations=369200 unoccupiedSlots=2044209 retestSlots=11814400
w=320 f=17 draws=10055 segments=332737 cells=171449 incidences=497002 over8=8575 maxEdges=233 full=31808128 eligible=7518624 ties=1487
fieldB=32768 lookups=424202 zero=166922 retests=501346 maxRetests=8 angular=2562952 angleSetup=3256021 adds=446832 carries=1455440
waves=5358 iterations=45979 retestIterations=84237 unoccupiedSlots=974326 retestSlots=2695584
w=3840 f=17 draws=10055 segments=919146 cells=2208185 incidences=3169999 over8=11560 maxEdges=52 full=202879936 eligible=105219082 ties=15725
fieldB=32768 lookups=2800097 zero=473124 retests=6184519 maxRetests=8 angular=16966574 angleSetup=9363850 adds=3573751 carries=9123192
waves=69006 iterations=191533 retestIterations=670509 unoccupiedSlots=2959057 retestSlots=21456288
peakKiB=16956
```
