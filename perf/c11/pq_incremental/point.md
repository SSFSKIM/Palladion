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

Run from this pin on the assigned Linux CPU:

```bash
set -eo pipefail
d=perf/c11/pq_incremental
bash "$d/point.sh"
build/point | cmp - "$d/point.tsv"
```
