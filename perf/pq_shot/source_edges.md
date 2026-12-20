# Direct transmission from the 2D source

**Reuse earlier than the finished pixel.** On both moving pairs, a
predictor retaining the previous signed fan list at the same address
reused **none** of the 5,608 boundary records. It could reach across
intervening constant and zero poses. That is a result for bit-identical
ordered lists in the current representation, not evidence against
reusing source geometry, moving a donor, or exploiting long holds.

## What the sender knows

[Beam](beam_source_test.cpp) takes original display lists and a fresh
ordinary CPU strip resolve. It samples one address per 128 display
pixels before seeing any values. The two pairs are illustration 200–201
and linearity 535–536 at 1920×1080, 16,200 sites × two frames × eight
poses each. All steps carry the stock colour, area alpha, four point
alphas and entity. Independent geometry describes the transmission of
**flattened** paints, not the coverage actually quantized by Hybrid64.

For each draw containing a point, multiply transmission by one minus
its opacity, once even if the winding magnitude exceeds one. A uniform
positive factor cancels when normalizing transmitted backdrop weights.
Zero is distinct: normalization would be undefined. A varying field is
sent at raw scale as weighted oriented triangles; the point samples,
packed alpha, ownership and legacy cut acceptance never decide its type.

[The producer](source_edges.h) needs no arrangement of polygon faces:

* Keep whole-pixel attenuation and finite legs entering the open pixel.
  Exact collinears share a support but keep their separate extents.
  Split at endpoints and actual finite meetings, including square walls.
  For each covered interval between splits, take the two limiting
  windings by a half-open ray with symbolic normal displacement. A
  numeric offset could jump over a thin region. Distant row crossings
  matter even with no local contact.
* A nonzero difference of the two transmission limits is a jump.
  Conversely, if every interior jump vanishes, a path between any two
  face interiors avoiding the finite vertex set preserves transmission.
  The constant case therefore needs no wall sweep. An opaque interior
  alone also suffices to terminate the product at zero.
* Close a varying field against exterior zero. Each directed interval
  contributes a triangle from the local origin with weight
  `T_left − T_right`. This is the sum of the weighted boundaries of
  all regions: internal edges cancel except for their jumps. Swap
  endpoints **and** negate weight to make a clockwise fan positive in
  orientation. A radial interval has zero fan area but may be the only
  jump, so classification precedes its removal. The synthetic diagonal
  control covers this even though neither measured pair needed it.

Numerically ambiguous cases fail this trial, not a fallback to constant.
The producer uses long double predicates and binary64 output; this is
not an exact-arithmetic guarantee or a device implementation. Time can
still grow quadratically in local pair checks, with additional row scans
for interval limits. Avoiding polygon faces does not bound dense overlap.

## What was paid

[Direct receipt](../../docs/doperpowers/ledgers/2026-12-20-classroom-joint/direct.counts),
`beamSource` and the matching `beamEncode`/`beamSaved` rows (not the
codec control or the separate sector run). These are pair totals.

| Work or output | Illustration | Linearity |
|---|---:|---:|
| Nonempty nontransparent draws submitted | 35,472 | 256 |
| Flattened segments / row-bin entries | 2,241,206 / 3,368,473 | 28,468 / 131,852 |
| Sample-column bounds tests | 13,428,360 | 724,200 |
| Paint-row visits / segments examined | 401,625 / 1,282,240 | 362,643 / 1,178,149 |
| Open legs / span-pair tests | 9,766 / 22,306 | 2,180 / 8,825 |
| Covered intervals incl. walls / ray tests | 27,027 / 712,314 | 13,864 / 631,837 |
| Zero / constant / boundary | 123,810 / 131,732 / 3,658 | 3,681 / 253,569 / 1,950 |
| Boundary with packed opaque / clear alpha | 139 / 133 | 55 / 34 |
| Signed fans / peak per step | 10,141 / 6 | 4,903 / 6 |
| Encoded geometry / explicit extra tags (B) | 96,276 / 2,108 | 38,948 / 4,140 |
| Complete file incl. stock and framing (B) | 416,281 | 137,767 |

[Sampling](source_edges_sample.h) is an extra flatten and row scan
**on top of** expansion and the full stock render. Pair tests exclude
support grouping and sorting; ray tests count examined row segments,
not elapsed work. Explicit tags exclude the shared mode byte per site.
All 15,044 fans were produced and encoded, including opaque cases.
[Guarded playback](../../docs/doperpowers/ledgers/2026-12-20-classroom-joint/DIRECT.md)
conditioned only 579 + 358 poses, but saved neither source work nor
bytes. No multiplier converts these counts to full-frame throughput:
flattening is already whole-list, the queries are sparse, and output
density changes with the scene.

## What to test for motion

First measure reuse of **unchanged flattened inputs and strip-local
crossing data**, separately from reuse of final pixel fans. Compare
warm consecutive poses and frame boundaries against fresh production.
Count discovery, resident bytes, invalidated old and new spans, rebuilt
intersections, stock work, and output bytes. A moving contour can
change winding far from its local legs; preserving an untouched edge
alone does not preserve either side's transmission. Compare the complete
ordered stock records and the independently reconstructed field,
including never-certified, clear and hidden cases. A colour-only edit
with unchanged opacity can leave transmission reusable while still
changing stock. A camera or lighting edit can invalidate consumer work
without changing any overlay inputs.

For reproduction, `pq-illustration-test` uses the original package and
hash variables described in [illustration.md](illustration.md).
`Beam.*` writes fresh `beam200` and `beam535` in `PLD_CUT_EXPORT`;
it never reads film files. `Film.*` writes the independent reference
pair; `Direct.*` checks the source against that reference, including
cell interiors and area and first moments. Use the same packet codec at
both ends. These private CPU checks do not change the rendering contract.

## First actual motion edit: borrow the selected legs

The [lift revision](../../docs/doperpowers/ledgers/2026-12-20-classroom-joint/revision.counts)
changes APPROACH_LIFT from 35 to 105 on illustration 200–201.
[History](beam_history.h) consumes the selected current draws, their
already flattened LocalRows items and the 64×4 packed stock resolve
synchronously. It never sees the donor, reference, or edited final
picture. Stock's compact offsets index the colour, point and entity
planes; transmission still uses **original** coordinates. Each dirty
tile probes four horizontal strata; each point can instead be in the
other half of its 128-wide stratum. Sort surviving queries by x,y
without losing their packed offsets. A vacated tile still needs all
eight current records, including clears.

The proof selecting whole draws needs the rounded flattened geometry
within its bounds. The revision uses a pixel guard in y as well as x:
control-clamped stock strip buckets alone are not the continuous field.
Re-bin actual segment extents on requested rows, including off-site
crossings. Restrict borrowed slots to the live active palette in paint
order; capacity beyond that can belong to another pose.

The 1,096 dirty tiles across two exposures required 4,384 probes,
2,184 site-exposures and 17,472 records, not just the 10,452 eventually
found different. Read 59,567 selected segments with no second flatten,
make 183,647 row entries, visit 61,530 row segments and emit 677 fans.
Fresh full history independently reflattened 35,472 draws and visited
1,279,787 row segments. Both paths still pay for their own stock work.
Among 721 changed records with unchanged packed words, 709 changed only
owner and 12 changed transmission. Comparing colour first is unsafe.

The sparse sender staged 1,721,864 B (2,184 × 776 B for sites plus
677 × 40 B for fans). Half the embedded record slots were unused,
838,656 B. This is transient sender storage, **not** the 48,730 B
patch or the resident receiver. The reported pixel, index and row-bin
capacities are separate observations, not a process peak. The complete
joined pair matched fresh across 259,200 records and 32,400 frame-site
results, including opening picks. This tests an edit within the same
sample grid and fixed view, not advancing the shutter to a new frame.

## Two edits: resolve only queried packed offsets

[The compact chain](../../docs/doperpowers/ledgers/2026-12-20-classroom-joint/compact.counts)
adds 105 → 70. [Lanes](beam_lanes.h) takes the same compact strip
program but runs the pinned CPU pixel body only at requested offsets.
Every request reads the original 4×4 class, visits that tile's commands
in paint order, and emits eight binary16 words and the sample-zero
entity. This skips an intermediate float plane, **not** strip generation,
transmission, packing or receiver work.

| Patch | Available pixel-poses | Resolved | Command tests | Mask / alpha / fill hits | Packet B |
|---|---:|---:|---:|---:|---:|
| 35 → 105 | 2,244,608 | 17,472 | 79,772 | 3,204 / 3,048 / 12,705 | 48,730 |
| 105 → 70 | 2,109,440 | 16,416 | 80,190 | 3,236 / 2,918 / 12,915 | 51,431 |

The first packet hash matches the dense-local predecessor. Both edits
matched independent fresh histories, pictures and picks. Neither real
patch overflowed; the shuffled control exercised eight fragment
overflows and matched dense across 768 pixels. `full_planes_B` counts
36 bytes per available pixel summed over poses, not peak residency or
physical traffic. The approximately 128:1 reduction in resolved pixels
follows from this query grid. It is **not** a whole-preview speedup;
a dense crop exercises a different locality regime.

## Dense crop: stream the sender, not a second resolve

**Keep the [streaming sender](beam_stream.h) for dense repairs.** The
[180×90 window](../../docs/doperpowers/ledgers/2026-12-20-classroom-joint/window.counts)
at [896,1076) × [344,434) intersects both edits at every address. After
clipping dirty work to the panel, 259,200 of 282,624 available lanes
are requested per patch. The win here is storage, not sparsity.

| Sender bytes, clipped | 35 → 105 | 105 → 70 |
|---|---:|---:|
| Decoded histories → streamed staging | 25,551,240 → 1,205,943 | 25,366,400 → 1,132,143 |
| Pixel array → one live pixel | 5,706,312 → 5,664 | 5,158,936 → 5,728 |
| BPR1 packet, unchanged | 913,911 | 886,938 |

[Receipt](../../docs/doperpowers/ledgers/2026-12-20-classroom-joint/sheet.counts)
at `a65fd71c9`: all five files identical, same command, winding and fan
counts. Group live segments by row in paint order. Stream one pixel at a
time through seven spatially predicted tapes, keeping fan bits literal.
The eighth pose completes each block; merge encoded first-exposure
blocks with the second by address. Empty, one-sided and erased cases
also matched the original packet writer in controls.

Staging sums reported capacities, including addresses and buffering,
not process RSS. The index (194,964 B) and transposed row bins (at most
102,532 B here) are separate. Tape size depends on spatial coherence
and fan density. Streaming does not shrink the packet: for these complete
updates the full replacement encoding was smaller. No timing claim.

## Clock: materialize real times, not a shift of slot labels

**Test eight true midpoints with opening ownership kept separate.**
On [this sweep](../../docs/doperpowers/ledgers/2026-12-20-classroom-joint/sweep.counts)
the RGB jump RMS against 64 midpoints was 11.808 for eight left edges,
8.027 with only the backdrop shifted, and 0.894 with both layers at
eight midpoints. This is a finite sensitivity comparison on one moving
16×90 panel, not an exact continuous integral or a price for eight.

[The 2D source](beam_clock.h) sampled [918,934) × [344,434) in
absolute coordinates. The SDK's 128 left edges per frame were 91,875
Flicks apart. Both frames' 16 coincident coarse ticks matched all 23,040
prior records, including ordered fan bits and owner. The full sweep
used 368,640 records, 22,195 boundaries and 53,389 fans. It built
full stock programs (35,859,959 segments, 11,819,784 commands), tested
2,198,656 lane commands and separately reflattened 567,552 draws for
transmission. The borrowed slab peaked at 78,120 B, excluding strip,
geometry and transport storage. These are diagnostic costs. The
128-pose input must not select or supply the eight-pose workload.

## Standalone eight: separate the opening pick

**Do not pick from the first midpoint.** [Each eight-pose arm](../../docs/doperpowers/ledgers/2026-12-20-classroom-joint/eight.counts)
matched all 23,040 independently clocked display records and 2,880
opening labels after sealing. The first midpoint instead lost 20 screen
hits, added two and changed 25 other owners. The opening is a separate
keyed, zero-colour-weight query; the left-edge control can use slot zero.

[OpeningLabels](beam_opening.h) walks the real opening list front to
back. One stock piece changes a suffix of sample-zero winding counts
on its half-open row. Use the stock near/far rounded threshold and
strict comparison, not a geometric tie heuristic. A positive-alpha
hit retires the lane even for entity zero. This needs no opening strip
commands, colour resolve or transmission fans.

The two openings sent 261 B for 11,520 B of labels. Only five draws
needed flattening (599 segments, 1,647 pieces), **but all 4,434 draws
were already expanded**, including 2,368 strokes. The reverse walk
examined 247,842 controls. This is not cheap scene evaluation by
itself, nor proof that the same reject rate holds for another panel.
The sixteen display poses still built full stock strips and flattened
35,472 draws again for transmission.
