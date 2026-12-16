# Where to evaluate the normal when lighting once per fragment

**Try the mean of geometrically covered sample positions before paying for
per-sample shading.** Keep this definition even when the opaque winner hides
some of those lanes if the lit fragment must be reusable. Never bake
opening visibility into the stored mask. For a narrower lobe, first try
averaging only GGX D; when a moving occluder can split a bright highlight,
retain separate values for the few at-risk lanes instead.

This is a private **CPU** study. It does not establish where any driver
evaluates ordinary varyings, a GPU speedup, or a native defect. Changing
the shading point changes output. In particular, a fresh retry must not
silently substitute a different estimator for the one the original attempt
used. No production change or preset proposal.

## Ordinary input vs a roughness stress

[Inputs and intersection](world.h), [light model](film.h). All 13 W3d mesh
draws, meshes, vertex normals, per-draw base, opacity, emission, roughness,
rigid motions, orbit, 40° camera, directional light, environment, exposure
and background taken from the pinned [workload](../../../../../../perf/tools/w3d/src/w3d.cpp).
Same explicit half-frame forward shutter at 60 fps. No cards or screen
overlay, shadow rays, textures or indirect transport. Material stress
changes **every** roughness to .10 (GGX α=.01); the actual translucent
material roughness is .35. Don't combine the results.

Use the standard four positions and eight left-endpoint times (U8).
Compare every estimate to shading each visible lane at exactly the same
hits, depths, ordering and times. Occupancy and transmittance are not
recomputed when changing lighting. `C` = evaluate each primitive at pixel
centre, even outside it; `S` = shade each sample. Ordinary varyings are
not marked sample or centroid in tier1_geometry.slang and msaa.slang
notes their location may vary. The first covered position is another
control, **not** a claim about Metal's first-sample write gate.

[Census](census.txt), f17 orbit. RMS / max absolute component, after AgX
and sRGB in continuous 8-bit code units. 320×180 complete. 1920×1080
is 57,600 deterministic sites, one hashed offset in each 6×6 cell, **not**
a full-frame maximum. `A` here uses the surviving positions (post opaque).

| width, material | C−S | centre specular only¹ | first−S | A−S | selective−S | mask D−S |
|---|---:|---:|---:|---:|---:|---:|
| 320 source | .159 / 12.80 | .102 / 4.56 | .0139 / .73 | .00125 / .168 | .00070 / .050 | .00078 / .116 |
| 1920 source | .0241 / 4.96 | .00458 / .921 | .0666 / 1.94 | .00173 / .111 | .00156 / .099 | .00083 / .111 |
| 320 stress | 1.114 / 91.41 | 1.105 / 91.40 | .0477 / 6.85 | .0360 / 4.33 | .00134 / .364 | .00154 / .350 |
| 1920 stress | .0771 / 7.83 | .0733 / 7.83 | .200 / 16.11 | .0472 / 6.49 | .00726 / .837 | .00117 / .214 |

¹ Replace only the specular term, keeping exact sample diffuse. The
ordinary 12.8 peak is **not** a 12.8 specular error. At that grazing torus
site the spec-only peak over five frames is .40. Normal extrapolation also
changes diffuse lighting. In contrast, at the stress flash, the centre
error is almost all specular. Even among the 53,223 pixels with matching
visible draw lists across lanes within every step (not necessarily the
same triangle), 243 ordinary centre results at 320 changed by over one code.

[Variants](variants.h): one call at the mean position of a mask, not an
average of normalized normals. Weighted means use actual post-order
contributions and are an optimistic deferred control. For mask D use the
unweighted mean and replace the GGX distribution factor by its mean over
the same lanes, keeping Fresnel, Smith and cosine from the mean position.
This still needs per-lane directions. Selective instead evaluates complete
sample lighting for groups with high D-denominator spread or near
view/light grazing, else one mean. It sees the sample normals and the
cost of this classifier is **not** in the shade count. At 320 source,
1,720,654 groups vs 2,361,798 visible hits, selective 1,721,320 calls.
At 1920 stress, 1,012,613 groups vs 2,360,279 hits, selective 1,022,740.
Neither count includes helper lanes, overdraw or discarded fragments.

## What would remain even with perfect sample lighting?

[Direct quadrature](study.h) at twelve fixed pixels over f15…19, including
frame centres, band and lamp, grazing cases and selected f17 outliers.
Not a representative distribution. Direct Möller–Trumbore with its own
normal interpolation, versus projective planes for the candidates, shared
BVH, inputs, lighting and film. Verify direct agreement at the four
positions before varying them. W and premultiplied radiance accumulate
before the one view transform; average backdrop uses the decoded display
background. Camera/model math and lighting are doubles except where
noted; positions and normals read as floats. Depth ties favor the later
draw. No hardware raster snap, derivative depth reconstruction, equal-key
colour arbitration or binary16 stores.

[Lattice](lattice.txt), pooled RMS / adjacent error RMS. Adjacent compares
the change in **signed error** between successive frames of the same site.
The path C → S → F → L → Q telescopes in signed colour, not in magnitudes.

| change | source | stress |
|---|---:|---:|
| C−S: rate/position at identical hits | 2.011 / 1.885 | 15.636 / 17.741 |
| spec-only at those hits | .194 / .243 | 15.505 / 17.648 |
| A−S | .00860 / .0133 | 1.673 / 2.255 |
| mask D−S | .00328 / .00372 | .01596 / .02868 |
| S−F: within-layer spatial lighting | .258 / .361 | .884 / 1.085 |
| F−L: coverage and layer mass | 2.304 / 3.474 | 2.263 / 3.433 |
| L−Q: shutter at dense spatial sampling | .696 / .890 | 2.231 / 3.706 |
| C−Q: total centre error | 2.630 / 3.062 | 14.812 / 16.697 |
| S−Q: total sample error | 2.472 / 3.544 | 3.309 / 5.087 |
| midpoint eight, sample shading vs Q | 2.265 / 2.749 | 2.397 / 3.155 |

L uses 46,368 spatial points at each original time. F keeps the four
samples' post-order masses but substitutes each draw and facing's dense
mean radiance at that time, attributing a missing dense bin entirely to
visibility. F−L includes silhouette and occlusion, not a pure boundary
length; curvature within the same draw/facing remains in S−F. Q uses
4,181 shifted Fibonacci points × 128 mid-times. Separately changing
space to 1,597 or time to 64 gave maximum differences across both
materials .0464 / .0291 codes; changing L to 17,711 gave .0091.
These are convergence checks, not guarantees. The [independent midpoint
grid](grid.txt), 32² × 256, was less reliable near aligned edges: halving
space moved a centre-site result by .98 codes. Do not use that grid to
rank sub-code differences. Tiny C−S differences are *paired*, not
subtractions of noisy reference estimates. `denseTimeC-S` repeats the
rate comparison at 128 mid-times; `denseTimeS-Q` holds the four positions.

**Adverse result:** at hdflash stress, C−Q RMS was 2.74, S−Q 5.81.
Centre error partly cancelled left-shutter error (L−Q 6.06); changing
to midpoint eight brought the sample total to 1.22. At the ordinary band
S−Q still reached 4.46 RMS, mostly coverage. Don't judge illumination from
a total that can reward cancellation, or expect fixing it to solve those
two independent error sources. Midpoints are diagnostics, not a replacement
for the current opening pick or shutter contract.

## Transport and reuse

[Transport](transport.h) models FP32 input quantization, differences,
2×2 solve and normalization, **not** device interpolation or a fully
FP32 BRDF. For perspective interpolation, unnormalized normal and vector
to eye divided by interpolated clip w are affine in screen x,y. Recover the
actual evaluation positions from clip, solve the two helper differences
in screen coordinates, then normalize at the desired point. Evaluate
derivatives before divergent branches. In a deliberately nonuniform quad
(each pixel at a different legal lane), assuming a unit grid gave .324
RMS vs .00125 with the solve on 320 source. Ordinary centre helpers give
.00125 too. The varied pattern is well-conditioned; this proves nothing
about singular helper configurations. A native test must guard and count
ill-conditioned or nonfinite transforms and test both backends.

[Withheld f51](transport.txt): `corrected` uses the mask after opaque
rejection for translucent groups and raw for opaque. `filtered` adds D
averaging for roughness below .2. `close` does it only on multi-lane
fragments whose mean GGX denominator is below 64 r⁴. At 320 stress f17
it needed 286 extra lane D evaluations instead of 927,809, same .358
peak. At f51, 492 vs 981,855, **both missed by 1.155**. These are trial
thresholds, not a bound. 320 f51 source centre peak 2.47, corrected .139.
The 1080 sample f51 source centre peak was only .525, corrected .0574.

[Reuse](reuse.txt) addresses the static coverage trial at `b891c133a`,
shaders/view3d/bind.py:99. For each pixel in fixed-camera Movers f17,
store raw stationary translucent colour once, assert the raw mask and
re-evaluated colour remain identical through all steps, and compare using
the actual surviving masks. Opaque shading uses raw coverage. `post`
uses current surviving lanes for all translucent, `raw` geometric masks
for all, `hybrid` raw for eligible stationary nodes, post for movers.
Suffix D uses the close-filter. Tests omit glyphs. No inference about
changing camera, light, normal map or material eligibility.

| Movers | 320 | 1080 sample |
|---|---:|---:|
| stationary nodes once / visible occurrences if repeated | 103,288 / 786,275 | 58,290 / 444,330 |
| never visible / hidden at opening then visible | 4,485 / 468 | 2,453 / 252 |
| mask changes / distinct nonempty masks on same node | 1,038 / 3 | 622 / 93 |
| source peak raw vs post | .01365 | .40875 |
| source peak hybrid vs post | .01365 | .00348 |
| source peak hybrid vs exact samples | .144 | .124 |

A moving wall changes the post mask even though the geometry is static.
Hybrid keeps this small here but is **not bit equivalent** to a fresh
post-mask path. Either always use raw, or define the same eligibility
and mask in the fresh control, across retries, and in every schedule.
Keep opaque rejection in resolve for stationary layers. Raw averaging
can still go wrong when a bright subregion is alternately exposed.

[Wall and split](split.txt) is intentionally adverse, not an authored
shot. Freeze all transforms at f17 and apply a synthetic opaque edge
independently to every pixel (exposed masks 0,2,10,11,15,11,10,2).
Ordinary raw peaks .843/.796 codes vs sample shading. With .10
roughness, a shared raw D average peaks at 3.49/9.28. For the same hot
condition, retain **disjoint single-lane colours** only on those static
nodes. Peaks fall to .147/.360. Extra records 15 of 183,871 at 320 and
646 over 100,519 in the 1080 sample, peak +1/+3 per pixel. No splits
for the original materials. These are modeled lane payloads, not an
implemented new GPU list: actual node capacity, per-pixel link limits,
walk cost and retry must include splits. No new slot can be assumed free.

### An occlusion-independent bound

[Proof implementation](reuse.h), [results](bound.txt). At one sample,
sort every stationary translucent layer even if hidden. Let eᵢ be its
cached-minus-sample RGB times opacity and all *earlier stationary*
transmittance. All other geometry only multiplies each eᵢ by a sequence
1 ≥ t₁ ≥ … ≥ tₙ ≥ 0. Thus Σ tᵢ eᵢ is a convex combination of the zero
vector and the prefix sums, with coefficients 1−t₁ and tᵢ−tᵢ₊₁, tₙ₊₁=0.
Take per-channel prefix extrema, then average the bounds over lanes.
These also bound any nonnegative normalized shutter average of that
same stationary data. Check every measured static error against this
interval. The guarantee is for unchanged layers, order, opacity and
linear radiance, not coverage error, dynamic shading, code values or
an fp16 implementation. In the 1080 wall stress sample, maximum
linear radius raw 7.30, raw D 5.64, split .0289. In ordinary fixed
Movers it is .00569 at 320 and .00218 in the sampled HD pixels.

## Replay

Private Linux CPU probe `a0a74d73c`, no native contact. From repository
root, one process at a time on an assigned CPU machine:

```sh
d=cpp/render/view3d/tests/shutter/gloss
run() { bash "$d/run.sh" "$@"; }
run build && run check
run full 320 17 1
run full 1920 17 6
run study 32 256 0 12
run study 0 128 0 12
for f in 17 51; do run transport 320 "$f" 1; run transport 1920 "$f" 6; done
for s in 1 6; do
  for p in '0 0' '1 0' '1 1'; do run reuse $((320*s)) 17 "$s" $p; done
done
```

The driver imports the same hash-pinned workload expressions as the
earlier tests. Direct intersection vs plane and sampled BVH vs brute
checks: 10,788 hit comparisons. Quad transport check: 6,160 directions,
peak component difference .00000436. Raw files retain earlier sets of
columns (`8cc22e12c` census/grid, `9fa771174` lattice, `6cbcd9488` transport,
`6249d2ae5` reuse, `7b6638ee3` split). Study columns: RGB RMS, worst channel,
adjacent RGB RMS, raw premultiplied linear RMS. Census percentiles are over
per-pixel maximum absolute component; xyd is x,y and the draw with the
largest individual centre residual, not necessarily the largest aggregate
contributor. −1 means unattributed. Full results are not native frame rates.
