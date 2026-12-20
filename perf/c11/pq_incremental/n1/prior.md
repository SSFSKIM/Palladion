# Why unchanged columns survive the paint-index test

**First reject dependencies hidden by opaque white ink, not small
paint deltas.** The package stacks many white outlines on top of
one another. A translucent white layer over opaque white is still
white, even when the translucent layer is in front. This gives an
exact pre-resolve test. It is not a general opaque-underlay rule,
and the page counts alone cannot tell us how often it wins.

## Measured baseline, before pruning

Coordinated CPU report :336: the two original opening controls
passed on `bcb086f23`, with the same probe sources as `043497151`.
Full data (no timings) at
`ba62dcf192835e368bcf5c681dd8eb14e1a14fc3:docs/doperpowers/ledgers/2026-12-20-opening.counts`.
Same package SHA-256
`3ae5f41db69abddc807aaf512f6256a381cca4fd6f3b76e1ea26707d14dcf4e9`.
The 6,218-page opening anchor retained 4,234,644 B beyond the program.
Opening itself is excluded below. Q0 and D count **8×4 page-steps**:
respectively changed paint span candidates, and pages actually
different in the eight stored half channels. I and R count distinct
pages crossing the 1–3 / 4–7 boundary, and those crossing but missing
a late step. The two visits to frame 1 are intentionally separate.

| Visit | Frame | Q0 | D | Q0−D | I | R |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 1 | 25,123 | 9,507 | 15,616 | 3,589 | 0 |
| 2 | 2 | 25,123 | 9,436 | 15,687 | 3,589 | 0 |
| 3 | 14 | 25,123 | 9,384 | 15,739 | 3,589 | 0 |
| 5 | 599 | 24,542 | 9,013 | 15,529 | 3,506 | 0 |
| 6 | 1 | 25,123 | 9,507 | 15,616 | 3,589 | 0 |

Visits 0 (frame 0) and 4 (frame 60) were mixed-program or bypass,
not zero. **78,187 of 125,034 (62.53%)** proposed page-steps were
unchanged in the five paired visits. Even though exactly 280 ranks
and 3,119 postings were visited at each later step in frame 14,
changed pages ranged from 1,168 to 1,403. Don't attribute the
entire gap to one mechanism or infer occlusion from a half match.

## Why saturation is plausible

At `bcb086f23:cpp/ir/tests/py/bench_builder.py` all fills are white.
In units of .04, ignoring a common translation, nominal center x is
25 × (group mod 8) + 3 × local slot. Every group has 49 or 50
outlines of radius .05–.07 on the same baseline as up to seven
other groups. **Three groups shift x by exactly 25 slots** in this
construction. This is a relation of nominal centers, not bitwise
coincidence of placed geometry.

For each group g in [0,47), enumerate i in [0,49+[g<34]). Count
as varying all i in the current one-second tween group and each
multiple of ten elsewhere. For each varying slot search all remaining
slots on the same baseline (equal floor(g/8)). Classify first by
a static center at exactly that integer x, then by static centers
on both sides at distance one, then just one side. The arithmetic
is over the builder, not a resource or raster traversal.

| Tween | Varying | Same center | Both neighbours | One side | Neither |
|---|---:|---:|---:|---:|---:|
| 0 (frames 1, 2, 14) | 280 | 162 | 75 | 28 | 15 |
| 9 (frame 599) | 280 | 162 | 81 | 29 | 8 |

The other contributors are span padding and actual sample coverage,
rounding before storing, and changes too small to cross a binary16
boundary. Positive alpha can still own a pick when fixed alpha is
zero. Never use a small-opacity threshold to drop a draw.

## A prior test, independent of the opening image

[Compiler](prior.h) · [use](opening.cpp) · [controls](opening_test.cpp).
Source candidate, not a result from the baseline. The coordinated
red control on `98f4364dd` reported two candidates instead of zero
on WhiteBarrier at opening_test.cpp:218. The new code narrows an
already matching program. Never apply it across an insertion,
coverage change or different resolve. For a simple safe first gate
require every premultiplied RGB component equal to float alpha for
**both** palettes and the opaque bit identical at each rank. Opaque
ranks are then fixed white, varying ranks translucent. A mismatch
uses the original postings. A changed opening class invalidates the
certificate; a later mismatch does not mutate opening. Compile on
first eligible use, not on every bind.

* **Point samples.** Decode their true four bits independently. Any
  opaque contact forces that transmittance to zero, wherever it
  occurs. This says nothing about picking: keep current labels via
  the opening's geometric owner ranks. Even a zero area byte may
  have live points.
* **Simple pixel.** A single colour accumulator. Partial masks are
  scalar areas; disjoint half masks do not sum to opaque. Require
  a single full opaque cover. On a white destination, each new
  channel becomes RN(a + RN(1−a) × 1) for the actual float product
  a of coverage and opacity. For 0 ≤ a ≤ 1, rounding 1−a errs by
  at most 2⁻²⁵, at worst the midpoint immediately below one. With
  nearest-even and the pinned operation order the result is one.
* **Complex pixel.** Refine the 64 samples by all partial masks. If
  there are at most six nonempty classes, no merge can occur.
  Every fragment is a union of classes; a required split increases
  the number of occupied fragments by one, bounded by the final
  class count. Opaque overwrites free slots or unite equal colours.
  Thus each sample is independent. On a white sample, fixed
  source-over gives a + mul_fixed(2²⁴−a,2²⁴) = 2²⁴ exactly.
  If every affected sample has an opaque witness, even in several
  different masks, the changed paint cannot affect colour. Keep
  points separate.
* **More than six classes.** An overflow can spread an effect outside
  a mask. Decline partial unions. A single full opaque reset still
  suffices: it erases all earlier fragments. All later occupied
  colours remain white under split, blend and merge, including the
  rounded mean of identical channels. This proves colour and points,
  not that overflow statistics before the reset were identical.

Per command, retain each column containing **any** unproved pixel
or point. One scan builds partitions and total opaque coverage; a
reverse scan also prices later-only coverage. Two partial opaque
masks which disjointly cover the pixel are tested on both complex
and simple paths. A full opaque underlay followed by changing white
must suppress replay; removing opacity or changing hue must not.
A returned hit still replays the full ordered program wherever the
proof declined. The proof does not crop, reorder or delete commands.

## Costs and causal accounting

8,100 headers need only 13 bits. A 32-bit posting holds original
mask (8), header (16), and guarded mask (8): **no extra hot posting
bytes** for the final test. The diagnostic keeps two intermediate
bytes per command (50,526 B at 25,263 commands), charged to the
5 MiB anchor cap. Compilation costs two coverage scans, one tile
of working state and three transient bytes per command, plus rank
cursors. The palette gate is linear, not a frame-sized image scan.
Compare this setup and guard against the avoided candidate work;
drop the diagnostic stages in a serving implementation.

On an authorized CPU turn use the same private `pq-opening-test`,
pinned package and `--gtest_filter='MathPackage.*'` on this isolated
branch. The original baseline counts remain fixed. New batch lines
partition Q0−D into disjoint, order-dependent reasons:

1. **empty:** no covered area or point in the posted part.
2. **behind:** the suffix-only test removes the last dependency.
3. **over_white:** white saturation in either order does so.
4. **other_equal:** still selected but all eight raw float channels
   identical before packing.
5. **half_only:** some raw difference, identical eight halves.

Q, I and R now describe the **post-proof** roles. Keep them distinct
from the baseline split comparison. The independent dense reference
also rejects any pre-half change outside those roles; it is not an
input to the proof. The counts are for the later seven steps only,
and an invalidated class gets no prior exclusion credit.
