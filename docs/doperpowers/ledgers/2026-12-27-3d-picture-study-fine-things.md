# Fine things: a body made of very many thin things

26 to 28 December 2026. Hair, fur, grass, a fir twig, the barbs of a feather, moss and the pile of a carpet are cases of one primitive, which is in the engine as `P.Strands` and
`P.Fur` ([the guide's section](../../authoring.md#hair-fur-grass-a-carpet)). This page says what it is, what was measured and against what, what it opens, and where it ends.

**Before you use it:** strands are drawn on Vulkan with rays alone, so on Linux. On a Mac a film that has some stops at the first frame with them and says `STRANDS_UNSUPPORTED: strands (Lines.strand) are drawn on Vulkan with rays
alone`. And a body keeps its shape: it moves, turns and is scaled with what it is on, but does not follow a skin that bends.

![A rabbit's coat of 300,044 strands on study 17's stage: without it, with it, and its face](2026-12-27-3d-picture-study-fine-things/stage.jpg)

![Moss on a stone, three heads of hair, a rug, a feather, a meadow and a fir twig, none of them tuned](2026-12-27-3d-picture-study-fine-things/places.jpg)

The moss has 260,000 strands, each head 100,000, the rug 500,000, the meadow 690,000 and the twig 9,000.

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

| | the engine's light, of the exact | a square is off by |
|---|---|---|
| a rabbit in brown fur, three lamps | .86 | .50 |
| a head of black hair, two lamps | .93 | .28 |
| the same by its front lamp alone | .86 | .20 |
| blond hair, two lamps | 1.03 | .23 |
| white hair, two lamps | 1.13 | .26 |
| black hair in even light | .98 | .17 |
| white hair on a pale skin, in even light | 1.13 | .20 |
| white hair on a white head, in even light, where all is to be 1 | .94 | .15 |

Bare skin beside them has .94 to 1.00 of the exact light in the lamps' pictures and .86 in the even light's; that is the engine's surfaces, not the strands.

![The rabbit and two heads of hair: the engine's picture on the left, paths through every strand on the right](2026-12-27-3d-picture-study-fine-things/exact.jpg)

The rabbit is the worst, and it says where the method ends: its lit places have .65 of their light and its shaded ones up to 1.5 times theirs, for its coat is two cells deep
([below](#where-its-structure-ends)). To the eye it is a softer rabbit, not a wrong one. Two things were tried against it and left out. What lets a lamp through near a strand could be read from
the 64 single rays instead of the smooth form fitted to them: the rabbit's squares went from .50 to .48, and the black hair's from .28 to .31. And a lamp's shade could go by cells of twice the
size: then the rabbit's squares are off by .58 and the black hair's by .41.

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

What these leave: white hair is about 13 % too bright, black hair in a lamp 7 to 14 % too dark.

## What it costs

The rabbit's 300,044 strands on study 17's stage, 1920 x 1080, eight steps of the shutter, on one L4 with nothing else on its machine: 1,200 MHz asked for, 1,125 the lowest it fell to. What the strands'
own passes take together, in milliseconds, the mean of frames 20 to 31, measured twice and alike to .03. The bars were set before the work began, to find where the time goes.

| | the strands | the bar | the whole frame |
|---|---|---|---|
| far, the rabbit about 50 pixels high | **3.2, misses it** | 2 | 36.6 |
| middle distance, 200 pixels | **4.9, meets it** | 5 | 43.2 |
| close, 1,000 pixels | **10.2, misses it** | 8 | 65.1 (53.5 without the coat) |
| the face fills the picture | 7.4 | | 57.5 |
| close, one step | 8.8 | | 58.2 |
| close, with an undercoat, 599,044 strands | 16.9 | | 71.8 |
| middle distance, with an undercoat | 6.4 | | 44.7 |

Study 17's own strands, the same coat as meshes, took 673 ms close, 36 at middle distance and 24 far away.

Where it goes, close, at middle distance and far away: laying the pieces in their tiles 3.7, 1.2, 1.1; the points' light 1.7, 1.1, .3; sorting the pieces 1.5, .3, 0; the coat's shade on what stands beside it 1.35, .7, .65, and the
sky's .44, .36, .34, of which the copying of whole pictures is .85 at any distance; choosing strands and cells .6, .5, .4; the cells' own light .4, .4, .5.

These are by `052ec106e4`. What came after it changes two numbers in the kernels of such a frame, not their work. A lamp's picture of the coat, which is drawn only in frames where the lamp or the coat moves, now looks at each cell
where it looked at every second one. It took .4 ms before that and hasn't been timed since. An L40S took 2.6 ms close, 1.75 at middle distance and 1.3 far away.

Making a body: the rabbit (350,044 strands of 7 points) 3.10 s alone on palladion-l4, .82 s of it the rays; a head (100,000 strands of 20 points) 4.05 s. It is made once and kept for as long as the
strands and their look are the same, whatever moves. It takes 136 MB of the card for the rabbit, 166 MB for the head, and up to 1.5 GB while it is made.

Its 50 pipelines take 2.4 s to make one after the other where the driver has kept none, the longest .29 s (`engine.strands.body`'s `csFar`; `pld-source-warm each strands` on the machine of an L40S). A film without strands makes none of them.

## Whether it stands still

A film at 960 x 540 with eight steps, against the same film at twice the size brought down, over 13 frames (half a second) of a body that turns by 60 degrees in 2 s. Differences are of the picture as it is
shown, 0 to 1; a tile is 24 pixels wide, and its swing is by how much its mean difference moves over the 13 frames.

| | a pixel, rms | a tile, rms and most | a tile's swing, rms and most | what the picture itself moves in these tiles |
|---|---|---|---|---|
| the rabbit | .020 | .0026, .024 | .0063, .028 | .18, .44 |
| black hair | .030 | .0063, .051 | .0076, .041 | .060, .32 |

The largest are at the outline, where one of the two films has a hair and the other not yet. Drawing fewer and wider strands is not what they come from: with ten times as many drawn (.02 pixels wide
instead of .2) the stage's rabbit differs by .011 a pixel at middle distance and .020 far away, and no tile's swing is above .0009.

## What it opens

- **Mammals, heads of hair, a beard, eyebrows, whiskers, down.** Colour, length and lay come from the skin's own picture, so an artist's painted map is a coat.
- **Meadows and lawns, reeds, a field of wheat**: 600,000 blades from the camera's feet to the horizon are one body, whose cells are flat.
- **Moss, a fir twig, a feather's barbs and barbules, thistles, dandelions, dust.**
- **Carpet, velvet, felt, a wool jumper's fuzz, a brush, a broom, steel wool, cables, optical fibres.** In the last four nothing grows from a skin: `P.Strands(points)` alone.
- **For science**: muscle and nerve fibres, streamlines by the hundred thousand that light and shade each other, polymer chains, needles of a crystal.

## Where its structure ends

- **A body keeps its shape.** It may be moved, turned, scaled and faded at no cost beyond the frame's own. Strands whose rows move are refused by name.
  This is the one limit that matters for the films we want.
- **Its look is made with it.** The kept light depends on colour, roughness, specular and width, so where one of these is animated the body is made again in every frame, for the seconds that it takes.
- **88 cells along the longest side.** Light is told apart by cell, and the rabbit's coat is two cells deep. So its light is softer than the exact one: where a lamp stands behind the rabbit, strands
  just past the edge of the shade still glow, and the lit edge itself has two thirds of its light. With 120 cells a side the squares of 12 pixels are off by .45 instead of .50 and the sum is .91
  instead of .85, for 2.5 times the time and the room of making a body; a head of hair, whose hair is many cells deep, gains next to nothing (.27 instead of .28). A coat thinner than a cell (a
  mouse's on a body a hundred times as long) has its light by the rays that know what is near alone. Two bodies help: a tail, an ear of its own.
- **Two bodies do not shade each other**, nor does one take the other's light.
- **Eight lamps** light a body, those that give it the most. In a scene of more than eight, or with a ball for a lamp, the surfaces' light is worked out another way (`view3d::many_lamps`), and there the
  strands throw no shade on skin and ground and send no light to them; among themselves they do. A lamp's shade is a picture of 128 pixels a side for each body, so beside a rug of 1.2 metres the edge of the pile's shade is lumpy.
- **A lamp among the strands** or close over them looks one way, towards the body's middle. Past what it sees, cells go through the others towards it, so the strands have their shade on every side; ground and
  skin have none there. And a lamp that leaves a thing out (`exclude=`), or stands in a bulb, still has that thing in its way to the strands: all opaque casters are one scene for them.
- **Skin and ground take the strands' light as brightness alone**, not as colour: beside a red carpet a white wall stays white.
- **A strand is round.** A blade of grass near enough to show its face, a ribbon, a leaf is a mesh and `P.Copies`.
- **Vulkan with rays alone.** On a Mac a film with strands is refused by name. So are entity ids and pictures by paths of light (`--light all`), mist in the same frame, and shutters of 3, 5, 6 or
  7 steps, because strands are laid over what is looked up in two views.
- **A clear solid that bends light shows no strands behind it**, as it shows no lines: its rays know meshes. Through a thin pane they are seen.
- **Thinning keeps the mean and not each strand.** Of strands .05 pixels wide a quarter is drawn, four times as wide. A strand's width for that is read at its root and its middle.
- At most 2^22 rows in a frame, and 2^16 in one strand.

## Ready for the 56th landing

Read on `e52f56876c`, which has what the 55th gathered up to `e7b7a616a6` and the lines' glow of `1bbc3a9f1d`; what the branch has after it is this page, the scripts of the stage and, in two test files, which cases a
processor's driver leaves out.

| | |
|---|---|
| build, all targets | done, no errors |
| CTests without a card | 331 of 332. `pld_overlay2d_check_script_test` failed once, a shell test beside 31 others; alone it passes, and nothing of this branch is in it |
| Python | 32,629 passed, none failed |
| GPU tests on Mesa's processor driver (strands, lines and their glow, forms, views, neighbours, materials, frames of the sky, seven of view3d's) | 304 of 308. The other four are strands' own, which that driver did not end in ten minutes. The seven cases that make two bodies or a large one are left to cards since; the nine others of strands and their body end well there, on a busy machine too |
| on cards (L4 and L40S): strands 11, their body 5, one strand's light 4, lines 44, glow 16, forms 1, views 27, neighbours 9 | all passed on both |
| materials, on an L40S | all 69 passed, in two runs: in the first other jobs had filled the card's memory, which refused 18 of them; they passed when it was free. Beside another machine's build the suite needs `PALLADION_SHADERC` |
| older films, before and after the branch: 27 scenes, a frame of each at 640 x 360, sharp and with a shutter of 180 degrees, on the processor's driver | all 54 the same bytes; `package_test` holds that a film without strands makes none of their kernels |

Not read: anything on a Mac, where strands are refused; `tools/gate`; and the times above are of `052ec106e4`, not of this head.

## Next steps

In the order in which I would take them.

1. **The branch goes into the 56th landing.** Merge `c12/fine-things` once, onto what the 55th has brought to `main`: they meet in some 21 files, most of them where lines, their glow and the cards' light are laid over the
   shutter's picture (`today.cpp`, `lines_tiles.cpp`, `lined.slang`, `source/src/package.cpp`). `Lines.strand`, `scale_tilt` and `ground` are 18, 19 and 20 and are kept for this; the schema's fingerprint is made anew. Then its
   suites once, on a card too. The price of close and of far, whose bars it misses, comes after: step 7 is the first cure, and would not reach either bar alone; close, laying and sorting the pieces are half of all.
2. **Strands that go with a skin.** The body stays the one of the coat at rest. For each frame a second grid of cells is made from about an eighth of the posed strands (they are an even thinning
   already), and each cell at rest gets a place and a turn from the moments of its strands at rest and posed. Answers and light stay with the cells at rest, and the lamps are turned back for each. I
   expect 1.5 to 2 ms for a moving body, which is a guess. First pictures: study 17's hopping rabbit, then a head of long hair for the study of people. It needs a second column for the rows at rest.
3. **Hand-over between strands and blades.** `docs/doperpowers/specs/2026-12-28-copies-with-forms-of-their-own.md` has forms by distance for copies: a blade under about 2 pixels is a strand's.
4. **More cells where a coat is thin.** The answers are kept for the cells that have strands alone; the pictures they are read from are whole cubes. Bricks of 8 cells, only where strands are, would
   give a coat like the rabbit's four times the cells across its depth for about the room it takes now.
5. **Skin under a coat need not be lit.** The engine lights every pixel of the rabbit's skin before the coat hides it.
6. **Shade between bodies**, strands' colour on skin and ground, and their shade there from more than eight lamps, from balls and from a lamp that stands among them; and a scene of casters for each group of lamps, as the
   surfaces have it, for what a lamp leaves out.
7. **`engine.strands.shares` and `.around` write in place**: each copies whole pictures now, .85 ms together at any distance.
8. The undercoat as study 17's default, at the price above.
9. `P.Create` of strands (they grow), copies of a body, strands of which a part shows.

## Where things are

`shaders/strands/` and `cpp/render/strands/` (the nodes), `shaders/light/strand.slang` (one strand's light), `python/palladion/three_d/{strands,fur}.py` (the author's side), `cpp/render/source/tests/strands_test.cpp` and
`cpp/render/strands/tests/body_gpu_test.cpp` (what is held to energy and to rays), `spikes/fine-things/` (the study's trial on slangpy, the exact comparisons and the scenes of `places.py`).

The rabbit's stage is `spikes/fine-things/stage/`: `pack.sh` makes the seven films that `packages` names, `times.sh` times them on a card alone (`perf/tools/hold_clocks.sh` holds its clock). What they read, 171 MB, is
not in the repository: study 17's rabbit, its texture and the strands as they were timed, on the MacBook in `~/.local/share/fine-things/stage/made`, with the heads in `../people`, the first trial's coats in `../data` and
the logs of every measurement in `../figures.tar.gz`.
