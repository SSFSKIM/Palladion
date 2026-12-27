# Fine things: a body made of very many thin things

Study for the 3D picture, begun 26 December 2026. Hair, fur, grass, a fir twig, the barbs of feathers, moss and the fuzz of cloth are
cases of one primitive. Its files are `shaders/light/strand.slang` (one strand's light) and `spikes/fine-things/` (the body, as a trial
on slangpy). Every number here was measured on NVIDIA L4 cards that others used at the same time, unless it says otherwise.

## What it is

A body is **strands**: rows of points with a width, a colour at each end and a seed. They stand in a random order, so the first part of
them is always an even thinning of all. Everything else is worked out from them, and all of it lies in the body's own space and moves
with it. It is one structure, not two (the brief's steps 2 and 3): the strands say where the detail is, the cells say what the light
does in the depth, and what is drawn is always strands, however far away.

1. **The body once.** Cells hold how much of the strands there is by direction (six numbers), their colour, and which way their tips lie.
   And every point of a strand keeps what is **near** it, found by 48 short rays: a number and a way (four small numbers) that say how
   much of the light from any direction comes through the next two cells. A second fit of the same form says what the cells believe about
   that place; where the two differ (at the outside of a coat, beside a gap), the cells' light is put right by their ratio.
2. **The light, when lamps or the body change against each other.** For each lamp a cell holds what arrives of the lamp itself, and what
   has come round from strand to strand. A strand scatters light on the cone on which it came, so the second is kept as lying about that
   cone: how much by colour, from which side, how far spread (eight numbers). Rounds of asking from cell to cell find it, from large
   cells to small. Solids in the body take part. The sky, and measured light, is the same with no cone.
3. **The picture, each frame.** The strands that are drawn are the first of the row, as few as make one about a third to a half of a
   pixel wide, and each is as much wider as it stands for others. Light is worked out for each **point of a strand**, not for each pixel:
   the lamp's lobes by Chiang's model through what is near, plus the cells' part. The pieces go into tiles of 8 pixels, are put in order
   by distance, and each pixel lays them one behind the other by the exact share of it that each covers, until it is full.

## One strand's light

Chiang's four parts, as the page of the light has them. What a strand as a whole sends (over its width) needs one table for a roughness
and tilt, by the turn and the eye's angle, without a dimension for colour: each part has one mean way through the strand, so its colour is
`e^(-loss * way)`. Proved on the card against `Hair` of the exact renderer (`cpp/render/light/tests/strand_gpu_test.cpp`):

| | worst error, as a share of the part's peak |
|---|---|
| at one place across the strand, 288,000 pairs, roughness .045 to 1 | 2.4e-5 (2.4e-3 of parts that carry less than a hundredth of the light) |
| a strand as a whole, white | 4.6e-4 off the outside, 8e-5 through, 7.5e-5 the second glint, 1e-3 the rest |
| a strand as a whole, any colour, of the white peak | 8.1e-4 through, 2.3e-3 the second glint |
| a white strand sends back 1 | 6e-6 |

A lamp with a size is one way, with the lobes spread by its size: against 16 places on it the sum differs by 1.5% on the rabbit and by
less than 1% on the heads.

## The body's light against the exact picture

Paths through every strand and solid, against the cells, 540 pixels high, in squares of 12 pixels, 160 cells along the body:

| | first light: sum, rms | all light: sum, rms |
|---|---|---|
| study 17's rabbit | .92, .21 | 1.06, .34 |
| black hair on a head | .98, .12 | .97, .10 |
| white hair on a head | .99, .12 | .92, .22 |
| a blond lock | 1.00, .50 | 1.14, .22 |

With 80 cells along the body, an eighth of the work, the sums stay within 4% of these and the rms grows by up to .1.

![Left the exact picture by paths, right the cells and the tiles](2026-12-27-3d-picture-study-fine-things/first.jpg)

Left: paths (12 s on an L4, white hair still with noise). Right: the cells and the tiles.

### The engine's body against exact light

`engine.strands.body`, 80 cells along the body, against paths through the strands themselves: for one of the 48 ways of each of some 2,000 cells, the mean over places on
the strands there (`go_answers_exact.py`). The first number is how far the engine's sum is from the exact one, the second the correlation over single cells and ways.

| | light that has come round | the light itself |
|---|---|---|
| a ball with brown fur all over (red, green, blue), away from its ground | +8%, +11%, +17%; .98 | -5%; .99 |
| the same beside its ground | +12%, +5%, 0%; .98 | -11%; .94 |
| white fur without ground | +7%; .93 | -16%; .93 |
| a blond lock | +12%, +16%, +15%; .95 | -9%; .96 |

What does not come by itself has gone round, so the two make up for each other: white fur has 1.013 of the light where the exact sum is 1.012. Skin sends a seventh to
half more than it should, the paler the more. The rays that find what is near a point agree with the study's (`go_near_exact.py`, a head of black hair): .2187 and .2185 of
the ways are open.

Made once for a body, alone on palladion-l4: the rabbit's second coat (350,044 strands of 7 points, 91,450 cells) takes 3.10 s, of which .82 s are the rays; a head (100,000
strands of 20 points, 156,330 cells) 4.05 s and .99 s.

## What a picture costs

At 1920 x 1080, the coat over half of the picture: 1.39 million points, 1.55 million pieces in tiles.

| | points and their light | pieces in tiles | order | tiles | all |
|---|---|---|---|---|---|
| rabbit, near (1080 high) | 5.6 ms | .26 | .69 | 2.1 | 6.7 to 8.0 ms |
| rabbit, 270 high, a strand .5 px | 2.1 | .08 | .22 | 1.5 | 3.9 ms |
| black head, 270 high, .5 px | 2.0 | .04 | .10 | .5 | 2.6 ms |
| rabbit, 90 high, .5 px | .5 | .04 | .09 | 2.2 | 2.9 ms |

