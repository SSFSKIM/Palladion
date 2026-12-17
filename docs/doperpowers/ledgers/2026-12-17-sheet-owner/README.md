# One owner per review pixel, with the full frame still required

**Compare a post-pass with 16 lanes per output pixel first.** It
leaves full frame production unchanged and pays a full texture read.
If reads dominate, compare fused ownership separately. Do not retile
the renderer just to fix the aligned 4K case: the current frame
composite already has 8×8 groups, unlike the earlier 64×4 producer.
For a required full **CPU** frame, continue to share its fetch and
reduce on CPU unless a measurement shows the extra path is worthwhile.

Private CPU [ownership probe](owner.cpp) at 1e144d575,
[observations](observed.txt). In the assigned checkout:
`bash docs/doperpowers/ledgers/2026-12-17-sheet-owner/run.sh`.
Uses the [same exact box and transport controls](../2026-12-17-sheet-cells/README.md).
No engine build, output API, GPU timing or file work. Independent
of the [terminal-sink handoff](../2026-12-17-sheet-cells/HANDOFF.md).

## Which end owns the reduction?

For each cell pixel, compute its two source intervals directly from
the global output ordinal. For enlargement reduce to source size on
that axis and replicate on host. No shortened last box or padded tap.
A team of L lanes within a workgroup owns one rectangle. Lane j takes
local row-major offsets j, j+L, … inside **that** rectangle. Reduce
componentwise u32 sums in a tree, then apply the bias and divide
once by the actual footprint. Disabled tail lanes contribute zero
and still participate in synchronization. Four consecutive teams
finish a group together and own the existing packed output words;
the scalar control processes 64 independent outputs per group.

* **Post:** point-read each original final RGBA8 texel once. Keep the
  texture for its other consumer(s). Use either one lane per output
  or 16 or 64 cooperating lanes. The scalar control and the two
  trees differ in work distribution, not data volume.
* **Fused:** each owner also produces the final RGBA8 pixels it visits,
  writes each at its original address and uses the same codes locally.
  This avoids only the post-pass read. It does **not** avoid rendering
  or full-target storage, nor the upstream reads needed to produce it.
  A pure index-based code generator models that last step. Verify all
  full target bytes and prove a disjoint complete partition by counting
  writes to every pixel. No inference about native shading arithmetic.
* **Fixed producer grids:** independently intersect each 8×8 or 64×4
  source tile with every affected box and sum its unrounded parts.
  Compare against both, not just the less convenient one. A packed
  split accumulator needs 12 bytes per split box before addressing
  and initialization. Separate emitted partials need 12 bytes per
  intersection of split boxes before combining. These are alternatives.
  Even whole boxes still need safe output word ownership. A group
  owning one pixel cannot independently overwrite its neighbour's
  packed bytes; account for staging or coordinate those owners.

All seven shapes agreed with the exact stock loop after expansion,
including irregular widths, portrait, enlargement and the last partial
group. Fused target bytes matched the independent full raster in both
team sizes. This is a control on addressing and reductions **given**
the same final codes. Native parity still needs checks of final colour,
entities, cut boundaries and retry lifetimes. The legacy
[2D](../../../../shaders/frame/composite_2d.slang) and
[3D](../../../../shaders/frame/composite_3d.slang) entries admit
individual pixels, and only ONE or LAST writes the final target
([composite_common](../../../../shaders/frame/composite_common.slang#L134)).
Never send an out-of-bounds lane home early across a group barrier.
The model assumes arbitrary order inside the finalized image, not
access to source pixels from a band that hasn't been produced yet.
For such cuts use post after completion or keep exact partials.

## What changes at 4K

| source → cell | split boxes 8×8 / 64×4 | corresponding partial contributions | output pixels |
|---|---:|---:|---:|
| 3840×2160 → 480×270 | 0 / 129,600 | 0 / 259,200 | 129,600 |
| 3839×2159 → 479×269 | 126,267 / 128,851 | 442,416 / 387,430 | 128,851 |
| 4093×2159 → 480×253 | 120,947 / 121,440 | 454,766 / 393,675 | 121,440 |
| 1920×1080 → 480×270 | 0 / 0 | 0 / 0 | 129,600 |

On aligned 4K, 64×4 early partial rounding corrupts 71,608 boxes
in this fixture. With the legacy 8×8 grid each box is already local.
The slightly different 3839-wide case has the opposite result: using
8×8 still needs 1,515,204 B of compact cross-group sums or 5,308,992 B
of emitted partials. Destination ownership avoids both.

| source | 32-lane issue slots, scalar / 16 / 64 | 32-byte sector touches, scalar / 16 / 64 |
|---|---:|---:|
| 3840×2160 | 8,294,400 / 8,294,400 / 8,294,400 | 8,294,400 / 1,036,800 / 1,036,800 |
| 3839×2159 | 8,757,792 / 8,360,480 / 8,578,432 | 8,269,047 / 1,497,972 / 1,944,186 |
| 4093×2159 | 9,326,880 / 10,752,000 / 13,830,016 | 8,252,323 / 1,884,688 / 2,123,406 |

On aligned 4K, 16-lane teams require four rounds vs one for 64,
but 1,944,000 vs 8,164,800 tree merges. Their modeled groups use
768 vs 3,072 B local storage for three u32 planes and five vs seven
barriers including packing. Count each 32-lane iteration with work
as 32 issue slots. Count distinct sectors within each iteration on
a hypothetical tightly linear array, reads for post and writes for
fused. No cache or swizzle inference. A scalar owner can have fewer
issue slots than a team when boxes straddle a team-size threshold;
it also needs no tree. Use scalar for enlargement. At the other
extreme 512×65 → 8×1 has only two team groups and 260 rounds at
16 lanes. These figures alone do not choose a native winner.

## Single-position payload, not process peak

At 3840×2160, every arm retains the **33,177,600 B** target. Post
reads another 33,177,600 B; fused does not. Both emit 388,800 B and
need 777,600 B more live if separate device and readback buffers
overlap. The sum with the target is 33,955,200 B. No per-image split
accumulator in either owner route. Group scratch is per concurrent
group, not multiplied by the entire dispatch. Test images, coverage
bitmap and materialized comparison arrays are verification-only.
If a full CPU reader also downloads the target, an added cell
download brings logical readback to 33,566,400 B rather than saving
any. A GPU-only consumer requires that target but not that download.
These are per-position logical figures; slot overlap, allocator
rounding, upload/readback lifetimes and any extra host copies need
their own accounting.
