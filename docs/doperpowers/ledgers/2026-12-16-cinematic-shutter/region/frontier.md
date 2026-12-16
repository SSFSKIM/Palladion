# When the reference itself misses the sliver

**Keep E16 as the general comparison, and take deferred clipped footprints
forward as the silhouette candidate.** On ten geometry-selected washer
silhouettes, mean lighting work dropped and the peak channel error fell from
38.43 to .40. But some expensive pixels needed almost four times the local
work counts of E16. When a whole blade turns edge-on, fitting too many
temporal events into a capped number of intervals loses to retaining time
resolution. Keep that counterexample. No native speed or cache claim.

This extends the [timed-by-scene crops](README.md), [facing and light
comparisons](footprint.md) and [independent holdouts](audit/README.md).
Private CPU evidence, not the delivered movie or a default. All cases here
use **triangle facing** for both estimators and reference. All use the same
shading, geometry input and film model; the solvers differ. The estimator
may simplify redundant geometry; the oracle always uses the dense model.

## Evidence and reproduction

`6909cedb3` contains the entire study. Use one run at a time, from the root
of an authorized Linux engineering checkout. The run script uses its own
runtime directory and executes one process at nice 18. No GPU or engine build.

```sh
d=docs/doperpowers/ledgers/2026-12-16-cinematic-shutter/region
bash "$d/run.sh" build
bash "$d/run.sh" scan bands 8 256
bash "$d/run.sh" scan rim 8 256
bash "$d/run.sh" scan cap 8 256
bash "$d/run.sh" scan blade 8 512
bash "$d/run.sh" face custom 16 256 washer 1103 662 203 6
bash "$d/run.sh" bins
```

Pinned stages and raw rows: [lattice pilot](pilot-silhouettes.txt),
[direct scan reference](scan-baseline.txt), [visible-layer control](layers-cap.txt),
[tighter swept hull](hull.txt), [removing redundant subdivisions](compact.txt),
[face/node budget](budget.txt), [spill](spill.txt), [facing guard](angular.txt),
[chords](chords.txt), [deferred lighting](first-moment.txt) and [full-frame bin
search](rows.txt). Report headers name pins and commands; output rows were
selected, not all runs of every control retained. The run logs carry process
IDs and loads, not timings. In scan mode the printed square grid describes
only the **lattice** control.

### Selection and reference independence

At `2a55a3f0d` freeze five local sweep frames 36,108,180,252,324 before
measuring errors. At frame k+.5 take the projected mesh's top boundary
at fraction .293 of its horizontal extent and bottom at .707. Each site
contributes a 4×4 tile for k−2 through k+1. This is an intentional silhouette
stress set, 640 pixel windows. No random or full-image representativeness
claim. The two original audit crops moved into development after their first
use. Two subsequent holdouts tested the fallback but not the area switch.

In the first pilot, halving spatial samples from 16×16 to 8×8 per pixel
changed one channel by **23.52 codes**. Even a seemingly dense regular grid
can keep missing an almost horizontal edge. Instead [scan.h](scan.h) derives
affine barycentric acceptance and reciprocal depth from unnormalized
world-space rays through the *instantaneous* mesh. Split y where x-intercepts
can change order (including pixel boundaries), then split x by those lines.
Integrate in each open trapezoid with 3×3 Gauss nodes, testing triangles
directly and resolving all hits there. No projected clipping cells, shutter
trajectory fitting, light reuse or shared temporal cuts from the candidate.
Use 256 midpoint times per topology segment. Across the ten sites, GL2
versus GL3 changed a channel by at most .00290; halving time changed at most
.00448. The separate 8×8 lattice at those same times missed by 23.23.
These deltas measure resolution, not shared modelling error. Reference
setup and line arrangement work are **not** counted as competitor costs.

### Which work survives

1. At the four pixel corners, retain the ordered shutter events and integrate
   not only W but each surface family's visible mass (alpha × transmission
   of nearer layers). A cap can replace an inner wall with little change in
   total W. Test the largest range across corners of W or any such mass
   against one quarter of maximum W. This routes expensive work, **never**
   proves that no event or colour change occurred. On the cap, eight of 96
   windows took the new route. Peak fell from 1.258 for HT to .655 at
   `54a965215`, versus E16's 1.055 on the same regular-grid comparison.
2. Clip the support list using separating axes of the middle projected
   triangle against all nine quadratic Bernstein vertex controls. This
   bounds the reconstructed trajectory, not arbitrary true motion. The
   broad-phase box in the crop probe is empirically padded; no claim of
   conservative native coverage. Remove only known redundant planar or
   constant-profile subdivisions: radial divisions of the blades and caps,
   axial divisions of constant-radius cylinders, and the disc's coplanar
   patch grid. Keep curvature and angular resolution. meshDelta separately
   compares U8 per-point colour and opening IDs, same times and sites,
   dense vs simplified. On the ten sites peak rounded to 0.00000; this
   is not bit identity and does not imply cheaper search.
3. **budget:** for 1–32 candidate faces use two-point temporal quadrature
   between corner events. Merge neighbouring cuts by smallest adjacent
   duration product until ≤min(4, floor(32/faces)) panels. At each node
   use projected polygon clipping and depth splits as in P. Otherwise keep
   the shared spatial quadrature. **spill** instead falls back to that
   spatial path if more than eight candidates would require merging.
   **facing** restricts this fallback to a potential projected area sign
   change. Selection, failed attempts and opening picks count. These are
   alternatives, not exact rewrites of the same preset.
4. **deferred:** retain budget's visibility integral but accumulate each
   cell's area × transmission × alpha and its first spatial moment into
   the triangle *after* sorting. Shade once at that visible centroid per
   triangle per clipped time. This preserves the visible weight, approximates
   radiance, and never merges different times, faces or direction edits.
   The clipped stage calls the light evaluator, including derivative
   replays, ≤64 times per topology segment by construction; the maximum
   observed here was 52. This is not a bound on the pilot, fallback, number
   of cells or total pixel cost. Another experiment with two fixed
   [chords](chord.h) through the footprint instead of cells missed by **42.83**
   codes. Splitting chords at support kinks recovered .40 but cost up to
   382 shade evaluations. Prefer visible moments.

## Ten-site results

Combine equal-size sites by root mean square of their per-site RMS values;
take maxima for peaks, arithmetic means for work. No differences across
site boundaries. RGB codes are floating sRGB ×255. Spatial/temporal numbers
are RMS adjacent differences of error, not differences of the movie itself.
Shades include ambient-only evaluations, lit is their direct-light subset,
and proxies are charged separately. Sum is the [counter model](README.md)
plus the new tests, mass operations, lookups, proxy and seed counts. It
does not price bytes, division versus addition, divergence or concurrency.

| method | RMS / peak | spatial / temporal | shades mean / peak | full lit mean / peak | work mean / local peak |
|---|---:|---:|---:|---:|---:|
| M8 | 10.731 / 67.18 | 15.381 / 5.262 | 10.26 / 50 | 5.27 / 25 | 981 / 1432 |
| E16 | 3.265 / 38.43 | 4.569 / 2.618 | 19.29 / 128 | 10.55 / 80 | 610 / 2480 |
| budget | .024 / .400 | .032 / .035 | 6.38 / 87 | 1.84 / 36 | 561 / 9714 |
| spill | .122 / 2.762 | .174 / .129 | 6.21 / 72 | 1.78 / 36 | 528 / 6456 |
| facing | .053 / 1.400 | .078 / .085 | 6.33 / 87 | 1.83 / 36 | 551 / 9729 |
| deferred | .024 / .400 | .032 / .035 | 5.43 / 57 | 1.36 / 21 | 567 / 9746 |

All opening picks agreed with the direct opening query. The mean is not
a universal win: on top36, deferred cost 1,608 vs E16 902 work counts.
Polygon tests, not lighting, dominate its local peak. On the separate
203+6 end-on blade crop (16²×256, spatial half RMS .0266;
see the [refined check](spill.txt)), budget and deferred reached **2.39**
peak vs spill .12 and facing .57 at this resolution. At 32²×512 spill
measured .109, budget 2.391. Preserve the endpoint choice and its cost;
a quality setting cannot silently switch estimates when the machine is busy.

## Full-frame search and a native falsifier

At `6909cedb3` [bins.h](bins.h) emits a separate whole-frame census,
not a multiplier for the stress tiles. Disc 45…63; washer 36,52,108,139,
180,205,252,324,327 (the last split at blade disappearance; ten segments,
no duration weighting). Charge three poses per segment. A tile touching
any moving triangle needs its **entire** candidate stack, including static
occluders. Do not skip a fully covered tile on that fact alone: depth and
lighting can still change. At quarter poses the largest vertex residual
of the three-pose fit was .00045 px at 4K on these cases. This sparse check
is not a proof. Unknown motion or a topology event not supplied to this
model must fall back.

| 8×8 tiles | moving pixel fraction | p99 / max candidate layers per active tile | box candidates | retained refs | short-axis spans |
|---|---:|---:|---:|---:|---:|
| disc 1080 dense | 1.69% | 27 / 50 | 915865 | 396052 | 99201 |
| disc 1080 compact | 1.71% | 17 / 46 | 872631 | 357941 | 86227 |
| washer 1080 dense | 12.87% | 15 / 25 | 429404 | 200972 | 44783 |
| washer 1080 compact | 12.87% | 12 / 25 | 650723 | 181731 | 34004 |
| washer 4K dense | 12.63% | 10 / 22 | 1498967 | 585413 | 81689 |
| washer 4K compact | 12.63% | 9 / 20 | 2428246 | 551224 | 64227 |

Invert the same three slab inequalities along rows, or transpose when
the other axis needs fewer lines. Exact agreement of *every triangle/tile
membership* with the direct box + slab tests at both resolutions, both
meshes and 8/16 tiles. For 4K compact washer the short-axis route needs
192,681 slab clips and 11,646 inverses vs 4,004,908 direct axis tests. It
does not save downstream processing if all 551,224 references are expanded
again. These figures include the static bins; partial-edge flags and extra
validation poses are diagnostics. Cell count and peak memory still need
measurement. A per-tile expansion estimate is not a whole-frame timing.

**Next decision:** test a native sparse overlay-free path *before* building
a full solver. First charge three actual mesh evaluations, motion bounds,
tile lists, the current opening ID pass and a complete output, against the
same uniform path at matched exposure. Compare retained spans and expanded
lists. Include a no-motion refusal, a clipping-heavy tile and a view-wide
change. If that lower bound loses, do not port the polygon arrangement.
If it leaves room, compare capped cell work and spill with the direct
reference, including FP32 and queue overflow. Current per-step geometry
and Y10 are not a continuous motion model; never infer intervening poses
or overlay classes from their endpoints. Different estimator = separate
keyed choice. No host, timing, production change or choice of default is
authorized by this evidence.
