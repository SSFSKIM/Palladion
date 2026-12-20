# Keep the split. The largest losses are on uniform prefixes.

One CPU population at 320×180, W-3d f31→32, coordinator :371.
Joint source `dfdb6b56441544866e7b8e7a9d0ba168df8a2020`; receipt
`bb32f49381de4db6b6465671e5c60da90e4fd7ea:docs/doperpowers/ledgers/2026-12-20-rim-transfer.counts`.
Disjoint [0,30), [30,140), [140,250), [250,360) each ended in
PASS. Sum group component SSE over those slices, then divide by
3 times total group size and take the square root. Do not sum
repeated discovery or include the separate (190,127) control.

## The row bound transferred

The [gate](gate.h) queried all 377 active pixel-frames at eight
poses. 2,096 dry, 809 wet throughout the square, **111 partial**.
3,936 corner tests and 308 additional strip reads, at most three
strips per partial as [bounded](PREFIX.md). 924 clip planes, 4,621
distance evaluations and 1,338 intersections yielded 292 positive
pieces (1,171 vertices, largest ring six). In 61 poses both
sphere and wave cut the pixel, requiring 10,004 fan tests and 578
fan clips. Against the independent ordered triangle partition,
all checked wet and joint areas and first moments agreed within
1e−13. No fallback. This is a geometric result, not a claim about
the accuracy of light reconstructed from a centroid.

All 15 pixel-frames with partial poses improved vs uniform-only
(fixed on partial poses). Their RMS fell from 1.79010 to .30419.
On 14 affected adjacent pairs 13 improved and one worsened by
.16816 at (172,129). Across **all 360 pairs**, RMS in continuous
film codes was 4.23551 fixed, 2.75965 prior, .59153 uniform-only,
.49160 split. On just the 145 previously unscored pairs the
corresponding numbers are 4.33350, 4.33178, .85161 and .67564.

| Active work | Rays | Direct tests | Sorted hits | Shades |
|---|---:|---:|---:|---:|
| Fixed | 12,064 | 599,668 | 30,594 | 20,117 |
| Uniform only | 5,060 | 272,061 | 13,285 | 8,658 |
| With split | 4,899 | 258,645 | 12,692 | 8,076 |

The split pays additional geometry above; also charge shared face
collection, sorting, masks and region selection. Not GPU times.

## Why the remaining failure is different

The reference found simultaneous exposed-background paths on 106
active R15 pixel-poses. On **all 2,402** nonempty paid background
probes the chosen path was present and largest at that pose. That
does not mean the other paths are negligible. Signed IDs below
encode front/back orientation, not primitive correspondence.

* Wet f31 (182,120): R15 sphere fraction .000371. Every paid
  probe saw (7,−7,1); the path (7,−11,11,−7,1) carried .48337
  area-time. The centroid red error was −5.786 vs +.101 fixed.
  The largest increase in jump error was 5.887 here.
* Dry f32 (198,126): R15 sphere fraction .001328. One torus
  selection then seven floors, despite .31438 torus area-time.
  Red error +5.660 vs −3.101 fixed. The previous endpoint was
  fixed-only, making the new jump 6.754. Neither example changes
  under the partial-wave rule.

For the 23 pairs with varying suffix at either endpoint, fixed
→ split RMS was 1.17508 → 1.39009. On the four pairs where the
dominant dense path changed, .71980 → 2.57451. These overlap;
a change between frames need not imply spatial diversity within
one pose. The [diversity selector](../2026-12-20-rim-residual/flag.h)
therefore searches for projected boundaries and overlapping depth
intervals without using centroid lighting or a change in the
last paid path. It may flag a hidden edge, unmerged seam or
spatially disjoint surfaces, and cannot detect variation from shading
alone. Its selection and sorting costs need comparison against
ungated background quadrature, including the cost of collecting
faces if those cannot be shared.
