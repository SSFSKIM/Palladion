# Two lit region studies at authored times

**Start with [the full comparison](frontier.md)** for the later independent
scanline reference, silhouette and lighting results and the costs of finding
moving tiles. This page pins the original direct-grid comparison.

**Track changes in coverage and in depth order; spend extra spatial samples
near their boundaries.** At the cutting plane's edge-on turn, even 64 uniform
times at four points left nearly 5 codes of peak error. A 3×3 spatial rule
with one level of local refinement, sharing the shutter integral at common
nodes, brings the peak to .61. On the washer's moving rim the peak fell from
34.24 for eight temporal midpoints to .15 for the same spatial rule. This
does **not** yet justify swapping rasterization for analytic events: the
latter can do more lighting work and has a much higher per-pixel tail.

Private C++20 CPU study `e6bca30b3`. [Raw rows](region.txt) include all
controls, convergence deltas, work components, PIDs, loads and dates. The
[prior search and adaptation controls](control.txt) are from `b0e70ad54`.
From the root of an authorized engineering checkout, one command at a time:

```sh
d=docs/doperpowers/ledgers/2026-12-16-cinematic-shutter/region
bash "$d/run.sh" build
bash "$d/run.sh" all 16 256
bash "$d/run.sh" grazing 32 256
bash "$d/run.sh" blade 48 768
bash "$d/run.sh" closing 8 2048
# Or: bash "$d/run.sh" custom 16 256 disc 930 461 49 7
```

## What was measured

A proposed **full-frame forward box exposure**, [k,k+1) at 30 fps, over
each of 544 pixel windows. The actual master preset at `b60c79f4b` samples
only the opening. “Open” estimates the difference between that choice and
the proposed exposure; it is **not a rendering bug**. There is no claim of
native image identity. These are double-precision reconstructions and
selected stress crops, not whole-shot scores or timings.

- **Disc:** the lit adaptation of S02_SliceIt, not the delivered unlit movie.
  See the [camera, clock and provenance](../crossing.md). K is zero-based
  relative to reconstructed frame 1395, with the normalized sigmoid applied
  *inside* each exposure. Flash: (930,461), K=49…55. Depth: (895,566),
  K=45…51. Grazing: (952,483), K=57…63. In that last crop the point (954,485)
  on frame 1455 goes from RGB (125.85,173.68,169.37) at opening to about
  (142.30,170.86,167.09) over the shutter. The previous unit-red angular
  example's location (932,463) at 1447 shows **no such change** to two decimals.
- **Washer:** S01_Hook from the washer-method chapter, source `scenes.py`
  (hollow sweep) and `style.py` (revolve_group), a new lit adaptation.
  No prior Palladion render. K is relative to the 330-frame linear sweep
  from .03 to 2π; camera φ=68°, θ starts at −55° plus 123 orbit ticks,
  advancing .05 radians/s. That offset is reconstructed, not observed:
  cues by word fractions 37/148 and 52/148 of 45.04 s after .3 s;
  stationary wait to frame 346, 30-frame gap reveal, moving wait to 484,
  then 15 frames of fade. A one-tick camera difference would shift the crop.
  Blade: (711,430), K=49…55. Closing: (971,311), K=324…329. Outer and
  inner tubes 6×20 quads, radii 2.5−.22x² and 1, opacities .8 and .92;
  end caps 3×20 and both blades 8×3, alpha .95. A genuine topology event:
  both blades disappear at 2π−.05. Both wall meshes retessellate as the sweep
  changes; this isn't just a rigidly turning door.
- All crops 4×4 at 1920×1080, no strokes, labels, axes, spindle or Screen
  overlays. The four standard positions are used for opening and fixed-pattern
  controls. [Scene](scene.h) uses SDK sRGB colours decoded to linear, geometric
  vertex normals interpolated in perspective, camera-facing two-sided shading,
  metalness 0 and roughness .5. Directional light (−7,−9,10) at 1.5,
  environment 1 and EV100 0 from the disc script, deliberately reused for
  the washer. [Shading](render.h) follows the GGX/Smith/Schlick direct
  equations in `shaders/tier1/tier1_geometry.slang`. All layers scene-referred
  over display black: accumulate W and S front to back, pool across all
  samples, output sRGB(W × AgX(S/W)), zero at W=0. Read the four matrices
  and contrast table in the repo's AgX config, not the device's generated
  OCIO code. No native half packing, coverage quantization, same-key colour
  tie policy or exact raster edge convention. Local IDs identify surface
  families (both caps share one), not native package IDs.

## Estimators and independent check

The dense reference reconstructs the mesh and camera at every centered
time step. Each regular subpixel grid point casts a world-space ray for
triangle hits; shade per point, re-sort all hits, no interpolation across
times, no event code. The candidate shares the scene, shading and film,
not the intersection or integration paths. Each row below uses the most
refined run for that crop. The last two columns are peak channel changes
halving just spatial resolution per axis or just time. Treat differences
within that convergence as unresolved. These are checks, not error bounds;
grids can alias (in particular, two clocks can round the blade removal to
the same fractional tick).

| crop | spatial × time | half space | half time |
|---|---:|---:|---:|
| flash | 16² × 256 | .0046 | .0023 |
| depth | 16² × 256 | .0078 | .0024 |
| grazing | 32² × 256 | .0113 | .0026 |
| blade | 48² × 768 | .0398 | .0485 |
| closing | 8² × 2048 | <.00001 | <.00001 |

- **U** samples the *left* endpoint of each uniform step, as in
  `cpp/eval/src/scene.cpp:2139`; **M** uses midpoints and pays an extra
  opening traversal for picking. Both cache pixel-centre shading per
  triangle and time, as a model of the Vulkan pixel-rate path. The denser
  U8x16 diagnostic instead shades at its points. ID checks compare sample
  zero at the current opening against the direct opening traversal. No
  disagreements on any tested E or Q window. A −1 in the table means a
  reference or diagnostic without an ID comparison.
- [**E**](events.h) fits three signed edge equations per candidate triangle
  and sample through endpoint/middle/endpoint projected poses. Skip
  sign-stable Bernstein hulls, sort the resulting cuts, then test overlapping
  spans for order swaps by fitting cross-multiplied inverse depths. Shade
  within each resulting interval and accumulate by duration. This is an
  approximation: sampled bounds with .15 pixel padding, quadratic fits,
  interpolated attributes and the camera view at the segment midpoint.
  Split a known discontinuity first; no speculative pairing across topology.
  noOrder4 removes the depth tests (depth crop peak 5.05 instead of .18).
  E4_fixed compares against dense time at the same four points (grazing
  peak .04, versus 4.93 at full spatial resolution). Doubling temporal
  segments alone, E16x2, leaves most of the spatial problem.
- **A** refines standard 4× to 16 or 64 spatial points when a lane differs
  from the first by >.01 in W or an S component. Even A64 leaves a ~6.7
  code peak on the blade. **Q** instead evaluates a tensor Simpson rule on
  a nested lattice. Reuse only identical spatial nodes' integrated W,S.
  Q1 splits once where the encoded difference between the centre and the
  rule exceeds .25 code in any channel. Q2 allows a second level. Selection
  uses display codes but averaging stays scene-linear. Q also caches the
  fixed disc and solid's hit lighting within a ray, not across different
  normals, directions or times of the moving layer. The static classification
  is known from the script, not guessed from endpoints.

## Results and costs

RGB RMS, maximum channel error, spatial and temporal RMS of error differences
between horizontal/vertical neighbours and between successive frames. All
in floating sRGB ×255. Work columns: mean shade evaluations, mean sum of
counts, peak pixel-local sum before shared setup. No byte or time weights.

| crop | method | RMS | peak | spatial | temporal | shades | sum | local peak |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| flash | M8 | .198 | 1.485 | .221 | .296 | 42.9 | 3105 | 2645 |
| | Q1 | .004 | .044 | .005 | .008 | 24.4 | 863 | 2698 |
| depth | M8 | .047 | .385 | .069 | .068 | 46.4 | 3905 | 3338 |
| | Q1 | .003 | .024 | .004 | .005 | 36.6 | 1331 | 4008 |
| grazing | open | 3.810 | 25.107 | 2.562 | 6.088 | 5.9 | 522 | 467 |
| | M8 | .782 | 4.604 | 1.186 | 1.069 | 52.2 | 4374 | 3854 |
| | E4 | .766 | 4.929 | 1.173 | 1.057 | 70.7 | 1640 | 3475 |
| | Q1 | .087 | .607 | .128 | .151 | 90.3 | 4052 | 19411 |
| blade | open | 45.78 | 196.48 | 26.19 | 69.30 | 1.3 | 158 | 151 |
| | M8 | 3.244 | 34.238 | 4.492 | 4.970 | 12.4 | 1367 | 1257 |
| | E4 | .652 | 6.686 | 1.019 | 1.023 | 18.4 | 600 | 1307 |
| | Q1 | .021 | .146 | .029 | .034 | 42.2 | 1113 | 5944 |
| closing | M8 | .007 | .025 | <.001 | .012 | 30.2 | 1458 | 1370 |
| | Q1 | <.001 | <.001 | <.001 | <.001 | 25.0 | 629 | 1121 |

Count one each for evaluated scene times, generated triangles, box queries,
membership tests, root solves, pair checks, cut insertions, n ceil(log₂ n)
sort allowance, shade calls, layer contributions, sample resolves, Bernstein
checks, cache reads and extra view transforms. Charge all scene-generation
work to this 16-pixel tile. The sum is a transparent sensitivity anchor,
**not relative speed**: setup amortization differs on a whole image;
hardware rasterization, transcendental cost, storage, edge coherence and
load imbalance matter. Even here the grazing comparison reverses if a shade
costs about ten ordinary tokens instead of one. The cold Q tile also
allocates up to 33² cache slots in this CPU model. Don't infer a universal
schedule or change the one-opening preset.
