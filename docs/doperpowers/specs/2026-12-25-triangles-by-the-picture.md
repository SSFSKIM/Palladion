# Triangles by the picture

Step 7a.3 of the [3D picture's design](2026-12-24-c12-3d-picture-design.md); row 5 of [dense shapes](../ledgers/2026-12-25-dense-shapes.md). By `gpu-driven-rendering`, 2026-12-25. Status: **tried outside the engine and changed by it ([the trial](../ledgers/2026-12-25-triangles-by-the-picture-trial.md), where the figures are). Steps 1 to 3 are built and stay: the moved hit, the bound, and `resolution="auto"` for bounded and closed ranges; and of step 4 the surface at rest. Large ranges are not built. The default stays a stated grid.** First user: `C5-water`'s open sea.

## What it is for

An author who writes a surface as a formula states today how many points it has. Too few, and a wave near the camera is a fold; "a grid with too few rows where the camera looks" cost the storm three hours, since no eye could tell it from bad foam. Too many, and each is worked out, drawn and met by rays in every frame. A sheet that reaches to the horizon can't be said at all. The author should say the formula and its range, and get a smooth surface at any distance, zoom and picture size.

What must be true:
- **No fold, no crack, no popping,** when the camera moves or the shape changes.
- **The shading is the formula's,** whatever the triangles are. Triangles decide the outline and what hides what.
- **The same triangles for raster and rays,** or a surface shadows itself.
- **A frame is a function of the package, its time and the settings.** Nothing is taken over from the frame before.
- What has a stated `resolution` keeps its triangles.

It is built in two parts. The first is of use without the second.

## Part one: the hit is moved onto the formula

A pixel's triangle says roughly where on the surface it looks. From there **the hit is moved along its line of sight onto the formula, and the normal is taken there.** The storm on 0.62 million triangles then flickers less than half as much as on today's 3.8 million with normals mixed from the corners.

**The step.** From the triangle's corners comes (u, v) at the surface's point and the distance z. Ask the formula for its place `F` and its slopes `Fu`, `Fv` there. Solve `F + Fu du + Fv dv = eye + (z + dz) * way` for `du`, `dv`, `dz`, and go there. Two such steps, then the normal from `Fu x Fv` at the last place: three evaluations. The cheaper form is one step and the normal. The normal without a step halves the flicker on rough surfaces and does little on smooth ones.

**Where.** In `engine.surfaces` (`shaders/view3d/find_surfaces.slang`), which turns the numbers of a pixel's triangles into its surfaces, each with one point and one normal, and stores them for light and shading. So it is asked once for each surface of a pixel, not for each triangle or sample, and what reads u and v (pictures, colours) reads the moved ones. It belongs to the one view in the middle of the shutter (`c12/one-view`), as two views pay twice. How a changing surface moves over the shutter is then the formula at its two ends at the same (u, v), in place of drawing the shape again.

**When it says no.** The line of sight runs along the surface, the place leaves the range or the triangle's neighbourhood in (u, v), the second step doesn't bring it nearer, or the hit would move by over a hundredth of its distance. Then the drawn point stays, with the formula's normal at its (u, v). Where two folds lie close the hit may land on the wrong one: 1 to 4 pixels in a thousand, along crests.

**What a mirrored ray hits** gets the same two steps along that ray, or a sea mirrored in a hull would flicker where the sea itself doesn't.

**Outlines stay the triangles' own,** and so does what hides what. That is why part two still needs a tolerance.

**Shadow rays don't start at the moved hit,** which may lie under the triangles: 63% of the lit storm shadowed itself. They start at the outer one of the two points, drawn or moved, lifted along the normal by an eighth of the tolerance there (of 1 to 4 pixels in the trial); a quarter, if single dark points show along crests, at the cost of a little shadow where things touch. Both points lie on one line of sight, so the outer one is the nearer one, and one stored depth serves. A grid with a stated resolution has no tolerance: its bound (part two) says how far it is off, and until that exists step 1 has to find the lift by trying.

**What it asks of whoever answers for a place:** the place and both slopes at any (u, v), and that the slopes are those of the shape that is meant. A formula that reads samples with straight lines between them is flat between two samples, and its slope would show every facet. Such a surface keeps its corner normals until its samples are read by a smooth rule.

**It stays in the engine if** its time on the storm's stand-in is under what fewer triangles save (*estimates:* 4 to 6 ms at 1080p for two steps; some 10 ms saved at today's two moments, but only 5 or 6 at one); if no picture gets worse beside the present one, at crests, seams, poles and where bodies touch; and if pixels without such a surface pay nothing.

**As built** (2026-12-26; figures in [the trial's ledger](../ledgers/2026-12-25-triangles-by-the-picture-trial.md#in-the-engine)). It stays: the storm on half its rows and columns costs 10.2 ms at 1080p where the full grid cost 13.8 without it, with less error and no more flicker; at 2160p that takes a quarter of the grid (23.6 for 25.7). Two passes in `engine.surfaces` (`cpp/render/view3d/src/formula_hits.h`, `shaders/view3d/surface_place.slang`), of nodes with formulas alone. Where it differs from the page above:
- *A step is taken only where the last answer misses by over a sixteenth of a pixel,* so fine grids mostly ask once.
- *The hit may move by its triangle's longest edge* where that is over a hundredth of the distance, or very coarse shapes keep dark ellipses.
- *Where the surface turns by over two degrees inside a pixel,* the normal is the mean of three: one normal flickers more than today's mean of the samples there.
- *Rays start at the drawn point,* lifted by an eighth of what the triangle's normals say it is bent, of a tenth of a pixel to one: starting at the outer of the two points bettered no picture, and costs a stored depth.
- *Whoever answers for a place* fills `ISurfacePlace` (place and both slopes at (u, v), at a moment); `samePointAt` is the same point at another moment.
- *Not moved:* transparent surfaces, views that the raster shades itself, and formulas past a stated work, of which the interpreter's is low (the storm's 24 waves would take a preview 40 ms). A master compiles a kernel for each formula.

## Part two: triangles by the picture

**One number at each place: how fine it should be.** `L(u, v)` is a real number; at `L = n` a cell is the range divided by `16 * 2^n`.

**1. What a cell misses, bounded.** Over a tile of the surface each expression of the formula carries three things for a cell of width h: its range; D, what it can change along one of the cell's edges; and E, how far its middle can be from the mean of its two ends.

| | D | E |
|---|---|---|
| `x + y` | `Dx + Dy` | `Ex + Ey`; a linear part has E = 0 |
| `x * y` | `top(x) Dy + top(y) Dx` | `top(x) Ey + top(y) Ex + Dx Dy / 4` |
| `f(x)` | `top(f') Dx` | `top(f') Ex + top(f'') Dx² / 8` |
| any | **never more than the width of the expression's own range** | **the same** |

`top` is the largest size over the tile, widened by half a cell. The last line makes it work: a wave shorter than the cell counts with twice its height, a longer one with its bend, each by itself, so a wind sea, rock and a smooth vault need no rules of their own. The length of a vector has to be one operation (convex, never steeper than 1); as squares and a root it is bounded many times too wide near nought. Sampling misses narrow things.

E is taken along u, v and the cells' diagonal, for widths an octave apart. A table point holds the most of the tiles around it; between table points the logarithms are mixed evenly.

**2. From there to L.** The widest cell for which E is within the tolerance at that distance, and never narrower than the smallest cell, both in pixels:

| | tolerance | smallest cell | storm, 1080p / 2160p | sea to the horizon | smooth bodies, 1080p |
|---|---|---|---|---|---|
| **Best** | 1/4 pixel | 4 pixels | 2.5 M / 8.9 M triangles | 7 to 8 M / 27 to 30 M | 0.06 M a sphere, 0.08 M a torus |
| **Fast** | 1/4 pixel | 8 pixels | 0.62 M / 2.5 M | 2 M / 8 M | the same |

Smooth bodies get their quarter of a pixel, so their outlines are round; at 4 pixels a torus has corners. Rough ones reach the smallest cell first and are at worst 1 to 2 pixels off (best) or 1 to 4 (fast), which shows at crests alone. A cell is measured by a tile's side without a jump in it, or a wall would count as width.

**A cell may be wider than another by at most a quarter of the way between them.** Otherwise points beside a very fine spot slide off it, and triangles stretch over it.

**3. The table is as fine as the picture asks.** 64 x 64 tiles to begin with. A tile is halved while it is wider than a quarter of its distance from the eye, or while more than 16 cells lie across it, and the two states are mixed (up to half the distance, up to 32 cells), so `L` has no jump. Some 5,000 points for a bounded surface, 13,000 to 35,000 for a sea to the horizon.

**4. Patches of 16 x 16 cells, a quadtree over (u, v).** A patch is split while `L` may be above its level anywhere in it, edges included, found from bounds and never too low. The processor makes the list, as part of the frame's description: sizes are known before the frame is recorded, and its key covers them.

**5. Points slide.** A point p has a level of its own, n: the coarsest grid that holds it. Its neighbour q in the next coarser grid lies toward smaller u, smaller v, or along the diagonal by which cells are cut, where both are odd.

```
w        = clamp(n - L(p), 0, 1)
stand(p) = p                                  where w = 0 or n = 0
         = stand(q)                           where w = 1, itself and not a sum
         = p + w * (stand(q) - p)             between
```

The formula is asked once, at `stand(p)`, so points never leave the surface. This has neither cracks nor jumps, since `stand` depends on the point alone and never on the patch that asks: a patch that wasn't split has `L` at or under its level at its edges, so every finer point there stands on a point of that edge. A point asks for `L` about twice and reads four table points on one to three table levels each time, more beside a horizon camera; a patch's record names the level to begin with.

**6. Numbers.** The place inside a tile comes from the point's whole-number coordinates (units of 2^-28 of the range). The card subtracts a thousandth from `L`, since it computes in 32 bits what the processor compared in 64. For the formula u and v are a patch's corner and a small rest: plain 32 bits turn normals by up to 1.2 degrees on a sea of 40 km.

**Outside the picture** tolerance and smallest cell grow to 16 times over 20 degrees, so shadows and mirrors have the surface at a small price. The raster takes the patches inside the view, which come first in the list.

**As built** (2026-12-26; figures in [the trial's ledger](../ledgers/2026-12-25-triangles-by-the-picture-trial.md#steps-2-and-3-in-the-engine)). An author writes `resolution="auto"`; the package then says how many of the coarsest patches lie along u and along v (`ParametricSurface.u_patches`, `v_patches`), and each frame's description gets its patches from them, the camera and the picture's height (`cpp/render/patches`, applied where `render/source` describes a frame). `engine.expr_patches` (`shaders/exprnodes/patches.slang`) places the samples, has them evaluated by the same evaluators as a grid's, and makes the one closed skin that raster, rays and the moved hit read. Where it differs from the page above:
- *A table point holds two numbers and no curves:* L, and W, how much its tile's parts count in its place. Both are mixed evenly.
- *The bounds of a long formula are taken over fixed half seconds of its time,* not over a moment, so frames share them. Which half second follows from the frame's time alone.
- *The card slides, not the evaluating kernel:* a pass writes u and v of every sample first. The evaluators know nothing of patches, so whoever answers for a place later has only to answer.
- *Where levels change quickly a sliver may turn over* in u and v as its points slide. It is wound by what it is.
- *A surface that asks for more than 28,000 patches (14 million triangles) gets a wider smallest cell,* by the root of how far past it asked. The limit is each surface's own; nothing bounds the sum of several.
- *Without perspective* nothing grows with distance, so a surface much larger than the frame would have all of it at the frame's fineness: beside the frame cells grow as they do beside a lens's picture, and then with how far they lie from it.
- *A tile's way is not always its two ends' distance.* A formula that goes round once or more between two table points comes back to where it was. Where the bound of an edge is more than that distance, seven places on the way say how fast it goes.
- *At a range's end that closes,* the edge there has the other end's positions to the bit, and keeps its own normals. At a pole, where the formula's normal is a rounding of nought, stands that of all of a patch's cells round it: one cell alone may be a sliver.
- *The rays' structure* is refitted in every frame from one of a flat arrangement of so many patches, which no frame has a say in. The list of patches follows Hilbert's curve, on the surface as in the plane, so what lies together there does here.
- *Smallest cell:* 4 pixels where a preset compiles kernels (the masters), 8 where it interprets (the previews), but 4 there too for a long formula: its light comes from its triangles' corners, where cells of 8 double the error of a rough sea.
- *An author may ask for the faster form* (`resolution="fast"`; `wide_cells` in the package): 8 pixels in masters too. A rough sea takes two thirds of the time, for 1.7 times its error at 2160 lines (.97 for .58 of 255).
- *A bent surface* is one formula, its own with the bends behind it, and both parts go by that. Where its shader asks for the place at rest, that place is bounded with the surface: a bend can lay flat what is rough at rest.
- *A formula past the moved hit's limit* (16,384 instructions of place and slopes, some 190 waves) has the same cells and its corners' normals. Smooth bodies lose nothing by it; a rough sea has a third more error (2.96 for 2.30 on the storm), which cells of 2 pixels would take away for four times the triangles. An author who wants that states a grid.
- *They keep an even grid of 129 x 129:* a surface with an image that lets light through (a ray finds the image's place by the grid's numbers), a body that is cut open (its cut faces are made from the grid, and would not meet other triangles), a formula that reads a field from place to place, one that is copied for the rows of a table (each copy would want its own cut), one that is folded at the entries of a table with corners (its light comes from its corners, which have a normal for each side of a fold), and any other that can't be bounded.
- *A surface at rest under a moving camera* is cut once for up to 24 frames, as fine at each place as the nearest of their cameras asks (`Choice::scene` in `cpp/render/patches`). The frames lie in fixed blocks, halved to 12 and 6 where one cut would have over a quarter more patches than a frame's own. A frame then pays under .1 ms at 1080p where it paid up to 1.2.

**Where it loses.** What is at about one distance everywhere takes fewer points by an even grid: a sphere a third, the storm from above four fifths. **So a surface that a small even grid serves keeps one:** the same bound gives that grid's cell from the nearest that the camera comes in the stretch, and the smaller count wins. Decided for a stretch of the shot, never for a frame. *(Not tried.)*

**The author's words.** A formula needs none. Of a part that can't be bounded (a texture made on the card, a map by a shader) its author states what it lies between, and "off by at most `rough * cell`, nothing finer than `finest`". Too small a `rough` breaks the tolerance unseen.

**A formula may ask how wide a cell is where it stands,** a third number that slides as u and v do. With moved hits a far sea doesn't crawl without it, and fading small waves by it takes the glitter from the horizon, unless the material's roughness takes over. So it is an offer, for calm with few samples, and waits for a user.

## What the rest of the engine sees

Points with place and normal, and indices, as today ([posed points](2026-12-25-shapes-by-samples.md)). New: (u, v) doesn't follow from a point's number; readers take it from the patch's record and the slide.

**Who answers for a place is a slot, not "a formula"** (`Palladion-advisor`). The record says: place and slopes at (u, v) of domain `k`, a bound for a tile, and a table of which edge of which domain meets which, with corners where three or five meet. A closed range is its first case: its two ends are one line, and patches there take each other's `L`. A pole's row is one point. Only the formula is built now.
- **Figures** (`PC-characters-3d`): domains are a cage's faces, 6,318 on a head, most wanting 1 to 4 cells a side, so a patch goes down to one cell; 16 is the formula's number. A place is a constant weighting of 16 to 30 posed points, its slopes, speed and values likewise. Points where 3 or 5 faces meet have closed forms; edges may be sharp in part. `L` comes from the posed cage. To judge by: `tools/figures/divide.py` on `pc/figures`.
- **Cloth** (`P3-simulation`): any triangle mesh. The rule goes through the solver's points or states from them how far it stays, since contact is worked out against it, and the surface it leads to doesn't depend on the camera. Point-normal triangles are local; they leave the flat one by at most about an eighth of the edge times the angle between the normals.

**Bends** ([a bending said once](2026-12-25-bending.md)). A surface may be bent by a chain of maps, each asked at one place. **Both parts go through the whole chain:** the bound because the maps are formulas of the place that comes in, by the same three things; the moved hit because it seeks the bent surface. For that each map hands on **two slopes and not only a normal**: `du` and `dv` can't be found from a normal. The slide happens before the first map.

**A surface at rest under a moving camera** *(built; [as built](#part-two-triangles-by-the-picture) says how)* is worked out once for a stretch of the shot, as today for a film: `L` from the nearest that the camera comes to each place, which the package says. That takes a tenth more triangles over a flight of two seconds, and over a zoom by 3.3 a third more than its closest frame needs, so a zoom wants more stretches. One stretch changes into the next without a pop, since both are within the tolerance.

**Blur and lens** may lower `L` later by a factor that changes as smoothly. **The speed of a point** is the formula at a second moment at the same slid (u, v).

## In steps

| | What | What it must show |
|---|---|---|
| 1 *(built, but in the views as they are)* | **The moved hit,** for formula surfaces with the grids they have, in the one view | the conditions at the end of part one; the storm's formula with half its rows and columns no worse than today's in full |
| 2 *(built)* | **The bound,** in the evaluator beside its ranges, for every operation, and through a chain. Of use at once: the build says where a stated grid is too coarse for its camera, and by how much | no error above it on the trial's surfaces but for the stretch of a slid triangle (1.4 times at worst); its time for 4,225 tiles (compiled, 1 to 2 ms of one core; above half a millisecond a frame it takes only the widths it needs, more workers, or the card) |
| 3 *(built)* | **Table, patches, slide,** bounded and closed ranges: `resolution="auto"` in the core. `C5-water`'s sheet and three films' surfaces as scenes | the trial's errors and counts; no crack to the bit; a flight, a zoom and a morph beside the exact surface |
| 4 | **Large ranges:** whole numbers for u and v, what lies outside the picture, speeds, stretches of a shot *(built)*, the choice of an even grid. **Built solids too** (wanted after the 53rd landing): below | the sea to the horizon; a stretch's change that nobody sees |
| 5 | Whether it becomes what a surface without a stated resolution does *(no: at a set distance a grid chosen well does as well in the same time; [figures](../ledgers/2026-12-25-triangles-by-the-picture-trial.md#step-4-a-surface-at-rest))* | pictures, by the owner of the words |

**Built solids** (`P.Sphere` and the like, tubes, rounded boxes, extrusions) take their sides from their radius in metres: `sides_for` in `python/palladion/three_d/shapes.py`, 24 to 512 for a picture 8 units high. C4's camera work found what that costs: a ball of 2 micrometres seen from near has 24 sides, and its outline is 1.6 pixels off at 360 lines and 9 at 2160 (their figures). They want the same choice, by the picture. Open: whether such a solid becomes a formula's surface, which then has patches or an even grid as any other, or stays a mesh whose sides the bound chooses for a stretch of the shot.

**Jumps** (`where`, `floor`) are drawn as today, a wall one cell wide. **Not decided:** cells longer one way than the other (a tube), and a smallest cell that counts how flat a far sea lies to the eye, where a factor of several may be had. A crease is up to 2 pixels off (4 with cells of 8), since no cell goes under the smallest: a cell might there, if so few do that they cost nothing.
