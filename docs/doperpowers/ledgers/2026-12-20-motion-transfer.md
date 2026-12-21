# Which moving edges warrant a different resolve?

**Keep the area-and-time correction as a selective CPU candidate.
Do not change the preset.** Correct coverage by visible lighting
region before film, not by object ID, and preserve the ordinary path
where a competitor can be in front. This matters even when every
ray agrees. These controls do not measure GPU time or demonstrate
whole-frame improvement.

## A moving bar, including its internal crease

W-3d mesh fixture, frames 50–52. Same opening plus seven later
samples at 2j/15 of the aperture; weights (1,2,…,2)/15. Compare
four spatial rays per pose with a signed area integral over moving
edges, including changes between faces. Shade the represented lit
regions at the existing j=4 pose, including floor uncovered between
sample times. The reference clips front triangles and integrates
light at 192 shutter midpoints. Errors below are in continuous RGB
levels on the 0–255 scale after film.

1. [Spatial control](2026-12-20-boundary-light.counts#L142),
   source `448966de6`: an isolated, scene-specific test admitted
   9,061 of 20,337 discovered 1080p pixel-frames. Fixed RMS 1.3603,
   reconstructing missing lighting at each pose .6546. At (652,1048)
   in frame 51 all 32 rays missed the top. But at (694,996) in frame
   52 the old spatial error partially cancelled a temporal error.
   Correcting space alone made it worse by 4.03 levels.
2. [Temporal control](2026-12-20-edge-time.counts), `425cd1295`:
   integrate the signed swept areas between matching edges, including
   the unsampled tail. On the same 9,061 sites, one light per active
   region plus swept areas reduced RMS .6579 → .1718. A coarse single
   diagonal lost (.8678); simply holding the tail left .6468.
3. [Visibility and lighting](2026-12-20-packet-time.counts#L191),
   `469cdf7db`: exclude other draws over whole pixel groups and the
   shutter using swept bounds before applying the correction. On
   19,376 admitted sites the same light budget left 34 pixels off by
   more than one rounded level; each lacked light for newly exposed
   floor. Paying for missing light eliminated those misses. Remaining
   adjacent-frame peaks were on **changes in eligibility**.
4. [Refine only refused groups](2026-12-20-refined-time.counts#L141),
   `cb090e2b7`: a masked second traversal gave the same decisions
   as per-pixel exclusion, using 20,050 bounding-box visits including
   the first traversal rather than 557,563. These are work counts;
   splitting, projection, edge integration and lighting are additional.
   At 1080p 19,492 of 20,337 sites passed. On this cohort fixed →
   corrected RMS **1.416 → .0456**, peak **24.595 → .2103**, pixels
   off by more than one rounded level **4,626 → 0**. On the original
   20,585 adjacent pairs peak fell 1.517 → 1.037. At 320 pixels wide
   on 738 original pairs it fell 7.346 → .368. Including newly
   auditable pairs changes the population. 84 attempted pairs at
   1080p and eight at 320 remain unscored. The residual peak at
   (649,1049) includes a pixel not cut at any of the eight instants.

The last figure is **not** a promise of perfect continuity. A boundary
can traverse a pixel entirely between poses. Opening visibility and
picking remain separate requirements. Rejecting an ambiguous group is
necessary; using a large group as the final rejection unit can itself
cause a flash.

## What transfers, and what fails

- [Changing contour identity](2026-12-20-sphere-transfer.counts),
  `396f3ce65`, three positive sites at width 320, not a census.
  Rebuild the contour and first moments at each pose. A quad switches
  the visible edge between j=2 and j=3; do not assume the bar's
  persistent correspondence. At frame 32 (181,148) four rays gave
  RGB (238,210,177); region centroids and the 192-pose reference both
  rounded to (242,217,185). At (173,138) both candidates still rounded
  green one level too high. At frame 31 (190,122) a wave was in front:
  reject rather than shade the ball.
- [Varying light](2026-12-20-region-light.counts), `9640db7b8`:
  identical anchor inputs can conceal a moving highlight. At 1080p
  the moving glossy test had 37.97 RMS with one shade. At the same
  eight poses, centre lighting recovered that motion but still missed
  1,613 sites by over one continuous level on a bevel. This is a
  **spatial** comparison at common times, not an M192 result.
- [Bevel integration](2026-12-20-bevel-light.counts), `b139f0d6c`:
  two samples following the normal variation reduced the 1080p peak
  from 10.50 to .452 at 54,944 top shades. But at width 320 that
  pair left a 14.14 peak. Integrating perspective-weighted sections
  along this one-dimensional normal field reached .0072 and .0161
  peaks at 221,856 and 21,612 top shades respectively. The choice
  depends on projected normal variation, not resolution alone. No
  general material selector follows from this fixture.

## Catching edges between poses

**Keep event discovery for fast, persistent edges.** In the
[follow-up](2026-12-20-axis-events.counts#L153) at `70a7f50bc`,
the bar crossed (649,1049) between two samples, but never cut the
pixel at a sample. The error in the jump to frame 52 fell from
1.03683 to .00974. A different pixel, (642,1053), looked like floor
at **every** pose, yet was partly covered after the last sample.
Its peak colour error fell from .682 to .00095. Adjacent (641,1053)
also looked like floor at every pose and correctly stayed untouched.

Over the original [20,585 adjacent pairs](2026-12-20-axis-events.counts#L197)
at 1080p, the peak fell 1.03683 → .26418 (now at a previously treated
edge), RMS .05725 → .05344. 343 improved and 127 worsened, by at
most .01473. Among all 21,185 scored pairs after expansion, peak
1.83790 → .26418. 86 pairs remain unscored. At 320 pixels wide the
original peak stayed .36751: no case here for paying the extra work
on that preview.

For this known camera and box, a projected material point moves less
than .88 pixels per axis from the nearest pose, including the tail.
Take the one-pixel neighbourhood of the **complete** cut union before
any exclusions. Find actual finite-segment crossings in shutter time
before accumulating signed areas. A nearby sample alone is not enough
to accept a pixel: inherit visibility only inside an already proven
rectangle, otherwise recheck. Across the three 1080p frames:

- 7,339 extra candidates; 58,712 edge tests, 4,437 roots and
  121,861 intervals. Of 770 events, 651 inherited exclusion;
  checking 119 more cost 2,068 extra box visits. 15 were refused.
- 755 added pixel-frames including 728 tail-only. 6,040 extra pose
  states, 1,173 extra signed updates. The new sites used 617 anchor
  lights plus 343 new top and 137 new floor evaluations. No change
  to the original 19,492 corrected sites. The dense 192-midpoint
  check found no missed change inside the neighbourhood, but did
  not see 32 nominated events; it cannot rule out shorter contacts.

This tests where to apply the previous correction, **not** a new
shutter preset. Costs also include the tile masks and event lists.
The bound cannot be transferred to newly appearing contours or
unknown camera paths. This is not full-frame or device evidence.

### Which work to retain

- Keep **both** gaps and the tail. No added pixel had both events.
  Subtracting the [tail-only sum of squared errors](2026-12-20-axis-events.counts#L183)
  (proportional to count × RMS²) leaves 27 gap crossings with 41.6%
  of the original error on the 755 additions. Their RMS fell .51642
  → .00758; the 728 tail crossings account for the other 58.4%.
- Keep the inherited visibility proof. It avoided 18,831 of 21,702
  marginal scalar box visits, including both frame-51 positives. For
  the remaining 119 queries in 80 tiles, compare scalar and grouped
  traversal on device before selecting either: grouping cut visits
  2,871 → 2,068 but raised plane pairs 8,107 → 10,989 and transformed
  planes 9,584 → 50,112. Fewer boxes alone is misleading.
- Charge all 1,097 lighting evaluations on the additions, not just
  480 for newly exposed regions. Every lit region seen by the
  midpoint reference on admitted sites was represented. The
  [remaining peak jump](2026-12-20-axis-events.counts#L201) joins
  two previously corrected pixels with their lighting accounted for.
  Enlarging the search area would not correct that error.

## Changing silhouette: whole-rim test, not selected examples

**Keep fresh contour discovery per pose; do not assume the ball
always covers the floor directly.** At `13ff03c36` on the original
320×180 frames 30–32, 576 of the 596 [rim pixel-frames](2026-12-20-rim-census.counts#L77)
were cut at one or more of the eight poses. Reconstructing coverage
and first moments afresh avoids assuming the same face remains front.
The independent mesh reference uses 192 midpoints; it never selects
the candidate pixels.

- The visibility check admitted 321 cuts, declining 255. Only 13 of
  20 extra reference sites had an isolated backdrop; score those
  without correction. **334** scored rim sites, not 596: RGB RMS
  5.219 → .287, peak 54.10 → 2.73, pixels wrong by more than one
  rounded level 124 → 6. Of the 321 corrections 292 improved and 29
  worsened (maximum loss .505). On 24 corrected sites at a contour
  change, ten misses above one rounded level fell to zero.
- **405 of 731** adjacent pairs were [scored](2026-12-20-rim-census.counts#L87)
  with clear support on both sides. Peak error in the change of colour
  47.137 → 2.728, RMS 4.545 → .303. On the same pairs the remaining
  spatial RMS at common times was .0030 versus .3033 from the two
  clocks. These are correlated residuals, not additive RMS values.
  The worst remaining jump ends at f32 (202,136): no sampled cut,
  but .001836 sphere coverage in the dense reference.
- Declined cuts account for 57% of the original squared **coverage**
  error, not necessarily 57% of visible error. The f31 (190,122)
  foreground wave still triggers refusal. Handling a translucent
  layer needs both the foreground contribution and the ordered
  background on rays not covered by the ball. More temporal samples
  do not establish that order.

## A full transmitting layer can be handled, not ignored

Frame 31, 320×180, [nine squares](2026-12-20-mixed-rim.counts)
around (190,122), private CPU source `0ee3dc48f`. Each has exactly
one translucent wave in front throughout the shutter. The negative
(190,127) has no such guarantee and was refused. On each side of
the moving silhouette, shade the actual ordered layers at that
region's centroid. The exposed background sees **two torus hits**
on each of the 58 sampled complement rays, not just a bare floor.

At the [centre](2026-12-20-mixed-rim.counts#L39), four rays estimated
50% ball coverage versus 31.66% at 192 midpoints. With fresh clipped
areas at the original eight poses the estimate was 31.62%. After
film the RGB codes went from (224,199,181) to (210,187,176),
matching the independent projected-triangle reference. The reference
splits changes in depth order inside the pixel before integrating
the ordered stack. Its two quadratures differed by less than
.000001 level here; this does not bound shutter sampling error.

All five cut sites improved: peak error 13.864 → .04713.
The four uncut sites all worsened slightly (peak .00067 → .00124).
Keep ordinary sampling outside the cuts. Across all nine, the
candidate took 104 centroid rays and 324 shades, versus 288 rays
and 910 shades. Geometry, exclusion, clipping and sorting are real
additional work. This does not establish a speedup, a general
transparency algorithm or a correction for all 255 refusals.

## Test the wave correction beyond the selected patch

**Keep the partial-wave split; reject a single background sample as
a general rule.** [Four disjoint CPU slices](2026-12-20-rim-transfer.counts)
at `dfdb6b564` cover the 360 locations selected by the rim census
across frames 31 and 32, including both endpoints (391 rim sites,
329 adjacent). Each binary passed. The third shell exited 1 at the
post-run load guard after PASS, scratch removed; the last slice ran
on another host. No speed inference. Pool component SSE before
dividing by 3n and taking the square root. Errors below are continuous
film levels against the 192-midpoint ordered reference; for pairs,
difference the signed errors at the two frames before scoring.

| Set | n | Four rays RMS | Previously eligible only | Uniform wave only | Split partial wave | Four rays → split peak |
|---|---:|---:|---:|---:|---:|---:|
| R15 cuts | 377 | 4.962 | 2.891 | .556 | .431 | 66.623 → 5.786 |
| Newly attempted cuts | 151 | 4.557 | 4.557 | .814 | .594 | 66.623 → 5.786 |
| Partial wave | 15 | 1.789 | 1.789 | 1.790 | .304 | 6.310 → 1.567 |
| All pairs | 360 | 4.236 | 2.760 | .592 | .492 | 66.623 → 6.754 |
| Varying exposed paths | 23 pairs | 1.175 | 1.175 | 1.454 | 1.390 | 4.821 → 6.754 |
| Dominant path changed | 4 pairs | .720 | .720 | 2.575 | 2.575 | 2.007 → 6.754 |

The last two rows overlap; neither defines the candidate mask.
The peak jump ends at (198,126). On f32 the sphere covers just
.00133 at the candidate clock. The exposed paths split .68429
floor / .31438 torus then floor. Giving that mass to one path per
instant changes red error from −3.10 to +5.66. At (182,120) f31,
all eight paid background rays omit the .48337 secondary path.
Integrating the clipped paths even at the same eight poses cuts
the latter red residual from −5.79 to +.32. Raising shutter rate
alone is the wrong first response.

All 15 spatially partial cuts improved vs uniform-only; 13 of 14
corresponding pair errors improved and one worsened by .168.
Of 3,016 candidate poses, 111 needed wave splits, with 10,004 fan
tests and 578 clips. Active rays 12,064 → 4,899 and shades 20,117
→ 8,076; another 10,976 fixed rays outside the mask in both arms.
These counts exclude discovery, gathering and reference work.
No failed candidate poses; the 14 cuts missed by R15 stay fixed.
The next comparison should preserve several background paths even
when the sphere is too small to hit any of the four fixed lanes.

## Preserve background diversity with positive weights

[Same population, four complete slices](2026-12-20-rim-residual.counts),
`c63568470`. Weight the four fixed background paths by transmitted
area in their respective quadrants, including virtual views behind
the ball. The foreground wave and sphere still use their joint
moments. Check each mass against independent projected partitions;
7,810 checked, maximum discrepancy below 6e−14. Adaptive uses this
only on geometric boundary or possible ordering changes, without
consulting dense samples. No temporal history.

| Pair RMS / peak | Fixed | Single background | Four quadrants | Adaptive |
|---|---:|---:|---:|---:|
| 360 pairs | 4.236 / 66.623 | .492 / 6.754 | .356 / 3.218 | .356 / 3.218 |
| 23 varying paths | 1.175 / 4.821 | 1.390 / 6.754 | .374 / 1.617 | .374 / 1.617 |
| 4 dominant changes | .720 / 2.007 | 2.575 / 6.754 | .205 / .352 | .205 / .352 |

At (198,126) f32 red error goes from +5.66 to −.74; at (182,120)
f31 from −5.79 to +.50. The changing-background regression reverses
in aggregate, not everywhere: versus single background, 53 pair
peaks improved and 31 worsened, at worst +.470 at (197,126).
The largest remaining jump ends at (173,130), not a prior peak.

The geometric selector found all 106 diverse **active poses**,
plus 392 false positives. At pair level it missed 2 of 23, since
an unchanged neighbour can have a varying background. Active rays
are 12,064 / 4,899 / 10,997 / 6,348 in table order. Adaptive ran
54,120 quadrant fan tests rather than 290,608, but the flag alone
used 647,660 sort comparisons, plus a separate face collection.
Keep the four-weight estimator as the quality control; the flag
is not yet justified on speed. A cheaper conservative selector or
a shared face classification needs a separate comparison.

## Route and shade from one face list

**Prefer the local edge grouping for this short sequence.** The
[active-pose control](2026-12-21-rim-adjacent/study.cpp) collects
once per pose and shades only the selected path. It takes no old
colour, fixed rays or reference records as input. Compare the
decision before examining either lighting control, then compare
each resulting wave, ball, background and ordered background
draw sequence with the frozen CPU driver. Unexpected prefix or
trace failures refuse this fixture rather than defining a general
fallback.

[Result](2026-12-21-rim-adjacent/active.counts), `2657de37e`.
Both selectors reproduced **every** route: 614 fully covered
poses, 1,033 with floor only behind the foreground, 386 depth
ambiguities and 112 boundary flags, 871 other negatives. All 498
quadrant and 2,518 centroid results agreed, including ordered
suffixes and fallback status. The standalone lighting path traced
6,348 rays with 387,006 face tests and 11,553 shades. It still
sorts ray hits. No new quality policy or independent 192-step
integration here; these are the 3,016 active poses only, not the
inactive neighbours, reference-only misses or a full image.

| Work across 2,402 selector calls | Sorted | Local | Mesh mates |
|---|---:|---:|---:|
| Per-query edge sort comparisons, summed | 647,660 | 0 | 0 |
| Segment tests | 18,205 | 19,857 | 19,857 |
| Additional endpoint transforms | 36,410 | 0 | 39,714 |
| Segment plane tests | 42,712 | 46,384 | 46,384 |

The sorted diagnostic collected 119,539 candidate faces just for
the selector. The shared candidate examines the same faces within
the lighting lists (149,917 entries across 3,016 collections).
The old driver additionally collected 43,411 entries in 498 calls
to verify the quadrant result **after** the centroid. That latter
duplication belongs to its instrumentation; don't charge it to
a renderer already shading one path. The standalone comparison
includes 54,120 quadrant fan tests. All controls run separately
from candidate accounting.

- [Local](2026-12-21-rim-adjacent/local.h): defer edges until the
  depth test declines. Rescan 26,440 faces in 983 lists. Assign
  79,320 events to 51,186 signed groups with 46,238 full key
  comparisons. Only one occurrence in each direction cancels;
  count excess incidents, don't toggle through duplicates. Reuse
  transformed endpoints in vertex-index order. 8,192 B peak group
  capacity plus 1,056 B directory; 31,456 B of live-bit clearing.
  The sorted control had 8,192 B peak key capacity alone.
- [Mates](2026-12-21-rim-adjacent/mates.h): one byte per background
  triangle plus scratch shared across draws. 76,310 toggles and as
  many lookups; no exceptional groups on this mesh. Construction
  visits 1,374,252 incidences and performs 2,055,137 bucket tests,
  with 2,066,692 B build scratch and 533,149 B retained including
  object and masks. Consider only if that index is already useful
  or amortized over many views.

These alternatives do different work. Neither the smaller comparison
count nor a shared collection is a timing result. Both still pay
for 130,332 background vertex depths and 544 band tests. The
classification decisions are identical, so neither solves the
pair-level misses above.

### Reproduction

Use the new study from this revision with its **frozen dependency
tree**, not similarly named current headers. In fresh private Linux
scratch with a single CPU, `tmp` the empty scratch path and `one`
the guarded command runner, pipe the following archive into
`source docs/doperpowers/ledgers/2026-12-21-rim-adjacent/run.inc`
from the checkout. The [recipe](2026-12-21-rim-adjacent/run.inc)
extracts and compiles only a standalone CPU translation unit.
Discard that private scratch after the run.

```sh
b=docs/doperpowers/ledgers
git archive c63568470b4c1a1cd252736669ff14924d7cd675 \
  perf/tools/w3d/src/w3d.cpp "$b"/2026-12-17-shot-ggx/{world,film}.h \
  "$b"/2026-12-20-axis-predepth/sweep.h \
  "$b"/2026-12-20-{sphere-transfer,mixed-rim,rim-transfer,rim-census,rim-residual}
```

## Keep one transformed face per active tile

[Masked CPU traversal](2026-12-21-rim-adjacent/tile.h), same
3,016 active poses, 224 occupied 8×8 tiles over both shutters.
Group pixel cones by column and row. Evaluate each node's near plane
once, then its x planes for the active columns and its y planes for
the surviving rows. At a leaf, reject outside triangles **before**
transforming their vertices and normals. Preserve the scalar test:
each cone plane can pass on a different vertex. The narrower rule
that one vertex has to lie in the pixel would drop spanning faces.

[Two runs](2026-12-21-rim-adjacent/tile.counts) with the same recipe.
Every one of 149,917 face entries matched a fresh Camera::collect
in order, identity, facing, transformed vertices and normals, cross
products and determinant. All selectors, active lighting results
and ordered background sequences remained exact. The scalar counts
below sum arriving mask populations at the respective nodes and
leaves. The original collector constructs a Face at leaf entry,
before its back-face and plane tests.

| Across active poses | Individual cones | Tiled |
|---|---:|---:|
| BVH node visits | 960,228 | 156,422 |
| Triangle visits at leaves | 558,770 | 172,352 |
| Face constructions including rejected | 558,770 | 116,341 |
| Face entries returned | 149,917 | 149,917 |

Of the tiled constructions 36,487 were back-facing opaque
triangles. The other 79,854 matched the independently counted
distinct (draw, face) pairs per tile. The untiled control
`fd4cc5c05` emitted all duplicates separately. Tiling required
96,096 plane setups, 1,681,731 box-plane tests, 1,234,679
triangle-plane tests and 1,860,292 vertex tests. Node visits are
not unit-cost equivalents.

At `a9ffbeee6` the final gather copied 35,980,080 B of face
payload from the per-tile pool into query vectors. At `ded92da95`
both selection and lighting borrowed the ordered links instead.
Both wrote 599,668 logical bytes of indices. The latter avoids
the gather but adds 399,916 indexed reads for lighting and 165,836
for local grouping (244,321 instead with mates). Peak capacities:
491,520 B for the pool and 44,288 B for links plus a 1,536 B
directory. These exclude growth copies, the active tile map, the
stack and the independent audit. The 24 B view is synchronous:
neither it nor a reference into the pool survives another tile.
These are CPU work and logical data counts, not a hardware speedup.

## Delay normal transforms until a ray actually hits

The tiled path still built all three shading normals per candidate.
At `0c0f35539`, a control counted 349,023 normal transforms for just
18,278 raw hits. The specialized [direct path](2026-12-21-rim-adjacent/tile.h)
keeps the positions, two edge vectors and a cross product in the
tile, not projected interpolation planes or shading normals. Leave
the orientation calculation alone. Read and rotate the three
normals only on acceptance. This costs three indexed vertex reads
per hit, including repeat hits; it does not cache normals.

[Receipt](2026-12-21-rim-adjacent/direct.counts) at `c840fe857`,
same invocation. 54,834 normal transforms, pool capacity 491,520 →
344,064 B. Of 387,006 face–ray pairs, 164,631 and 149,360 rejected
on the first and second barycentric signs. No parallel rejects.
That leaves 146,030 barycentric divisions instead of 774,012 in
the scalar expression; another 18,278 for depth. Compare signs
before division only when a negative result cannot round to
negative zero. Keep the exact divisions and original test for the
sum; no approximate reciprocal. These are source operation counts.

After candidate lighting, replayed all those rays against fresh
scalar faces. Compared acceptance before sorting or deduplicating,
including every rejected pair, and depth and normal components on
each raw hit. The 149,917 ordered face entries still matched in
identity, facing and transformed positions. The extra ray log and
controls are audit work; the measured 40 B list view includes its
references to audit and counting state. No projection-mode,
full-frame or elapsed-time claim.

## Reject one cone, accept a wall of its neighbour

**Do not test every surviving box for containment.** The minimum
corner certifies all enclosed vertices and child boxes, but its
cost outweighed the saved tests. Instead share an existing rejection.
Two adjacent pixel cones use the same separating plane with opposite
signs. If the box maximum falls below −1e−8, its minimum for the
opposite wall exceeds +1e−8. This proves just that wall, not the
entire adjacent cone. Pass a mask by value down the traversal.
Only the near plane gets an explicit minimum test.

[Same guarded run](2026-12-21-rim-adjacent/walls.counts) and
ordered comparisons as the [direct control](2026-12-21-rim-adjacent/direct.counts).
Count one dot per evaluated box extreme or triangle vertex against
a plane, not one per triangle test. Excludes setup and mask work.

| Variant | Box maxima | Extra minima | Triangle vertices | Total dots |
|---|---:|---:|---:|---:|
| No inheritance | 1,681,731 | 0 | 1,860,292 | 3,542,023 |
| Explicit minimum, `9838c17db` | 1,312,311 | 1,140,839 | 1,359,498 | 3,812,648 |
| Reuse rejection, `ba4a65bd7` | 1,327,555 | 2,912 | 1,452,061 | 2,782,528 |

Verified opposite rounded coefficients and offsets on 40,768
wall pairs. This check rejected `8d4ff1cc4`: screen y increases
down, reversing the order of the row planes. The correction stores
both axes in screen order while preserving the original evaluation
order. All 149,917 face entries, 387,006 ray decisions and 3,016
active lighting results still matched. No timing inference.

### Reuse vertex tests without losing the boundary

[The same comparisons](2026-12-21-rim-adjacent/vertex.counts)
passed with a 512 B direct-mapped cache per draw and tile,
`18ba3012c`. A record holds the vertex index plus two acceptance
bits per geometric wall: unknown, one side, the other side or
both. The two cones both admit the tolerance band. Negating a
single bit failed that control at `3db051aa3`.

868,958 of 1,452,061 vertex queries reused a result. That reduces
box-plus-vertex plane dots from 2,782,528 to **1,913,570**, paying
for all lookups, 193,715 tag installations including 170,728
replacements and 1,490,944 B of resets. It does not reduce face
or lighting work further. Compare the shared-list, tiled and
vertex-cache choices independently if measuring on a device:
extra mask logic, indirection and cache pressure are not captured
by a count of dot products. These trials preserve the weighted
background estimator. They do not make that estimator equivalent
to the four original samples.

## Transfer the geometry path to two whole mesh frames

This is a different lighting test. **No experimental background
weighting**: use the frozen direct scalar reference, with four
spatial lanes per pixel and pose. Run the same recipe at
`0161d4fe2`, passing 31 or 32 as the argument to run.inc. The
[whole-frame control](2026-12-21-rim-adjacent/frame.h) covers
each pixel of both 320×180 W-3d mesh views. Camera at f+j/15 for
j=0…7, weights 1/15 then 2/15 each, ordered lit layers to opacity,
AgX and the private background. Opening tag = nearest draw on the
first spatial lane of pose zero, zero if empty. This is the CPU
fixture's direct-ray policy, not production raster, Screen or
a comparison of alternative visibility estimators.

[Every exposure](2026-12-21-rim-adjacent/mesh.counts), scalar
weight, opening tag, shade count and unrounded film triple agreed
with the separate per-pixel camera path. Both use the same shading
function and accumulation order. The pre-sort audit also compared
every ray against every returned face. RGB sums are diagnostics,
not the equality test.

| Work or capacity | Frame 31 | Frame 32 |
|---|---:|---:|
| Pixel-poses | 460,800 | 460,800 |
| Eye rays | 1,843,200 | 1,843,200 |
| Face–ray tests | 63,078,352 | 63,074,120 |
| Accepted hits | 2,542,983 | 2,543,063 |
| Scalar → tile box visits | 68,944,910 → 6,557,866 | 69,034,978 → 6,525,586 |
| Scalar → tile face starts | 32,917,051 → 8,740,293 | 32,968,084 → 8,738,394 |
| Peak face vector capacity, B | 5,505,024 | 5,505,024 |
| Peak link vector capacities, B | 282,624 | 294,912 |

The sparse rim's much smaller pool is **not** a whole-frame bound.
The number of logical link bytes equals the number of ray tests
only because each 4-byte link serves four rays. This transfer still
constructs a tile's complete candidate pool before knowing which
triangles hit. No hardware or elapsed-time inference.

## Stream fixed lanes without a candidate pool

**Intersect at emission for the fixed four-lane experiment.** Each
triangle passing the tile tests is already paired with the bits of
its requesting pixels. Intersect those rays immediately, retaining
accepted hits in traversal order. After the tile, sort and resolve
each lane as before. This is not the adaptive rim path: that one
needs a face list to decide which directions to sample.

[Same mesh views](2026-12-21-rim-adjacent/stream.counts) at
`8b992abcc`, passing `31 stream` then `32 stream` in separate
invocations. At `49e3def2b` the no-pool control failed. Now no
face pool or candidate links are allocated. Matched the fresh
scalar hit lists before sorting at every ray (including their
original face ordinals, depths and normals), then the complete
exposure, weight, opening draw, shade count and film at every
pixel. Comparing to the prior materialized arm also gives the
same traversal and intersection counts.

| Tile storage or work | Frame 31 | Frame 32 |
|---|---:|---:|
| Peak live hits per tile / max per lane | 2,328 / 10 | 2,350 / 10 |
| Retained stack capacities | 156,480 B | 152,960 B |
| Ray and stack descriptors | 12,800 B | 12,800 B |
| Logical hit appends (bytes) | 101,719,320 | 101,722,520 |

The sum of the named hit storage and descriptors is at most
169,280 B here, vs the earlier 5,505,024 B **pool alone** plus
links. Neither is total memory: the common Tile object still
includes its empty link directory; vector growth, traversal,
output, oracle and allocation overhead are separate. Ten hits is
an observation, not an admission limit. No native timing claim.

## A material you cannot pick still changes the picture

**Do not use the opening pick buffer as an edit map.** In the
mesh-only 320×180 views, the lower of two coplanar panes (draw
12 under 13) never won a single affected opening pick. Recolouring
it and changing its opacity from .5 to .8 still changed 1,620
RGB8 pixels over the two frames. The moving opaque sphere also
affected 356 pixels that its opening picks missed.

[Revision driver](2026-12-21-rim-adjacent/revise.h),
[receipts](2026-12-21-rim-adjacent/edit.counts) at `13d15e594`,
same recipe with `31 revise` or `32 revise`. The opening-only
negative at `b1c3b3b46` lost 200 shading results in frame 31.
During cold streaming mark **all** shaded draws before the opaque
stop across every lane and pose. Transpose those 16-bit unions
into per-draw lists of nonempty 8×8 tile masks. Reset just the
selected output sites and stream every pose for those bits, in
order. Without rebuilding the index, first change emission on draw
5, then revise draw 12, keeping the sphere revision.

| Frame, edit | Linear changes / selected | RGB8 changes | RGB8 missed by first ID | Eye rays | Face–ray tests |
|---|---:|---:|---:|---:|---:|
| 31, sphere | 680 / 680 | 680 | 200 | 21,760 | 975,844 |
| 32, sphere | 673 / 673 | 673 | 156 | 21,536 | 816,108 |
| 31, pane | 791 / 791 | 778 | 778 | 25,312 | 1,077,152 |
| 32, pane | 852 / 852 | 842 | 842 | 27,264 | 1,107,376 |

A full redo is 1,843,200 eye rays and over 63 million face–ray
tests per frame. Cold setup scanned 57,600 masks per frame;
the mask field is 115,200 logical bytes within the 48 B output
records. Inverted lists retained 25,952 / 26,208 B including
vector objects and slack. Fresh full-picture references checked
every site after each edit, not just those selected, including
linear RGB, weight, dependency mask, opening, shade count and
unrounded film. Colours that round alike still require the right
linear value.

This assumes unchanged camera, geometry, order, clock and local
shading. Neither edit crosses an opacity class; changing the class
can reveal unseen geometry and changes face culling. No indirect
light or shadow dependency is modeled. No timing or native claim.

## Further edits without new rays

**For repeated edits to a known draw only.** Capture an ordered
[lighting tape](2026-12-21-rim-adjacent/brush.h) as the sparse
repair runs. Store two binary64 factors per shaded layer with
draw and lane, preserving the order of each multiply and add in
the frozen GGX evaluation. Do not pre-multiply opacity or subtract
the old layer from the resolved colour. At the next edit regenerate
the ordered transmission and the full eight-pose fold from the
tape. No intersections, normal transforms or fresh GGX factors.

[Full-frame comparisons](2026-12-21-rim-adjacent/brush.counts)
at `f43665835`, same revise arguments. First edit the sphere as
above, replay a second emission, then revise the pane over that
result, then replay new pane paint at .125 opacity. The first
revision per draw pays the earlier geometry work plus recording;
each tape is discarded before changing targets. Replay matched
fresh whole pictures, including floating exposures, dependencies,
picks and display values. No unedited endpoints are recorded.

| Frame, target | Replay sites | Layer evaluations | Retained tape, B |
|---|---:|---:|---:|
| 31, sphere | 680 | 27,948 | 482,076 |
| 32, sphere | 673 | 26,117 | 450,879 |
| 31, pane | 791 | 81,504 | 1,393,638 |
| 32, pane | 852 | 87,596 | 1,497,812 |

Storage includes the object and vector capacities, not the image
or draw index. This fragment of the screen alone can take more
than a megabyte. Lighting and all other materials remain fixed
during each capture/replay pair. Roughness and opacity class changes
at the target are refused (negative control at `3a9c2b6bf`).
This is not a persistent cache with cross-job invalidation.

### Keep the unlit operation, not its two factors

When the normal points away from the sun the frozen shader returns
only emission and ambient. Encode that case with an unused opcode
bit. Still recompute it from the revised material and preserve its
lane and transmission. A separate repeat-literal code saved **zero**
lit pairs on either frame or material, even with coplanar panes.
Removed it. [First compact arm](2026-12-21-rim-adjacent/factor.counts)
at `badc46c85` allocated an upper bound then compacted by copying,
so peak allocation for factors alone reached 1,995,120 B.

[Final arm](2026-12-21-rim-adjacent/reserve.counts), `38b2252cc`,
same two revise runs. Size the literal array from the previous
positive-light counts, not old light values. It needs an additional
normal–sun dot test per shaded layer during cold collection and
sparse capture, plus the count in each output word (still 48 B).
No second array to seal. Assert the population and compare fresh
whole frames as before, also checking the restored counts.

| Frame, target | Lit pairs | Ambient/emission only | Total tape, B |
|---|---:|---:|---:|
| 31, sphere | 19,197 | 8,751 | 342,076 |
| 32, sphere | 17,495 | 8,622 | 312,943 |
| 31, pane | 35,247 | 46,257 | 653,542 |
| 32, pane | 37,099 | 50,497 | 689,876 |

This is a smaller repeated-edit option, not evidence to record
every draw eagerly. The 26 KB inverse index alone can drive a
first edit without retaining any of these tapes.

### Change roughness without retracing

The fixed tape refuses roughness changes for good reason: its
specular factor is already evaluated. The [adjustable arm](2026-12-21-rim-adjacent/brush.h)
retains three additional cosines for **lit target layers only**.
Keep the product of the light cosine and Fresnel term instead of
the final specular term. Recompute the GGX distribution and
visibility on those layers on replay. Preserve the clamp, order
of division and original accumulation. This pays extra arithmetic
and memory even if the next edit only changes colour.

[Full replay](2026-12-21-rim-adjacent/gloss.counts) at `bdc82b03b`,
same arguments. After the second sphere emission, set roughness
from .5 to .08. Keep that revision while testing the pane edits,
ending with a roughness-only change to .12. Fresh full-frame
results matched on both views, including exact exposure and film,
picks and dependencies.

| Sphere | Frame 31 | Frame 32 |
|---|---:|---:|
| Additional triples | 11,593 | 11,478 |
| Total retained tape, B | 735,324 | 706,191 |
| Linear changes | 423 | 418 |
| RGB8 changes | 138 | 140 |
| Peak channel change, codes | 18 | 21 |

The pane had **no** directly lit target layers in either view:
changing roughness alone correctly had zero effect. Its paint
and transmission changes still affected the image. Each sphere
tape's extra vector held 393,216 B of capacity including slack.
Do not project this result to general global illumination,
arbitrary light motion or a native material ABI.

[Skip dark targets](2026-12-21-rim-adjacent/dark.counts) at
`a353ea9d5`. For a roughness-only change **from the current
material**, keep one byte per selected site indicating whether a
target layer received direct light at any sampled pose. Replay
all eight poses at marked sites only. The same 423 and 418
sphere exposures changed; replay evaluates 19,724 and 17,957
layers instead of 27,948 and 26,117. It still scans 33,388 and
31,501 opcode bytes respectively. A target with no lit layers
(the pane) bypasses even that scan. This does not authorize
skipping any of the paint or opacity edits. Same two full-frame
checks; no general claim that every lit site's roughness matters.

## Repositioning a moving mesh between unchanged endpoints

**For an interactive edit, start with just the moving draw's hits.**
Choose the full hit index instead when its memory is affordable and
the first drag must avoid any background search. Keep the box-only
route when even the actor was unknown during rendering. These are
alternatives in a private CPU experiment, not native timings.

[Fixture](2026-12-21-rim-adjacent/retime.h) and
[whole-picture replay](2026-12-21-rim-adjacent/move.h), `b0ef67d6e`.
Use the archive recipe above with arguments `31 move`, then `32 move`.
The only change is draw 5's translation in each of the eight poses;
all other trajectories, light, materials, BVH order and camera rays
stay fixed. Starting with the original motion (0), change six interior
positions, including motion in depth through the two panes (1); then
change **only** the opening (2); move entirely offscreen (3); repeat
3; restore 0; remove again. This stresses disocclusion rather than
modeling the frequency of such edits. No Screen, shadows, indirect
light or new integration policy.

- Both shutter endpoints stayed fixed on 0 → 1. **5,832 RGB8
  pixel-frames changed with no opening pick changes.** In the frame
  31 negative control (`2f7ce8d82`), even the full prior material
  map selected just 680 sites and missed 2,252 of 2,919 changes.
  The new path enters previously unrelated pixels.
- The [box route](2026-12-21-rim-adjacent/envelope.h) tests old
  and new draw roots only at changed poses, using the scalar
  half-space tolerance and corner choice. Form the product of
  accepted columns and rows **within** a pose, union the resulting
  tile masks, then recompute all poses of those pixels. No endpoint
  interpolation, prior pick or rounded display comparison decides
  which sites to render.
- The [hit routes](2026-12-21-rim-adjacent/plate.h) instead retain
  the actor's raw hit stream per pose and trace only its **new** root
  for each changed pose. Union pixels with any old or new raw hit at
  those poses. Replay every lane and pose at these pixels: re-intersect
  the known triangles to recover depth and signed normals, splice at
  the original draw position **before** sorting and deduplication,
  shade in visibility order, and fold in the original order. A stable
  identity is the draw and BVH face ordinal, not a candidate-list rank.
  All hits count, even behind an opaque stop. In the synthetic tie
  control a hidden 17th hit changed which of two equal-depth faces of
  one draw survived (index 0 → 1). That's a host sort observation,
  not a claim about these shorter mesh stacks.
- The eager option records the twelve remaining draws in the cold
  pass. The on-demand option discovers their hit lists at **first
  contact**, once for all shutter poses. It allocates a two-byte
  per-pixel directory then, not before. On 2 → 3, eight sites on
  frame 31 and one on frame 32 still needed discovery: some old
  hits came from poses unaffected by earlier edits. The assertion
  that any removal is warm failed at `d22270839`. Neither removal
  traced a new sphere. The second removal required no background
  traversal either, but did retest the retained triangles.

[Measurements](2026-12-21-rim-adjacent/move.counts), sums over six
transitions per frame including no-op and return. Same cold frame
traversal (63,078,352 / 63,074,120 ray–triangle tests), with both
hit recorders observing the same unsorted stream in the comparison.

| Edit work, both frames | Box only | On demand | Eager |
|---|---:|---:|---:|
| Pixel updates requested | 35,780 | 17,306 | 17,306 |
| All-draw or background search tests | 80,407,808 | 18,032,452 | 0 |
| New sphere search tests outside that search | 0 | 1,365,492 | 1,365,492 |
| Accepted face retests | 0 | 1,626,753 | 1,626,753 |
| Total ray–triangle tests | 80,407,808 | 21,024,697 | 2,992,245 |
| Additional hit cache after cold frame, B per frame | 0 | 131,680 | 13,034,112 |
| Same cache after edits, B per frame | 0 | 2,475,104 | 13,034,112 |

The cache figures include container objects and vector capacities,
not the output, geometry, postings, scratch, allocator overhead,
transient growth or control copies. Both recorders pack identities
in 32 bits with explicit fixture limits. Retests reconstruct faces
per hit, not per tile. The counts don't price those transforms,
lookup traffic, discovery, sorting, repeated shading or cache growth.
Long sweeps may fill the on-demand directory. A different actor,
camera, geometry, culling, material or lighting dependency requires
a new analysis or a rebuild.

### From repaired visibility to the viewer

All three outputs matched whole scalar renders in every pixel, including
unrounded exposure, film, opening and layer metadata. Returns reuse
already computed scalar witnesses. [Replace memberships](2026-12-21-rim-adjacent/repost.h)
only on the hit-selected pixels, including removals from other draws'
lists; compare every list and population against cold reconstruction.
Across the two chains there were 17,302 RGB8 changes and 5,111 opening
changes. Four extra sites in the raw-hit union were harmless.

[Viewer packets](2026-12-21-rim-adjacent/delta.h) carry RGB8 and opening
independently. Sum of serialized bytes over the same twelve updates:
115,866 for full requested tiles, 96,602 for full changed planes,
62,715 for independently masked planes, **61,434** choosing per plane
whether an eight-byte mask saves space. Include counts, addresses,
modes, masks and values. An unchanged update costs two bytes. Each
decode starts with the correct prior viewer and checks all 57,600
sites, including untouched neighbors. ID-only clears were exercised
synthetically; all actual opening changes here also changed RGB.
This excludes initial synchronization, revision identifiers, transport
and compression. It is not a video packet reuse experiment.

### Keep eager replay without keeping the full lists

**The packed alternative changes the memory recommendation above.**
It fits the full background index into slightly less retained space
than the on-demand arm used **after** this sweep. It does not beat
the latter's 132 KB start, nor does it establish which feels faster.
For a known series of drags compare packed eager against on-demand;
for a rare or speculative edit avoid paying compression on every frame.

[Tile archive](2026-12-21-rim-adjacent/archive.h),
[paired results](2026-12-21-rim-adjacent/archive.counts)
at `ed7569d35`. Use `31 pack` and `32 pack` with the same recipe.
The pack arm uses the repository's static zstd 1.6.0 from the warm
release configuration. No frame-sized static list during construction:
process one 8×8 tile at all eight poses before advancing, preserving
the order of additions at each pixel. Separately retain the moving
draw's identities as before. Seal one independent level-3 zstd block
per tile, including zero counts for the clipped tail. Verify **every**
per-site ordered hit list against its decoded version before reuse of
the tile scratch. Release all uncompressed static vectors before edits.

| B per picture | Frame 31 | Frame 32 |
|---|---:|---:|
| Counts and raw static records | 10,565,008 | 10,565,900 |
| Ordinary zstd on the same records | 2,333,391 | 2,345,048 |
| Predicted and byte-separated zstd | 2,219,926 | 2,227,150 |
| Retained including directory, objects and actor | 2,373,742 | 2,380,966 |
| Earlier uncompressed eager capacity | 13,034,112 | 13,034,112 |

Most of the saving comes from ordinary compression. For the last
~5% of block bytes, predict the face ordinal from the preceding one
for the same draw in the tile. Store the signed difference, draw
and lane in a word; separate the four byte positions before compression.
One count byte per pixel-pose, with refusal above 255 static raw hits
in its four lanes. This isn't a general file format or renderer limit.

On edit, visit tiles first, decompress once per requested tile, then
replay all eight poses from the independent local offsets. The two
chains read 220 and 229 blocks (including repeats across updates),
1,203,489 and 1,214,379 compressed bytes, producing 5,249,752 and
5,349,568 bytes. Maximum named decode scratch 137,784 B. Cold
`lists_B` covers per-tile list capacities (135,168 B maximum);
`buffers_B` is encoder input and destination capacity only (151,345 B
maximum). Neither is measured peak memory. Exclude comparison buffers,
audit copies, cameras, zstd internals and allocator/temporary costs.
There are 920 blocks to encode per frame, additional tile setup, and
real decode work. The new schedule trades that work for residency.

Both frames matched the same full scalar controls, including the
repaired indices and all viewer decodes. Against `b0ef67d6e`, 69
common rows per frame matched after excluding plate capacity, including
every edit's ray-test and viewer payload counts. The compressed arm
still paid 2,992,245 ray–triangle tests across both chains. **No
elapsed or device speedup follows from these counts.**
