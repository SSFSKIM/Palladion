# Glow: light from a thing that shines, moves and changes shape

A lava stream, molten metal in a mould, a neon sign on a driving car, a lit screen, a fire, glowing cracks, a swarm, a candle at a cheek: how such a body lights the scene about it. This page is what a builder needs. The code beside it is the proof: [`glow.cpp`](glow.cpp) is the form on a processor, [`card.slang`](card.slang) the same passes on a card.

**The form in short.** The body's faces are summed each frame into the cells of a tree that rests in the body's own frame. Each cell of 8 cm knows by direction how much of its light gets out, past the body itself and past what lies against it. A lit place sums cells by closed form, near ones finer than far ones. Rays from the picture then answer one question only: what part of that light other things keep away. The part is told by neighbouring pixels, over a width that the rays themselves show to be safe.

- Any frame is a function of the scene, the time and the settings. Nothing is kept from the frame before.
- Nothing in it is random by frame. A pixel's rays are fixed by numbers of the pixel and of the cell.
- The error is judged against exact light (8 000 to 16 000 rays a pixel): OKLab × 100, as a mean over 9 pixels.

## What it reaches

COST_AND_QUALITY

## The passes

| pass | over | does |
|---|---|---|
| cells | the body's faces | sorts them by cell (2 cm, Morton key in the body's frame) and sums them upward, by halves of space. A cell holds: emission × area, middle, covariance, mean normal, squares of normals, box, area. All but the box are plain sums. |
| maps | cells of 8 cm × 64 directions | 16 rays a direction, from faces picked by what they send that way. Stopped by a resting thing within 2 cm: lost. Stopped by the body: lost, but kept apart with its distance, for places that stand before that part. 8 of the places whose light got out are kept: the picture's rays go to those. Larger cells' maps are sums. |
| tile cut | 8 × 8 pixels | one cut of the tree, fine enough for every pixel of the tile; at most 192 cells |
| sparse | one pixel in 4 | 4 rays, nearest hit: where do rays disagree, and how fast do the edges move |
| light | pixels | the closed-form sum; where rays disagree within about 6 pixels of the tile, 4 rays (*fast*: 2), any hit |
| blocks, bend, wide | 4 × 4 pixels, then pixels | the filter's widths ([below](#how-far-rays-may-be-shared)) and the list of pixels that ask for themselves |
| own | listed pixels | 16 rays (*fast*: 8) |
| rows, columns | pixels | sums of asked and of seen, by channel; the light is the closed form × seen / asked |

A cell is *opened* (its halves taken instead) when size / distance > .15 / √(its part of the place's light / .05), the root held between ¼ and 3. A cell cut by the lit place's horizon counts as 2.5 times nearer. The finest cells nearer than size / distance = .35 go over to their faces by corners (Lambert's formula).

### A cell's light at a place

`light = what gets out that way × cos / distance²`, with three corrections:

1. **Spread.** The mean of cos / distance³ over the cell's covariance, to the second order, held between .4 and 1.6.
2. **Horizon.** The cell's heights over the horizon count as even between two bounds: ±√3 deviations, clipped by its box. What lies under it brings nothing.
3. **Between directions.** Reading a map between four directions shrinks a flat face's cosine by the length of the directions' mean; divide by it. And never let a cell send more than what faces that way.

What faces a direction `d` (mean normal n, squares N): `max(n·d, 0) + ½ (√(dᵀNd) · bend − |n·d|) · exp(−.7 (n·d)² / (dᵀNd − (n·d)²))`.

### Which cells a pixel asks

Each cell of the pixel's sum has a part `p` of its light. With `m` rays to spend, the cell is asked `m p` times: its count is `⌈m p − t⌉`, with `t` in 0..1 from the pixel's place in a 64 × 64 pattern plus a number of the cell. So while the body moves a pixel keeps asking the same cells, and a ray is given up or added only where a cell's part has changed. More rays contain the fewer. Each asked cell goes to `asked` by p / probability, and to `seen` the same if its ray arrives.

Within the cell the ray goes to one of the 8 kept places of that direction, picked by what each brings (cos / distance²).

**Close by** (under 16 cm, wholly under 8 cm) the map of a whole cell says too little: the ray goes to the cell's own faces, looks at the body too, and the map's loss is left out.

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
7. **Where it is under 20 px, the pixel casts 16 rays of its own and halves the width.** Without this the bend is seen but the few rays left in the window are too noisy.

**What it buys:** at that foot the worst place falls from 13.4 to 6.4, in the scene's 1080p quarter 14.2 to 6.6, and steps in motion from 2.0 to 1.5. No scene got worse by more than 5 %. **What it costs:** BEND_COST, and the own rays of 2 to 27 % of the pixels.

`dense` = 12 px in place of 20 saves two thirds of those rays and gives back half of the gain. Filtering by rows and then columns, each with its pixel's own width, is as good as the full window (.592 → .618 in the worst scene).

## Rules, each with the fault it cures

- **Cells rest in the body's frame**, not blocks of faces by index: such blocks came out as long slices and changed with every new mesh, and the light jumped. A body without a frame of its own (lava) uses the world.
- **The map asks about blockers within 2 cm, the picture's rays end 2 cm short.** Otherwise a surface that touches the body is asked by nobody or twice.
- **What the body hides of itself comes from the maps alone.** Asked by the picture's rays it boiled.
- **A ray to a place under the horizon says nothing**: neither asked nor seen. Counted as arriving it lit the dark edges of fingers round a coil (worst place 14 → 5).
- **Rays start off the surface, and are aimed from there.** Aimed from the surface itself, slanting faces shaded themselves.
- **Asked and seen are weighed the same**, by channel. Any other quotient changes the light's colour or its sum.
- **The pattern of pixels is 64 × 64.** One of 8 × 8 showed.
- **One share for the whole body is enough.** Eight shares for eight parts gained 1 %, in the swarm too.
- **Near and far go over by distance, not by a switch.** At 16 cm no line shows; with 32 cm a faint ring did, where a cell that has no map of its own opens.

## Shiny surfaces

With a lobe of width α the cut is held under .6 α, and the lobe is widened by half of size² / distance². The lobe's share is kept apart from the matte one: `lasked`, `lseen`. Tested for roughness .3, .45 and .6, metals among them. It takes 2 to 4 times the cells. Smoother surfaces are not this form's: they need rays of their own that follow the mirror.

## Light thrown on

The lit scene lights itself: 22 % of the light in the hollow, 12 % by the stream, 31 % in the room with the fire. [`thrown.py`](thrown.py): resting places, one for each 6 to 20 cm and side of a surface; 256 ways from each, traced once and kept; each frame their first light by about 64 rays, then 8 rounds over the table; a pixel reads the 8 nearest.

| | left out | with places of 6 cm | 12 cm | 20 cm |
|---|---|---|---|---|
| hollow | 11 to 14 | .44 to .49 | .64 to .68 | |
| stream | 4.3 | | | .55 |
| fire | 7 | .11 to .18 | | |

**One form with the measured fill?** Yes, for the most part. Shared: the places, their table of ways, the rounds, and how a pixel reads them. Not shared: the first light (here from the cells above, there from what was measured), and that the glowing body itself stands in the ways and moves, so whether it blocks them must be asked anew each frame. That blocking is the only part whose cost was not measured.

## What the engine must keep

RECORDS

- For a face: emission by frame. For a density (fire): cells of its own grid enter as faces that shine all ways; the maps' rays are weakened by what the density swallows.
- The resting scene's structure and the body's own, as two: rays ask them apart.
- A scene with nothing that glows has no cells. **It must cost nothing:** no pass is recorded, no target allocated. All passes hang on the count of the body's faces, which is known before the frame is recorded; the kernels here with an empty tree were not timed because an engine must not dispatch them.

## Cost

COST

## Where it fails

- **Behind the cracks, at the wall's foot**: a thin line up to 6. The map's 8 kept places stand for a whole cell of 8 cm, and the nearest part of it hides first. 16 places, or maps for cells of 4 cm, halve it at 2 and 4 times the memory.
- **The hollow** (molten bronze in an arch): 6.5 in the worst hundredth, on the floor behind the arch, seen at a grazing angle. The closed form of large cells brings 5 % too much there. A cut at .05 in place of .15 takes a third off, for six times the cells.
- **Fingers 2 cm from a coil**: 5 at 1080p, 8 in a small picture, at their edges.
- **Steps in motion**: the worst hundredth changes by .3 to .8 from frame to frame, on figures in half shadow, against .1 for the exact light with fresh rays. I don't see them in the films. Next to the neon car it is 1.8: there the error is fixed to the car's light and drives along with it.
- **A fire** has a mean error of .25, a light tree .16: the tree's mean is better, its worst place is not (2.8 against 7.1).

## Not proven

- A shutter that is open while the body moves. The cells of one moment are used for the frame.
- Things that move fast between body and surface, beyond the walkers and the hand here.
- Bodies of more than about 130 000 faces, or more than one body: several go into one tree, but each with its own frame needs a tree of trees.
- The sort and the sums of the cells on a card.
- Mirror-like surfaces, glass, light inside skin and smoke.

## What was tried and dropped

17 and 64 balls that follow the shape, each with its true shadow (worst place 9 to 51). A light tree with the same rays and the same filter: its mean is close, its worst places are 13 to 80, and in motion it is 3 to 20 times less steady. Blocks of faces by index. Rays that ask about the body too. Closed forms put right by their own rays. Aiming at a cell's middle. Terms of the first order for a cell's lean. Maps of 12 and 16 directions a side (1 % less bias, 4 times the memory). Maps for cells of 16 cm. Shares by groups.

## Taken from others

- Closed form × (seen / asked): Heitz, Hill, McGuire, *Combining analytic direct illumination and stochastic shadows*, 2018.
- One cut of a tree of lights by place: *Lightcuts* (Walter 2005), and its random forms (Yuksel 2019; Lin, Yuksel 2020). Light trees with bounds of normals: Conty Estevez, Kulla 2018: the rival here.
- Clusters that keep what they send by direction: point-based global illumination (Christensen 2008); there by harmonics, here by a small map that also knows what gets out.
- Squares of normals: SGGX (Heitz and others 2015).
- Numbers that belong to an item, so that a changed weight changes few picks: coordinated Poisson sampling, from statistics.
- A width narrowed until windows agree: Lepski's method, from statistics. Filters by the light's spread and the blockers' distance (Mehta and others 2012) are the usual width above.
- ReSTIR was not used: it lives on the frame before.
- The project's own study of many lamps (`perf/tools/shadows/LAMPS.md` on `c5/lamps-study`).

## Run it

`./setup.sh` once on a Linux machine with Embree, then through [`run.sh`](run.sh) (`GLOW_HOST` names the machine):

```
./run.sh compare.py SCENE [--big X,Y] [--ways places,tree] [--gloss .3,.45,.6]   errors and a sheet of pictures
./run.sh moves.py SCENE TIME [--big X,Y] [--hold]                                steadiness
./run.sh thrown.py SCENE                                                         light thrown on
./run.sh foot.py                                                                 the wall's foot, part by part
./run.sh card_data.py SCENE TIME; card.py DIR SCENE... [--fast]; card_check.py   the card
```

Scenes: `hollow`, `stream`, `screen`, `neon`, `fire`; then `cracks`, `swarm`, `near`, made after the form stood. `places` in [`compare.py`](compare.py) is the form, with its settings.
