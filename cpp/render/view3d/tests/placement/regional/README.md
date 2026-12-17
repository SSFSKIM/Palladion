# When independent objects need different shutter times

**Share the times, but do not replay a whole frame at each one.** The
simplest safe reduction here is one common rest stack per tile plus all
the original poses while any local actor is moving. It is effective on
short, staggered excursions and nearly useless on sustained motion. Going
further needs a decision about what the consumer actually uses. Equal
integrated areas do not preserve point samples, and equal point samples
do not preserve areas.

Private geometric diagnostic, [source](main.cpp) b53638cc6,
[measurements](results.txt). No package or renderer changes. No colour,
shading, GPU timing, exposure-class or picking claim.

## Input and independent controls

Replicate the [earlier square](../motion_support/README.md) on a
128×72 field: 18×18 pixels, 9 px out and back on a triangular pulse,
23,520,000 integer Flicks in a full 30 fps shutter. Times and radii
below in 1/256 frame. This starts **after** motion support is supplied;
not a way of discovering it from eight collapsed poses. No reconstructed
package. All actors opaque, horizontal motion, integral y, fixed depth
order, no indirect effects. Earlier actor wins. See `suite` for placement.

- **Sparse**: four separated pulses. **Staggered**: twelve, centres
  16+20j, radius 3. Together the latter swept bounds touch every tile.
- **Wide**: same twelve placements but centres 96+5j, radius 96
  (motion for 75% of the shutter). **Crowd**: same times, overlapping
  squares, alternating directions. **Locked**: twenty squares moving
  together, centre 128, radius 96, every tile touched.
- Paired falsifier: two coincident squares at rest, rear either moves
  with front or half a frame later. The two individual motion distributions
  are unchanged. At (77,36) rear visibility is zero together, 3/256 apart
  (48/256 for the broader pair). U8 left gives 1/8 for the narrow separated
  case. Integrating objects independently loses the timing relationship.
- [Raster](field.h): bin swept rectangles on 8×8 tiles, sweep clipped row
  boundaries using a bit per actor, accumulate visible area by owner and
  independently count hits at the [four x positions](../../../../tier0/src/pattern.cpp)
  1,3,5,7 over 8. No y subsampling error in this construction. The
  denominator 32×91,875 per pixel makes displacements integral at every
  tick. All weight and coverage sums use signed 64-bit integers. Check
  mass conservation for every pixel, including background.
- Independent continuous-time control at both edge tracks per object
  where on screen, plus worst point difference (first pixel if tied).
  Direct floating tents, split x in the pixel and search front to back
  at each subinterval midpoint. 32,768→65,536 uniform temporal midpoints
  changed at most 3.73e−9 on these suite sites; 65,536 vs the integer
  integral differed by at most 1.25e−9. Separately, the fast pair
  crossing at (80,36) differed by 1.99e−8. No full-frame dense oracle.

## Scheduling

[Global and local plans](schedule.h). Split the time domain wherever
a tent switches slope, a vertical edge crosses a pixel boundary, or two
edges exchange order. Round a crossing up to the first tick of the new
interval (at equality either adjacent area formula agrees). Between
cuts the clipped lengths of all visible owners are affine: the sorted
endpoints and layer identities are fixed. The mean over the integer
ticks of each interval is therefore given by its middle tick, or an
equal split between its two middle ticks. This is exact for area in the
stated model, **not** for the temporal integral of a step-valued hit test.
The global schedule takes the union of tile cuts. A separate U8 control
takes the eight left endpoints without event discovery.

- **Held**: range-query the global plan with the union of local motion
  intervals, plus one actual idle pose weighted by all remaining mass.
  This noncontiguous reuse is for an additive integral with identical
  rest states; it is not a reordering of an exposure-class computation.
- **Local**: use only the tile's cuts then combine rest poses. Full
  per-owner area arrays matched global exactly for held and local in
  every case; held also matched the four-point counts. Local changed
  four-point exposure by up to .00358 wide and .00895 crowd. Forgetting
  edge/edge crossings changes area by .00588 in crowd, even with fixed
  depth priority.
- **Runs**: given the global plan (or U8 for runs8), compute when each
  moving edge passes each of the tile's 32 x rays. A positive-going
  edge passes strictly after equality, a negative-going one at equality
  for [left,right) membership. Reflect the changed interval about the
  peak with an inclusive last tick. Sort and unique cuts; binary search
  the pose list and use prefix weights to combine each nonempty interval
  at its first **existing** tick. Does not require evaluating every
  pose. Separately, `validate` checks every constituent pose, ray and
  binned actor, plus both directions around exact tick ties. All four-point
  results matched their respective schedules exactly. Reusing these same
  representatives for area loses .05066 wide, .04459 crowd, .015625
  even on wide U8. This cannot serve as a common reuse key.

## Work, not speed

- Staggered: 34,560 global tile jobs → 2,736 held (240→217 distinct
  ticks; 2,880→228 actor/time keys). Local 1,872 jobs but **318** ticks.
  Even held is more work than 1,152 U8 jobs; U8 peak area error .12370.
- Wide: 58,752 → 52,608 held. Local 3,312 but 408→540 ticks. For the
  point consumer alone, runs keeps 317 ticks and 5,310 jobs after
  9,216 ray/edge candidates, 5,184 changes and 39,546 search comparisons.
- Crowd: 72,864 → 14,993 held looks good until counting stack visits:
  79,442 → 78,956. Local 3,823 jobs but 506→999 ticks and 6,072→9,367
  actor/time keys. Runs8 saves 1,152→333 jobs but 1,256→1,230 stack
  visits and 11,232→11,230 clipped row edges at 10,048 candidates and
  12,498 comparisons. For this short schedule prefer direct traversal.
- Locked: held still needs 5,328 of 5,760 jobs. Local saves 2,052 jobs
  but increases unique time keys 40→57. No universal scheduling win.

`bins` counts emitted actor/tile indices; `pairs` counts candidate
actor pairs including repeated tile visits. `pieces` counts linear
separation tests, `roots` strict crossings before deduplication.
`cuts` sums unique tile time boundaries including endpoints; their
concatenation is sorted and deduplicated into `globalCuts`. Crowd uses
157 indices, 496 pair visits, 15,765 tests, 2,467 tile cuts (19,736 B
at 8 B each) for 283 global cuts. `busy` counts merged moving intervals.
Sorting, range lookup for holds and allocation are additional costs.
Runs discovery is **additional** to supplying the original plan; its
`cuts` include the end sentinel, prefix storage is 8 B per pose plus
8 B. U8 needs no affine plan. `poses` counts distinct ticks executed,
not GPU launches. `evalKeys` deduplicates time/actor across tiles for
diagnosis; actual rendering visits each listed actor per tile job.
`rowEdges` counts nonempty clipped endpoints before sorting. `planB`
is a hypothetical expanded list of 16-byte pose records, not peak memory:
global/U8 can broadcast one plan and regional lists can stream one tile
at a time. Excludes indices, diagnostic sets, control images and scratch.

Reproduce on an admitted CPU lane from the checkout root with
`bash cpp/render/view3d/tests/placement/regional/run.sh build`, then
the same command with `check` and `suite` separately.
