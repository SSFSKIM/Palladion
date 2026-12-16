# Translation is not a proof

Stock Hybrid64, serial CPU, pinned preparation and resolver, one transparent
overlay. No GPU, times, production edits or new preset. Generated polygon
controls, not a claim about the camera_pixels package or arbitrary cameras.

First try to falsify the strongest easy claim: exact +4 in every device
vertex, exact shift of the 4×4 lattice, no clipping. The first probe
failed at x≈256 on a single polygon. The shifted picture changed one
pixel, including rounded RGB8. Doubling the draw, including a translucent
second paint, also found a discrepancy. So did both cases around x=8192.
See the four cross lines of the executable: boundary, number of paints,
input index, changed RGBA pixels, changed RGB8 pixels (any code), point
alpha and entity mismatches. Each verified the exact vertex delta.
At 256 all pieces are in the near branch. At 8192 the crossing also
changes the near/far selection. These are existence checks, not estimates
of how often this happens. The class bit matters independently when
translation breaks 4×4 alignment; see [hidden motion](hidden.md).

## Conservative phase certificate

The program is a 48×6 array of immutable three-polygon icons with a
common integer translation and fixed colours, opacity, paint order,
IDs and standard samples. 1920×192. One icon can have overlapping
paint and both simple and complex tiles. Each occupies its own 32×24
slot, guarded by ≥4 pixels on all sides. No off-screen motion, path
effects, curves, non-identity linear transform, deformation, revision,
precision mode change or nontrivial backdrop. A new job starts empty.
Check the verbs, a 1/1024 coordinate lattice and |dx/dy|≤32 on all
nonhorizontal edges once. Place exactly using the original binary32
affine: at these magnitudes every translated coordinate is representable.

A slot can move by integer multiples of four in both axes if either x is
unchanged or the entire pair of x ranges, expanded two pixels beyond all
controls, fits in one power-of-two band below 8192. Why sufficient:

* Vertex differences, row clipping, y midpoints, local y offsets,
  subpixel lane selection and true double slopes are identical after
  subtracting the integral offset. Horizontal edges need only their
  endpoint columns. Other edges enter the same precision branch.
* For a nonhorizontal piece the first clipped x and last x are convex
  interpolations to roundoff. In the sample formula only y-eligible
  lanes can affect coverage. The input range and slope bound give far
  less than one pixel of rounding drift (binary32 spacing ≤1/8192
  before 1920, |dy|≤1 within the row, |slope|≤32, double interpolation
  starts from a vertex within the slot). The extra margin covers the
  ±.01 guard and subtraction of sample x in [0,1). Thus both double
  additions of x and the subsequent binary32 rounding and additions
  stay on the same respective grids in both placements. A multiple
  of four is an even number of grid steps; ties-to-even commute too.
* The mask comparisons therefore agree. In area_right, subtracting
  the translated x from the translated integer column edge gives the
  same input difference. The analytic arc test uses order, comparisons,
  and differences of bounded, exactly translated vertices. No touched
  4×4 tile or pixel is shared between adjacent icons. Zero-width
  horizontal guards and the vertical ±.01 convention cannot bridge
  eight pixels. With a closed path the gaps outside it have zero
  winding. All retained pixels thus have identical local draw order,
  class, coverage, colour, four point alphas and entity.

## Counts and costs

[Program](pan.cpp), [receipts](pan.tsv). Immutable artwork is checked
once (288 × 11 vertices), not for each motion. A proof miss builds the
icon at its current screen position and goes through LocalRows with
every 64×4 cell covering its slot, including transparent output.
Even when other icons use the same wide cell, only a newly requested
icon's slot is copied out. A slot hit places the existing pixels.
Check the full 1920×192 canvas including unoccupied areas against
stock StripBuilder then resolve, bytewise in all planes.

| Requests | Admits / checks | Changed edges / fresh | Commands / fresh | Naive RGB8 pixels wrong |
|---|---:|---:|---:|---:|
| 96 aligned (+4 x) | 25,500 / 27,648 | 23,628 / 304,128 | 50,474 / 630,552 | 47 |
| Aligned shuffled | 16,962 / 27,648 | 117,546 / 304,128 | 243,887 / 630,552 | 1,305 |
| 96 chronological (+1 x) | 0 / 27,648 | 304,128 / 304,128 | 669,303 / 669,303 | 235,661 |
| Unit requests ordered by x mod 4 | 23,736 / 27,648 | 43,032 / 304,128 | 96,163 / 669,303 | 8,328 |
| Unit chronological, four phases | 23,736 / 27,648 | 43,032 / 304,128 | 96,163 / 669,303 | 235,661 |
| 13 vertical (+4 y) | 3,456 / 3,744 | 3,168 / 41,184 | 6,269 / 81,497 | 0 |

Naive diagnostics shift the previous fresh output (within the overlap)
in request order, not the last admitted entry. One uncompressed slot
per icon costs 7,966,080 bytes for full float planes, IDs and metadata.
The unlimited history comparator, for counts only, retains every distinct
placement under the same sufficient certificate. It needs 2,148 refreshes
for either aligned order and 3,912 for the set of unit requests. One
slot achieves the former in order, but not under shuffle. Neither
comparator attempts pixel-level minimality. Phase order would require
out-of-order presentation or extra storage not included here.

**Ordered** delivery need not give up all phase reuse. Reserve four
entries per icon (x mod 4, still explicitly check y and both x ranges).
Exact palette encoding of the **payload only** holds up to 176 complete
36-byte pixel values and one byte per slot pixel. Full comparison after
a hash probe, never tolerance or reliance on the hash. Overflow passes
the complete current result through and invalidates the entry. The
control with 768 different IDs exercises this rejection. No payload
overflow on the generated motion. With caching disabled, the initial
chronological control failed the fourfold edge reduction check.
The working bank reached the unlimited certificate's refresh count in
8,197,632 bytes, at 3,004,416 pixel hashes (nine words each), 3,154,813
probes, 19,913,688 payload bytes written (excludes metadata and hash
scratch), and 18,229,248 indexed decodes including scratch writes.
Charge also 512 bytes of zeroed lookup scratch per refresh and a
27,648-byte transient uncompressed icon. No admission reads any rendered
pixel. The dictionary is an expensive way to preserve order.

These are work counts. Every position still clears 13,271,040 bytes
and copies 7,962,624 bytes into the destination. Every packed update
still requires assembly, resolve and the extraction of every refreshed
slot. The table's workspace is retained LocalRows capacity; packed_output
is peak resolved subset payload (up to 8,294,400 bytes), not constrained
by the separate 8 MiB retention cap. Additional records, cell marks,
rank, packed commands, caller-owned output, validation-only full list,
unlimited control history and fresh planes are not included in either
number. No overflow-stat or timing claim. The aligned case has a
useful preparation signal; the extra work makes the four-phase result
a poor basis for recommending a general playback policy.

Reproduction on the assigned Linux CPU lane: use the private CMake
include and build pq-pan only, no input files. After building:

```bash
set -e -o pipefail
build/release/bin/pq-pan | sed '/^cross /d' | cmp - perf/c11/pq_incremental/pan.tsv
```
