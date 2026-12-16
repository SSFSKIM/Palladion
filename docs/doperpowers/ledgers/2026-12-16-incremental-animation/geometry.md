# Local geometry and pan: Hybrid64, native CPU work counts

On the same 139-draw mathematical illustration, picking a local update
instead of a full build reduced both segmentation and occupied pixel work.
**Do not build a spatial index on a camera pan.** The shared placement
change is already a sufficient reason to draw fresh. A short edit with
a cold start did not reach 10× overall. This is the geometry arm of the
[pre-raster study](README.md), not a delivery benchmark.

## Exactly what moved

Start with mvt 1198 from the 82ab68e85 extraction in the parent study.
1080p PDL SHA256 `dbb4c9be81400ba0260961b07ec64f904b6610646bf0c42a04a328fffb8e4372`.
The edits are **constructed** at the display list, not observations of
the original animation. Move the last draw, the last six draws, or all
draws under a shared camera. The 10 placements in `geometry.cpp:trial`
include a cold base, eight different subpixel to large moves (through
4-pixel and wide-tile boundaries and into other objects), then a return.
Both local arms had eight outputs different from the base. The planner
gets no edited-slot list. Tests also move a translucent even-odd hole
under a curve, through the ragged edge and offscreen, hide it, and
renumber it.

## Scope of the proof

* Compare ordered slots in a fixed, valid, immutable set of paths, one
  sample pattern and one configuration per run. The pointer check is
  sufficient **only** within these pinned path lifetimes. Camera header,
  size, count, ordinal identity or all-slots changes take fresh work;
  a changed camera costs one header check before bounds, index or draw
  traversal. The fresh path still constructs and renders its display list.
* The lazy table stores 16 bytes per draw for its whole support in wide
  tiles. Damage is the union of old and new boxes of different slots.
  Rebuild **every** current draw whose box intersects damage, in order,
  including unchanged occluded draws or an edge affecting Hybrid's
  4×4 mode. Whole draws only; no trimming of curves or renumbering of
  retained ordinals. No resolving outside damage. Overlap probes are
  capped at one grid plus a draw scan, summed damage visits at one grid;
  exhaustion always means fresh, never reuse.
* This box bound applies to the current CPU **Hybrid64**, not to exact
  reference sub-bands, an analytic preview, filters or downstream
  effects. Y is the bucket range in `strips.cpp:bucket_all`: extrema of
  transformed control points, inclusive last strip. For x, restrict
  transformed controls to ±16,384 px on both axes (otherwise assume
  global influence), default 0.05 px tolerance, IEEE no contraction.
  Even the largest cubic has fewer than 1,200 steps by `curve_steps`,
  so no recursive subdivision. For the represented parameter in [0,1],
  the positive Bernstein coefficients sum to one in real arithmetic.
  The rounded complement, products and sums in `flatten.cpp:eval`
  use fewer than 32 roundings per weighted term including repeated
  factors; 32u/(1−32u) × 16,384 < 0.032 px absolute error (u = 2⁻²⁴,
  even with cancellation; underflow adds far less than 0.001). A
  piece endpoint interpolates within that segment in double, narrows to
  float, then adds at most 0.01 px padding in `make_pieces`. Within this
  range double arithmetic error is below 0.001 px even for a near-flat
  segment (the exact interpolation fraction is in [0,1], double has
  ample exponent range for float endpoint differences). A full pixel
  of x guard, rounded out to a whole wide tile, covers all touched pieces.
* A closed draw contributes no coverage before its first touched tile
  or after the last. Hybrid gaps use integer mask winding: at each sample
  height the half-open crossings of each closed contour sum to zero;
  horizontal edges change no winding. A row bucket accepts the whole
  row or none. After the last tile all its deltas are applied. The
  stored analytic accumulator is **not** used to decide Hybrid gaps.
  This is why this whole-draw bound does not authorize dropping an
  arbitrary left-hand part of a draw.
* The complete result is one base plus **all** dirty tiles, including
  explicit transparent overrides. A missing command does not mean read
  from the base. Compare every tile (including old locations) against a
  fresh build, packed CPU resolve, all RGBA and four sample alpha bits
  and the winning ordinal. A missing tile must have zero bits throughout.
  IDs for another package would require a fresh mapping or picks.

## Work including the cold picture

| 1080p change | Width | Draws built / 1,390 | Segments / fresh | Tiles resolved / nonempty fresh | Clears | Largest patch |
|---|---:|---:|---:|---:|---:|---:|
| one | 64 | 154 | 13,747 / 106,800 | 1,396 / 11,320 | 57 | 48 |
| six | 64 | 198 | 19,695 / 106,800 | 1,951 / 11,313 | 182 | 152 |
| camera | 64 | 1,390 | 105,870 / 105,870 | 10,878 / 10,878 | 0 | — |
| one | 16 | 152 | 13,546 / 106,800 | 3,196 / 22,844 | 186 | 168 |
| six | 16 | 197 | 19,630 / 106,800 | 4,841 / 22,817 | 543 | 464 |
| camera | 16 | 1,390 | 105,870 / 105,870 | 22,451 / 22,451 | 0 | — |

The local arms each scanned 1,251 draw pairs, 7,965 or 11,357 control
points including setup, and did 2,217 or 12,944 overlap tests (64 wide;
2,217 or 12,988 at 16). The pan took fresh work on all nine transitions,
zero draw comparisons, points or overlap tests. This is a bound on
planner work, not proof of zero time penalty. At 64 wide on the single
draw, the eight changed positions after the cold one required 264
resolves versus 9,056 occupied fresh tiles and 3,067 vs 85,440 segments;
the cold request is why ten positions only reach about 8×.

The smaller tile reduces absolute pixels (one draw: 204,544 vs 357,376)
but the unmodified builder **still writes a full header grid** at every
build: 291,600 vs 72,900 four-word headers across the nine local builds.
Neither that grid nor an extra read or copy of full planes is free.
As in the parent study, no per-frame base copy is needed to represent
the result. A dense float sink would still write at least 331,776,000
bytes over these ten 1080p outputs. No sink, GPU, encoding or timing in
this arm. A next native comparison should separate patch granularity
from header allocation and count consumer access to the complete image.

Compile with the README's `cxx` function:

```bash
cxx "$src/geometry.cpp" cpp/curve/src/flatten.cpp \
  cpp/render/tier0/src/{coverage,pattern,resolve,strips,thread_pool}.cpp -o "$out/geometry"
"$out/geometry" "$dir/1198.pdl"
```
