# What the four-point shutter estimate misses

**Use a coverage integral when the pixel only grazes the moving silhouette.**
The [independent washer crops](audit/README.md) found a 69-code miss that
accurate time integration at the same four points did not fix. The useful
comparison is not “more time or more space?” The thin rim needs both, and
it needs them at the same times. On the cap with the blades disappearing,
ordinary 16-point spatial sampling is still competitive.

## Facing convention first

The [first region study](README.md) flips a normal toward the viewer per
sample. Near a silhouette a smooth normal can rotate through grazing *inside
one projected triangle*, where `tier1_geometry.slang` uses primitive facing,
not that dot product. Run with `face` to choose the side from geometric
winding. Direct rays use the oriented world-space triangle; event samples use
the sign of projected area with y down. Both align stored normal orientation
to the face before flipping. This is still a CPU reconstruction, not native
clipping, front-face quantization or packing.

[Raw results](face.txt), `63ed31bf7`, always compare against the **same**
primitive-facing reference, with the [original sampling definitions](README.md).
Only sideShift compares the old and new shading models, evaluating both
on the same direct grid. Side shift alone: .281 RMS / 1.920 peak at the
outer rim, zero to five decimals at the cap and at the other five test
locations on their 16² × 256 grids. That difference is not estimator error.
The [earlier area trial](partitions.txt) at `366071a59` with the original
normal rule plateaued at 1.13 peak on the rim for P8 and P16. Using primitive
facing improved P16 there to .183. Do not combine results across models.

```sh
d=docs/doperpowers/ledgers/2026-12-16-cinematic-shutter/region
bash "$d/run.sh" build
bash "$d/run.sh" face rim 48 512
bash "$d/run.sh" face cap 32 512
bash "$d/run.sh" face all 16 256
```

## Costs and controls

- **E16** is unchanged as the 16-point swept control. **P4/8/16** instead
  clip each pixel against the projected triangles. Each convex cell has a
  fixed membership. Split again at inverse-depth equalities; sort, composite
  and shade at each centroid with exact cell area. Require total area one.
  This integrates coverage, not the shading variation inside the polygon.
  Use two Gauss nodes per time panel, extra split for the blade cutoff.
- **C2** uses three poses to interpolate the projected triangles and
  cuts the time panels at corner events before clipping, with two Gauss
  nodes between successive times. Expensive worst case: the pinching plane
  in the grazing crop triggered **9,831 shades** on a single pixel. Do not
  use unconditionally. C's steps/f includes camera queries for individual
  pixels, not that many full mesh evaluations.
- **H** retains Q1's shared nodes, but reuses the four corners' shutter
  knots to perform C2 when their integrated W range is more than one quarter
  of maximum W and at most eight candidate triangles' swept boxes touch the
  pixel. Merge adjacent small panels until at most four remain. This bounds
  the extra sample times per segment, not the total search work or memory.
  Low variation in W cannot exclude a colour change: the cap never switches.
- **HT** adds per-face and facing light derivatives to H. Within each 4×4
  segment, reuse the first-order approximation near a seed for changes in
  unit normal and view of at most .016 each. Count each seed, lookup and
  approximation, use the direct path close to the N·V clamp. No sharing of
  coverage, depth, opacity or visibility. Deterministic traversal matters:
  changing evaluation order can change seed selection. The [earlier lighting
  ablation](light.txt) at `080571c57` measures additional error vs Q1, not
  vs the dense reference. On the blade, holding direct light within the
  same neighbourhood changed a channel by .266, the derivative by .016.
  No bound for a polished lobe, animated lights or other materials.

Each row below reports RMS / peak, spatial / temporal RMS of error differences
in floating sRGB codes, mean / peak shade evaluations, peak full lit
evaluations, then mean / local peak work counts. A shade includes the
ambient-only branch, a lit evaluation a full direct-light evaluation; cheap
dot-product replays are listed separately in raw rows. The original
equal-weight sum adds a seed construction and a replay as one each when
present; lit is a subset, not added again. Pixel peaks are full-shutter
totals, with shared node work charged to first use; setup is in the mean,
not the local peaks. These counts do **not** rank runtimes.

| location | method | RMS / peak | spatial / temporal | shades | peak lit | work |
|---|---|---|---|---:|---:|---:|
| outer | M8 | 8.429 / 69.43 | 13.283 / 12.542 | 7.3 / 31 | 22 | 777 / 767 |
| outer | E16 | 1.090 / 10.31 | 1.730 / 1.628 | 21.6 / 146 | 96 | 574 / 2200 |
| outer | Q1 | 1.290 / 8.67 | 2.094 / 1.460 | 23.7 / 182 | 116 | 601 / 2866 |
| outer | P4 | .622 / 3.27 | .589 / .693 | 7.9 / 39 | 24 | 604 / 1319 |
| outer | P8 | .090 / .635 | .116 / .114 | 14.8 / 76 | 45 | 1139 / 2676 |
| outer | HT | .097 / .575 | .140 / .160 | 13.8 / 88 | 20 | 779 / 3059 |
| cap | M8 | .310 / 2.53 | .453 / .493 | 24.2 / 39 | 22 | 1260 / 1176 |
| cap | E16 | .104 / 1.055 | .149 / .128 | 69.9 / 339 | 204 | 1293 / 4314 |
| cap | P4 | .153 / 1.584 | .170 / .214 | 18.4 / 66 | 35 | 935 / 2989 |
| cap | P8 | .035 / .352 | .040 / .050 | 32.7 / 102 | 57 | 1711 / 4465 |
| cap | HT | .120 / 1.258 | .181 / .151 | 24.5 / 179 | 4 | 1041 / 6062 |

Opening ID mismatches: zero. 37 of 96 rim windows took area integration.
Reference halving space/time: outer .0204/.0010 RMS, .129/.005 peak;
cap .0044/.0068 RMS, .039/.081 peak. Don't rank the sub-code differences
between P8 and HT on the outer rim beyond this resolution. HT's lower
average than E16 at the cap hides both worse error and a **higher** local
work peak. P4 also fails badly on the rapidly sweeping blade (over 32
codes in the coarser all-crop control). E16 remains a useful control.
