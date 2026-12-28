# Fine things: a body made of very many thin things

26 to 28 December 2026. Hair, fur, grass, a fir twig, the barbs of a feather, moss and the pile of a carpet are cases of one primitive, which is in the engine as `P.Strands` and
`P.Fur` ([the guide's section](../../authoring.md#hair-fur-grass-a-carpet)). This page says what it is, what was measured and against what, what it opens, and where it ends.

@@PICTURES

## What it is

A **body** is strands: rows of points with a width and a colour. They stand in no order, so the first part of them is always an even thinning of all. Everything else follows from
the strands, and lies in the body's own space, so a body that is moved or turned keeps it. It is one structure from close by to far away: strands say where the detail is, cells say
what light does in the depth, and what is drawn is always strands.

1. **Once for a body** (`engine.strands.body`, 3 to 4 s on an L4, kept). Cells, 88 along the longest side, hold how much of the strands there is by direction, their colour, which way
   their tips lie, and what is solid under them. Every point of a strand keeps what is near it: how much of the light from any direction comes through the next two cells, found by
   short rays. And every cell keeps its **answers**: what a light of 1 from each of 48 directions becomes there once it has gone round from strand to strand until nothing more comes.
   So no frame solves anything, whatever its lamps do.
2. **For each frame, the light** (`engine.strands`). Of the cells that somebody sees: each lamp and the sky mix the answers of the directions they come from. How much of a lamp's own light
   reaches a cell is read from a picture taken from the lamp (`engine.strands.shade`), which is kept while lamps and body stand still, and from two or four rays past the other things of the scene.
3. **For each frame, the strands.** Of thin strands only so many are drawn as are .2 pixels wide together, each wider by what it stands for, and each by as few of its rows
   as a picture tells from all of them. Light is worked out for each point of a strand: the lobes of Chiang's model, through what is near, and the light of the cells.
4. **The picture** (`engine.strands.tiles`, `.drawn`). Pieces go into tiles of 8 pixels, are put in order by distance there, and each pixel lays them one behind the other, by the exact share
   of it that each covers in each quarter of the shutter, until it is full.
5. **What stands beside them** (`engine.strands.shares`, `.around`). Skin and ground have the strands' shade, the light that comes through, and what the strands send on.

A frame without strands has none of these nodes, and a film without them doesn't compile their kernels (`source::add_strands`).

## For the design page, in short

A coat is not drawn as shells, cards or a volume. It is strands at every distance, and only their number changes. What light does among them is solved once for the body, for a light from any
direction, and a frame reads it. That is why the lamp may move for nothing, why a coat far away is the cheapest, and why the solution can be compared with paths through the same
strands. The price is that a body has to keep its shape. The four kernels that a frame spends its time in are the tiles' laying, the points' light, and the two copies of whole pictures for
what stands beside the coat.

## One strand's light

The model is Chiang's, as the exact renderer has it. What a strand as a whole sends needs one table for a roughness and a tilt, without a dimension for colour, since each part has one mean way
through the strand. Against `Hair` of the exact renderer, on the card (`cpp/render/light/tests/strand_gpu_test.cpp`):

| | worst error, as a share of the part's peak |
|---|---|
| at one place across the strand, 288,000 pairs, roughness .045 to 1 | 2.4e-5 (2.4e-3 of parts that carry less than a hundredth of the light) |
| a strand as a whole, white | 4.6e-4 off the outside, 8e-5 through, 7.5e-5 the second glint, 1e-3 the rest |
| a strand as a whole, any colour, of the white peak | 8.1e-4 through, 2.3e-3 the second glint |
| a white strand sends back 1 | 6e-6 |

## The light in a coat against exact paths

The engine's own pictures against paths followed through every strand and solid (`go_engine.py`), in squares of 12 pixels: how much light there is in all, and how far a square is off.

@@EXACT

What a cell answers, against paths through the strands themselves, for one of the 48 directions of each of some 2,000 cells (`go_answers_exact.py`). The first number is how far the sum is from the exact
one, the second the correlation over single cells and directions.

| | light that has come round | the light itself |
|---|---|---|
| a ball with brown fur (red, green, blue), away from its ground | +8 %, +11 %, +17 %; .98 | -5 %; .99 |
| the same beside its ground | +12 %, +5 %, 0 %; .98 | -11 %; .94 |
| white fur without ground | +7 %; .93 | -16 %; .93 |
| a blond lock | +12 %, +16 %, +15 %; .95 | -9 %; .96 |

What does not come by itself has gone round, so the two make up for each other: white fur has 1.013 of the light where the exact sum is 1.012. The rays that find what is near a point agree with the
study's (`go_near_exact.py`, a head of black hair): .2187 and .2185 of the directions are open.

What these leave: white and blond hair is 10 to 15 % too bright. Black hair, whose picture is nearly all glints, is right to 4 % in single lamps, and 13 % too dark in one that stands behind it.

## What it costs

@@TIMES

Making a body: the rabbit (350,044 strands of 7 points) 3.10 s alone on palladion-l4, .82 s of it the rays; a head (100,000 strands of 20 points) 4.05 s. It is made once and kept for as long as the
strands and their look are the same, whatever moves. It takes 136 MB of the card for the rabbit, 166 MB for the head, and up to 1.5 GB while it is made.

@@COMPILE

## Whether it stands still

@@STEADY

## What it opens

- **Mammals, heads of hair, a beard, eyebrows, whiskers, down.** Colour, length and lay come from the skin's own picture, so an artist's painted map is a coat.
- **Meadows and lawns, reeds, a field of wheat**: 600,000 blades from the camera's feet to the horizon are one body, whose cells are flat.
- **Moss, a fir twig, a feather's barbs and barbules, thistles, dandelions, dust.**
- **Carpet, velvet, felt, a wool jumper's fuzz, a brush, a broom, steel wool, cables, optical fibres.** In the last four nothing grows from a skin: `P.Strands(points)` alone.
- **For science**: muscle and nerve fibres, streamlines by the hundred thousand that light and shade each other, polymer chains, needles of a crystal.

## Where its structure ends

- **A body keeps its shape.** It may be moved, turned and scaled, and its look may change, each at no cost beyond the frame's own. Strands whose rows move are refused by name.
  This is the one limit that matters for the films we want.
- **88 cells along the longest side.** Light is told apart by cell, so a body whose coat is thinner than about a cell (a mouse's coat on a body a hundred times as long) has its light by the rays
  that know what is near, not by the cells. Two bodies help: a tail, an ear of its own.
- **Two bodies do not shade each other**, nor does one take the other's light.
- **Eight lamps** light a body, those that give it the most.
- **Skin and ground take the strands' light as brightness alone**, not as colour: beside a red carpet a white wall stays white.
- **A strand is round.** A blade of grass near enough to show its face, a ribbon, a leaf is a mesh and `P.Copies`.
- **Vulkan with rays alone.** On a Mac a film with strands is refused by name. So are entity ids and pictures by paths of light (`--light all`), mist in the same frame, and shutters of 3, 5, 6 or
  7 steps, because strands are laid over what is looked up in two views.
- **Thinning keeps the mean and not each strand.** Of strands .05 pixels wide a quarter is drawn, four times as wide. A strand's width for that is read at its root and its middle.
- At most 2^22 rows in a frame.

## Next steps

In the order in which I would take them.

1. **Strands that go with a skin.** The body stays the one of the coat at rest. For each frame a second grid of cells is made from about an eighth of the posed strands (they are an even thinning
   already), and each cell at rest gets a place and a turn from the moments of its strands at rest and posed. Answers and light stay with the cells at rest, and the lamps are turned back for each. I
   expect 1.5 to 2 ms for a moving body, which is a guess. First pictures: study 17's hopping rabbit, then a head of long hair for the study of people. It needs a second column for the rows at rest.
2. **Hand-over between strands and blades.** `docs/doperpowers/specs/2026-12-28-copies-with-forms-of-their-own.md` has forms by distance for copies: a blade under about 2 pixels is a strand's.
3. **Skin under a coat need not be lit.** The engine lights every pixel of the rabbit's skin before the coat hides it.
4. **Shade between bodies**, and strands' colour on skin and ground.
5. **`engine.strands.shares` and `.around` write in place**: each copies whole pictures now, about .5 ms of a frame far away.
6. The undercoat as study 17's default, at the price above.
7. `P.Create` of strands (they grow), copies of a body, strands of which a part shows.

## Where things are

`shaders/strands/` and `cpp/render/strands/` (the nodes), `shaders/light/strand.slang` (one strand's light), `python/palladion/three_d/{strands,fur}.py` (the author's side), `cpp/render/source/tests/strands_test.cpp` and
`cpp/render/strands/tests/body_gpu_test.cpp` (what is held to energy and to rays), `spikes/fine-things/` (the study's trial on slangpy, the exact comparisons and the scenes of `places.py`).
