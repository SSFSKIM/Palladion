# Study 10 — Light only as fine as the eye can see it

**No separate pass.** Four films with tile counts averaged 8.88 ms for lamps and sky. Pricing the decision and reconstruction puts one place in four at 7.86 ms and one in sixteen at 7.56. Neither saves half. Keep the light class only if another pass already knows it. No shortcut kernel or new quality comparison followed this bound.

## The price, in GPU milliseconds

Only **today** is measured. The free decision knows the answer before it traces. It pays the sparse-tile rate on all work left in a thinned pass, fine tiles included; it can keep the dense pass instead. The middle case prices a decision the renderer might actually make.

| Film | Today | Free decision: ¼ / ¹⁄₁₆ | Find + rebuild | Middle: ¼ / ¹⁄₁₆ |
|---|---:|---:|---:|---:|
| lens_aperture | 3.42 | 1.61 / 1.13 | .21 + .20 | 2.96 / 2.76 |
| before_play | 15.61 | 12.02 / 10.28 | .32 + .33 | 14.07 / 13.46 |
| saddle | 3.32 | 1.45 / 1.16 | .23 + .25 | 2.82 / 2.66 |
| reading_room | 13.15 | 7.42 / 6.03 | .19 + .15 | 11.61 / 11.36 |
| **These four** | **8.88** | **5.63 / 4.65** | **.24 + .23** | **7.86 / 7.56** |
| down_landscape | 4.03 | — | .24 + .19 | — |
| after_rain | 11.01 | — | .49 + .57 | — |
| hub_gear | 14.35 | — | .34 + .33 | — |
| container_port | 7.76 | — | .23 + .20 | — |

The other four have recorded pass times only. **Don't fill in their missing counts with the first four.** Let all their targetable work vanish, or none. The eight films at one in sixteen then lie between 3.02 and 6.97 ms with a free decision; without the room, 2.59 to 7.11. Under the middle case, vary their eligible share from 0 to 100%: 6.77 to 8.75 ms (without the room 6.12 to 8.37), against 9.08 (8.50). These are conditional ranges, not confidence intervals. The [earlier 64-direction count](2026-12-26-3d-picture-study-16-lit-films.md#L38) found light even over 4 × 4 in 97%, 57%, 76% and 76% of these four pictures. Those are **pixels**, not whole tiles or the cost in them.

**Middle case.** Keep the launch dense for the fine work. Of the easy work, only try tiles with one observed draw and no broken cover. Use the fraction of its directions for each lamp pass and the fraction of eligible lamp tiles as a proxy for sky and filter work. Assume the cheap proof succeeds on half of that; no measured classifier exists. Count a 2 × 2-only fit at one in four even on the coarser path. Charge .05 ms for the surface tests and record (a quarter of the proposed 4K allowance), plus the measured cost of a lamp list and edge walk and one first sky-knot lookup. Rebuilding in shading is charged half of what the existing second-view lamp lookup and sky interpolation test cost together. These are price anchors, not measured new passes. Varying proof success from a quarter to three quarters moves the four-film ¹⁄₁₆ cost from 8.46 to 6.67 ms. Omitting each sampled span in turn gives 7.52 to 7.62 at half success. For comparison, giving the free decision *also* dense prices on all residual fine work gives 4.20 / 3.10.

## Why the easy area misleads

Percent of sampled 8 × 8 lamp-tile pairs, then sky tiles. No constraint, full, hidden, other constant, plane, sixteen independent cells, spread only, still fine. Counts include the view margin. The last columns show estimated million directions per frame and how many of them went to the fine class.

| Film and source | Dim | Full | Shut | Flat | Plane | Cells | Spread | Fine | M directions / fine |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| lens lamps | 3.5 | 76.9 | 3.7 | 10.6 | .9 | .6 | 0 | 3.8 | 3.08 / .44 |
| lens sky | 23.9 | 73.7 | .2 | 1.7 | .1 | .1 | 0 | .2 | .70 / .01 |
| before lamps | 29.1 | 40.8 | 12.7 | 6.4 | 1.3 | 1.4 | 0 | 8.3 | 17.28 / 5.12 |
| before sky | 11.8 | 43.9 | .4 | 28.7 | 3.7 | 1.7 | .1 | 9.7 | 7.75 / 1.01 |
| saddle lamps | 9.2 | 87.4 | 2.0 | .1 | 0 | .1 | 0 | 1.3 | 2.37 / .20 |
| saddle sky | 76.4 | 17.9 | 0 | 5.0 | .3 | .1 | 0 | .3 | 3.36 / .03 |
| room lamps | 73.6 | 9.5 | 9.9 | 2.6 | .4 | .5 | 0 | 3.6 | 23.79 / 5.01 |

Only .37% of lit tiles in before_play moved fast throughout. None did in the other three samples. Most of the moving tiles already have an easier answer. The room has no sky pass, just an environment colour.

**Inside the fine lamp tiles** (percent of tiles / percent of their directions; columns overlap):

| Film | Several draws or partial cover | Partial shadow | Lamp half-size under .02 rad | Glossy bend |
|---|---:|---:|---:|---:|
| lens | 85 / 85 | 80 / 85 | 0 / 0 | 56 / 59 |
| before | 83 / 80 | 83 / 89 | 9 / 6 | 32 / 30 |
| saddle | 15 / 13 | 95 / 98 | 100 / 100 | 4 / 3 |
| room | 85 / 89 | 86 / 91 | 29 / 17 | 44 / 47 |

Partial means that neither full nor absent would fit at some sample. Glass can do that too. Small means the upper half extent divided by distance, or the sun's chord radius, at every contributing place. A glossy bend changes a normal component by over .0175, with a visible specular component at GGX width below .25. These are observations, not disjoint causes. In before_play the fine lamp tiles alone take an estimated 3.17 ms. In the room they take 2.71. The seam of a shadow and the edge of a thing often share the same pixel.

**Whole things.** Over a run of four frames, the same lamp slot reached all or none of a draw's sampled, visibly lit places for 31%, 44%, 28% and 43% of the draw-slot pairs in lens, before, saddle and room. Weighted by visits that falls to 1.9%, 11.8%, 16.1% and 13.8%. In the fixed lens rig near one second there was no moving caster: 13 of 25 pairs, just 4.5% of visits. At thirteen seconds the still view already cost no light passes. A draw number can group copies, and lamp slots can change. Nothing here proves a whole hidden side or the empty space between the surface and light. Do not cache a visibility bit from sample agreement.

**What survives.** Use the same 8 × 8 index as the proposed surface record, reading its one-draw, plane or round verdict, depth and normals, not fitting them twice. Where a light pass already knows the answer, one writer can give a word per casting lamp, not per three-lamp group: two bits for fine, constant, plane or absent; ten each for the value and two slopes. The sky needs a class pointing at existing knots; a scalar isn't enough. Only do it when the proof is free. A proof that no blocker can cross a receiver's cone over the shutter can remove the rays. A few rays that happen to agree cannot. A whole-scene mover box is too broad, as [study 16 found](2026-12-26-3d-picture-study-16-lit-films.md#L231). Keep decisions independent of earlier rendered frames.

## What the time actually pays for

These are GPU milliseconds, on the same frames as the 9.09. A **ray pass** includes setting up a place and writing its answer. Even giving all of that time to the rays gives them 5.70 and leaves 3.38 elsewhere. The [full split](../../../perf/tools/fine/counts.csv) has the time and direction estimates by class, pass, film and lamp index. A lamp index belongs to that frame's list, not a name guaranteed across the film.

| Pass | down | lens | before | rain | saddle | hub | room | port | mean |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Lamp first directions | .97 | .86 | 2.88 | 1.48 | .67 | 1.99 | 3.71 | 1.30 | 1.73 |
| More beside a disagreement, including transmission | .30 | .40 | 3.39 | .78 | .08 | 3.21 | 3.42 | 1.05 | 1.58 |
| Own directions where a surface can't share | .60 | .15 | 2.20 | .51 | .11 | 1.90 | 2.62 | .44 | 1.07 |
| Lamp lists and filters | .20 | .53 | 1.96 | .62 | .11 | 1.86 | 2.77 | .99 | 1.13 |
| Second view: lookup and own directions | .12 | .07 | .54 | .59 | .20 | .62 | .63 | .21 | .37 |
| Sky: read keys, test and fill gaps | .86 | .68 | 1.39 | 2.79 | .67 | 1.24 | – | 1.02 | 1.08 |
| Sky: fresh directions | .27 | .14 | .45 | .83 | .19 | .80 | – | .62 | .41 |
| Sky: fresh lists, filter and finish | .17 | .15 | .44 | .81 | .10 | .56 | – | .61 | .35 |
| Moving sky correction: directions | .15 | .20 | .96 | .57 | .38 | 1.20 | – | .51 | .50 |
| Moving correction: find, filter and finish | .19 | .27 | .82 | .62 | .61 | .90 | – | .71 | .51 |
| Making sky keys, all passes | .20 | – | .59 | 1.41 | .20 | .09 | – | .32 | .35 |

The [lamp pass](../../../shaders/shadows/shared_rays.slang) already asks just one first direction per facing surface and lamp. Neighbouring disagreement opens the other directions. Isolated places and narrow edges get their own rays, with early termination. The second shutter view already takes what it can from the first. The [sky](../../../shaders/sky/around.slang) already tries one place per 4 × 4, then individual places where that fails, then fresh directions. What moves is asked apart at reduced size.

All eight use the shared path. In particular [the recorded reading room](../../../perf/c11/unseen/1-again/reading_room/scene.py#L443) has six rectangular desk lamps, a bounce rectangle and the moon. It isn't the ball-lamp case of the [many-lamp path](../../../shaders/shadows/many_rays.slang), which already samples alternate pixels and treats weak lights in blocks. No credit here for eliminating that path. Nor do I subtract any changes in progress. The outline trial still reads first, extra and own rays. The by-lamp trial (`c5/shares-by-lamp`, `de6f3deafa`) already tries doing the extra work the moment a group disagrees and finding the isolated places inside the filter.

## What the count says and doesn't say

I used the eight packages as recorded. The 54th and the soft-edge branch used schema 86. These inputs say 80. So this is the control renderer of study 18, `85cd397a3b`, not a forecast for another lamp algorithm. The times are **its** single-L4 pass stamps from 568 counted frames, equal weight per film. No timing from an instrumented shader enters the result.

The [probe](../../../perf/tools/fine/probe.py) reads the shares that actually reach shading. It counts every surface of one 8 × 8 tile per square of sixteen, jittered within that square and fixed in the picture. It takes frames 64–67, 784–787, 1144–1147, 1504–1507 and 2224–2227. Four frames before each are free to warm up. Same 1920 × 1080, eight moments, half-frame exposure, two views as needed. A single decision at a screen tile must suit **both** views and every surface evaluated there. These are the engine's integrated shares. It does not expose eight separate exact visibility fields.

For each lamp use its unshadowed RGB contribution times the local slope from scene light to 255 codes. The reciprocal of the largest channel gives a tolerance in the fraction arriving. Sky uses the three bands at diffuse incidence, plus the fill, separately. The tolerance is approximate. It uses the unit-exposure Reinhard and sRGB slope at the shaded colour, in the working primaries, not the final grade, shutter weights, glare, specular sky opening or overlay. It does not budget for several lights being wrong together. It is a way to price a candidate, **not a one-code guarantee**. Surfaces that do not reach this shading path impose no constraint, which particularly favours skipping work under glass. A dim cell includes empty and back-facing places. It is not necessarily a physically weak source.

Intersect the allowed intervals over each 2 × 2 cell. A whole tile can use no light, full light or a constant if the same answer lies in every interval. Next try one plane through the sixteen cell centres. [The reader](../../../perf/tools/fine/read.h) counts it only if it has a witness. Failing that, try sixteen independent values, then count a tile as spread if every motion seen by the shutter on the nearest surfaces is at least two pixels in its half. That last concession is deliberately too generous: motion parallel to a thin line leaves its width intact. There is no lens blur erasing detail in this test.

**Allocation, not a stopwatch within a pass.** A ray is a positive-weight direction sent, after early stopping. A transparent ray can visit more than one structure. In each ray pass I apportion its time by those counts; in the two filter directions by tiles dispatched. The list of surfaces that cannot share runs over the down filter's tiles. A filter or transfer for lamps must suit *all* the lamps of the tile. I charge sky lookups by the actual places asked, counting first and fallback separately. I associate moving-sky work by the corresponding full-size position, not by matching the true receiver. Key views have another camera; they stay charged. So do list setup and other passes not apportioned. A pass absent on a sampled frame or on an unsampled start uses that pass's distribution over the film's sample. A pass never observed stays charged. Counts are estimates expanded by 16, not a census. Different cost per ray, divergence and different lamp sets in other spans all limit the estimate.

**Projection.** Start at today's exact pass times. Reserve 1.2 ms across the eight films, including what is already fixed; distribute the remainder of that reserve proportionally. No cost to discover which tiles can share, nor to rebuild the missing answers. A dim tile's variable cost disappears. A tile with a constant answer pays no filter or transfer either. Of the remaining eligible work keep 1.8 / N for lamps and 3 / N for sky, up to one, using [the whole-tile measurements](../specs/2026-12-24-c12-3d-picture-design.md). The sparse estimate applies that same multiplier to fine work in a split pass, capped at the original dense cost for that pass. N = 16 even grants that rate to the tiles proved only at N = 4. This is an optimistic cost model for this route, not a physical limit. It does not mix in the cost of scattered single pixels.

## Looking at the films

I looked at 1080p frames and twelve-frame centre clips at native pixel size, slowed to a fifth speed. They are **controls**, not pictures of a shortcut. The short clips are dithered GIFs; I also checked frames four apart without that palette. They show what remains sharp, not a one-code difference.

- **down_landscape**, 900: soft rolling blue, a line that stays thin beside the orange glow. **saddle**, 1700: the beads move over a broad white surface; their narrow shadows stay attached at the feet.
- **lens_aperture**, 800: smooth cyan glass against the slivers of metal at the opening. **before_play**, 1120: deep folds of red. The dark vertical seams hold while the scallops move up.
- **after_rain**, 1900: tiny grass blades break every long stripe of water. **container_port**, 2708: the trolley slides across the thin cables and the long shadows remain sharp across their width.
- **hub_gear**, 2000: teeth turn in and out behind bright metal. The spokes already look dotted. **reading_room**, 1450: window bars and a bright strip along the shelf rails remain distinct against the blue and brown.

## Repeating the count

Use study 18’s packages and control logs (branch `scratch/lit-frame`, `254a756d9b`), not the first baked film set. Run [probe.py](../../../perf/tools/fine/probe.py) once in a disposable pool copy, before configuring and building `pld-lit-film`. The probe adds private Vulkan storage to a serial test, not the renderer's graph. Use its binary as `sparse` beside `pk80/`, with [spans.sh](../../../perf/tools/fine/spans.sh) on one L4 alone; [rows.py](../../../perf/tools/fine/rows.py) takes the control log directory then `results/`. Use `--detail` for the split, `--csv` for the data and `--leave` to omit each span in turn. The [picture run](../../../perf/tools/fine/run.sh) uses the unchanged control instead, with the starting frames above.

A first full-density probe hit the device watchdog after frame 2231 in down_landscape. The kernel log records Xid 109. I discarded that run. The sparse probe completed the four films above in separate short processes. It then hit Xid 109 again starting hub_gear frame 60. I stopped all counter runs. The journal says context switch timeout in each case; it does not establish why. The timer also had an unrelated CPU crash in its test resident map. The final count serializes frame description. The scripts are for inspection, not a request to run a known hang again.
