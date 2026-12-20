# Keep more than one background path when the rim exposes different layers

On the two W-3d frames, use the [four weighted background
rays](residual.h) selectively for quality. They recover the two large
losses of the single background centroid. Do **not** infer a device
speed advantage from the smaller adaptive ray count: the selector
also did 647,660 sort comparisons, besides face scans and tests.

Joint source `c63568470`, light `d45f073ed`, receipt
`f6acaf07a:docs/doperpowers/ledgers/2026-12-20-rim-residual.counts`.
PASS slices [0,30), [30,140), [140,250), [250,360). Sum squared
signed RGB jump errors then divide by three times pair count and
take the square root. Against the independent ordered M192 integral,
unrounded 0–255 code units:

| Pairs | Fixed | Split wave, centroid | All quadrants | Adaptive |
|---|---:|---:|---:|---:|
| All 360 | 4.23551 | .49160 | .35642 | .35635 |
| Varying exposed paths, 23 | 1.17508 | 1.39009 | .37390 | .37388 |
| Changing dominant path, 4 | .71980 | 2.57451 | .20502 | .20502 |

The last two are diagnostic subsets, not new populations. Adaptive
worsens 31 pairs vs centroid; unconditional quadrants worsen 186
(peak-change tolerance 1e−6). Both still pay for the original wave
and sphere radiance. For quadrant Q and sphere/wave masks S,M, give
its original lane the nonnegative mass

    |Q| − |Q∩S| − α (|Q∩M| − |Q∩S∩M|).

Shade to the first non-sphere opaque stop, ignoring the wave because
its transmission is already included. At most 5.33e−14 discrepancy
vs independent clipped quadrant mass, no fallbacks. Correct weight
does not imply a single ordered path throughout Q.

* f31 (182,120): the old centroid never saw the bowl between torus
  hits, despite .48337 geometric exposed mass on that path. With
  the full wave, its new **transmitted** weight is .27500. Red
  residual −5.786 → +.502. Still worse than fixed +.101.
* f32 (198,126): the old centroid saw the torus only at the opening.
  Its new weight is .33333 vs reference R15 .31438. Red residual
  +5.660 → −.742. The f31 endpoint stays fixed at −1.093, so the
  red jump residual drops from +6.754 to +.352.
* The largest jump loss vs centroid (+.46995) is at (197,126).
  The f32 blue error improves from +.31154 to −.15841, but the
  unchanged f31 blue error is +1.45812. Better endpoint accuracy
  need not mean a better jump.

On 3,016 active pixel-poses only, the respective fixed / centroid /
quadrant / adaptive counts were 12,064 / 4,899 / 10,997 / 6,348 rays
and 20,117 / 8,076 / 17,656 / 11,553 shades. The last two include
1,753 / 325 virtual rays looking through the sphere where the
original lane would have stopped. Adaptive used quadrants on 498
poses. Count collection, clipping, sorting and classification too;
the held neighbours and references are comparison work. This is
a private local discriminator, not a preset change.
