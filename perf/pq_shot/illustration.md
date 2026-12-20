# When is it safe to shade one lane?

Private CPU discriminator, not a renderer setting. The subject is the original
C11 illustration at 1920×1080. Each exposure samples **one** frame at its
eight authored instants. Neither adjacent pictures nor the known trajectory
select the moving draws.

The target is `pq-illustration-test` with `PLD_MOTION_ILLUSTRATION` pointing
to the built scene.pldn; `PLD_MOTION_HASH` optionally pins its verified key.
The full bridge and Worker checks live in [the driver](illustration_test.cpp).
[The producer](../c11/pq_incremental/n1/motion.cpp) handles contact and
class changes. These sources need the joint private tree, not the isolated
consumer checkout.

## Settle: avoid expansion first, then avoid unnecessary shading

`Authored.RankUnion` discovers moving ordinals after expanding every pose;
`Authored.Projected` projects subsets from the Worker before any full
snapshot or expansion. On admission the latter counts the full expansion
only as evidence. It still pays signature comparison, both temporary
sublists when cold, mobile expansion on every visit, static repair keys,
live exposure storage and opening labels. Refusal invalidates the donor
and pays ordinary production. The one-step closing never expands to eight.

The [spatial proof](motion_merge.inc) comes **after** class selection.
For each relevant stream and 64×4 header, mark the 4×4 cells touched by
anything except a full-cell FILL. Union the exclusions per pose. The rest
see the same ordered, position-independent operations on identical initial
state, including the four named point samples and opening ordinal. They
need one lane even in a complex cell. If every pose is uniform, a single
ordered fold also suffices. This is not a test of the final pixel colour.
The table dies before returning the borrowed sources. Its construction,
failed probes, full-sized fragment bank and potential loss on detailed
work are part of the comparison.

The advisor's CPU run of `457b06a18` on package prefix `9ae07be58cc0`
reported 37,888 → 192 expanded strokes, 2,316,368 → 1,447,223 replay sites
and 2,912,940 → 1,820,940 logical patch bytes across the four hot visits.
The proof read another 453,572 input bytes. These are counts, not time or
physical memory traffic. The broad flight was still 16,588,800 pixel-poses.

## Flight: no previous receiver assumed

`Authored.Flight` takes the complete expanded bridge, first on the broad
cut, then on the settle as a losing-case check against sparse projection.
[Rolling replay](illustration_band.cpp) consumes one row at a time.
Spatial alone processes every pose; temporal alone shades all sixteen
lanes of each representative. Joint uses both. The three arms share a
producer for the comparison, so subtract temporal discovery when assessing
the spatial control. No timing of the combined verification loop estimates
a candidate. Compare full geometry and producer state too, not just sites.

A run stretches across consecutive equivalent roles without any update.
For A,B,A the earlier A must still close before B, then start again.
Only interrupted representatives require a saved packed value. At most
four can recur in eight steps. On the first detailed pose, copy the complete
run and opening owner, not just the current colour. Earlier uniform runs
remain valid because the backdrop is constant. The same reasoning does
not give a proof for a textured or radiometrically varying 3D backdrop.

Each arm expands against fresh stock binary16 RGBA and all four point
alphas, run splits, display-linear float bits, encoded RGBA, tagged owner
and live pick, including a zero entity. The spatial control additionally
preserves stock fragment overflow counts. A temporal equivalence that
ignores an occluded prefix need not preserve that prefix's diagnostics.
Every band emits a bitmap and one or sixteen colour/ordinal pairs per
cell; the verifier decodes against the stock picture. Count the opening
label map once plus full receiver storage. The post-equality control
inspects words and owners only after all shading. Neither is a codec size.

## What displaced the first flight comparison

On position 200 of the same package, `7d1c1dfd3` recorded 726,652
adjacent matches but only 51 returns after an interruption. Replaying
those returns costs 681 extra pixel-poses. Test only the neighbouring
step and stop on the first unequal coverage word; the terminal-only
alternative misses too many coincident boundaries on position 274.
The `666d7d5ed` comparison prices all three and a reverse index:

* For each wanted pose in a 64×4 header, keep a bit per intersecting
  command in each 4×4 cell. Discover backwards, execute in increasing
  bit order. Retire a cell behind its last full opaque FILL; the class
  is still the global one. If an older prefix might matter outside the
  last 64 commands, the ordinary scan remains available for that cell.
* The wide arm consumes a 16-bit mask of wanted cells per pose and
  header instead of eight role IDs per cell. Do not even initialize
  incidence storage for cells served by the preceding pose. The test
  regenerates every decision with an independent scalar walk.
* Simple pixels initialize only float colour. In complex cells one
  fixed colour owns all samples until a nonempty, nonfull mask. Before
  that mask initialize the remaining slots, preserving slot numbering
  and the stock split and overflow rules. Never merge equal colours
  afterwards: their histories can affect the next overflow.

The advisor's `2b1127a18` comparison including `bb4320d49` reports
3,331,598 sites and 6,672,684 applications at 200, the same with and
without wide discovery. Named discovery + source + index I/O fell from
137,522,104 to 99,935,984 B. Separate initialization of mask and colour
arrays fell from 533,055,680 to 121,038,480 B. Do not add these as a
bandwidth estimate: the latter can be register writes, and the bank's
reserved size did not shrink.

## Rejecting geometry before making the outline

`Authored.GatedFlight` keeps the snapshot, not the expanded bridge, on
the candidate input path. Gate opens before any eager expansion and rolls
after the input bytes have expired. [Independent evidence](illustration_gate.inc)
compares its schedule against the full device outline, then checks each
row's global class, ordered span, paint and payload against tagged stock
strips, including commands that cannot affect the final picture. The
same wide receiver verifies the image and picks from the original labels.

The control hull targets this precise strip builder, not arbitrary
image filters. Include a horizontal tangent at y=0 even when coverage
is zero: it can change the representation of a neighbouring edge.
A diagonal square cap and acute miter can both reach farther than
half the width. `GateReach.*` exercises them as eager fallbacks and
checks round strokes with closure, direction reversal, caps and
subpixel boundary contact. A larger filter or different stroker would
need a fresh reach proof. Price the control scan, expansion, deferred
inputs, reschedules, live geometry and label table; the extra stock
strips, eager paths and tagged rerun are verification only.

For horizontal rejection the gate needs the **entire** closed outline
beyond one side, including the sweep's 0.01 px piece guard. At the left
edge, all deltas of such an outline apply together at column zero and
their signed crossings cancel per sample in the Hybrid64 integer winding.
Dropping only a leg can instead remove a fill across the whole width.
The mixed probe covers both cases and actual near-edge class changes
on either side. On real input every rejected outline whose stock hull
reaches a strip must independently clear a horizontal margin of 0.02 px.

Keep the ordinary broad route unless joint wins after charging discovery,
source walks, saved values, construction, packet and receiver costs. No
production chooser or device implementation is changed by this witness.

## Isolated geometric cuts: what the extra record can and cannot do

`Cut.*` uses both original packages: `PLD_MOTION_ILLUSTRATION` (200 and
274) and `PLD_MOTION_LINEARITY` (535, 575, 605, 978, 1010). The existing
hash variables pin those packages. Each position contributes all of its
distinctly submitted poses; counts are visits, not unique geometry.
`CutWire.*` exercises transport separately. All are CPU-only tests in
`pq-illustration-test`.

Read [the scan](../c11/pq_incremental/n1/motion_cut_detail.h) as a side
channel. Its oriented line and opacity describe continuous ink after
flattening. They **do not** replace stock packed area, the four point
fields, opening pick or the stock run key. At equal packed values, two
different cuts can leave different portions of a contrast edge visible.
An alternative resolve using that information must distinguish those
cuts even across a return. Conversely, a geometric sample can miss by
less than a rounding unit and stock can still classify it as covered.

[The census](illustration_cut.inc) checks every strip operand and every
claimed crossing against independently clipped geometry and signed ray
tests, including other draws covering the pixel without local edges.
The geometry oracle is deliberately expensive. Its copies, sorted
exact-key dictionaries and cold verification tape are not production
work. The per-row packets, in contrast, are actually encoded, including
empty rows. Their bytes are **in addition to** stock; `stock_B` covers
tile headers, commands and data, not a complete output image.

[The point audit](illustration_points.inc) resolves three separate
questions on the same emitted stream, without filtering it:

* Which side contains a standard sample according to the line? Exact
  ties are reported separately. To inspect the stock decision, order
  endpoints by height, start from the nearer endpoint used by
  `make_pieces`, apply the near/far evaluation and strict column test,
  then interpret the result with the original ink orientation. Compare
  with the actual command bit (or implicit FILL/absence) and packed
  alpha. `rounded_ties` counts non-ties landing exactly on the stock
  threshold. `direct_vs_stock` asks whether always evaluating in double
  **before** narrowing to float would give the same point bit.
* How expensive would stronger admission be? `disputes` counts pixels,
  not taps. `if_proximity_drop` counts cuts with a tap within 1/1024 px
  of the line; this is a measured heuristic, not a certified error bound.
  A one-pixel diagram rule can lose both edges along its entire length.
  `if_q8_or_point_drop` additionally withholds cases where ideal area
  rounded to a byte and multiplied by the paint fails to reproduce the
  packed colour. This includes MASK results, not just integration error.
* Is a geometric cut useful even when its stock appearance is clear or
  full? Keep those in `eligible/candidates` (contact yield). To measure
  reach among strictly partial stock alpha values instead, use
  `eligible_partial/stock_partial`. Translucent interiors can contribute
  to that denominator without any geometric cut.

## Full transmission witness

`Film.Flight` and `Film.Zoom` in `pq-illustration-test` require the same
package paths **and hashes** as above and a fresh `PLD_CUT_EXPORT`
directory. They write `film200` and `film535` for the same-host CPU
experiment. `Film.*:Reduction.*` also covers synthetic geometry and
classification. The sample is one address per 128 raster pixels,
**before** requiring any cut: 16,200 sites × two frames × eight poses
per pair. The old StockPair subset is a cross-check, not the population.

[The arrangement](film_geometry.h) represents the transmission of the
flattened paints, not what the stock masks happened to sample. It splits
on the supporting line of each finite leg entering the open square.
Extending a leg can add cells but cannot change a winding inside one:
every actual boundary in the square lies on a support. A half-open ray
through each convex interior reads the entire draw's row, including
off-pixel crossings. Multiply by `1−opacity` once for a filled draw,
regardless of winding magnitude. Keep all faces, even under an opaque
layer. Thus `legs` counts actual contacts, not plane splits; `whole`
counts draws filling all positive-area faces, even with internal seams.

[The export](film_driver.cpp) keeps packed Y5 and entity from a separate
full resolve. A zero-transmission partition can coexist with nonopaque
packed alpha; it has no positive backdrop mass to normalize. An
`Uncertain` step with cells still has a full oracle; one **without**
cells is an arrangement failure, billed in `missing`, never evidence
for a clear pixel. `sum_T`, `sum_xT`, `sum_yT` sum raw integrals over
successful steps, with pixel-local coordinates; `area_firsts_defect`
checks unweighted totals against (1, ½, ½) before and after narrowing.
The [reducer](../c11/pq_incremental/n1/motion_transmission.h) tests
all face vertices, not just those three moments. Neither the expanded
cell count nor the size of this oracle exchange estimates the cost of
a production screen hint.
