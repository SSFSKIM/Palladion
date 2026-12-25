# Triangles by the picture

Step 7a.3 of the [3D picture's design](2026-12-24-c12-3d-picture-design.md); row 5 of [dense shapes](../ledgers/2026-12-25-dense-shapes.md). By `gpu-driven-rendering`, 2026-12-25. Status: **a design to be tried, nothing built.** First user: `C5-water`'s open sea.

## What it is for

An author who writes a surface as a formula states today how many points it has. Too few, and a wave near the camera is a fold; "a grid with too few rows where the camera looks" cost the storm three hours, since no eye could tell it from bad foam. Too many, and each of them is worked out, drawn and put into the rays' structure in every frame, also where a pixel holds twenty of them. A sheet that reaches to the horizon can't be said at all.

The author should say the formula and its range, and get a smooth surface at any distance, zoom and picture size.

What must be true:
- **No fold is seen:** the drawn surface is off the formula's by under a quarter of a pixel, and its shading too, so far as triangles are the reason.
- **No crack** between parts of different fineness, and **no popping** when the camera moves or the shape changes.
- **The same triangles for raster and rays,** or a surface shadows itself.
- **A frame is a function of its time and settings.** Nothing is taken over from the frame before. What it depends on beside the scene is the camera and the picture's size.
- What has a stated `resolution` is drawn as today, to the byte.

## The form

**One number at each place of the surface: how fine it should be there.** `L(u, v)` is a real number; at `L = n` cells are the range divided by `16 * 2^n`. Everything else follows from it.

1. **`L` comes from a small table and the eye.** On a coarse grid over the range (64 x 64 tiles to begin with) the description holds the formula's place and how strongly the surface bends there. Between the grid's points both are mixed evenly, so `L` has no jump in place, and none in time either while the formula has none. `L` rises as the root of the bend, falls with the distance from the eye, and has a floor and a cap in pixels.
2. **Patches of 16 x 16 cells, a quadtree over (u, v).** A patch is split while the largest `L` inside it is above its own level. The list of patches is part of the frame's description: the processor makes it, so that sizes are known before the frame is recorded and the frame's key covers it.
3. **Points slide.** A patch's point stands on its own level's grid where `L` is at or above it. Where `L` is lower, the point slides along u or v toward its neighbour in the next coarser grid and has arrived when `L` is a whole level lower. From there it goes on by the `L` of the point that it has arrived at, not by its own: the coarser patch's own point moves by that one. The formula is asked at the place where the point has slid to, once, so points never leave the surface.
4. **So there are no cracks, without stitching.** A patch that wasn't split has `L` at or below its level everywhere, its edges included. The finer patch beside it computes the same `L` at the same edge, so its points there have slid onto the coarser one's, whatever the difference between the two levels is. The card subtracts a thousandth from `L`, since it computes in 32 bits what the processor compared in 64.
5. **And there is no popping:** a patch splits at the very moment when its new points still lie on the old ones.

**Detail at all sizes** (`C5-water`). A wind sea, terrain and rock have no one bend: what a cell of width h misses goes as `c * h`, and the smallest wave alone would send every near patch to the finest level. For these the author states two numbers, "off by at most `rough * cell`, nothing finer than `finest`", and `L` rises with 1 over the distance and not with its root. A sea's spectrum gives both exactly.

**A formula can ask how wide a cell is where it stands:** a third number beside u and v, at the place the point has slid to, changing as smoothly as `L`. It is known before the formula is asked, since `L` comes from the table. Without it a point on a coarse part reads one height of a wave that its cell can't show, at a random place of that wave, and the sheet crawls as the points slide. With it the formula reads a mean over its cell.

**What a reader sees** is what it sees today: points with place and normal, and indices (posed points, [shapes by samples](2026-12-25-shapes-by-samples.md)). New is that a point's (u, v) no longer follows from its number; what reads u and v (pictures and lines on the surface, materials) takes them from the patch's record and the point's slide.

**Who answers for a place is a slot, not "a formula"** (`Palladion-advisor`). A posed cage with a rule of subdivision, a cloth made finer than its solver's points and a height from samples want the same patches. So the record says: place and normal at (u, v) of domain `k`, and a table of which edge of which domain meets which, with corners where three or five meet. A formula with a closed range is the first case of that table. Only the formula is built now.

*What the next two ask of the record,* kept here so that the formula's form doesn't close the door:
- **Figures** (`PC-characters-3d`): the domains are a cage's faces, 6,318 on a head, and most want 1 to 4 cells a side. So a patch is as wide as its domain needs, down to one cell, and 16 is only the formula's number. A place is a constant weighting of 16 to 30 posed points, its speed and its values the same weighting, its normal from the same table's derivatives. Points where 3 or 5 faces meet have closed forms. Edges may be sharp, fully or for a part. `L` comes from the posed cage, not from the rest pose. The exact surface to judge by: branch `pc/figures`, `tools/figures/divide.py`.
- **Cloth** (`P3-simulation`): any triangle mesh. The rule goes through the solver's points or states from them alone how far it stays, since contact is worked out against it, and the surface that it leads to doesn't depend on the camera, only how finely it is cut. Point-normal triangles are local to one triangle and its three corners; they leave it by at most about an eighth of the edge times the angle between the normals.

**A surface at rest under a moving camera** must cost no more than today, where it is worked out once for a film. The camera's path is in the package, so `L` is taken from the nearest that the camera comes to each place over a stretch of the shot, and one mesh serves the stretch. That is still a function of the package and the time.

**Blur and lens** may lower `L` later, by a factor that changes as smoothly: the record leaves room for one.

**Outside the view** patches stay, by the same `L` with the distance alone, so that shadows and mirrors have them. The raster takes the patches inside the view, which come first in the list of triangles.

**Closed ranges** (a sphere, a tube): a range that closes is known from the table's two ends, and the patches at them take each other's `L`. A pole's row is one point, as today.

**The speed of a point** is the formula at a second moment at the same slid (u, v).

## What is open, and how each is settled

| | Question | Settled by |
|---|---|---|
| 1 | How the bend is found so that small waves in a wide range aren't missed between the table's points. First the range of the formula's second differences over a tile, by the interval evaluator: it misses nothing, and falls to nothing on a flat part. Samples second, if the range is too wide to be useful | an offline trial before any engine code: the storm's sea, a ripple, a sharp crease, a formula with noise, against a grid 8 times as fine; largest error in pixels, and the number of triangles. The author's word for the smallest detail that matters is the way out if measuring isn't enough |
| 2 | A formula that reads what only the card has (a texture made in the frame) | the processor takes the range that the texture states for the table, and the author's word for the bend |
| 3 | What the table costs the processor: 4,225 points, two or three times over, in every frame in which the formula changes | the same trial, by the evaluator of many places at once (`formula_lanes`). Above half a millisecond of a worker it goes to the card, a frame ahead |
| 4 | How many triangles are left over | the 1.9 million points of the storm's stand-in: a quarter of them would be a gain, near all of them would mean that the author had chosen well |
| 5 | What has to be right. An error along the line of sight moves nothing in the picture; it is the shading that suffers, and the normal can be asked of the formula at the pixel | the trial counts triangles both ways, and looks at a shadow's edge on the coarser form |
| 6 | Jumps in a formula (`where`, `floor`) | cells on both sides of a jump are drawn as today, a wall; the bend is capped, or a jump would take all patches |

It falls if the picture isn't within its quarter of a pixel with fewer points than the grid that a careful author would state, or if a moving camera shows the points sliding.

## In steps

1. The trial (rows 1, 3, 4), as a program outside the engine with pictures in motion.
2. The table and the patches in the description; the evaluator over patches; readers of u and v. One kind of surface, `resolution="auto"` in the core; `C5-water`'s sheet and three films' surfaces as scenes.
3. Large ranges, closed ranges, speeds, what lies outside the view.
4. Whether it becomes what a surface without a stated resolution does: with pictures, by the owner of the words.
