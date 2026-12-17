# Exact overlay picks without a colour resolve

**Use the current opening overlay's strips, when present.** In a
valid 2D-only frame a click costs a backwards walk of one wide tile,
not a colour resolve, entity render or previous-frame ID image. This
doesn't make a colour donor a pick donor. No change to the daemon's
contract or the frame graph. In particular, no proof from a colour hash
that the prescribed strip *paint table* is still current.

## Which step and which bytes

The graph at c16551c37, cpp/graph/src/today.cpp:73–74, declares
`IdsRead::First` on the overlay and view inputs to the composite.
The earlier implementation agrees: cpp/render/tier0/src/gpu_resolve.cpp:313
and cpp/render/frame/src/frame.cpp:495. This is **shutter step 0**,
not the nearest unique step. No overlay at opening means no overlay
entity. In a mixed frame the final composite still needs the opening
view's answer wherever the overlay yields zero (shaders/frame/composite_common.slang:177).
This trial never computes 3D IDs.

At c16551c37, cpp/render/overlay2d/src/frame_data.cpp:
`FrameData::make` keeps the first step per hash in **this** frame.
Use only the verified opening section for the same frame, output size,
sample pattern and settings. Check readiness, step and errors; pin
the owner and generation. Its `Section::strips` is enough before upload.
`pack` concatenates tiles, commands, data, simple and complex lists into
words, and copies paints separately. Offsets below are in **words**
within each corresponding array (packed: use the section uniforms'
tile_base/cmd_base/data_base and paint_base, not a global tile offset).
The probe reads the existing CPU StripBuffer, not a reinterpreted stream.
It assumes a valid built section; a missing, untrusted or partial
section isn't evidence of a blank frame.

* Reject coordinates outside width × height. Wide tile index =
  (y / 4) × tiles_x + x / wide_w; local column lx = x % wide_w,
  row ly = y % 4. Four-word tile header: need only first-command
  ordinal, count and data base. Not complexity flags, lists, blend
  state, area or any other tile. The fixed query context includes
  sample_bits: the low byte k is **position 0's index**, not mask bit 0.
* Walk commands in reverse order from first + count − 1. Word zero
  gives op, inclusive x span and paint ordinal. Skip misses before
  loading the second word. For a fill the position is covered.
  Otherwise add word one to the tile data base and let c = lx − x0.
  Alpha reads relative word 2c + 1, bit 4ly (not the coverage byte).
  Mask reads relative word 2(4c + ly) + (k >> 5), bit k & 31.
* A covered paint with **float** alpha > 0 wins. Return its entity
  immediately, **including zero**, and never look through it for a
  different overlay ID. Exhaustion returns zero. This is exactly
  [point_update](../../../cpp/render/tier0/src/resolve.cpp#L135)'s last
  assignment. It doesn't need to reproduce the rounded fixed alpha,
  area, transmittance or fragment merges. A point at an edge inherits
  the builder's tie decision, not a new point-in-path convention.

The [CPU driver](point.cpp) compares every result to fresh StripBuilder
and resolve. Swapping only one entity leaves the tiles, commands, data,
RGBA and four alpha values unchanged but changes the correct answer from
31 to 77; the old strips duly return 31. Also covers empty sections,
exactly zero and 2⁻³⁰ paint alpha, translucent zero-ID foreground,
standard sample exactly on the edge vs one float to its left, duplicates,
tail tiles, both fill rules, 8/16/32/64 tile widths, Hybrid64/Analytic/
Mask64 and position 0 at mask indices 8 and 56. CPU Tier 0 sources and
headers on this branch have no diff against c16551c37. No GPU run.

## Price

[Table](point.tsv). Each strategy matched 640,248 fresh IDs in the
mixed-curve sweep (259×103, 24 configurations). Table shows selected
rows; the executable checks all. Separate 1920×1080 test: 2,513
rectangles including 512 stacked on a small part of one tile. The
section costs 10,052 segments, 71,901 commands and 1,142,136 data
words before asking any questions. **Do not count that build as
free unless already available.**

* One winning click scanned one command (32 logical bytes); another
  in the same tile scanned 524 (2,116 B). Worst case: entire tile list.
* A 16×16 box there scanned 30,941 commands at 223,164 B. Grouping
  requests by tile, keeping four pending row bits per column, and
  retiring points on the first hit needed 557 commands and 51,504 B
  across four headers. It still read **11,785** mask words (one half
  per pending pixel × overlapping mask), and sorted in 1,569 comparisons.
* For 4,096 scattered queries, 187,772 → 156,976 B at 58,967 sort
  comparisons and 3,208 distinct tiles. Use the scalar path for
  isolated clicks; no evidence to sort sparse queries by default.

Bytes = 4 × (3 per header + command first words scanned + offset words
read + alpha bit words + mask words + paint alpha reads + entity reads).
Logical operands, not cache lines, traffic or time. Excludes uniform
metadata, queries and result writes. Grouping additionally stores a
24-byte request per query on this build, a u32 result per query, clears
1,280 B per visited tile, sorts and remaps to the input order including
duplicates. No constant cost assumption for large selections. Initial
controls failed with a zero-only answer and with independent searches
for the box. Comparison counts can vary by standard library.

## If no current strip section exists

[Cold arm](cold.h), [results](cold.tsv). For an isolated click only,
test from the **current valid DisplayList** (already expanded strokes).
No old image, ID or strip needed. This is a different, narrower option
for Hybrid64 and Mask64, not Analytic. It does not substitute for
validation: the backwards walk may never visit a draw whose geometry
or resource would be refused. It does not establish the cost to produce
or validate a display list.

Walk from front to back. Recompute the transformed control bounds of
each active draw to reject just those excluded from the query row by
the stock bucket rule. Flatten survivors with the original frame view
and tolerance. Keep only the segments for this four-pixel row, then
use the pinned make_pieces. No other draws are needed to determine
which sample wins: in touched tiles the Hybrid64 analytic point bits
use the same sample coordinates, comparisons and half-open y intervals
as Mask64, even when the area byte or the fragment result differs.
An Alpha tile collapsed to fill/empty also requires the corresponding
point bits. The scalar count uses the exact p.near branch, subtraction
order, strict x comparison and deltas from pieces wholly to the left;
even-odd uses the low bit, nonzero tests the word. Compare modulo
2³² as in the wide counter; with fewer than 16 crossings the four-plane
version can't alias a nonzero winding to zero.

Include horizontals when testing whether the query's 4×4 tile is
touched. For untouched runs the stock sweep uses row 0 **mask bit 0**,
not position 0. Use that lane's winding from pieces wholly to the left:
no other delta changes it before this tile. The cold probe preserves
this shortcut rather than relying on a uniform-gap assumption. Pure
Analytic uses a different, ordered float area sum for gaps and is
refused here. The strip-only path above still handles it.

Rows: cold, case, mode, tile width, position-zero bit, full segments
and commands once, queries, draws visited, control points transformed
in prepass, draws flattened, segments made, pieces made, touched/gap
decisions (for nonempty row buckets), near/far sample comparisons.
The row bucket walk is another scan of the generated segments. All
queries are independent, repeating work for sweeps; no prebuilt index.
The test also pays pattern setup, temporary vectors and candidate
winding logic; the counters are not a total cost. Fresh checks include
four full mixed sweeps and a 22-contour steep/offscreen case deliberately
straddling the sample (an earlier placement missed the far branch).

For the 1080 case, a click on top needed one draw, four segments and
ten pieces. The deep miss on foreground paints needed all 2,513 draws
inspected, 10,052 control points transformed before flattening 589
draws to 2,356 segments and building 5,710 pieces. The box and scatter
needed **189,520 and 883,032** segments vs 10,052 once for the full
section. Prefer an existing section for multiple queries. If there is
no section, [batch the cold requests](batch.md) rather than repeating
the scalar probe. No recommendation to force a display list or
synchronous section build on a colour hit.

Run from this pin on the assigned Linux CPU:

```bash
set -eo pipefail
d=perf/c11/pq_incremental
bash "$d/point.sh"
build/point >build/point.out
grep -Ev '^(cold|plain|batch)' build/point.out | cmp - "$d/point.tsv"
grep '^cold' build/point.out | cmp - "$d/cold.tsv"
grep -E '^(plain|batch)' build/point.out | cmp - "$d/batch.tsv"
```
