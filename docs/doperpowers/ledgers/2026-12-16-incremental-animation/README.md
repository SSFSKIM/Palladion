# Incremental animation before raster, private CPU study

**Spend the next native trial on pictures that differ.** The clipped reveal
is a proof witness. Even perfect equal-picture detection only addresses
part of one chapter (the independent exact audit found 93 such transitions
among 1,265 key changes, 98 unavailable). The six-paint edit below keeps
every picture distinct while avoiding almost every strip build. No renderer,
key contract or default changed.

## What was proved

Frozen `49c99e015`, based on `4ee2c1db1`; the relevant curve, Tier 0,
PDL and reference sources match the input pin `82ab68e8545b9bfdc17783a75630aa208350ff98`.
`proof.h` compares **validated, renderable one-step overlay PDLs** in the
same configuration at native scale. No hashes of output, frame positions,
animation annotations or visual tolerances. Unsupported cases take fresh
work. It sees device-space outlines **after** placement, dash generation,
seam decisions, joins, caps and stroke expansion, **before** Tier 0
flattening, binning, coverage and compositing. It does not yet save
evaluation, stroke expansion or list construction. PDL is a replay
boundary, not the live renderer's coordinate conversion or ID space.

* Same ordered draw slots, identity placement, solid paints and fill rules.
  Byte-identical paths need no walk. For a different path, stream entire
  polygon blocks starting at Move, including Close continuations and
  implicit closing edges. Compare retained blocks bitwise. A block entirely
  at y ≤ −1 or y ≥ ceil(height/4)×4 + 1 cannot contribute to a row, including
  padded rows. This is a conservative geometric guard, not an error budget.
  No curve in the changed path may rely on a control box to contain rounded
  vertices. Do not cull individual outside edges: a contour with no vertex
  inside can surround the whole screen.
* In `tests/reference/src/exact.cpp` the root is resolved over the frame;
  deleting such a block contributes no row edges, leaving the ordered
  sub-band inputs unchanged. In `cpp/render/tier0/src/strips.cpp` it
  contributes neither row pieces nor winding deltas nor 4×4 edge counts.
  Relative segment order, contour membership and cyclic adjacency of
  remaining pieces (`single_arc`) survive. Expanding the item's bounds to
  include extra empty rows emits nothing. Lateral clipping does **not**
  follow: even far-right edges can introduce reference sub-band splits,
  and left-of-frame winding can affect an entire scanline.
* A change to active draw membership, notably zero opacity, declines
  reuse. Otherwise changed paints need not change Hybrid64 coverage:
  replace the **whole** paint table including opaque flags, fixed colours
  and current entity numbers. A picture hit also requires equal active
  paint and background. An ordinal hit identifies the winning paint
  position, **not** an entity ID. Real IDs require current mapping or
  fresh picking. Identical opaque fills on top of each other, with the
  foreground changing to opacity zero, give equal RGBA and four point
  alphas yet pick 2 → 1. No implication for 3D picking.
* This is an execution proof, not a replacement public frame key.
  Generalizing upstream requires one predicate shared by both frame
  writers, excluding unsupported inputs and preserving validation errors.
  No cross-backend, temporal, filter or stochastic reuse is claimed.

## Independent replay of the frozen predicate

Benchmark-audit replayed `replay.cpp` against separate fresh CPU exact and
Hybrid64 float renders with the background applied, fresh strips compared
without paint contents (equal lengths required), and resolved PDL ordinals.
I checked the 284 result rows against the independent audit: zero false
accepts; all admitted paint slot counts correct.

| Positions, inclusive | Size | Adjacent pairs | Picture | Coverage / ordinal each |
|---|---|---:|---:|---:|
| linearity 620–667 | 1080p | 47 | 46 | 46 |
| linearity 620–667 | 2160p | 47 | 46 | 46 |
| mvt 1139–1198 | 1080p | 59 | 0 | 59 |
| unseen linearity 578–620 | 1080p | 42 | 38 | 38 |
| unseen tangent edit 578–667 | 1080p | 89 | 84 | 84 |

Both sizes reject 620→621, then accept through 667 (including the
additional independently verified endpoint). Both new clips conservatively
miss destination 579: equal pictures and ordinal, different strip.
The held-out edit changed num_dashes 260→181, dashed_ratio .5→.67 and
hold_width(tangent, 5)→7.25; resulting script SHA256
`63ba4f8a46080a476afe491c55b8aa6c0583ee01b2557cd19d929bff18123e6c`.
This edit is now development data.

## One complete source plus a transient patch

`study.cpp` compares to the pinned **base**, not the previous patch. A miss
replaces that base. On the first paint change it indexes existing strip
commands by paint slot (two command visits plus one tile-header scan).
Query the changed slots, sort and deduplicate tile IDs. Resolve only those
64×4 tiles with **all** their commands in the original order. No new
geometry, raster data or previous pixel values enter the decision.
A new output can read directly from the base or the current patch, never
a chain. The pack operation reuses resident commands and data; the
layout follows the CPU experiment at `ed68bad50`.

Fresh work includes the first position. Counts charge both path arrays in
full per comparison, not actual memory bus traffic. Each row below passed
fresh strip equality (after rebinding, excluding stats), forward dependency
checks and bitwise comparison of every occupied tile's RGBA, four point
alphas and ordinal to a separate full build and fresh resolve. Commandless
tiles are transparent. No reuse of overflow statistics.

| Shot | Draw pairs | Path bytes | Builds | Segments vs fresh | Occupied tiles resolved vs fresh |
|---|---:|---:|---:|---:|---:|
| linearity 620–667 1080p | 799 | 7,820,802 | 2/48 | 15,876/394,158 | 2,288/54,958 |
| same 2160p | 799 | 7,834,770 | 2/48 | 15,940/395,742 | 5,364/128,874 |
| mvt 1139–1198 1080p | 8,201 | 6,748,656 | 1/60 | 10,680/640,800 | 4,731/67,920 |
| earlier reveal 1080p | 714 | 6,600,425 | 5/43 | 38,652/330,492 | 5,699/48,905 |
| edited reveal 1080p | 1,513 | 14,489,966 | 6/90 | 46,766/720,372 | 6,870/103,206 |

For mvt: 8,100 headers and 3,307 commands indexed once, 13,788 bytes
resident for the index, six slot lookups → 198 references → 61 of 1,132
occupied tiles per edit. Strip payload 554,136 bytes, packed base
10,437,040 bytes including ordinals, patch 562,420 bytes. These are
payload sizes, not RSS: also charge the pinned PDL, temporary indices,
allocator overhead and any sink. An A→B→A seek (1139,1198,1139) used
one build, 1,193/3,396 occupied resolves. A synthetic transformed pan
declined after one draw check per transition with no index.

### CPU diagnostic, not a performance row

One single-thread nice-15 run under `tools/measure`, one-minute load
157.30. Process CPU ms across all 60 mvt frames, parsed PDL to dense
float RGBA. Candidate: 6.152 preparation (including comparison 0.603,
index construction, queries and rebinding), 21.655 packed resolve,
83.115 output. Fresh: 261.326 preparation, 237.830 packed resolve of all
nonempty tiles, 82.426 output. Both include the first frame. No time
charged for verification, PDL I/O, upstream work, encoding or transfer.
The builds share scratch and always run candidate first; CPU scheduling,
caches and memory pressure were uncontrolled.

Through sparse resolve this is ~18×; with dense materialization ~5.2×.
Each arm fills 1,990,656,000 output bytes across 60 frames and reads
and overwrites another 278,200,320 bytes each (1,132 × 256 × 16 × 60)
for occupied tiles. No wholesale previous-frame copy. Dense arrays
matched bitwise; a ragged control also checks the packed path against
the unsliced mirror. This does not establish device throughput or the
cost of retaining tiles in the same-file delivery schedule.

## Replay

Use the original `perf/c11/library/{linearity,mvt}/scene.py` at the
input pin. As in `perf/c11/render_quality.py:_position`, extract each
native position via `pld-overlay-pdl PACKAGE --frame N --size WxH
--shutter-steps 1 --out N.pdl` (default 0.01 px stroke tolerance).
No scaled 1080p replay in lieu of 4K. Each argument list below is
one sequence, ordered numerically; `out` is a scratch directory.

```bash
src=docs/doperpowers/ledgers/2026-12-16-incremental-animation
cxx() {
  clang++ -std=c++20 -O2 -ffp-contract=off -Wall -Wextra \
    -Icpp/curve/include -Icpp/render/tier0/include -Iperf/tools/pdl/include \
    "$@" perf/tools/pdl/src/pdl.cpp cpp/curve/src/path.cpp
}
cxx "$src/replay.cpp" -o "$out/replay"
cxx "$src/study.cpp" cpp/curve/src/flatten.cpp \
  cpp/render/tier0/src/{coverage,pattern,resolve,strips,thread_pool}.cpp -o "$out/study"
"$out/replay" "$dir"/*.pdl
"$out/study"  # controls; assertions required
"$out/study" --patch "$dir"/*.pdl
# Only during an authorized timing slot, mvt:
PALLADION_MEASURE_WAIT=1 tools/env tools/measure nice -n 15 "$out/study" --cpu "$dir"/*.pdl
```
