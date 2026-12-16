# Singletons, extra colours and the highlight between the samples

**Use the sample position directly on singletons. Don't split every
transparent fragment.** For a discrete four-sample target the best
storage compromise here is to separate lanes only when their lit
colours differ substantially. For the physical image, **even exact lane
lighting is insufficient**. The next quality question is the footprint
of the highlight, not how accurately to store four point estimates.

Private follow-up to the [placement control](README.md), tested code
**b16ee1058**, [trial output](adaptive.txt). No shipping change or
hardware evaluation. All runs use the same software Vulkan, real half
stores, stack, AgX, sRGB rounding and opening pick as before.

## Two physical misses, opposite directions

Red at (160,122). A half-pixel foil occupies x in [0,.5] within the
pixel. An opaque black edge hides [0,.25] on alternate shutter steps.
Original normals interpolate between x components −.2 and .2.
The second foil changes both endpoints to −.3 and .1 and roughness
to .065. Now the bright direction falls on the always-visible lane.

| Foil | Independent area | Fresh per-lane | Original shading | Raw centroid | Mean of raw lane colours | Sparse / all separate |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| .10, peak between lanes | **24.19** | **0** | 0 | 108 | 0 | 0 |
| .065, peak on lane | **52.63** | **131** | 0 | 0 | 127 | 131 |

The first highlight exists. The raw centroid greatly overstates it;
matching the lane reference erases it. On the second foil both lanes
together overstate area radiance by about **31×** and the raw centroid
is closer in code than the adaptive estimates. No method in the table
reconstructs both. These are fixed spatial stresses, not W3d prevalence.

[Independent integral](area.cpp): normals are affine before normalization
and constant in y; the triangle diagonal does not affect the physical
integral. Integrate each quarter separately with 65,536 midpoints, shutter
weights 1/2 and 1, opacity .75. For coaxial light and orthographic view,
n·l = n·v = n·h, v·h = 1; simplify the GGX/Smith terms and evaluate in
double, independent of raster snap, quad derivatives and packing. Exposure
factor 1/1.2, illuminance .03. Mean premultiplied scene energy .00863442
and .0273349; W=.28125 for both. Apply the CPU OCIO view to energy/W,
decode to display linear, weight by W over black and re-encode. Reducing
each quarter to 4,096 points left both output codes unchanged at OCIO
precision. One midpoint per quarter reproduces the independent point
values .00234 and 130.77 before rounding. A constant-normal case checks
energy and coverage analytically. This measures the same eight times;
no conjectured trajectory between alternating edge positions.

## Work actually taken

[Shader](../../../../../shaders/view3d/placement/adaptive.slang),
[checks](adaptive.h). Classify by **raw** geometric coverage. Singletons
use the bit index directly: no centroid accumulation, division by
population, lane loop or extra colour storage. Transport and derivatives
are still necessary. In Direct, 1,357,130 of 1,387,136 shaded transparent
groups (97.8%) and only 87,757 of 347,721 opaque groups (25.2%) were
singletons. These are global counts, **not** the 9–32 queue distribution.

Opaque writes one colour. For multiple samples use the centre for full
coverage or the centroid for partial. Average actual lane lighting instead
when roughness <.2 and some light at the mean has 1−(n·h)² < 64α²
(using the clamped dot). This heuristic has classification cost and can
miss a narrow lobe. Only two opaque groups took the extra path in Gloss;
none did in Direct, Holdout or Blind. A test originally assumed every
glossy shot had such a hit; f51 disproved it. The test now checks actual
calls against the number of groups selected. These data **do not** justify
an opaque speed claim. On Direct this avoids lighting 962,883 lanes one by
one; it does not reduce the original 347,721 logical lighting calls.

Transparent multi-bit variants, same opaque shader:

- **Mean** (5): evaluate each raw lane even when only a subset is visible,
  average premultiplied RGB before packing, keep alpha, one 32-byte node.
- **All separate** (6): one disjoint ordinary link per stored lane. Fresh
  emits only survivors, shared capture emits every raw bit and rechecks
  opaque depth at resolve. The same lane always gets the same evaluation.
- **Sparse** (7): keep a mean when each pre-pack channel spans at most
  1/256 in premultiplied linear light. Otherwise re-evaluate and emit
  the disjoint links. This spends two RGB extrema and repeat calls, not
  an array of colours per fragment. The threshold limits local absolute
  spread, not aggregate error, changes in ordering, or output codes.

The W3d comparisons below are full 320×180 frames, U8, no cards. Direct
is the original orbit/materials. Others are fixed camera Movers with
all materials narrowed. f51 was held out for Mean and All; Sparse was
introduced **after** the f51 result, then tested on f83 without retuning.
Integer RGB RMS / worst channel vs fresh per-lane (1), not vs area.

| Frame | Raw centroid (2) | Mean | All separate | Sparse |
| --- | ---: | ---: | ---: | ---: |
| Direct f17 | .02218 / 1 | .02138 / 1 | .01984 / 1 | .02125 / 1 |
| Gloss f17 .10 | .04337 / 6 | .01049 / 1 | .00636 / 1 | .00992 / 1 |
| Holdout f51 .065 | .03834 / 9 | .02178 / 5 | .00722 / 1 | .00932 / 1 |
| Blind f83 .08 | .01684 / 1 | .01521 / 1 | .01273 / 1 | .01463 / 1 |

Mean adds zero links or tickets over Raw. Added 32-byte links and tail
tickets summed over eight steps relative to Raw; peak is the difference
of largest single-view link counts, not total traffic or measured residency.

| Frame | All links / tails | Sparse links / tails | Sparse peak Δ | Transparent calls Mean → Sparse |
| --- | ---: | ---: | ---: | ---: |
| Direct | 45,513 / 4,880 | 3,493 / 21 | 400 | 1,432,706 → 1,439,698 |
| Gloss | 46,720 / 4,943 | 2,574 / 14 | 305 | 1,433,469 → 1,438,622 |
| Holdout | 87,447 / 5,243 | 2,107 / 5 | 273 | 1,578,012 → 1,582,210 |
| Blind | 83,999 / 2,775 | 4,335 / 0 | 537 | 1,627,273 → 1,635,898 |

Direct extra node payload 111,776 B sparse vs 1,456,416 B all. The
fixture pre-reserves generous pools; no saving in actual reservation is
asserted. On f83 the raw control already demanded 864–900 tail128 tickets
per view instead of 512. The initial refusal is recorded. All f83 modes
then got 4,096, adding 28,672 B to the unit reservation (81,577,728 B).
On the shifted foil even Sparse takes the full split: 800 → 960 fresh
nodes, 120 → 160 retained, 1,120 → 1,600 fresh lighting calls. Disjoint
links can **turn an otherwise legal dense view into a walk overflow**:
1,025 fully covered four-way splits already exceed 4,096. A fresh
fallback cannot cure a view that itself exceeds that limit. Don't ship
this diagnostic representation without handling that case.

## Retry and replay

Replay (Movers f17, cards included) compares each of 5/6/7 against its
own stored fresh run: recycled shared, failed capture and full replay,
failed step 3 and fresh suffix. Exact linear words, bytes and IDs. Sparse
vs Mean shared: retained 104,289 vs 104,183 (+3,392 B), peak mover pool
75,590 vs 75,268 (+10,304 B), tickets 70,036 vs 69,997. Sparse capture
retry demanded 104,289 and fresh retry 174,668. Both foils also check
exact shared and rejected 4,097-hidden-layer fallback for all three
variants. These are real refusals, not mocked counts.

[Excerpts](adaptive.txt) omit harness chatter and progress, not cost of
failed submissions. For modes 5–7 each eight-counter block (opaque,
transparent) is groups, stored sample population, raw singletons, partial
opaque rejection, lighting calls, multi-rate groups, transport fallbacks,
fully hidden transparent groups. Counts include retries, not helpers,
SIMD occupancy or native timings. The [prior notes](README.md) define
modes 1 and 2. From checkout root, only on an assigned software host
under the same battery/CPU limits:

```sh
for stage in configure build area Direct Gloss Holdout Blind Replay Foil Shift; do
  bash cpp/render/view3d/tests/placement/run.sh "$stage" || exit 1
done
```
