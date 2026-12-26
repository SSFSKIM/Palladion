# Glow: light from a thing that shines, moves and changes shape

A lava stream, molten metal in a mould, a neon sign on a driving car, a lit screen, a fire, glowing cracks, a swarm, a candle at a cheek: how such a body lights the scene about it. This page is what a builder needs. The code beside it is the proof: [`glow.cpp`](glow.cpp) is the form on a processor, [`card.slang`](card.slang) the same passes on a card.

**The form in short.** The body's faces are summed each frame into the cells of a tree that rests in the body's own frame. Each cell of 4 cm knows by direction how much of its light gets out, past the body itself and past what lies against it. A lit place sums cells by closed form, near ones finer than far ones. Rays from the picture answer one question only: what part of that light other things keep away. This is done at one pixel in four. How far rays may be shared is read from the rays themselves: where that is far, the pixels between read their neighbours; where it isn't, they go on a list and ask for themselves.

- Any frame is a function of the scene, the time and the settings. Nothing is kept from the frame before.
- Nothing in it is random by frame. A pixel's rays are fixed by numbers of the pixel and of the cell.
- The error is judged against exact light (8 000 to 16 000 rays a pixel): OKLab × 100, as a mean over 9 pixels.

## What it reaches

In short: far steadier than the rivals and without their gross faults, but **not yet a few ms**. It takes 9 to 26 ms for a frame of 1920 × 1080 on an L4 ([cost](#cost)), and it leaves [visible faults in some places](#where-it-fails).

Quarters of a 1080p picture, pixel for pixel. *Error:* mean / worst hundredth / worst place. *Steps:* how much the error changes from frame to frame, over 15 pixels, on surfaces at rest: worst hundredth / worst place. The light tree has about the same rays and the same filter. Exact light drawn twice with other rays differs by .003 to .1 in the mean, and by up to .3 / .6 in steps.

| | the form | *fast* | light tree | steps, form | *fast* | tree |
|---|---|---|---|---|---|---|
| lava stream, legs of a man | .74 / 2.2 / 4.7 | .75 / 2.2 / 4.3 | .82 / 3.8 / 20 | .71 / 1.2 | .84 / 1.6 | 3.6 / 15 |
| lava stream, the man | .27 / 1.3 / 2.5 | .29 / 1.4 / 2.8 | .62 / 2.2 / 36 | .63 / 1.6 | .81 / 1.9 | 2.6 / 24 |
| hollow filling with bronze | .99 / 3.3 / 3.7 | .99 / 3.3 / 3.8 | 2.4 / 10 / 13 | .39 / .43 | .41 / .45 | 6.8 / 7.4 |
| screen before a face | .11 / .38 / 1.1 | .11 / .41 / 1.0 | .17 / 3.6 / 20 | .11 / .28 | .15 / .37 | .30 / 2.2 |
| neon on a driving car | .49 / 1.6 / 3.7 | .50 / 1.6 / 4.1 | .68 / 3.7 / 9.4 | 1.8 / 4.8 | 1.8 / 4.8 | 10 / 26 |
| fire in a room | .17 / .47 / .89 | .17 / .49 / 1.1 | .14 / 1.1 / 2.2 | .19 / .36 | .26 / .49 | .48 / .74 |
| cracks in a floor | .58 / 2.5 / 6.0 | .66 / 2.7 / 6.2 | .99 / 3.9 / 8.7 | .68 / 1.5 ¹ | | 2.9 / 5.5 |
| swarm of 500 | .15 / .83 / 1.8 | .17 / .89 / 1.6 | .53 / 3.4 / 13 | .61 / 1.2 | .63 / 1.3 | 4.5 / 9.4 |
| fingers round a coil | .63 / 3.0 / 5.3 | .63 / 3.0 / 6.2 | 1.0 / 10 / 80 | .58 / 1.3 | .60 / 1.3 | 7.8 / 32 |

¹ Measured before the last two changes (filter by rows and columns, cells opened by weight).

*fast* is 2 rays in place of 4, and 8 of a pixel's own in place of 16. The last three scenes were made after the form stood. The first pictures of cracks and swarm were taken with nothing changed; the form was then mended where they, and the fingers, showed it wrong.

## The passes

| pass | over | does |
|---|---|---|
| cells | the body's faces | sorts them by cell (2 cm, Morton key in the body's frame) and sums them upward, by halves of space. A cell holds: emission × area, middle, covariance, mean normal, squares of normals, box, area; with an open shutter also the mean way its faces go. All but the box are plain sums. |
| maps | cells of 4 cm × 64 directions | 16 rays a direction, from faces picked by what they send that way. Stopped by a resting thing within 2 cm: lost. Stopped by the body: lost, but kept apart with its distance, for places that stand before that part. 8 of the places whose light got out are kept: the picture's rays go to those. |
| running sums | maps × directions | per direction the sum over all maps up to this one. Maps are numbered in the tree's order, so a larger cell holds a run of them: its map is the difference of two sums, and a ray's target is one binary search. |
| tile cut | 16 × 16 pixels, two depths | one cut of the tree, fine enough for every pixel of the tile. 64 lanes work through one tile's tree together, each round's results in the lanes' order, so the list is the same in every run. A tile that holds things at two depths gets two lists. |
| places | one pixel in 2 × 2 | the closed-form sum, and 8 rays to the nearest hit |
| blocks, bend, wide | 4 × 4 pixels, then places | the filter's widths ([below](#how-far-rays-may-be-shared)) |
| across, down | places | sums of asked and of seen, by channel; the share is seen / asked |
| read | pixels | light × share from the up to 9 places about it, turned to the pixel's own normal; or an entry on the list |
| own | listed pixels | the closed-form sum and 8 rays, any hit; then rows and columns among the listed pixels |

**Reading a neighbour's light.** A place counts if it lies on the pixel's plane (within one and a half pixel steps) and its normal agrees by .6. Its light is turned to the pixel's normal by `(w·n + .1) / (w·n_place + .1)`, with w the mean way its light comes from. If that factor leaves ½ to 2, the pixel goes on the list.

**The list** takes the entry that the engine's lists of fresh places use (`c5/fresh-path`): `x | y << 16`, then surface (2 bits), step (2), part (8). Glow is one more part. Widths come from this same frame's rays, never from the frame before.

A cell is *opened* (its halves taken instead) when size / distance > .15 / √(its part of the place's light / .05), the root held between ¼ and 3. A cell cut by the lit place's horizon counts as 2.5 times nearer. The finest cells nearer than size / distance = .35 go over to their faces by corners (Lambert's formula).

### A cell's light at a place

`light = what gets out that way × cos / distance²`, with three corrections:

1. **Spread.** The mean of cos / distance³ over the cell's covariance, to the second order, held between .4 and 1.6.
2. **Horizon.** The cell's heights over the horizon count as even between two bounds: ±√3 deviations, clipped by its box. What lies under it brings nothing.
3. **Between directions.** Reading a map between four directions shrinks a flat face's cosine by the length of the directions' mean; divide by it. And never let a cell send more than what faces that way.

What faces a direction `d` (mean normal n, squares N): `max(n·d, 0) + ½ (√(dᵀNd) · bend − |n·d|) · exp(−.7 (n·d)² / (dᵀNd − (n·d)²))`.

### Which cells a pixel asks

Each cell of the place's sum has a part `p` of its light. With `m` rays to spend, the cell is asked `m p` times: its count is `⌈m p − t⌉`, with `t` in 0..1 from the pixel's place in a 64 × 64 pattern plus a number of the cell. So while the body moves a pixel keeps asking the same cells, and a ray is given up or added only where a cell's part has changed. More rays contain the fewer. Each asked cell goes to `asked` by p / probability, and to `seen` the same if its ray arrives.

**Within the cell** the ray goes to one of its maps, by what each sends that way (the binary search), and there to one of the 8 kept places. This is where the time was: finding the target by a walk down the tree took 7 of 7.3 ms, tracing the rays .3.

**Close by** (under 16 cm, wholly under 8 cm) the map of a whole cell says too little: the ray walks down to the cell's own faces, looks at the body too, and the map's loss is left out.

## How far rays may be shared

This piece stands by itself: it takes any filtered share of light (lamps, mirrored rays), not only this form's.

**The fault it cures.** A filter's width is usually taken from the light's spread and the blocker's distance. Both are means over all of the light. At the foot of a wall behind glowing cracks a single crack is left, seen past a single rim: the edge there is ten times narrower than the mean says, and the filter carried light 20 pixels into the dark.

**Rule.** The rays that were cast already say how the share runs across a place. A symmetric window's mean goes wrong by how much the share *bends* in it, a one-sided window's by how much it climbs.

- **In:** by pixel, `asked` and `seen` as one number, rays, place, normal. **Out:** a half width in pixels along rows and one along columns.
1. Sum by blocks of 4 × 4 pixels, on the surface of one pixel of the block.
2. For each block and each axis, at the three distances below, take the share C at the block and A, B on both sides. `D = |(A + B)/2 − C|`; where one side is missing (less than .3 of the other side's rays), `D = |A − C|`.

   | for a half width of | C over | A and B at | to the sides |
   |---|---|---|---|
   | 24 px | ±1 block | 3 to 5 blocks | ±3 blocks |
   | 12 px | the block | 2 to 3 | ±2 |
   | 6 px | the block | 1 | ±1 |

3. `allowed = .1 · m + .002 + √(max(m(1 − m), .003) · (1/rays of A and B + 1/rays of C))`, m the share over all three. The first term is the 10 % that may go wrong, the last is what chance does.
4. From 24 downwards: where D ≤ allowed, the width stands. Otherwise it is `width · √(allowed / D)`; if that falls under the next width, go on there. The floor is 2 px.
5. Smooth `1 / width` over 3 × 3 blocks, so that no block shows.
6. The pixel's half width is the smaller of this and the usual one (.2 of the edge's mean width, at most 24).
7. **Where it is under 20 px, the pixel casts rays of its own (16 when this was measured, 8 now) and halves the width.** Without this the bend is seen but the few rays left in the window are too noisy.

**What it buys:** at that foot the worst place falls from 13.1 to 7.5, in the scene's 1080p quarter from 14.2 to 6.6, and the steps in motion from .76 / 2.0 to .68 / 1.5. In the other scenes the mean stayed or fell. **What it costs:** passes 1 to 5 .4 to 1.4 ms at 1080p, and rule 7's own rays: 3 to 16 % of the lit pixels over a whole 1080p picture, up to 62 % where fingers fill it.

In the cracks' quarter a limit of 12 px in place of 20 cuts the pixels that ask from 7.3 % to .9 %, for a worst place of 7.5 in place of 6.4. Filtering by rows and then columns, each with its pixel's own width, is as good as the full window (.592 → .618 in the scene that lost most).

## Rules, each with the fault it cures

- **Cells rest in the body's frame**, not blocks of faces by index: such blocks came out as long slices and changed with every new mesh, and the light jumped. A body without a frame of its own (lava) uses the world.
- **The map asks about blockers within 2 cm, the picture's rays end 2 cm short.** Otherwise a surface that touches the body is asked by nobody or twice.
- **What the body hides of itself comes from the maps alone.** Asked by the picture's rays it boiled.
- **A ray to a place under the horizon says nothing**: neither asked nor seen. Counted as arriving it lit the dark edges of fingers round a coil (worst place 14 → 5).
- **Rays start off the surface, and are aimed from there.** Aimed from the surface itself, slanting faces shaded themselves.
- **Asked and seen are weighed the same**, by channel. Any other quotient changes the light's colour or its sum.
- **The pattern of pixels is 64 × 64.** One of 8 × 8 showed.
- **One share for the whole body is enough.** Eight shares for eight parts of the swarm: .457 → .452.
- **Near and far go over by distance, not by a switch.** At 16 cm no line shows; with 32 cm a faint ring did.

## Shiny surfaces

With a lobe of width α the cut is held under .6 α, and the lobe is widened by half of size² / distance². The lobe's share is kept apart from the matte one: `lasked`, `lseen`. Tested for roughness .3, .45 and .6, metals among them. Error by scene (stream, hollow, neon, 480 × 270): .52 / 2.7 / 7.2, 1.1 / 5.5 / 7.2, .45 / 4.5 / 8.2; the tree's worst places are 45 to 78. It takes 1.3 to 2 times the cells. The kernels don't have it, so its time isn't known. Smoother surfaces are not this form's: they need rays of their own that follow the mirror.

## Light thrown on

The lit scene lights itself: 22 % of the light in the hollow, 12 % by the stream, 31 % in the room with the fire. [`thrown.py`](thrown.py): resting places, one for each 6 to 20 cm and side of a surface; 256 ways from each, traced once and kept; each frame their first light by about 64 rays, then 8 rounds over the table; a pixel reads the 8 nearest.

Error, mean / worst hundredth, over the whole picture:

| | left out | places of 6 cm | 12 cm | 20 cm |
|---|---|---|---|---|
| hollow | 11 to 14 / 34 | .43 to .49 / 3.0 | | |
| stream | 4.3 / 31 | .15 / 1.9 | .33 / 4.9 | .56 / 11 |
| fire | 7 / 17 | .22 / 2.7 | | |

The table of ways is large: 4 bytes × 256 × places, so 187 MB for the stream at 6 cm (183 000 places), 49 MB at 12 cm. No part of this has run on a card.

**One form with the measured fill?** Yes, for the most part. Shared: the places, their table of ways, the rounds, and how a pixel reads them. Not shared: the first light (here from the cells above, there from what was measured), and that the glowing body itself stands in the ways and moves, so whether it blocks them must be asked anew each frame. That blocking is the only part whose cost was not measured.

## What the engine must keep

| record | bytes | how many |
|---|---|---|
| face: corners, emission | 48 | faces of the body, by frame |
| cell | 96, and 40 for the walk that finds the cut, and 4 | 60 to 100 000 here |
| map: light sent and hidden, by direction, with a border | 1 000 | one a cell of 8 cm or larger: 7 to 10 000 |
| kept places of a map, 8 a direction | 6 100 (as 32-bit floats; 16-bit offsets from the cell would halve it) | one a cell of 8 cm: 4 to 5 000 |
| list of a tile's cells | 4 a cell | at most 192 a tile |
| by pixel: light, closeness and widths, asked, seen, twice | 8 each | |

Cracks, the largest: 14 MB of cells, 10 of maps, 31 of kept places. Stream: 2.9, 1.3, 4.0.

- For a face: emission by frame. For a density (fire): cells of its own grid enter as faces that shine all ways; the maps' rays are weakened by what the density swallows.
- The body's own frame, by frame of the film.
- The resting scene's structure and the body's own, as two: rays ask them apart.
- A scene with nothing that glows has no cells. **It must cost nothing:** no pass is recorded, no target allocated. All passes hang on the count of the body's faces, which is known before the frame is recorded; the kernels here with an empty tree were not timed because an engine must not dispatch them.

## Cost

1920 × 1080 on an L4, ms. The run had the card with other jobs beside it (busy 15 % of the time), so these are close, not times for the record. The two filter passes were timed in a later run, after a mend.

| pass | stream | hollow | cracks | swarm | neon | near |
|---|---|---|---|---|---|---|
| maps | .5 | .2 | .5 | .4 | .1 | .7 |
| tile cut | 1.7 | 1.6 | 2.0 | 1.6 | 1.4 | .5 |
| sparse rays | 3.0 | 1.6 | 2.0 | 3.9 | 1.4 | 2.5 |
| light and rays | 13.0 | 3.2 | 6.7 | 16.6 | 4.8 | 6.3 |
| the filter's widths | 1.4 | .5 | .4 | 1.2 | 1.1 | .9 |
| own rays | 2.6 | 1.3 | 3.1 | 1.3 | 1.6 | 10.4 |
| filter | 1.6 | .7 | .6 | 1.3 | 1.3 | .9 |
| **all** | **24** | **9** | **15** | **26** | **12** | **22** |
| rays a lit pixel | 5.8 | 2.6 | 3.3 | 5.4 | 4.6 | 5.4 |
| cells a tile | 20 | 36 | 92 | 100 | 17 | 10 |
| cells / faces | 22 k / 127 k | 13 k / 31 k | 100 k / 95 k | 7 k / 40 k | 2.5 k / 5 k | 63 / 3.4 k |

*fast*: at most 16.5 for the stream, 8.2 for the hollow, 12.4 for the cracks, 11.4 for the neon, timed on a busy card; swarm and near were disturbed too much to say.

**Not in these times:** sorting and summing the cells, building the body's structure, lobes, fire, light thrown on.

The card gives what the processor gives: against exact light the means of the two lie within .13 in every quarter, the card's the better where they lie furthest apart (it cuts finer, by tile).

**The rays are the cost.** With none, the light pass takes 1 to 3 ms (swarm about 6). Ways down, none of them tried:

- The sparse rays are thrown away after they have said where rays disagree. Counted as their pixels' own they would save up to a fifth of the rays.
- The tile cut walks the tree from its root for each tile. Starting from a cut for 64 × 64 pixels should take most of its 1.6 ms.
- Close to the body each own ray asks two structures (near: 10 ms). The body's own hiding there changes slowly over the surface.
- Rays for every second pixel. On the processor 1 ray in place of 4 raises the mean by 10 to 30 % and the steps from 1.3 to 2.3.

## Where it fails

- **Thin tubes that hide one another** (neon on the driving car): steps of 1.8 / 4.8. The maps are the cause: cells of 8 cm are too coarse for tubes of 15 mm. Rays that ask the body itself bring .28 / .49. **Maps for cells of 4 cm** (`maps=1`) bring 1.7 / 2.4, and lower the error of the neon (.56 → .50) and of the cracks (.58 → .51) as well. They take up to 4 times the maps' rays and bytes. I recommend them for the highest preset; the times above are with 8 cm.
- **Behind the cracks, at the wall's foot**: a thin bright line is left, up to 7.5. About 5 of it is there without any filter: the 8 kept places of a map stand for a cell of 8 cm, and its nearest part hides first. Maps of 4 cm bring that 5 to 3.
- **The hollow**: 6.9 in the worst hundredth of the small picture, along the floor's far edge, seen at a grazing angle. A cut three times finer takes a third off and needs six times the cells.
- **Fingers 2 cm from a coil**: 5 at 1080p, at their edges.
- **A fire**: the tree's mean is better (.16 against .21 in the small picture), its worst place is not (7.1 against 2.7).

## Not proven

- **That nobody notices it in motion.** Steps were measured, and stills looked at; nobody has yet watched the films at full size. 1.8 / 4.8 beside the neon car may well be seen.
- **A few ms.** See the cost.
- A shutter that is open while the body moves. The cells of one moment are used for the frame.
- Things that move fast between body and surface, beyond the walkers and the hand here.
- Bodies of more than about 130 000 faces, or more than one body: several go into one tree, but each with its own frame needs a tree of trees.
- The sort and the sums of the cells on a card.
- Mirror-like surfaces, glass, light inside skin and smoke.

## What was tried and dropped

17 and 64 balls that follow the shape, each with its true shadow (480 × 270: worst place 9 to 51). A light tree with the same rays and the same filter: its worst places are 2 to 80 at 1080p, and its steps are 2 to 20 times larger. Blocks of faces by index. Rays that ask about the body too. Closed forms put right by their own rays. Aiming at a cell's middle. Terms of the first order for a cell's lean. Maps of 12 and 16 directions a side (1 % less bias, 4 times the memory). Maps for cells of 16 cm. Shares by groups.

## Taken from others

- Closed form × (seen / asked): Heitz, Hill, McGuire, *Combining analytic direct illumination and stochastic shadows*, 2018.
- One cut of a tree of lights by place: *Lightcuts* (Walter 2005), and its random forms (Yuksel 2019; Lin, Yuksel 2020). Light trees with bounds of normals: Conty Estevez, Kulla 2018: the rival here.
- Clusters that keep what they send by direction: point-based global illumination (Christensen 2008); there by harmonics, here by a small map that also knows what gets out.
- Squares of normals: SGGX (Heitz and others 2015).
- Numbers that belong to an item, so that a changed weight changes few picks: coordinated Poisson sampling, from statistics.
- A width narrowed until windows agree is an old idea of statistics (Lepski's method); the rule here is my own version, not taken from a paper. Filters by the light's spread and the blockers' distance (Mehta and others 2012) are the usual width above.
- ReSTIR was not used: it lives on the frame before.
- The project's own study of many lamps (`perf/tools/shadows/LAMPS.md` on `c5/lamps-study`).

## Run it

`./setup.sh` once on a Linux machine with Embree, then through [`run.sh`](run.sh) (`GLOW_HOST` names the machine):

```
./run.sh compare.py SCENE [--big X,Y] [--ways places,tree] [--gloss .3,.45,.6]   errors and a sheet of pictures
./run.sh moves.py SCENE TIME [--big X,Y] [--hold]                                steadiness
./run.sh thrown.py SCENE                                                         light thrown on
./run.sh foot.py                                                                 the wall's foot: which part went wrong
./run.sh card_data.py SCENE TIME; card.sh SCENE... [--fast]; card_check.py       the card
```

`big.sh`, on the machine itself, draws the tables of this page. Scenes: `hollow`, `stream`, `screen`, `neon`, `fire`; then `cracks`, `swarm`, `near`, made after the form stood. `places` in [`compare.py`](compare.py) is the form, with its settings.
