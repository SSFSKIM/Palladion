# Slats: exposure under a moving flag, slat, pane and label

Private CPU study. Base `4ee2c1db1` includes the device retention findings, unlike
local main at launch (`f8e5b3fe5`); no renderer delta. First result `f4f7be963`,
frozen endpoint and stroke schedule `ae56daa57`. From this directory:

```sh
nice -n 18 python3 -B check.py
nice -n 18 python3 -B study.py --dense
nice -n 18 python3 -B study.py --phase .12109375 --shift -.421875 --rough .0025 --dense
```

**Use the analytic shot to catch missed events; try interval lighting on predictable
motion, not as a general replacement for discrete shutter steps.** Uniform sampling
can miss most of a specular sweep without missing a single piece of geometry at
the times it actually visits. A frame-average cache can also look sound while
losing the phase of the shadow. This is a shutter comparison at **fixed spatial
samples**, not spatial convergence, production shading, file delivery or timing.

## Shot and independent checks

An orthographic scanline, invariant vertically. For frame f=0…15 expose
u=1.25f+phase+[0,1] (80% shutter), x=0…31, four points with the x positions of
standard 4×. The 64 x positions used for Screen coverage match S1 in
`cpp/render/tier0/src/pattern.cpp`. The coordinate along the line is also a local
slope coordinate, in pixel units. A strip light moves at 1.5 px/exposure across
a glossy receiver. For ray r, its slope interval is

    c = r − 1 − shift − 1.5u
    [c − 3/64, c + min(3/64, |(u mod 2) − 1|/4 − 1/8)]

The upper limit is a moving flag; reversed bounds mean no light. Multiply the
mass in the interval by 9. The density is the 1D marginal of the normalized
isotropic GGX **slope** distribution, ρ(z)=a²/[2(z²+a²)^(3/2)], a=rough.
This is a lobe proxy, not a microfacet BRDF or a Tier 1 roughness input.

A dark opaque slat moves left at 1 px/exposure in front of the receiver,
a 60%-opaque pane moves right at 0.5 in front of both. Repeating bands,
fixed depths, back-to-front in scene linear over an opaque receiver. See
`uniform` in [shot.py](shot.py) for the point integrand. A black Screen stroke
0.25 px wide moves right at 2. Its full area and **all** point alphas define
the class. Use uncovered points for the backdrop, tone-map the class mean once,
apply Screen in sRGB, decode before averaging classes by duration. Same scalar
test curve as the private `f98d1aa8f` probe, not OCIO. Here O=0 and W=1. No
claim about general order changes, depth ties or translucent pixels over a plate.

* Direct midpoints evaluate visibility and the CDF ½(1+z/√(z²+a²)) anew.
  Analytic exposure enumerates crossings, then integrates the CDF on affine
  edge segments. The mean of z/√(z²+a²) between endpoint values p,q is
  (p+q)/(√(p²+a²)+√(q²+a²)), including p=q. This follows by rationalizing
  the divided difference of √(z²+a²). Flag cusps are either clipped or dark.
  Thus the continuous result needs no assumption a dense grid found a peak.
  Both use the same film equations; [check.py](check.py) also checks known
  integrals and a point swap with unchanged area.
* At CLI shutter phases k/256, every hard event lies on the 256-step lattice.
  All maximal run counts agree at 256/512/1024 direct steps. Largest code
  disagreement vs analytic: nominal .0152/.0038/.0010, narrow shifted
  .3737/.0440/.0108. At the extreme (-.5,1,.001), evaluating just the 23
  pixels with analytic transmitted glint >.001 at 1024/4096/8192 gave max
  .00682/.000164/.000042. The CLI's `--pixels` emits setup, then one JSON
  array per pixel [f,x,code,energy,work]. No images or scene data needed.

## Independent unseen edit, after freeze

Benchmark-audit chose (−79/256, +.71813, .00117) and supplied
[audit/integrate.py](audit/integrate.py) and [audit/quality.txt](audit/quality.txt).
Reproduce from `ae56daa57`'s shot and study (unchanged here), in this directory,
with NumPy for the independent integrator only:

```sh
nice -n 18 python3 -B study.py --pixels --phase -.30859375 --shift .71813 --rough .00117 > "$CLAUDE_JOB_DIR/tmp/pixels.jsonl"
shasum -a 256 "$CLAUDE_JOB_DIR/tmp/pixels.jsonl"
OPENBLAS_NUM_THREADS=1 VECLIB_MAXIMUM_THREADS=1 OMP_NUM_THREADS=1 nice -n 18 python3 -B audit/integrate.py "$CLAUDE_JOB_DIR/tmp/pixels.jsonl"
```

Candidate JSONL SHA-256 (reproduced locally):
`5221c296e5f3c964fa1e84cd86192181419acb92ddcb5221e1f8920297dc3efe`.
Independent direct integration inside each of 256 cells, 16/32/64 Gauss–Legendre
nodes, reconstructing the runs. The 32→64 change was 2.42e−11 codes max;
candidate vs 64 agreed **within that convergence** (3.13e−13 max). Reference
glint sum 4.6525396263. Setup-inclusive units 140.0703, light norms 36.5391 per
pixel, maximum 18 per pack. This checks implementation agreement on one unseen
alignment, not the representativeness of the model.

## What goes wrong

Energy is transmitted strip radiance only, averaged over four points *before*
Screen. E-frame = sum of absolute **frame total** errors divided by reference
energy across the shot; bias allows those errors to cancel. Codes are floating
sRGB ×255. Δt is RMS of adjacent-frame **changes in error** at fixed x over
15×32 differences, not motion magnitude or a perceptual score. All pixels enter.

| Conditions | Uniform steps | Bias % | E-frame % | RMS / max codes | Δt |
|---|---:|---:|---:|---:|---:|
| nominal (0,0,.04) | 8 | +8.69 | 17.89 | 2.416 / 24.34 | 3.421 |
| nominal | 10 | −.26 | 8.15 | 1.326 / 14.88 | 1.882 |
| nominal | 16 | +.17 | 2.01 | .385 / 5.25 | .562 |
| nominal | 32 | −.05 | .18 | .042 / .65 | .061 |
| nominal | 64 | −.02 | .024 | .011 / .20 | .015 |
| (−.5,.125,.04) | 10 | +.39 | 5.11 | 1.102 / 9.58 | 1.676 |
| (.25,−.75,.04) | 10 | −1.05 | 6.91 | 1.314 / 9.89 | 1.828 |
| (−.25,.5,.0025) | 10 | −15.32 | 20.88 | 4.215 / 36.15 | 5.667 |
| narrow (31/256,−.421875,.0025) | 10 | +33.38 | 40.46 | 4.189 / 42.23 | 6.148 |
| narrow | 12 | −91.16 | 91.16 | 9.029 / 88.92 | 12.916 |
| narrow | 64 | +1.22 | 2.27 | .434 / 4.47 | .617 |
| narrow | 512 | +.0002 | .019 | .003 / .044 | .005 |

Two deliberately invalid controls, nominal at 256: ignoring point pairing but
keeping the full stroke area reads **107.01 instead of 74.49** at (8,16).
Freezing the flag at mid-shutter reads **61.94 instead of 123.72** at (5,10).
The latter's −.86% shot bias hides 38.51% E-frame. Even if geometry hits can be
replayed, the moving light's visible interval must be recomputed. The pressure
on retention differs from a fixed pose with no cast shadows (`b42c3c48e`).

## What can be shared, and what it costs

1. For this translating stroke, precompute its ordered runs in local time
   (35 transitions, **not** a list of distinct colours). Crop and translate the
   runs per pixel. This depends on path, motion law, pattern, masks and style;
   no reuse across changed shape, scale or an extra overlapping draw was tested.
2. Intersect each lane's geometry and flag spans with those runs. Shade lists of
   ≤8 consecutive pieces from one lane. Share the two endpoint norms between
   adjacent live pieces only, reapplying the current transmission, label and
   duration. The list starts cold; every gap clears the carry. A list has at
   most 9 boundaries and 18 light square roots. Write contributions in original
   order, **not** a regrouped sum. Pack8 and unshared intervals gave identical
   Python doubles in all development sweeps. This does not establish native bit
   identity. Root generation, list assembly and class resolve are separate work.
3. Nominal: 50.06 → 35.19 mean light square roots/pixel, peak 532 → 302;
   even the latter exceeds uniform 16's peak 128. Unlimited carry would give
   34.21 mean, peak 274. Eight-piece splitting costs 0.98 extra norms/pixel
   to bound each shading job; 4.81 lists/pixel on average, up to 20 here.
   A scheduler still pays for tails. These are scalar loops, not dispatches.

**Work proxy, not a speed ratio.** Use each count below once as a sensitivity
anchor. A lane is a foreground classification; a piece is its accumulation
on one subinterval or midpoint. A root is a candidate edge test or range
search. A cut is an emitted interior entry before deduplication; sort charges
n ceil(log₂ n) comparisons per nonempty list of n interior entries. Labels
are full state evaluations, runs nonlinear resolves (including cold template
states in the setup charge). Packs charge list starts. Baseline pays no list,
root or sort cost. Charge all 1,145 template setup units once over the 512
pixels (2.24/pixel); no warm cross-shot discount.

| nominal per pixel | norms | lanes | labels | runs | cuts | roots | sort | pieces | packs | sum |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| pack8 | 35.19 | 14.69 | .16 | 2.84 | 13.10 | 22.01 | 20.74 | 21.58 | 4.81 | 135.12 |
| uniform 10 | 45.82 | 40 | 10 | 1.30 | 0 | 0 | 0 | 40 | 0 | 137.12 |
| uniform 64 | 299.92 | 256 | 64 | 2.04 | 0 | 0 | 0 | 256 | 0 | 877.96 |

At nearly equal proxy work, compare uniform 10 to pack8 (narrow 138.81 vs
140.39). At max error <.25 code and E-frame <.05%, the first passing sampled
uniform rows are 64 nominal and 512 narrow (7,010 units); pack8 evaluates
the analytic solution. This is a comparison point, **not** a new quality gate.
If event costs (cuts, roots, sort, packs) all double, nominal pack8 costs ~196
units: it loses to uniform 10 on work and still beats 16. At equal other
weights those costs can rise roughly 13× before matching uniform 64.
Broad lobe (0,0,.5): even uniform 16 gives .143 max, .028% E-frame. If setup
is not shared, a single pixel can lose badly. Actual break-even requires
native costs including divergence, memory, scheduling and output.

The interval estimator is a different sampling choice, not a cache hit, a
substitution within a fixed-step preset, or a general solution to motion in
ray-query acceleration structures (§4.13). Unknown occluders, nonlinear motion
and general scattering need other estimators or conservative subdivision.
