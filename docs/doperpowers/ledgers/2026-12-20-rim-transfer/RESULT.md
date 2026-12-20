# The moving wave is recoverable; one background path can be wrong

**Keep the joint wave split. Do not assume a single centroid
represents the exposed stack.** The 19 newly treated pixel-frames
with varying exposed paths carry 129.725904 of 129.733079 squared
same-clock RGB error on all 151 new sites. Every one of the 2,402
paid background probes chose a present, largest-area signed path.
The bias is omitted secondary area, not a failure to pick a majority.

[Source and denominators](README.md) at `dfdb6b56441544866e7b8e7a9d0ba168df8a2020`.
Coordinator :371 receipt
`bb32f49381de4db6b6465671e5c60da90e4fd7ea:docs/doperpowers/ledgers/2026-12-20-rim-transfer.counts`.
All four serial Linux CPU slices passed: [0,30), [30,140),
[140,250), [250,360). The third wrapper yielded to load after
binary PASS. The pooled 360 pair sums of squared component errors
are 19374.676403 / 8224.914932 / 377.903077 / 261.000767. Divide
by 1080 before taking roots. Repeated geometry census excluded.

## What improved and where it failed

Continuous 0–255 film RMS vs ordered M192. Pair rows are changes
of signed errors, not differences of colours. Subsets overlap.

| Population | n | Fixed | Prior | Uniform only | With split |
|---|---:|---:|---:|---:|---:|
| Sampled cuts | 377 | 4.96203 | 2.89144 | .55642 | .43103 |
| Newly corrected | 151 | 4.55656 | 4.55656 | .81355 | .59392 |
| New, stable suffix | 132 | 4.84434 | 4.84434 | .64570 | .35105 |
| New, varying suffix | 19 | 1.40229 | 1.40229 | 1.53739 | 1.39540 |
| Spatially partial prefix | 15 | 1.78950 | 1.78950 | 1.79010 | .30419 |
| All pairs | 360 | 4.23551 | 2.75965 | .59153 | .49160 |
| Previously unscored pairs | 145 | 4.33350 | 4.33178 | .85161 | .67564 |
| Varying-path pairs | 23 | 1.17508 | 1.17499 | 1.45432 | 1.39009 |
| Changed dominant path | 4 | .71980 | .71980 | 2.57451 | 2.57451 |

Of the 115 wave stops, 100 were wet on all eight poses and 15
had actual partials. 111 partial poses, 61 also partial sphere.
All 15 sites improved over uniform; rounded misses over one
dropped from six to zero. Of 14 affected pairs, 13 improved.
At (172,129) the f31 blue error fell .20116 → .03300 but
f32 was outside the rim with unchanged +2.50118; cancellation
weakened and the jump rose .16816. Keep the 14 missed sites
and 329 fixed-only neighbours in the evaluation, not the
correction. All 215 previously scored pairs retained .31110 RMS.

* **f31 (182,120)**. Four lanes miss the ball; area .000371 vs
  .0000784 M192. A full wave is present. At every sampled pose
  the exposed centroid chose torus twice then floor. The reference
  sees the bowl twice between those torus hits over .48337 of
  the whole pixel-shutter. Red error +.10123 → −5.78591 despite
  +.31505 timing alone. The next endpoint stays +.24936. Largest
  jump loss vs fixed: 5.88714.
* **f32 (198,126)**. Dry. Area .001328 vs .001476 M192. The
  centroid sees torus only at opening, floor alone afterwards.
  Torus paths occupy .31438 at R15 (.31350 M192); at f31 they
  occupied .96754 M192. Red error −3.10054 → +5.66042 against
  f31's −1.09340. The resulting 6.75381 is the largest remaining
  jump; timing alone on f32 is −.27646. Neither loss is fixed by
  changing the wave split. The original 66.62281 peak at (188,121)
  fell below this new maximum.

## Work and implications

3,016 active pixel-poses. Four fixed rays: 12,064 rays / 20,117
shades. Uniform only: 5,060 / 8,658. Split: 4,899 / 8,076,
including 283 rays / 453 shades on partials vs 444 / 1,035 fixed.
No fallback. Include collections, ordering and geometric work:
3,936 corner tests, 308 additional outer-row reads, 292 wet
pieces, plus the sphere intersections. Joint moment disagreements
were below 9.4e−14; quadrature sensitivity below .000854 at both
clocks. These are neither native results nor elapsed time.

The next discriminator is whether retaining several positive
background contributions repairs the two failures without undoing
the joint mask gains. Evaluate unconditional and selected use on
the same pairs; never use reference path diversity as a selector.
