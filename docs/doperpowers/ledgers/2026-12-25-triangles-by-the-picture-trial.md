# Triangles by the picture: the trial

The offline trial of [the design](../specs/2026-12-25-triangles-by-the-picture.md), 2026-12-25. Program: `perf/tools/by_the_picture/` (`trial.cpp` says how to build and run it). No engine code, no GPU. Everything below is measured unless it says *estimate*.

## Verdict

**As written it falls. With the changes below it holds, and brings more than the page hoped for.**

- *As written* (a quarter of a pixel, normals mixed from the corners) the storm takes 8.9 million triangles where its author stated 3.8 million, and it cracks at nearly every change of level.
- *What decides it is not the triangles but the pixel.* Each pixel's hit is moved along its ray onto the formula, and the normal is taken there. The storm at 1080p then needs **0.62 million triangles and flickers less than half as much as today's 3.8 million** (4.3 codes against 9.4). With 2.5 million it is 2.5 codes. A plain sampling error of 16 places a pixel is 5.8.
- *The slide must lead to where the coarser point itself stands.* Then there are neither cracks nor jumps.
- *A sea to the horizon* (40 km, eye 3 m up), which no even grid can say, takes 1.9 to 2.0 million triangles at 1080p, all directions included.
- *Where it brings nothing:* a small closed body at one distance. For the same error a sphere takes 8,174 points where an even grid takes 2,789. Nobody will notice at that size.

## Errors and counts

The setting proposed below: a quarter of a pixel, no cell under 8 pixels ("fast") or under 4 ("best"), 16 times coarser outside the picture. Error: distance between triangle and formula in pixels, largest and 99.9th percentile over the visible surface, before the hit is moved. Normal: corner-mixed against exact, 99.9th percentile. "Even grid": points for the same largest error as this scheme at a tolerance of one pixel (points of that in brackets).

| Surface | fast 1080p: triangles; error | best 1080p: triangles; error | fast 2160p | best 2160p | normal, best 1080p | even grid (this scheme) |
|---|---|---|---|---|---:|---|
| Storm, 24 waves | 0.62 M; 2.4, 1.3 | 2.5 M; 1.1, 0.59 | 2.5 M; 2.3, 1.2 | 8.9 M; 0.95, 0.40 | 35° | 1.94 M (1.09 M) |
| Storm from above | 0.36 M; 2.4, 1.6 | 1.4 M; 1.1, 0.70 | 1.4 M; 2.2, 1.4 | 5.8 M; 0.72, 0.43 | 43° | 0.64 M (0.80 M) |
| Storm to the horizon | 1.9 M; 2.2, 1.2 | 7.3 M; 0.97, 0.54 | 7.5 M; 2.1, 1.1 | 26.9 M; 1.0, 0.47 | 59° | none |
| Wind sea, 96 waves, 150 m to 8 cm | 0.61 M; 1.2, 0.71 | 2.4 M; 0.55, 0.33 | 2.4 M; 1.1, 0.67 | 9.8 M; 0.60, 0.29 | 19° | 7.1 M (2.0 M) |
| Wind sea to the horizon | 2.0 M; 1.1, 0.64 | 7.8 M; 0.51, 0.29 | 7.8 M; 1.1, 0.58 | 29.9 M; 0.54, 0.26 | 22° | none |
| Rock, nine octaves of noise | 0.59 M; 4.0, 2.3 | 2.4 M; 1.8, 1.0 | 2.4 M; 3.9, 2.0 | 9.8 M; 1.9, 0.88 | 47° | 28.8 M (8.9 M) |
| Ripple, 400 wide | 0.34 M; 0.61, 0.25 | 0.45 M; 0.26, 0.19 | 0.81 M; 0.31, 0.19 | 1.0 M; 0.26, 0.19 | 1.0° | 2.8 M (0.09 M) |
| Ripple, 4,000 wide | 0.42 M; 0.57, 0.25 | 0.55 M; 0.22, 0.17 | 0.92 M; 0.28, 0.19 | 1.1 M; 0.24, 0.19 | 1.5° | 268 M or more (0.11 M) |
| Crease, 4 mm in 20 m | 0.10 M; 4.2, 1.6 | 0.18 M; 2.0, 0.49 | 0.26 M; 4.0, 1.0 | 0.47 M; 1.8, 0.21 | 19° | 2.2 M (0.12 M) |
| Sphere | 64 k; 0.26, 0.24 | the same | 66 k | the same | 0.02° | 2.8 k (8.2 k) |
| Torus | 84 k; 0.24, 0.23 | the same | 131 k | the same | 0.03° | 4.1 k (11.8 k) |
| Sheet that bends into a tube, at 0.7 | 67 k; 0.41, 0.36 | 93 k; 0.23, 0.21 | 262 k | the same | 0.35° | 8.1 k (13 k) |
| Jump (`floor`) | 0.12 M; beside the walls exact | 0.33 M | 0.35 M | 0.99 M | – | – |
| Plane | 512; 0 | 512; 0 | 512 | 512 | 0° | 2 triangles |

Largest normal errors of the seas are 70° to 90°, at crests where the storm folds over itself.

**The quarter of a pixel everywhere, for comparison:** storm 8.9 M (largest error 0.23), wind sea 22 M, wind sea to the horizon 102 M, rock 44 M. That is no fault in the counting. These surfaces have detail at every size: halving the error halves the cell, so it takes four times the triangles, and at a quarter pixel cells are 1 to 5 pixels wide. The advisor's 40,000 triangles are right for a smooth wave, and the smooth surfaces above agree.

## Corners, pixels, moved hits

The same triangles, three ways to shade. "Flicker" is the change between neighbouring frames that the exact surface doesn't have, in 8-bit codes, rms over the picture, 16 places a pixel, 1080p, a sharp highlight, 2 m/s. "Noise" is the exact surface against itself, its samples moved by half a sample: what the picture's own sampling does.

| | triangles | corner normals | normal at the pixel | hit moved, 1 step | 2 steps | noise |
|---|---:|---:|---:|---:|---:|---:|
| Storm, today's grid | 3.8 M | 9.4 | 3.7 | | | 5.8 |
| Storm | 8.9 M | 5.1 | 2.5 | 1.0 | 0.8 | 5.8 |
| Storm | 2.2 M | 13.1 | 6.0 | 2.6 | 1.9 | 5.8 |
| Storm, best | 2.5 M | 11.6 | 6.3 | | 2.5 | 5.8 |
| Storm | 0.42 M | 21.9 | 13.4 | 6.3 | 4.5 | 5.8 |
| Storm, fast | 0.62 M | | | | 4.3 | 5.8 |
| Wind sea | 0.45 M | 24.7 | 12.4 | 6.2 | 4.1 | 9.3 |
| Wind sea to the horizon (720p) | 0.54 M | 24.3 | 12.7 | 7.2 | 5.4 | 9.3 |
| Storm to the horizon (720p) | 0.61 M | 17.9 | 13.6 | 8.7 | 7.3 | 9.0 |
| Rock | 2.8 M | 28.6 | 20.8 | 13.8 | 11.6 | 15.8 |
| Ripple | 0.085 M | 3.7 | 3.0 | 1.0 | 0.4 | 1.0 |
| Torus | 6.7 k | 0.51 | 0.49 | 0.45 | 0.34 | 0.18 |

Taking the normal at the pixel halves the flicker. Moving the hit halves it again or better, and is the larger step for smooth surfaces, where the pixel normal alone brings nearly nothing. What remains lies on outlines only. That is also why the tolerance can't simply be 4 pixels for everything: a torus of 2,510 triangles is perfect inside and has a polygon for its outline.

**Do the slides show?** With corner normals, plainly: patches of light flow into one another as the points move. With moved hits I can't see them: a row of the picture laid out over the 48 frames of a flight looks like the exact one's (storm and wind sea; looked at as stills, crops and such rows, not played). Over 48 frames of a zoom by 3.3 the storm flickers with 6.1 codes on 0.34 million triangles, today's grid with 12.3 (720p, 9 places a pixel). The slide itself adds nothing measurable: with normals at the pixel, flicker is 1.2 times the standing error for sliding points and 1.3 times for a fixed grid.

**A mesh that goes with the camera** (a fan with even angles, rows by logarithm of distance, 0.99 M triangles: a projected grid) flickers with 31 codes where the sliding one has 25, both with corner normals. Its points swim over the waves; ours stand still where L does.

## What to change in the design

1. **The slide (point 3).** For a point p whose own level is n: `w = clamp(n - L(p), 0, 1)` and `stand(p) = p + w * (stand(q) - p)`, with q its neighbour in the next coarser grid, and `stand(q)` by the same rule. The last step uses `stand(q)` itself when w = 1, not a sum. The cell's width goes along in the same mix.
   - *As the page has it* (L read once at p): a crack at 614 of 614 changes of level in the storm, up to 0.6 of a cell on a rough field.
   - *L read again at arrival* (the advisor's): no crack, but a point jumps when it arrives, since L(q) isn't L(p): up to a third of a cell at a crease for one step of the camera.
   - *The mix:* no crack and no jump. Checked to the bit in 32 bits against patches chosen in 64, along whole edges, seams of closed ranges included: 12 surfaces, six frames each, some 460,000 edges, with level differences of 1 and 2; differences of 3 at other tolerances (816 edges, at the jump).
   - *Cost:* a point asks L 1.7 to 2.4 times on average (3.0 at worst among these). It stops as soon as w = 0. Each asking reads four table points on each table level that has a part there: 1 to 3 levels as a rule, 6 to 7 near a horizon camera, since it walks down from the coarsest; a patch's record can name the level to begin with.
   - *The processor's choice still covers it.* `stand(p)` depends on p alone, never on the patch that asks. A patch that wasn't split has L at or under its level on its closed rectangle, so on its edges every finer point has w = 1 and goes to a point of that same edge. L was never above a chosen patch's level (checked at all points and between them).
2. **The bend is replaced by "what a cell of width h misses",** bounded over a tile. Next section.
3. **The table is itself as fine as the picture asks.** 64 x 64 tiles over 40 km are 625 m each, and a table point beside the camera is off by whole waves. A tile is halved while it is wider than a quarter of its distance from the eye, or while more than 16 to 32 cells lie across it. Between the two states the levels are mixed, so L still has no jump. Without the second rule the ripple of 4,000 takes 12.6 million triangles instead of 1.2.
4. **A limit on how fast cells widen:** a cell may be wider than another by a quarter of the way between them. Without it points beside a very fine spot slide off it; one ripple was 13 pixels off, others 480. It costs at most 3% (12% at a coarse crease).
5. **A cell never under 4 or 8 pixels,** in place of the cap in L. This is what makes rough surfaces cheap, and it holds jumps to a narrow band. "Pixels" by a tile's side without a jump in it, or a wall counts as width.
6. **Hits are moved onto the formula,** and the normal is taken there.
7. **Outside the picture** tolerance and smallest cell grow to 16 times over 20 degrees. Without it the wind sea to the horizon takes 5.5 million in place of 1.2 (tolerance 4).
8. **u and v in whole numbers.** The fraction inside a table tile must come from the point's whole-number coordinates, or L is off by more than its thousandth. And 32 bits for u and v don't hold a 40 km sea: normals are off by up to 0.7° in the middle and 1.2° at 15 km (rms 0.11° and 0.26°). The formula needs the patch's corner and a small rest, or the place relative to the eye.

Dropped: **counting only errors across the line of sight.** It saves nothing at sea (the eye looks along the surface) and 14% to 37% on torus and ripple, and a cone of normals taken from samples missed the ripple's tip by 200 pixels. The moved hit gives the same gain without a rule.

## How the bend should be measured

**Bounds over each tile, by an arithmetic of its own.** Beside its range, each expression carries for a cell of width h: D, what it can change along the cell's edge, and E, how far its middle can be from the mean of its ends. That is `Dev` in `surfaces.h`:

- `x + y`: D and E add. A linear part has E = 0.
- `x * y`: `E = |x| Ey + |y| Ex + Dx Dy / 4`.
- `f(x)`: `E = max|f'| Ex + max|f''| Dx² / 8`.
- each: never more than the width of the expression's own range.

Then `h = the widest cell with E(h) <= tolerance * distance * pixel`, and `L = log2(range / 16 h)`. E is kept at widths one octave apart, along u, v and the diagonal; a table point holds the most of the four tiles around it.

The last rule does the work: **a wave shorter than the cell counts with twice its height, a longer one with its bend,** each by itself. So detail at all sizes gets E ~ h and a smooth surface E ~ h², without being told which it is.

| Measure (tolerance 1 pixel) | storm: largest error, triangles | ripple, 4,000 wide | crease |
|---|---|---|---|
| second difference as wide as the tile | 12.1, 0.04 M | 20.7, 3.5 k | 9.9, 10 k |
| and one 64 times smaller | 4.9, 0.43 M | 11.0, 33 k | 9.9, 10 k |
| the same, the most of the tiles around | 2.6, 0.62 M | 5.4, 63 k | 6.1, 16 k |
| four places in each tile | 1.8, 0.86 M | 2.0, 92 k | 5.8, 39 k |
| the formula's second derivative at the table's points | 4.9, 0.43 M | 11.0, 33 k | 21.2, 6 k |
| the same at four places a tile | 1.8, 0.87 M | 2.0, 93 k | 15.7, 25 k |
| error at 11 widths, four places a tile | 2.3, 0.52 M | 47, 59 k | 5.6, 38 k |
| **bounds** | **0.66, 2.2 M** | **0.74, 0.22 M** | **0.83, 0.23 M** |

- *All sampling misses* narrow things in wide tiles, and none keeps its tolerance. The page's first form misses nearly everything smaller than a tile.
- *Bounds keep it:* at a tolerance of 1 the largest error was 1.03 (sphere), at a quarter 1.06 times the tolerance on the smooth surfaces and 1.4 times on noise, crease and the storm to the horizon. A slid triangle is stretched by up to an eighth, and an edge's bound isn't quite the triangle's.
- *How much too wide are they?* The error that really occurs is 0.9 to 1.0 of the bound on sphere, torus and ripple, 0.66 in the storm, 0.43 in the wind sea. At equal largest error they take about as many triangles as the best sampling, or fewer: the storm 0.46 M (between two runs) against 0.52 M.
- *Trap:* `sqrt(x² + c²)` taken apart is bounded far too wide near nought (the crease took four times the triangles). The length of a vector must be one operation with its own rule: it is convex and never steeper than 1. `sin(r) / r` is unbounded in the one tile that holds r = 0; small tiles there keep it cheap.
- *Bounds of the second derivative alone* need one width in place of eleven and do as well on most, but take twice the triangles in the wind sea (7.8 M against 4.1 M): they can't know that a wave is smaller than a cell.

**The author's word.** `rough * cell, nothing finer than finest` saves the search altogether, and nothing else: one evaluation a table point in place of twelve. With rough = .03 for the wind sea (C5-water's upper end) the largest error is 4.2 pixels at a tolerance of one, with .06 for the storm 4.1. Both numbers would have to be some four times as large to keep the promise, which no author would guess. So it is a word for formulas that can't be bounded (a texture made on the card), and "the smallest detail" alone isn't enough: it tells where to look, not how high the detail is.

## The table's cost

4,232 places, 24 waves, compiled, double precision, one core, the best of 300 (`cost.cpp`):

| | AVX-512 (8 lanes) | AVX2 (4 lanes) |
|---|---:|---:|
| value | 0.08 ms | 0.22 ms |
| value, first and second derivatives | 0.24 | 0.61 |
| bounds, one width | 0.30 | 0.73 |
| bounds, eleven widths, the waves' ranges taken once | 0.96 | 1.9 |

The refined table has 4,300 to 11,000 points for the bounded surfaces and 13,000 (fast) to 35,000 (best) for a sea to the horizon at 1080p, so 3 to 8 ms of one core there (*estimate*, by count). That is above the page's half millisecond in every frame in which the formula changes. Ways down, not tried: only the four or so widths that a tile's distance can ask for, several workers, or the card. Not measured: the engine's own evaluator, and the choosing of patches (the trial's is slow and locks).

## One mesh for a stretch of the shot

L from the nearest that the camera comes to each place, against one mesh a frame (fast): flight of 2 s, storm 0.70 M against 0.62 (+13%), wind sea +10%, horizon +13%. Zoom by 3.3: +31%, +32%, +27% over the zoom's finest frame, 4.8 times its first. So: one mesh for a flight of a few seconds, stretches for a zoom. The change between two stretches wasn't tried.

## What the moved hit needs from the renderer

- **Where:** the kernel that turns the triangle's number in a sample into place and normal for the light. From the triangle's corners it takes (u, v) at the pixel, asks the formula for place and both derivatives, and solves for (u, v, distance) along the ray.
- **How often:** two steps are three evaluations a pixel and surface (the last for the normal), one step two. *Estimate* from the storm's stand-in (1.7 ms for 1.9 million points): 4 to 6 ms at 1080p, against some 10 ms saved in formula, structures and raster at two moments. The kernel's real cost is the first thing to measure in the engine.
- **When it says no:** the ray runs along the surface, the place leaves the range, or the hit would move by over 1% of its distance. The drawn hit stays, with the formula's normal at its (u, v). In the storm 0.05% of the pixels at 1 pixel of tolerance, 0.4% at 4.
- **Two folds close together:** the hit lands on another fold than the exact one in 0.1% (tolerance 1) to 0.4% (4) of the storm's pixels, always at a crest. Nothing seen in the pictures but sub-pixel changes along crests. Normals within one degree of the exact ones: 90% before moving, 98.9% after one step, 99.5% after two (tolerance 1); 65%, 95%, 98% (tolerance 4).
- **Outlines stay the triangles'.** Hit by one form and not by the other: under 0.02% of the picture at sea, 0.04% for the torus at tolerance 1.
- **Shadow rays** must not start at the moved hit: 63% of the lit storm then shadows itself. Start at the outer one of the two points (drawn hit, moved hit) along the normal, lifted by an eighth of the tolerance there:

| Tolerance 2 pixels; share of the lit side | falsely dark | falsely light |
|---|---:|---:|
| moved hit, lifted by half the tolerance: storm | 0.03% | 0.99% |
| drawn hit, lifted by an eighth: storm; torus | 0.09%; 0.74% | 0.34%; 0.01% |
| **outer of both, lifted by an eighth:** storm; wind; torus; rock | **0.12%; 0.04%; 0.004%; 0.51%** | **0.33%; 0.03%; 0.03%; 1.2%** |

  At a tolerance of 4 a few dark specks remain along crests (0.10%); a lift of a quarter leaves 0.01% and loses 1.3% of contact shadow in place of 0.8%. The edges of the storm's shadows on 0.42 M triangles look like the exact ones; with corner normals they are ragged.

## The cell's width as a third parameter

With moved hits a sea to the horizon doesn't crawl without it. Averaged over 100 places a pixel, the strip under the horizon changes by 8.1 codes from frame to frame on both the exact surface and ours. Waves faded by cell and pixel change by 4.5, and are further from the exact picture (21.7 codes against 15.7): the glitter is gone, since a faded wave no longer roughens the light. With only 9 places a pixel it helps (11 against 21 codes). So it is worth offering, for calm at few samples; the lost slopes would have to go to the material's roughness. With corner normals it halves the crawl near the horizon and doesn't save the picture.

## Against what others do

- *Dicing to pixels (REYES)* is what a quarter pixel with corner normals comes to: one to five pixels a cell, and rays need it all.
- *Projected grids* swim (above).
- *Hardware tessellation with fractional edges* gives rays no triangles.
- *CDLOD* is this scheme with L by distance alone. The mix toward the coarser point is its morph, carried over several levels.

## Not tried

Anisotropic cells (a tube needs few along its length), a smallest cell that counts foreshortening (a far sea has cells 8 pixels wide and a fraction of one tall, so a factor of several may lie there), moved hits for mirror rays, and speeds of points.

## In the engine

2026-12-26, branch `c12/n4-moved-hit`: step 1 of the design, on the grids that surfaces have. **It stays.** The storm is `perf/workloads/sea/scene.py`, `FORM=formula WAVES=24`: 1500 x 1270 samples in full, 750 x 635 half, 375 x 318 a quarter.

**Time,** `palladion-l4`, clocks held at 1200/6251 MHz, warm 12 s, one shutter step, sun, sky and shadows, milliseconds a frame, master preset (a kernel for each formula):

| | 1080p: before | moved | of it hits + tiles | 2160p: before | moved | hits + tiles |
|---|---:|---:|---:|---:|---:|---:|
| Storm, full | 13.8 | 16.3 | 2.38 + .16 | 25.7 | 33.4 | 7.4 + .59 |
| Storm, half | 7.62 | **10.2** | 2.39 + .15 | 18.4 | 27.1 | 8.1 + .58 |
| Storm, a quarter | 5.69 | **8.17** | 2.37 + .15 | 15.0 | **23.6** | 8.2 + .58 |
| Two balls, a ring, a pole (coarse) | 3.11 | 3.94 | .54 + .18 | | | |
| `examples/ripple` | 3.47 | 3.74 | .17 + .08 | | | |
| `examples/expr_surface` | 1.71 | 1.95 | .17 + .07 | | | |
| Without a formula: gear; saddle | 2.49; 2.35 | 2.49; 2.35 | 0 | | | |

At 2160p a sea gains only by a quarter of its grid: there are four times the pixels to ask for, and the same triangles to save. One step costs .1 to .7 ms less than two on the storm and leaves half of the grid's error a hundredth higher, a quarter's a fifteenth: two stay. Under the preview's interpreter the three small scenes pay .8 to 1.7 ms. The storm would pay 40 to 80 there, so formulas over 96 of its instructions keep their corners.

**Picture,** 1280 x 720, 8-bit codes, the largest channel of a pixel; the truth has four times the samples a side of the grid and nine pixels for each. Flicker: rms change of the error from one frame to the next, over 8 frames.

| | error before | moved | flicker before | moved |
|---|---:|---:|---:|---:|
| Storm, full | 2.95 | 2.27 | 7.0 | 6.6 |
| Storm, half | 6.35 | **2.39** | 15.7 | **7.2** |
| Storm, a quarter | 12.1 | 2.77 | 23.7 | 9.1 |
| Bodies on 1/2, 1, 2 times a coarse grid | 2.42, .865, .383 | 1.37, .560, .326 | | |
| Ripple; on a sixteenth of its cells | .766; 1.42 | .764; .927 | | |
| `expr_surface` | .246 | .241 | | |

What is left of the bodies' errors lies on their outlines, which stay the triangles'. Seen worse than before: crests of the coarse storm are stepped by single pixels, where the drawn normals were a mean.

**Didn't settle,** of 635,000 surfaces at 720p, kept as the triangles have them / with the formula's normal at the drawn place: storm full .08% / .27%, half .3% / .7%, a quarter .86% / 2.1%; bodies .26% / .9%; coarse ripple .08% / .15%. They lie along crests and outlines.

**Tried and left out:** rays from the outer of the drawn and the moved point (errors the same to .02 codes on five scenes); the mean of four samples' normals (flicker 6.5, 7.2, 9.0 at 2.6 to 2.9 ms in place of 1.8); the triangle's own spread of normals laid on the formula's (worse). A move of at most a hundredth of the distance left dark ellipses on the coarsest ring.

**Left as it is:** a surface of more than about 10^15 m² or less than 10^-20 m² per unit of u and v (Jupiter in metres by its angles; a molecule in metres) isn't moved and keeps its triangles' look: the normal's length squared is out of the bounds that `surface_place.slang` tests. It costs no picture that was good before. The cure is to divide both slopes by their largest components before the cross product, as the grid's own normals do; it is for the next change of that file.

### Long formulas

2026-12-26. A wind sea of 96 waves took 355 ms a frame for its hits, where 24 waves take 2.4. **It is not the number of operations but how many numbers are held at once.** The graph works out all of x, then y, then z, and what they share (about six numbers a wave, slopes included) is held meanwhile; NVIDIA has 255 registers a thread, and what doesn't fit goes to memory. The evaluation of the grid had the same fault, before the moved hit too.

**The cure:** `expr::lower` puts the operations of each scope in the order that holds the fewest numbers (`cpp/render/expr/src/order.cpp`), for the evaluator's kernels, the hit's, the rows' and the interpreter's tape alike. A sum of waves holds 25 whatever its length. `palladion-l4`, clocks held at 1200/6251 MHz, 1080p, master preset, milliseconds:

| Waves | held before | evaluate, before → after | hits, before → after |
|---|---:|---:|---:|
| 24 | 154 | .73 → .45 | 2.4 → 1.65 |
| 48 | 298 | 1.15 → .83 | 4.2 → 3.2 |
| 64 | 394 | 1.54 → 1.08 | 6.1 → 5.3 |
| 80 | 490 | 3.5 → 1.3 | 12.3 → 6.5 |
| 96 | 586 | 24 → 1.65 | 368 → 10.4 |
| 128; 192 | | 2.5; 4.9 | 15.0; 22.3 |

The wind sea's frame went from 391 to 20.7 ms, the storm's from 15.4 to 14.4. Pictures are the same bytes on the L4 (these, 19 example scenes, and formulas with jumps, tables, loops, pseudo-random values and a morph). The interpreter has 64 registers and refused 48 waves; it draws them now.

**The limit** (`formula_hits.cpp`): 400 numbers held or 16,384 instructions of the place function, about 190 waves; past it a surface keeps its corners' normals for the whole shot, and pays nothing. **What is left:** a sum by halves over x, y and z that share its terms still holds 93 numbers at 24 waves and 3,039 at 1,000; no script in the repository writes one. Costs now grow with the instructions alone (the hit's kernel has the place function twice), so equal terms as a loop over a table would be the next gain.

**A small sine that is divided.** NVIDIA's own sine is off by about 1e-7 however small its argument, which nothing shows until something divides by it: the slope of sin(r) / r, and so a ripple's normal near its middle, was off by .05 at r = .002 and by up to 12 at .0001. Below 1/32 a sine, tangent or sinh is now its series' first two terms (off by at most 1e-4 there), but only where its value reaches a quotient, power, logarithm or arctangent (`divided_again`, `cpp/render/expr/src/digits.cpp`), in the kernels and the interpreter alike. In every sine it cost 5 to 6 % of a sea of waves, which has no use for it; by this rule the seas keep the same code, and no scene measured is slower. One of the test pictures changes, a ripple with its peak in view: 182 pixels of 1280 × 720, and the dark seam down the peak is gone. The 19 example scenes, the storm, the wind sea and 96 waves are the same bytes.

## Steps 2 and 3 in the engine

2026-12-26, branch `c12/n4-picture-grid`: the bound (`cpp/eval`, `Misses`), and table, patches and slide for bounded and closed ranges, which an author asks for by `resolution="auto"`. **They stay.** Scenes: `perf/workloads/by_the_picture`; "stated" is the grid somebody would set by hand there: storm 1500 x 1270, ripple and crease 1000 x 1000, sphere and torus 200 x 100, sheet 400 x 200.

**Counts and errors,** in pixels, the edges' largest distance from the formula and what 99.9% lie under; 1080p, smallest cell of 4 and 8 pixels:

| | 4 pixels: triangles | largest, 99.9% | 8 pixels: triangles | largest, 99.9% |
|---|---:|---|---:|---|
| Storm | 2.61 M | .82, .57 | .69 M | 1.97, 1.31 |
| Wind sea, 96 waves | 2.60 M | .48, .32 | .67 M | .97, .70 |
| Crease | .18 M | 1.92, .98 | .10 M | 3.95, 2.08 |
| Sphere; torus | 64 k; 93 k | .25; .23 | the same | |
| Bent sheet | .13 M | .24, .22 | .04 M | .49, .45 |

No crack: 35,389 edges between patches of different levels compared to the bit on the processor, and on the card every side of every triangle of ten surfaces has its other. The card's places are the processor's to the bit, its positions the formula's within 7e-7 of the surface's size.

**Pictures,** 1280 x 720, 8-bit codes, the truth on a grid 2.5 to 8 times as fine each way and nine pixels for each; 8 frames of each move. Flicker: rms change of the error from one frame to the next.

| | error: stated | auto | flicker: stated | auto |
|---|---:|---:|---:|---:|
| Storm, a flight; closer; going in | 2.11; 1.86; 1.14 | 2.25; 1.90; **1.01** | 4.67; 4.51; 3.28 | 5.05; 4.71; **2.91** |
| Wind sea | 1.76 | 1.89 | 4.43 | 4.80 |
| Ripple; crease | .345; .100 | .339; .103 | .69; .96 | .66; .98 |
| Sphere; going in, near | .066; .052 | .068; **.046** | .30; 1.21 | .47; **.94** |
| Torus; bodies that touch | .083; .266 | .087; .273 | .34; 1.27 | .31; 1.35 |
| Sheet that rolls up; rolled up | .072; .045 | .073; .047 | 1.09; .85 | 1.11; .91 |
| At 2160p by the triangles alone (same pixels): storm; bodies; sphere | .91; .074; .009 | **.58; .049; .007** | | |

At 720p the storm's stated grid is finer than so small a picture needs. At 2160p it is not, and patches are better. Nothing pops: the frames across a half second's end (another block of bounds) differ no more than the others. Looked at: crests, seams, poles, where balls touch the floor, each other and a bowl's rim, the crease, the horizon, both ends of a zoom, the sheet flat and rolled. Over the whole 48 frames of seven moves no frame's error changes by more than others' at a half second's end. What is worse beside the stated grid: single bright pixels along the crease, whose tip in the outline is flat over three pixels (no cell is under 4 pixels, and that grid has a point beside the tip); far slopes of the storm have a little more grain. **Step 1's two weaknesses:** outlines are no longer polygons (a sphere's stays within a quarter of a pixel at any distance); crests of a rough surface are still stepped by single pixels, less with cells of 4 than of 8.

**Time,** `palladion-l4`, clocks held at 1200/6251 MHz, warm 12 s, one shutter step, sun, sky and shadows, `master-1080p`, milliseconds, the middle of 23 frames; formulas in the lightest order (`c12/n4-lighter-order`); smallest cell 4 pixels:

| | frame: stated, auto | evaluate | place, fix-up | rays' structure | raster | hits | rays |
|---|---:|---:|---:|---:|---:|---:|---:|
| Storm, 24 waves 1080p | 13.8, 14.7 | 0.45, 0.45 | 0.23, 0.72 | 4.24, 4.08 | 1.91, 1.99 | 1.83, 1.98 | 3.91, 4.28 |
|  2160p | 28.5, 45.9 | 0.45, 1.72 | 0.27, 2.39 | 4.26, 14.2 | 4.20, 7.27 | 6.08, 6.21 | 8.93, 9.94 |
| Wind sea, 96 waves 1080p | 20.8, 21.6 | 1.66, 1.55 | 0.23, 0.65 | 4.87, 4.01 | 1.86, 1.92 | 8.32, 9.31 | 2.74, 2.94 |
|  2160p | 50.5, 78.5 | 1.66, 5.57 | 0.24, 2.58 | 4.25, 16.1 | 4.12, 7.56 | 29.2, 34.5 | 6.73, 7.81 |
| Ripple 1080p | 5.09, 6.06 | 0, 0.03 | 0, 0.10 | 0, 0.82 | 1.35, 1.32 | 0.78, 0.76 | 1.76, 1.83 |
|  2160p | 15.7, 18.6 | 0, 0.04 | 0, 0.23 | 0, 2.05 | 3.50, 4.34 | 2.99, 2.93 | 4.65, 4.57 |
| Crease 1080p | 5.49, 4.80 | 0, 0.01 | 0, 0.04 | 0, 0.46 | 1.65, 0.69 | 0.54, 0.51 | 2.03, 1.83 |
|  2160p | 15.2, 14.7 | 0, 0.03 | 0, 0.10 | 0, 1.16 | 4.36, 2.48 | 2.01, 1.97 | 4.18, 4.26 |
| Sphere 1080p | 2.27, 2.40 | 0, 0 | 0, 0.02 | 0, 0.16 | 0.33, 0.29 | 0.24, 0.24 | 0.74, 0.73 |
|  2160p | 7.15, 7.56 | 0, 0.01 | 0, 0.03 | 0, 0.24 | 0.95, 1.07 | 0.89, 0.88 | 1.88, 1.90 |
| Torus 1080p | 2.19, 2.66 | 0, 0.01 | 0, 0.02 | 0, 0.23 | 0.31, 0.36 | 0.25, 0.26 | 0.67, 0.76 |
|  2160p | 7.33, 7.88 | 0, 0.01 | 0, 0.03 | 0, 0.23 | 0.92, 1.18 | 0.94, 0.93 | 1.97, 2.01 |
| Sheet that rolls up 1080p | 2.47, 2.40 | 0.01, 0 | 0.02, 0.02 | 0.28, 0.18 | 0.34, 0.21 | 0.13, 0.14 | 0.83, 0.79 |
|  2160p | 6.81, 6.52 | 0.01, 0 | 0.02, 0.02 | 0.28, 0.17 | 0.99, 0.69 | 0.45, 0.49 | 1.90, 1.82 |
| Bodies that touch 1080p | 4.25, 5.77 | 0, 0.02 | 0, 0.10 | 0, 1.13 | 0.51, 0.58 | 0.67, 0.68 | 1.69, 1.77 |
|  2160p | 13.0, 15.3 | 0, 0.02 | 0, 0.12 | 0, 0.93 | 1.64, 2.00 | 2.51, 2.50 | 3.94, 4.59 |

- *What the same error as the stated grid's costs:* at 2160p the storm's patches have three times the grid's triangles for two thirds of its error (.58 for .91). With cells of 8 pixels they have .97 and take **31.1** ms, where the grid takes 28.5; at 1080p 9.57 for 13.8, with .4 more error at 720p (2.51 for 2.11). The wind sea: 55.6 at 2160p for 50.5, and 15.2 for 20.8. The crease: 13.5 for 15.2, and 4.38 for 5.49, at the same error. So a picture of 2160 lines pays 15 to 23 ms for the last third of a rough sea's error. Masters keep 4, and offer 8 as `resolution="fast"`.

- *The rays' structure decides* (figures of this point: clocks not held, both ways in one run). Built anew it took 10.9 of 19.5 ms for the storm at 1080p and 43 of 73 at 2160p. Refitted from a flat arrangement of patches along Hilbert's curve it takes 4.1 and 14.3. Rays then take 7% longer than through a built one at 1080p, at the beginning of a flight as after two seconds of it (3.17 for 2.98 ms; 3.16 for 2.95), and 6% less at 2160p: each frame's is refitted from the flat one and never from the frame before. The pictures are the same bytes both ways. The flat one is built when a frame first has more patches than the last size holds, in steps of up to a quarter. The timing program puts away what two frames didn't ask for, so it builds that one again whenever the count of patches comes back over a step (15 ms at 2160p, in the means and not in the middles). By its code the engine keeps such a product while its store has room.
- *Beside a stated grid at rest* patches paid .1 to 1.5 ms at 1080p: they followed the camera, where the grid is evaluated and built once. [Step 4](#step-4-a-surface-at-rest) took that away.
- *The table* (before the review's fixes, whose cost is within what a busy machine's figures scatter): 7.1 ms of one thread a frame for the storm at 1080p and 24 at 2160p, 8.7 and 35 for the wind sea, .3 to 5 for the others at 1080p. The bounds are .75 of the storm's and 2.6 of the wind sea's, spread over the 12 frames of their half second. An L4 describes frames on 13 threads, so no frame waits for it there but the first.

**Where light doesn't come from the formula** (in previews a formula over 96 of the interpreter's instructions; in masters one over 16,384, some 190 waves) the corners' normals have to do. The storm's error is then 2.96 with cells of 4 pixels, 4.26 with 8 and 2.30 with 2, for 2.30 by the hit and 2.17 on the stated grid; the ripple's .405 for .363, a sphere's and the bodies' .002 to .02 more. So a long formula has cells of 4 pixels in previews too. In masters it keeps cells of 4: an author who wants more states a grid.

**The review** (one round) found four things that a user could have met, each now with a test that failed before: bounds that pointed into a formula's samples after the formula was gone; a colour's number that took the other end's where a range closes; a view without perspective of a small part of a large surface, which had its triangles everywhere; and a coil that goes round once between two table points and was taken for short. A pole's normal came from one cell, which on the L4 was a sliver: it comes from all of a patch's cells round it now.

**Same bytes:** eleven scenes with stated grids, five of them by the interpreter too and two blurred, are the bytes of the base; and frames of four scenes with patches are the same in another order and from another process.

**Blur at 2160p** (2026-12-28, L4, eight shutter steps, eight frames each of the storm both ways, the wind sea and the bodies): drawn, by eye without a fault that the stated grid lacks, in up to 5.5 GB of the card for a frame's own. **Not known:** the time and the picture on a Mac (it was run on Vulkan alone); how a formula with a `floor` in it looks when the camera comes near (its wall is one cell wide, as on a grid).

**Bends** (`c5/bends`, merged): a formula surface and its bends are one kernel of (u, v), so the bound and the moved hit go by the bent formula without a word more. What had to be added: a material may read the place at rest from a triangle's corners, and a bend may lay flat what is rough there; so the bound takes the larger of what an edge misses of either place. Where a bend closes a range, the two ends keep their own places at rest.

**On the landing branches** (merged with `c5/solid-figures`, whose bends it needs): three things there read a surface's grid, or its number, and needed a word.

- *Edges by the area of each surface* (stills) go from triangle to triangle across the mesh. In patches the one across a side lies in another patch every sixteen cells, coarser or finer. The frame's patches go to the card once more, sorted by Z's curve, 16 bytes each; the shader finds the patch that holds the place beyond a side by halving, and goes on through triangles that have slid together until they are a line. Where a range closes, the triangle beside the end is the one at the beginning.
- *A colour scale* takes the number by its ratio to the ends where it is said so. Then the logarithm of the number is what is bounded. The kernel asks `x == x` before it gives a number, which the bound took for a decision and answered with the finest cells everywhere.
- *Bodies that are cut open* and *formulas that read fields* keep their grid.

## Step 4: a surface at rest

2026-12-28. A formula surface that rests while the camera goes by was cut, evaluated and refitted anew in every frame. Now it is cut once for up to 24 frames, and what the card makes of it is made once in those. It was to be built if it saved over about .3 ms at 1080p on a film's surface at rest.

**How.** The frames of a scene lie in blocks of 24 that begin at frame 0. Of a block the part counts over which the surface rests. The cut takes, at each place, the smallest pixel and the least distance over the cameras of every other frame of it, the last one and the one after it. It is taken if it has at most a quarter more patches (and four) than the frames have by themselves; else blocks of 12, then of 6, then each frame has its own. Everything follows from the scene and the frame's number (`OpenedScene::standpoints`, `rests`), so frames may be drawn in any order and by any process.

**What it saves,** `palladion-l4`, clocks held at 1200/6251 MHz, one shutter step, `master-1080p` and `master-4k`, a camera that glides for 48 frames; milliseconds a frame:

| | evaluate, place, fix-up, rays' structure: each frame its own | held, 1080p | the same at 2160p |
|---|---:|---:|---:|
| Ripple | 1.08 | .09 | 2.87 → .20 |
| Crease | .50 | .04 | 1.43 → .11 |
| Bodies that touch | 1.20 | .05 | 1.03 → .07 |
| Torus | .31 | .02 | .25 → .02 |
| Sphere | .20 | .01 | .26 → .02 |

A camera that goes in fast has blocks of 6 or its own cut in each frame, and saves nothing. Rays and raster of the slightly finer cut cost under .1 ms more.

**No pop:** at 720p no frame of six films (ripple, crease, sphere, torus over 48 frames; bodies and a flight into the storm over 144) is further from the middle of its two neighbours than the 12 frames about it by more than 5 %, and at the blocks' borders by at most 3 %.

**A whole frame,** same films and machine, stated grid and `resolution="auto"`:

| | 1080p: stated, auto | 2160p: stated, auto |
|---|---:|---:|
| Ripple | 7.65, 6.79 | 20.8, 22.0 |
| Crease | 6.99, 6.70 | 20.1, 18.0 |
| Sphere | 3.78, 3.19 | 9.76, 9.90 |
| Torus | 3.19, 3.56 | 10.3, 11.1 |
| Bodies that touch | 11.8, 12.7 | 29.5, 31.4 |
| Storm, in motion | 18.5, 16.9 | 30.6, 52.2 |
| Wind sea, in motion | 22.0, 25.3 | 53.7, 82.7 |
| Sheet that rolls up | 3.87, 3.63 | 13.7, 10.6 |

Whole frames scatter by some .5 ms from run to run (other passes than these surfaces'), so differences below that say nothing. The two seas and the sheet are from the build before step 4, which doesn't touch what moves.

**What the picture gains.** Against a grid 4 to 8 times as dense, 1080p, 8-bit codes: rms in the pixels of outlines, then of the whole picture; stated, auto.

| | outlines | whole picture |
|---|---:|---:|
| Sphere; going in | 5.0, 5.5 | .34, .31; .34, .27 |
| Torus; going in | 4.0, 4.8 | .30, .35; .30, .34 |
| Bodies that touch | 3.6, 3.7 | .70, .52 |
| Ripple | 5.0, 4.6 | 2.16, 2.20 |
| Crease | 4.2, 5.5 | .43, .49 |
| Sheet | 3.5, 4.2 | .21, .27 |

So at a set distance patches give nothing over the grid that somebody chose well by hand, and a grid as fine as costs the same time wins (the sphere's dense grid takes 4.7 ms where patches take 3.4). They serve the author who doesn't want to choose, and the camera that comes close: no grid stated for the far view holds there.

**The default stays a stated grid.** `ParametricSurface` has 32 x 32 samples unless its author writes a number, `resolution="auto"` or `"fast"`. Built solids go by their own rule of sides. Nothing chooses patches by itself.

**Dark streaks near the storm** are not the patches' fault: its stated grid has them too. Rays of sky and sun that leave a rough surface meet the same surface's flat triangles a pixel or two away. The remedy tried is a start further off the surface. Three rounds, 1280 x 720, against a dense grid: how many pixels are visibly darker than it, and for the bodies the rms, where a start too far off loses the shadow under a contact.

| start, in pixels | storm, stated: darker | storm, auto: darker | bodies, stated: rms |
|---|---:|---:|---:|
| as it is: .1, and .7 where the hit is over 2 off its triangle | 2.14 % | 2.54 % | .72 |
| .1, and 1 where it is over .25 off | 1.66 % | 2.49 % | .72 |
| .1, and 2 where it is over .25 off | 1.51 % | 2.48 % | .72 |
| the same, and also where the triangle is turned by 4 degrees from the formula or the hit was refused | 1.46 % | 2.38 % | .71 |
| 2 everywhere | .92 % | 1.05 % | **2.60** |

So the distance between formula and triangle explains a quarter of the streaks on the grid and almost none on patches, whose cells are within a quarter of a pixel nearly everywhere: there it is likely the neighbouring triangles that the ray meets, not its own (concluded from the last row, not seen one by one). No start that spares contacts is far enough. What would cure it is to ask, of a hit on the ray's own surface a few cells away, whether the formula itself is met there; the exact renderer does that. Not built. Going from the first row to the second is one line, costs nothing measured, and is left to whoever changes the rays' starts.

**Seen on the way, not the patches':** the gold ball of the touching bodies has a ragged, blocky fringe along the lowest part of its rim, where it mirrors the floor that it touches. `perf/workloads/by_the_picture/scene.py` with `SHAPE=bodies`, frame 15, 3840 x 2160, `master-4k`, pixels x 1760 to 2240, y 1380 to 1450. It is the same with patches, the stated grid and one eight times as dense, with one shutter step and with eight. It belongs to the mirrors.

**Seen on the way too:** a stated grid with hundreds of triangles in a pixel has dark dots along its outline where the edges are cleaned. `materials_test.cpp`'s hills, 160 x 90, unbent, on the 54th alone (ce7910a400), against their own grid of 41 x 41: with 801 x 801 samples 55 of 57,600 numbers are off by more than 40 codes, with 401 x 401 two, with 201 x 201 none. A surface cut by the picture has no cell under 4 pixels and none of this. It belongs to the cleaning of edges. Not mended: nobody states such a grid for so small a picture.

**Open: copies.** A thing drawn for each row of a table is drawn in all of its triangles, however small a copy is in the picture: a copied `P.Sphere` in those that its rule of sides gives it, a copied formula surface in those of its grid (one cut would be too coarse for the copy that stands nearest). For thousands of small copies that is most of what the raster does. *What it would take:* the thing in a few sizes of triangle, each with half the sides of the last (a formula over a coarser grid of its own, a solid by its rule of sides), made once; for each row, where the card works out its place, the size whose sides are within a quarter of a pixel from there; a list of rows and a drawing order for each size in place of the one there is; and for rays one structure for each size, of which a copy names its own. A row that crosses from one size to the next jumps by less than half a pixel, which has to be looked at in motion. What a pixel says of its triangle (`TriangleIds`) counts a draw's triangles times its rows and would count each size by itself.

**Open: formulas that read fields** keep a grid of 129 x 129 because the bound has no rule for such a read. A given field's numbers lie on the processor with their range and slopes by blocks (`eval::GridField::over`), so a rule is possible; one that the card makes has none.

## Where it stands, and what is open

2026-12-28. `resolution="auto"` and `"fast"` are built for bounded and closed ranges, in motion and at rest, and stand for the 55th landing. The items below are open. None is begun; gains that are not measured are marked so.

**What was asked of the faces** (by the project's advisor), and where each stands for a surface that is cut by the picture:

| | | Known from |
|---|---|---|
| 1. A straight edge is at most about 1/4 px off the formula | Met on smooth bodies: sphere .25 at most, torus .23, sheet .24. **Not met** where the smallest cell of 4 px holds: 99.9 % under .32 (wind sea), .57 (storm), .98 (crease); at most .48, .82, 1.92 | Measured at 1080p, "Steps 2 and 3" |
| 2. The number follows from formula, moment, camera and size alone | Met, with two additions: at rest the cameras of a fixed block of up to 24 frames count together, and the smallest cell is 4 or 8 px by the preset, the formula's length and `"fast"` | Code; the same bytes in another order of frames and from another process |
| 3. No crack between parts of different fineness | Met | 35,389 edges compared to the bit; on the card every side of ten surfaces has its other |
| 4. A place keeps its u, v and values, and no jump is seen when the number changes | Met: points slide on the surface and the formula is asked where they stand | Six films, no frame over 5 % off its neighbours, 3 % at blocks' borders. Not looked at for a surface that changes between patches and its grid (below) |
| 5. Blur asks once, at the middle of the shutter | Met | Code (`middle`, `chooser.cpp`); storm, wind sea and bodies looked at with eight steps |
| 6. What throws a visible shadow edge is no coarser than what is seen | Met inside the picture: raster and rays have one skin. **Not** for what throws a shadow from outside the picture: there cells grow up to 16 times over 20 degrees. Nor does anything count how much a low lamp enlarges a shadow | Code (`grid.cpp`, `outside`); no such shadow was looked for in a picture |
| 7. A stated `resolution=` stays | Met | 13 films with stated grids are the same bytes as the base |

Of the scenes it is to be judged by: `mends` reads a field and keeps an even grid of 129 x 129, so it gains nothing yet beyond that. A ripple under a gliding camera was drawn (step 4), one with a slow push in was not. A plane has one patch of 512 triangles, where two would do.

**Open, in the order they were planned.** The notes of `c12/n6-faces` (2c40952ae9, `2026-12-28-faces-of-a-surface-notes.md`) have the places in the code for most.

1. *The default.* An author who writes no number gets 32 x 32 (`python/palladion/three_d/surface.py`). By hand, the ring of `mends` is then 6 to 12 px off at 1080p. Against 32 x 32 no picture was compared. First the readers of the grid without a cap need a bound of their own, or they go from 33 x 33 to 129 x 129 samples: cut faces (`cpp/render/cuts/src/in_frame.cpp`), points for bakes (`cpp/eval/src/surface_points.cpp`), places in a body for its shader (`cpp/eval/src/body_places.cpp`).
2. *Surfaces that read a given field.* They keep 129 x 129 (`asked`, `cpp/render/patches/src/chooser.cpp`, `texture_count`). `eval::GridField::over` has a given field's range and slopes over a box; `cpp/eval/src/misses.cpp` has to know the field again where the kernel has taken it apart (`kFetch`). Expected: `mends` within the bound of point 1 above, and a sea from tables gets as many samples as the picture asks. How samples are read between (`curve`, `straight`, `nearest`) is being built on `c12/n4-samples-between`; the bound has to cover the curve's overshoot, .074 of a sudden step.
3. *One choice for a whole clip.* `asked` is answered for each frame. By the code, a surface with an alpha image would change between patches and grid at the first frame of its fade, and one whose formula reads a value that isn't finite in some frame would at that frame. Nobody has seen it. Two tests were planned, one for each.
4. *Copied formula surfaces* keep their grid (**Open: copies** above). The form of each copy is to be chosen by the same number as copied meshes' forms (`c5/copies-own-forms`). That was to be agreed before it is built.
5. *The join with the smaller sheet* (`c5/sheet-moments`: a formula surface's triangles once for all moments; `c5/copies-at-two`: `csCopies`). It meets patches in `cpp/render/exprnodes/include/palladion/render/exprnodes/layout.h` and in every reader of `shares_words()`, `side_corners()` and `rest_words()`. A patch surface stores 32 bytes and a flag for a sample and 24 bytes of corner numbers for a cell, at every moment.
6. *By a table, later:* a plane as one cell (`Misses::steps()` is 0); a level for u and one for v, for tubes and rolled sheets; the 1 ms of a thread that a small body's table takes, which a film with a hundred of them would pay for each. No gain measured.
7. *Not this branch's, seen on the way:* the streaks near a rough surface (above, handed to who works on the rays), the gold ball's rim in mirrors, the dots along the outline of a grid far finer than the pixels.

Not known: the time and the picture on a Mac.
