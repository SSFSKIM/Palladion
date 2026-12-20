# Share geometry at integer sensor offsets, not shaded colour

**8mid solved 6,058 distinct visible addresses for 14,016 requests
(56.8% fewer), with bit-identical output to fresh 8mid.** This did
not avoid any of the 1,329 Screen-conditioned integrations, 16,647
radiance calls or 3,081 grouped film views per colour. The reduction
is in visibility work, not in sample rate or measured frame time.

Source `2a8fd6e15`, including [time-reuse.cpp](time-reuse.cpp) from
`53bb438ab`. Receipt `d40229f46:sweep.counts` in this directory,
`phaseInput` through `PASS time-reuse`. The earlier `phaseScore` lines
are a separate flat-background trial. See [PHASE.md](PHASE.md) for
the clock controls and [TIME-QUALITY.md](TIME-QUALITY.md) for quality
**between** arms. Here even the eight-step arms read the dense clock
packet; this is not a price for acquiring only eight SDK instants.

## When the same geometry is available

Illustration B (lift 105), frames 200/201, x=[918,934), y=[344,434).
The 60 Hz SDK grid has 128 left ticks per exposure, 91,875 Flicks
apart. For this static World and off-axis pinhole the only geometric
change is the principal point: 3/64 pixel per tick. A positive offset
d means a destination x uses the earlier ray at x−d. Across both
exposures group indices k, k+64, k+128 and k+192, using **scene**
ticks, not Screen ticks. There are n/2 such groups per arm. Compare
the eye, optical basis and focal bits and require exact offsets
0, 3, 6 and 9. A one-Flick error, unmatched phase or changed eye
fails the controls. No similar claim for parallax, rotating rays,
deforming geometry or approximate reprojection.

Within a group, visit every destination, skip only stock alpha one,
and index the union in a 25×90 directory. Ask for ordered polygons
if **any** consumer needs a Boundary. For 8mid, 1,791 / 1,716 /
1,411 / 1,140 addresses serve one / two / three / four requests.
Rings recur much less often than geometry as a whole. Re-evaluate
the original All path at the actual destination pixel with its own
Screen and camera. No sharing across estimator arms.

## Matched work, both exposures

Each pair is fresh → shared. Local candidates are the active
triangle/site incidences (`spanLength`), not BVH leaves. Pairs are
visibility clip comparisons, not Screen edge pairs or time.

| Arm | Visible solves | Ring requests | Row gate tests | Local candidates | Clip pairs |
|---|---:|---:|---:|---:|---:|
| 8left | 13765 → 6001 | 1327 → 1175 | 264846 → 67370 | 82221 → 34657 | 63178 → 19447 |
| 8mixed | 13765 → 6001 | 1327 → 1175 | 264307 → 67229 | 81374 → 34397 | 57318 → 17803 |
| 8mid | 14016 → 6058 | 1329 → 1166 | 265731 → 67319 | 82500 → 34624 | 58495 → 18045 |
| 16mid | 28013 → 12112 | 2666 → 2350 | 531464 → 134611 | 164992 → 69249 | 117210 → 36200 |
| 32mid | 56026 → 24216 | 5319 → 4676 | 1062103 → 269194 | 329892 → 138446 | 239434 → 73747 |
| 64mid | 112036 → 48430 | 10631 → 9348 | 2124292 → 538415 | 660125 → 277003 | 476875 → 147070 |
| 128left | 223856 → 96817 | 21272 → 18715 | 4248436 → 1076909 | 1319730 → 553979 | 955192 → 294509 |

8mid changes 16 geometry passes to four and 9,160 BVH box tests to
2,334. Count the 23,040 input visits, 9,000 directory initializations
and 14,016 scatters too. Peak visibility output **rises** from 265,184
to 344,576 B. Four slices occupy 646,816 B, peak routing 238,648 B
and two frames of active resolve streams 1,059,840 B including their
embedded eight-step controls. These are component capacities, not RSS.

Only first-half light can be folded immediately. Buffer unrounded
visible second-half values and decode the corresponding Screen tuples
again to preserve addition and run closure order. That costs 538,968 B
and 11,520 extra reads for 8mid, 8,607,288 B and 184,320 extra reads
for 128left. The static input (15,096,416 B geometry and 19,832,360 B
decoded packet) is common. The combined verification process peaked
at 105,328,640 B RSS including fresh work and a dense audit log of up
to 50,135,040 B. Do not extrapolate this panel buffer to a full frame
without a bounded scheduling strategy.

## Checks

Fresh solves use each actual camera independently. Every exposed
destination matched on ray, uniform proof, ordered owner moments,
every consumed ring ID and vertex bit and pre-film light. Per arm
2,880 endpoints matched in linear and continuous encoded values
after chronological resolve, including the edit channel. For 8mid
that compares 1,730 consumed rings (6,858 vertices) against fresh,
not merely the 1,493 built once. Across all seven arms, the fresh
discovery counts, emitted rings, vertices, light calls and grouped
resolve counts also agree with the two independent time-quality frame
bills combined. Both programs consume the same decoded source; neither
comparison independently validates how the SDK produced it. Singleton
diagnostic views and opening selection are outside the colour reuse bill.

## Separate opening selection on real eight-step batches

**Changing the display phase cost no extra 3D opening queries.**
Both MID and LEFT needed the same 1,457 underlying selections. The
larger work reduction came from compiling candidates for the crop;
sharing exact rays across starts removed another 339 queries (23.3%).
These are independent optimizations, available to **both** arms.

Source `a79df43cf` includes [eight-open.cpp](eight-open.cpp) from
`7a90b1f7b`. See `78ed0847e:eight.counts` lines 115–128. Each arm
starts cold. MID seals before LEFT opens; neither uses the dense
clock. MID paid separately for its Screen opening (261 B on wire,
11,520 B decoded, 4,434 draws examined, five flattened). LEFT uses
display slot zero. The post-publication clock comparison at lines
187–189 matched all 23,040 records and 2,880 labels per arm.

At the two frame starts, 1,423 nonzero Screen labels win outright.
Otherwise use the point at (.375,.125), tagging face+1 or zero sky
separately from Screen. At source column X only destinations (X,200)
and (X+6,201) can request the ray. Traverse 22×90 source positions,
test 3,960 destination bounds and read 2,880 opening labels. The
625 + 832 requests leave 862 unused positions. Scatter immediately;
there is no lookup table or hit cache. The selected tags occupy
23,040 B; another 23,040 B per arm holds audit-only depths.

| Route per arm | Rays | Plan records scanned | Box tests incl. build | Point triangle tests |
|---|---:|---:|---:|---:|
| Fresh BVH | 1,457 | — | 556,371 | 223,168 |
| Same plan, no sharing | 1,457 | 88,877 | 45,668 | 26,658 |
| Same plan, shared rays | 1,118 | 68,198 | 35,159 | 20,433 |

Both planned bills include one [lane hull build](openplan.h): 501
box tests plus 290 primitive setups and 1,486 sign dots. It retained
61 candidates in 31 leaves (5,656 B plan, 5,544 B growth copies).
Replay checks every retained leaf once per ray, in original order.
The independent fresh bill matches both `refillOpening` controls.
The verification process peaked at 20,140,032 B RSS.

All tags and selected depth bits matched the true opening; there
were no sky selections. In the separate four-lane audit (lines 97–98),
using first-midpoint Screen alone changed 47 picks, moving only the
3D pose changed 100 and doing both changed 147. The other 1,357
underlying picks kept their IDs but changed depth when only the pose
moved. A first midpoint is not an opening, even when an ID matches.

For another shot, keep fresh per-destination selection as the control.
The crop plan depends on candidate density; a wide or dispersed hull
can make its full-list scan more expensive than BVH traversal. Sharing
also requires an identical scene and exact integer ray translation.
Without that identity, use independent opening rays. Neither saving
is required for the separate opening contract.

Japanese Classroom by NovaZeeke, Mitsuba adaptation by Benedikt
Bitterli (CC BY 3.0). Preserve the modified conversion and licence
at `01fd2283d:perf/c11/library/classroom/` and the AgX notice under
`cpp/render/frame/colour/`. Private CPU geometry and direct/environment
light only; no native timing, GI, shadows or textures.
