# Changing overlay, no view: consume the records once

**If the step products are already live together, skip the external
accumulator.** Give a single final gather the same support proof as
the stored fold. On the archived cubic lift that changes the comparison
from 349.03 → 208.65 MB (halving the run) to **68.27 MB** (no run).
Those are logical overlay reads plus run reads/writes per 1080p
exposure, *not* bandwidth measurements or frame cost. Keep the 32 B
representation for genuinely streamed inputs, not as a reason to
materialize eight products. A change to point alpha alone can change
an encoded byte even though the background is fixed.

## Scope and prior control

At `d4507e353`, specialize only if **every** view port element is
absent, not merely scene weight zero or an empty mesh list.
cpp/graph/src/today.cpp:106–148 includes lights, cards and environment
in deciding whether a view exists. Keep every logical overlay element
in order; absence contributes a zero record, duplicates still occupy
time. Keep opening IDs separate, from the actual opening input, even
if its colour is held, absent or shared. No previous frame, edit
identity assumption or change of key.

* [Earlier row-merge experiment](exposure.md): correct background
  prefixes and ordered closes on synthetic spans. No actual Y5 product
  lifetime, and its CPU background wasn't restricted to rounded halves.
* `48ad0dd03` already implemented the **dense** broadcast gather for
  up to eight steps. The 4K all-kept trace eliminated 506.25 MiB of
  run scratch with eight dense overlays still resident, not proof of
  GPU speed or of a one-input streaming peak (execution-ceiling ledger
  at d4507e353, lines 9–26). Don't repeat that trial.
* d4507e353 cpp/render/regions/src/composite.cpp:304–345 restricts
  varying overlays using an eligible Tier0 source, but inside active
  tiles still uses 64 B. Its other 32 B layout is for a **held** overlay,
  retaining a changing view's sums. It is not the 32 B case here.
  The new question is which accumulator to pay for **after** proving
  the same support, with current products and actual rounding.

## Exact state and a negative that reaches the sink

In shaders/regions/compose.slang:59–108,148–191 an absent view gives
exactly (background, 0, 0) each step. Store uint4 raw (all eight
halves), float3 closed and float m, **32 B**. Initialize m=1, closed=0.
On byte-equal raw increment m. On any changed word, add the previous
run's original weighted close to closed, then start the new run at 1.
Close the remaining run even when the final step itself split. Keep
the same no-contraction setting, branches at a=0,1, original division,
sRGB functions, multiplication by m/n and ordered add. Do not average
in encoded space.

Rebuild the open background sum on close, starting from the first
operand, or use eight ordered float3 prefixes (96 B, 128 B as float4)
from the **actual** constant table. Replaying costs n minus the number
of runs repeated adds per channel, no more than originally. In fact
upload() at composite.cpp:188–201 expands a finite half to binary32;
multiplying its ≤11-bit significand by an integer 1..8 needs ≤14 bits,
and the nonzero results stay normal in binary32. Every such partial
sum is exact, even for nonblack. This explains why one cannot show
a repeated-sum rounding failure on that input at n=8. It is **not**
permission to contract the close, assume device division is exact,
or generalize to arbitrary float backgrounds or a changing view.
For parity replay the original operations. State induction: after
each prefix raw, m and closed are identical to the general fold;
the discarded fields are uniquely determined by m.

**Counterexample to comparing only RGBA.** Construct a realisable
one-pixel input in an interior 4×4 Hybrid64 simple tile. No view;
background sRGB red 0.0126171875, green and blue zero (table red
2⁻¹⁰). All values here use the linear branches of the transfer
functions, no pow. These are raw binary16 fields in hex:

| Steps | Premultiplied R,G,B,a | Labelled point alphas |
|---|---|---|
| 0–1 | 231a 0000 0000 3804 | 3c00 0000 3c00 0000 |
| 2–6 | 231a 0000 0000 3804 | 0000 3c00 0000 3c00 |
| 7 | 065e 0000 0000 3c00 | 3c00 3c00 3c00 3c00 |

For the first two rows use a lone opaque straight fill of the left,
then right half pixel, other edges outside the tile; straight red
0.02763211727142334. Standard x positions 3,7,1,5 eighths give the
listed point bits. Each area gives lround(255/2)=128. The simple path
multiplies by 128 × RN(1/255), then **rounds to half** before composition:
red 1818/131072, a=257/512. Finish with full opaque red 1630/2²⁴.
See cpp/render/tier0/src/{pattern.cpp:17–23,strips.cpp:384–388,456–475}
and shaders/tier0/tier0_resolve_common.slang:227–265,275–289.

Scalar check with binary32 RN at each operation. Decode the first
two rows as (R + (1−a) × (12.92 × background)) / 12.92, the last
as R / 12.92. Linear red words are 3acc764a and 36fc526d. Keeping
the **2,5,1** boundaries gives prefix 3ab2e780, final **3ab3070a**;
wrong **7,1** gives prefix 3ab2e781, final **3ab3070b**. The final
encoded red times 255 is 4.499999523162842 vs 4.5, hence **4 vs 5**
by shaders/view3d/control.slang:25–30. Cross-checked with integer
ratios and explicit ties-to-even after each operation, and separately
with reciprocal multiply for decode. Synthetic arithmetic, not an observed capture
or native shader result. Omitting the Y5 half rounding itself spoils
this fixture. A nonzero background is not by itself a view.

## One proof, three consumers

For P=2,073,600 pixels, N=32,400 8×8 tiles and K active, A=64K.
Eight present inputs, zero padding for these dimensions. No credit
for shaders exploiting zero or identical values inside A. Every
consumer reads 16(P+7A) Y5 bytes: all eight on active sites, one
on each proved held site. The latter gets the exact ordered eight-
step closure of its one record. Stored variants have seven writes
and seven reads per active pixel at stride s, adding **14sA**.
Their slot + map reservation is sA + 4(N+K) on a nonempty strict
subset, sP+4 dense. Reprice the ragged-grid fallback at the actual
stride; preserve the empty dummy if that implementation requires it.

Direct: one output dispatch per admitted rectangle. Every 8×8 group
already knows its coordinates. Test the held bit and branch before
loading the other seven records. It needs neither a rank nor an active
list: for this proof **reuse the 135 uint32 wide-column masks (540 B)**
directly, one per 8-row band, bit floor(x/64). Dense needs no mask.
General 8×8 proofs could use 1,013 uint32 words. No change to
nonempty work or to clipping/ownership of ragged dispatches. The
eight addresses fit: 64 B for records' base pointers, 8 table,
8 mask, 16 rectangle, 8 picture handle, 8 opening ID handle and
8 ID output pointer = 120 B before final alignment to 128. Width,
count, presence and flags can follow the background in the table,
as in the broadcast control. Declare all input uses in the single
pass. Do not use one pointer outside its actual lifetime. Charge
up to eight closes per lane when sizing a dispatch: the existing
per-step price and its at-most-two closes don't cover this kernel.

[Per-group arithmetic](overlay_fold.tsv) uses
`14a4285b0:perf/c11/pq_incremental/cubic.tsv` active8. Recomputed
all 15 local_bytes entries exactly. Mean logical bytes; map and run
are different memory classes; neither table counts actual map
traffic, register spill, repeated cache-line fetches or allocation
rounding.

| Support | K | 64 B run + maps | 32 B run + maps | Reads + run transfers 64 / 32 / direct |
|---|---:|---:|---:|---:|
| Dense | 32,400 | 132,710,404 | 66,355,204 | 2,123,366,400 / 1,194,393,600 / 265,420,800 |
| Admit cubic Y only | 20,640 | 84,753,600 | 42,482,880 | 1,364,705,280 / 772,915,200 / 181,125,120 |
| Guarded cubic XY | 4,896 | 20,203,200 | 10,176,192 | 349,028,352 / 208,650,240 / 68,272,128 |

Against **dense** direct, local 32 B wins this byte count only
for A/P < 1/5 (12 of 15 groups); 64 B needs <1/9 (4 of 15).
Against **equally sparse** direct neither wins on transfers.
That's the discriminating comparison. At dense changing coverage
even the smaller run adds 928,972,800 B. No throughput ranking follows.

Proof is not free. The 15 groups are consecutive captured W-math
frames lifted into eight-element overlay lists, **not authored
shutters**. Current d4507e353 declines their cubics. The proposed
guard in that pin's comparison source (14a4285b0 cubic.md:55–177)
retains both sides of every unequal middle after matching ordered
ends, covering whole wide tiles including complexity and winding.
Use only under its finite Direct generated-fill, pattern, Hybrid64,
tolerance, placement and numeric guards. Otherwise widen or go dense.
Totals: 3,570 end comparisons plus 8,712 visits / 791,736 points
naively, or union opening middles for 4,974 visits / 456,588 points /
32,082 band ORs. With additional source-slot reuse: 2,934 distinct
slots / 371,762 points / 17,160 ORs. Direct can stop at band masks
rather than expanding 1,784 spans, lowering and scanning N entries
per group. The CPU oracle's 6,025 changed tiles across all 15 are
not a free proof. If complete strips are already present, mixed.md
at that private pin got 17,256 marked tiles by command span union
on the captured math, vs 73,440 here before strips. That comparison
must also pay for strips and their scan, and cannot size omitted
producers before it has them.

## Availability decides the recommendation

* In the legacy path cpp/render/tier0/src/gpu_resolve.cpp:214–234,
  274–315 stores all n steps together. Stock graph wiring at
  d4507e353, cpp/graph/src/today.cpp:46–75,116–148 instead creates
  a product per distinct nonempty overlay; absent and repeated
  positions remain in the logical list. The graph overlay producer
  is a **separate** source pin, `822ddea49:cpp/render/overlay2d/src/node.cpp`:
  119–129,149–186,295–324. It checks full-sized 16 B products,
  prepares the strips and resolves the complete grid. Fusing simple
  and complex lists is **not** fusing time. It does not declare
  recyclable products. The consumer does not earn early release
  merely by reading one step per pass (graph/exec.h:411–422).
* For eight fresh distinct co-resident products **all arms pay**
  265,420,800 logical Y5 bytes of storage and producer writes at
  1080p, plus preparation, strip uploads, etc. Add 33,177,600 B
  for writing the linear picture and, if requested, opening ID
  production, 8,294,400 B ID read and 8,294,400 B ID output.
  No sink, retries or capture savings assumed. XY mean Y5 + run
  storage before maps is 285,474,816 / 275,447,808 / 265,420,800 B.
  A hit saves only work actually bypassed; do not count cached or
  repeated steps as freshly built, or reuse opening IDs by colour.
* If a **real one-slot** producer can consume and release each of
  eight distinct private steps including retry obligations, XY 32 B
  needs only 43,204,608 B of Y5 + run on average; dense 99,532,800 B.
  Direct would need all eight at once. Compared with one-step
  recycling, retaining even one **extra full overlay** costs more
  than this average 10,027,008 B run. Keep the streaming option in
  that regime; require actual ownership, admission and whole-write
  evidence. A split binding, additional reader, unavailable step
  or excessive dispatch must not silently change results.
* Genuine changing nonblack input: `d4507e353:examples/walking_skeleton/scene.py:21–44`
  has a moving disc and held equation on (0.06,0.07,0.09). For an
  explicit eight-step setting at frame zero, the source law at k/240 s
  puts the 1080p disc centre from x=150 to 196.561, y=742.5, radius
  108 (core/scene.py:86–99, eval/src/scene.cpp:2200–2206). Conditional
  on that unchanged prefix and equivalent guarded Direct bounds,
  five wide columns × 28 bands = 1,120 active tiles, giving 41,205,760 B
  reads vs 73,318,400 including 32 B state transfers. It's a source
  example, not evidence a compiled resource path passes that guard.
  For unsupported cubics use the dense row. The builtin presets at
  cpp/graph/src/preset.cpp:48–66 default to **one** step: there is
  no multi-step saving to claim at that setting.

**Decision:** compare direct with the same proof first whenever all
addresses are already available. Keep 32 B as the serial comparator
if simultaneous residency or dispatch length is limiting. Do not
start another state compression branch based on the dense trace.
Only a native comparison with the real producer, matched picks,
output words and actual live reservations would settle elapsed cost.
