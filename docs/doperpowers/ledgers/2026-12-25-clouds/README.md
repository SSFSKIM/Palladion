# Clouds: what they are made of, and light in them

> Study of `C12-densities`, 2026-12-25, for [light and mist in the air](../../specs/2026-12-24-c12-densities-design.md). `clouds.cpp` beside this page is all of it: a walk as the GPU does it, and a path tracer that follows each ray of light to its end, over one and the same cloud. Build with `clang++ -O3 -march=native -ffast-math -std=c++23`; `clouds ref <scene> out.bin 480 6000` traces, `clouds walk <scene> out.bin 480 4` walks, `clouds cmp out.ppm ref.bin walk.bin` compares. Judged beside photographs of NASA's (KSC-2014-3582 for a sun behind clouds, KSC-00pp0888 for one in front).

## The form

- **Depth below the balls' common surface, in metres,** and not a sum of soft balls: billows are eaten into it to a depth that goes with their own size, whatever the balls' size. With a sum that is full at once under the surface the noise only scratched a thin skin, and one saw balls.
- Two looks into one tile of noise (128 a side, round lumps by the square of the distance to the nearest point, three octaves; and the same swirled, for torn threads): billows of the largest size eat .8 of it, those 6.13 times finer .16, and it comes to its whole thickness over .08.
- **A billow has to be thick for light** (optical depth 10 to 30), else a cloud is fog with a soft outline. .2 a metre for a cloud of 1 km with billows of 110 m.
- What is finer than a pixel fades to its mean *and* makes the edge softer by .13 of its depth. With the mean alone the cover at edges was off by .09 to .34, so a cloud would shrink as the camera goes back; now by .02 or less, also at three times the pixel.

## The light

Droplets throw light nearly straight on (mean cosine .84). What is right, and what each part is for, as rms in codes of 255 against traced paths:

1. *Few throws, from the sun to the eye:* by the optical depth `t` on both ways together and the angle, a table once and for all: the moments of the droplet's lobe, each left by `exp(−t (1 − m))`, and every path counted once (`1 / t`). It is exact looking into the sun and for one throw. With the way to the sun alone in it a cloud lit from the side was 20 codes off; with both 11.
2. *Many throws:* as light that each throw sends anywhere, with throws `1 − .84` as frequent. A grid of twice the cell of the shape's.
3. *How that light gets about:* it spreads as heat does, on a grid half as fine; then each place looks round along 14 lines, three times over. Spread alone is 10 codes off and flat, since near a surface light comes from what one sees; one look 5.9, two 4.0 (with a lobe that sends light anywhere, where nothing else is left to be wrong). This gives the billows their relief.
4. *A colour that isn't white* takes light at every throw, by channel; a table for white serves with a factor.

| Scene | rms | mean | 99 of 100 under |
|---|---|---|---|
| heap cloud of 1 km, sun behind it | 6.3 | −2.6 | 17.5 |
| the same, sun from the side | 5.9 | −.9 | 16.4 |
| the same, sun in front | 5.8 | −1.2 | 15.3 |
| the same, sun 4 degrees up, dusk | 6.5 | 2 | 21.9 |
| a deck of clouds from just above it, low sun ahead | 8.0 | −1 | 23.4 |
| a storm 40 km wide with an anvil, from 60 km | 9.7 | 2.5 | 32.6 |
| a small cloud of four balls, as in a cartoon | 7 to 9 | −1 | 22 |
| dark smoke that rises and leans | 6.4 | −.5 | 18.7 |

Only the first was looked at while the parts were chosen; the last four were written when the form stood, and drawn as they came. The structure is the traced picture's in all of them.

What it takes: the grid of light half as fine (3 cells a side in place of 2) costs 2 to 4 codes; the spread on a grid half as fine and three looks .7 in place of the full one and two; 10 directions in place of 14 .5. Steps of a pixel's width or of the finest noise's texel: four times finer changes nothing (.1). Five looks toward the sun close by, then the grid: 20 change nothing. A deck of clouds from close by asks 120 steps a line, everything else 5 to 20.

## The form, and the light in it, a second time (evening)

`forms.cpp` with `kinds.h` takes `clouds.cpp` further; it is built into the engine (`shaders/view3d/cloud*.slang`). Commands: `forms walk|ref <scene> out.bin <width> <paths>`, scenes `fair`, `tower`, `cb`, each by `SEED`; `pic`, `cmp` as before.

**Form.** What gave a cloud away was that between its balls and its billows nothing had a size. Now there are nine sizes, each about half of the one before:

- *A list of balls*, by rules from a kind, a width, a height and a seed: turrets that rise from one base, each a stack of balls with bulges on it. A ball also says how flat it is, how much lumps eat it, how torn and how thin it is, and whether it belongs to a sheet that the wind draws out.
- *In the grid*, once for a form: the balls' common surface, moved in and out by the noise with lumps of a tenth to a sixth of the cloud's width and their halves and quarters; less where it faces down and where it has stopped growing (the same noise, five times as wide), and torn there; cut at one height, a little ragged and with its rim rounded. In a sheet the noise is drawn out seven times along the wind.
- *In the walk*: billows a fifth of those lumps, with their halves and quarters, and the same six times finer.

A grid of 160 cells along its longest side shows it as well as one of 256.

**Light.** With so many furrows the light of the first study was wrong in a way that took the drama out: a cloud's shaded side got sunlight. It had gone round through the air: the spread from cell to cell let empty cells hand light on. Now light spreads from cell to cell in mist alone; from one side of a furrow to the other it goes on straight lines, which are told apart from the first by the air they have crossed; and what leaves a cell is what reaches the first air. Two or three turns of both are enough. An evenly lit white cloud is again as bright as its sky (1.000 of it on the mean; the form that let light end at a line's last hundredth had .64 deep inside: a white cloud loses nothing, so a small leak drains all of it).

Three clouds against paths traced to the end, 480 px wide, blocks of 4 x 4, codes of 255, rms (99 of 100):

| | tower | fair weather | storm |
|---|---|---|---|
| sun alone, first form | 17.1 (42) | 13.8 (40) | 25.2 (61) |
| sun alone, now | 9.7 (31) | 11.5 (36) | 19.6 (55) |
| daylight, now, the spread on a grid half as fine, two looks | 5.4 (16) | 5.6 (16) | 10.1 (25) |

(The paths of the first study's table ended by lot after 400 throws, with a weight that grows without end: right on the mean, but with specks. They go on to 20,000 now.) What is left in the storm is the anvil's shadow on the tower: light that has been thrown forward in the anvil has spread by the time it gets there, and here it hasn't.

**Steps.** The grid says below nothing too how far it is to the form, and inside how far to where it is full; the walk goes a third of that. With steps three times as long as the finest thing that is seen, and one look toward the sun in place of five, against a walk of half that thing with twelve looks:

| 960 px, the cloud over the whole picture | places a line | looks into the noise | rms | 99 of 100 |
|---|---|---|---|---|
| fair weather, as the engine walks now | 621 | 240 | .2 | .7 |
| fair weather, now | 67 | 42 | .5 | 1.6 |
| tower, as the engine walks now | 160 | 58 | .2 | .9 |
| tower, now | 30 | 13 | .7 | 2.4 |

## 2026-12-26: denser mist, and light that gets everywhere

The heap of the day before was too soft and too grey beside photographs. Traced to the end it was just as soft, so neither the walk nor the cells of its light were at fault: its billows had an optical depth of 8, and light goes in for about 6 before it is thrown any way. With 32 and more they are heads with edges, white where the sun falls.

At that density the light was wrong by much. In an even sky a white cloud has to have the sky's own light everywhere; it had 0.45 of it inside, since what crosses a furrow came back a little more with each round (each took 0.6 of what was still missing). The first round now takes the other side of a furrow to be as light as this one: only what leaves the cloud for good is lost, and the later rounds correct where the two sides differ. Inside: 1.00 to 1.01. In the engine, whose few rounds don't reach the middle of a large cloud, three grids do it from coarse to fine.

Codes of 255 against paths traced to the end (480 px, 1,500 paths a pixel, blocks of 4 pixels), sun from the side:

| | a heap | a tower |
|---|---|---|
| before | 9.4 | 9.3 |
| the first round even (study) | 6.6 | 4.9 |
| and places' light no farther than a cell where it is thin | 5.8 | 4.7 |
| the engine, two looks round | 6.2 | 5.3 |
| the engine, one look round (kept) | 6.7 | 5.8 |

What didn't help: an exact look towards the sun over 1.5 cells (0.1), adding to the light that is thrown about what the fine look says beyond the coarse one (0.0), a look round on the coarse grid first (worse by 0.2).

Times on an L4 at 1080p, medians of 12 rounds, in ms, the day before and now (`light`: once for each change of the sun, the sky or a place; its cells are now half as long where a frame's clouds are few):

| | form | light | walk |
|---|---|---|---|
| a heap over the whole picture | 1.35 to 0.47 | 2.60 to 3.90 | 10.7 to 6.0 |
| the same at half size | 1.33 to 0.47 | 2.58 to 3.87 | 3.10 to 1.80 |
| a tower, half | 4.27 to 1.57 | 5.03 to 8.83 | 1.97 to 1.58 |
| a storm, half | 11.1 to 3.07 | 6.04 to 6.81 | 1.64 to 1.29 |
| 20 heaps, half | 28.9 to 9.46 | 49.1 to 11.6 | 4.43 to 2.71 |

The forms ask the balls at every other corner of the cells; the light leaves out empty cells with nothing beside them and those that no way leads out of, crosses gaps in one step and stops where no sun is seen. The card didn't hold its clocks (1,245 MHz at the lowest, by its 72 W).

## 2026-12-26, later: what makes one look real

Judged by fresh eyes that didn't know which of 18 pictures were ours (nine clouds of the engine's, nine crops of photographs, one size and one compression, order by lot). Each judge named what gave the clouds away, and that was mended:

| what the judge saw | what it was | what was done |
|---|---|---|
| crumbs along the outline, and nothing in the body | heads of all sizes added up along the first surface | each size is put on the surface that the one before made (`cloudGrow`) |
| the same edge all round; "a round lobe out of focus" | an edge that had stopped growing was smooth and wide | it dries out: holes as deep as the edge is wide, at two sizes, pulled about by eddies |
| bare walls below a fringed cap, towers like a vase | heads were lower wherever a side leaned over, and stacks got wider upward | lower only at the base; stacks get wider downward; a head's height by what it stands on, size by size |
| a belly instead of a base, with a bright rim | a base rounded over a third of a head; the page's light behind an edge taken from right behind it | flat, dark, a little ragged; the light that is thrown forward comes from round about |
| a small cloud like cotton, or like clay | too thin, too soft (an optical depth of 250 over its width) | 400, and an edge of .07 of a head |
| an anvil like a wing | one smooth wedge | eleven strands of uneven length that bend, torn into threads |
| an anvil "like motion blur", joined to the tower like a wedge stuck on | the strands: a real one is a single flat body | the tower opens like the mouth of a horn into one sheet, flat above, longer down the wind, thick and lumpy at its rim against the wind, with threads at its far end alone |
| one size of bump along the whole outline | every dome has the same heads on it | noise many heads wide says which domes are bare and which are all small heads (`cloudBusy`) |

*The third judge,* shown the nine beside nine photographs in one size, told all nine (74 to 98 % sure). Asked what an ordinary viewer would say who sees each for three seconds: four pass, two pass "but feel painted", and the three storms did not. The last two rows of the table are what came of it.

The rim was measured: with the sun out, the walk against paths traced to the end (320 px, 300 paths, sky brighter than the ground), 99 of 100 blocks were within 15.9 codes seen from below and 18.6 from above. With .6 of the light behind an edge taken from round about (the sky's mean and first moment): 10.6 and 12.

Against traced paths, the shapes of today at a side sun (400 px, 400 to 500 paths, so some of it is noise): a heap 9.8, a tower 9.9 codes RMS over the cloud, mean -5 and -6: the parts beside the lit ones are a little too dark, by up to some 25 codes in patches. Side by side the walked one has a little more contrast; nobody would call either the wrong one. Shorter cells of light make it less (a heap's are as long as its form's, a tower's twice); that is the next gain.

A cloud that grows was looked at as a film of 10 s, 30 frames a second: no frame changes more than those beside it (but for the video's own key frames), and heads go up with what carries them.

**Kinds are functions of the script since then.** The same balls, bit for bit within 3e-6 of the cloud's width, come from `python/palladion/three_d/clouds.py` as came from the engine's own code before, for three kinds, three seeds and four ages, at 1 to 3 ms a cloud. So the engine's part is what every billowing thing shares, and a storm's sheet was drawn anew in minutes without a build.

**Tried on what nobody had tuned for** (2026-12-26): five storms by seeds and suns not seen before, all of which read as storms; and five shapes of an author's own, each a function of 5 to 20 lines, drawn once and not changed: a plume of dark smoke bent by the wind, a mushroom with dust round its foot, a ring, a chimney whose puffs are a formula of the row and the time (160 rows, the heads go up with the smoke), and 300 particles of a burst by samples. The first four look like what they are meant to be at once. *The burst doesn't yet:* where neighbours fly far apart, the way that the heads have come differs too much from one to the next, and they are drawn out into fibres between them. It wants heads that are made anew as they go (two sets that take turns), or only as much of the way as neighbours share.

**Clouds before other things than the sky** (2026-12-26). Every picture so far had nothing behind its clouds but the page. A works with two smoking chimneys, a wall of stripes with posts in a cloud, and fields seen from above showed three faults at once, none of which a cloud in a bare sky can show:

- *A pale blue rim* wherever a hill, a wall or the ground stood behind: what an edge throws forward was added as the page's colour. The edge now lets that light through instead, whatever it comes from (the design's "What shows through a cloud's thin edge"). Against the traced paths of the four pictures above nothing changes: 9.8, 9.9, and 10.5 and 11.7 for 99 of 100 at the rim, where it was 9.8, 9.9, 10.6 and 12. With a quarter or all of `t` in place of the half: 10.9 to 13.3, and 10.4 to 12.
- *A level line across the smoke in a haze:* the haze asked at two places how much of the cloud lay before it, and one of the two went from before the cloud to behind it all at once. A layer now asks all eight places of a walked body for what lies before, in and behind it.
- *Smoke drawn out like hair:* a column of the author's that said how far each puff had come. Without it, as an author writes it at first, the same smoke looks right: the pattern stands and the puffs go through it.
- *Behind and before at once.* What a glow or a haze loses to a cloud in it was first asked of the mist and of each cloud by itself, and the parts multiplied. But the cloud hides the far part of the glow, which is the part that the mist had dimmed most. The mist now changes how the glow counts along the way, and of clouds that are walked apart (one that fades beside one that doesn't) the nearer hides its part of what the other would have hidden.

And three that the time lapse showed, whose clouds grow: *a needle* on a heap's top and tops cut flat, since the heads had less room in the grid than they reach (`Cloud::reach` is what every bound is made of now, and a form is nothing at its grid's sides); *a ghost column* over a storm that comes up, whose horn and sheet stood at their full height before the tower was there (they come up inside it); and, of balls much higher than wide, tops outside the box.

Times on an L4 held at 1,200 MHz, 1080p, six rounds, in ms (`form` and `light`: once for each change; `walk` and `resolve` each frame), at 81c2a5b624, before several walks could be read in any order. At up to 50 W, 43 W in the middle:

| | form | light | walk | resolve |
|---|---|---|---|---|
| a heap over the whole picture | 3.8 | 16.5 | 32.6 | .62 |
| the same at half size | 3.8 | 16.5 | 9.3 | .60 |
| a tower, half | 2.9 | 13.7 | 4.4 | .58 |
| a storm, half | kept | 9.9 | 3.2 | .46 |
| 20 heaps, half | 45 | 20.0 | 10.7 | .56 |
| soft balls over the whole picture | .02 | none | 10.2 | .65 |
| the same, half | .02 | none | 2.6 | .61 |
| that, half, in a haze | .02 | none | 2.6 | 1.75 |
| that, half, 24 lamps in a haze | .02 | none | 2.6 | 3.08 |
| no cloud: a haze; a glow in a haze; 8 glows | none | none | none | .51; .78; 1.17 |

Frames without a cloud pay for the code that reads one: a haze was .47 before there were bodies, 8 glows 1.06. The kernels that have air in them grow by it too (the lit one from 1,632 to 2,024 kB of SPIR-V), so a driver that meets them for the first time compiles for longer. A form of each without bodies, as there is one without air, takes both back: that is the next thing here.

## 2026-12-27: forms by a pipeline's constants, a cloud's shadow, and clouds under the clear sky

**Kernels leave out what a tile's air hasn't.** The kernels that ask the air fix a constant when their pipeline is made (`kAirBodies`): one form for tiles with clouds, one for tiles with haze and lights alone, beside the one without air. The driver's figures for one still in a haze with a cone and words, first compile, no cache (L4, `PALLADION_GPU_FIGURES=1`):

| | made in | registers | binary |
|---|---|---|---|
| the lit resolve by tiles, without bodies / with | 8.8 s / 24.9 s | 128 / 168 | 618 kB / 1,164 kB |
| the cards' fragments, without / with; the 52nd's one form | 1.7 s / 3.2 s; - | 128 / 168; 168 | 185 kB / 244 kB; 330 kB |
| the folds of long lists (128, parallel), without / with | 1.6 s / 5.0 s | 96 / 168 | 142 kB / 267 kB |

A frame without a cloud makes the first alone, and nobody waits for the second before a cloud comes.

**A cloud's shadow** is a picture of the cloud from each lamp, of how much is lost a quarter, half, three quarters and all of the way through it (`cloud_shade.slang`), and multiplies the shares of light that the solids' shadows leave (`shaders/shadows/clouds.slang`), for up to eight lamps by threes and for more, or for balls of light, by their tiles' table: there a lamp may be open, named, one of several on the last name, or known by blocks of 4 x 4 pixels, and each of the four takes it. The test (`cpp/render/shadows/tests/clouds_gpu_test.cpp`) holds it to lines through the cloud to 48 points of the lamp.

**Judged once more** (nine clouds under `P.ClearSky`, suns from 55 degrees up to 2 below, seeds nobody had looked at, among nine photographs; `films/hours.py` beside the data of this study): all nine told, two of them (a heap at 48 and one at 24 degrees) said to pass in a film. Whiteness and shaded sides are right now. What gives them away, the greatest first: one hard outline all round, where a real one is hard where it grows and torn into veils where it dies; a base cut like a plate; one cone with one size of bumps; perfect clouds alone in clean air; the storm's sheet, lozenges and no ice; a rim toward the sun that is thin and even all round, where a real one is wide and burns near the sun.

**Most of the first and all of the last is one number.** Ours held 400 to 1,000 optical depths across their width. A heap a kilometre wide with .3 g of water in a cubic metre holds some 60, a mountain of turrets 150 to 400, a storm 1,500. With .3 of the kinds' `thick` the rim is wide and bright toward the sun, light comes through the furrows, and the heads keep their form; with .15 they turn to cotton.

## 2026-12-27, later: a sky of clouds

`P.Clouds` is one walk over a table of rows: each tile of 16 pixels has a list of the clouds before it, nearest first, and clouds that are alike but for place and size have one form, one light and, for each sun, one picture of what they keep from the ground. So a thousand clouds have ten or so of each, as fine as a lone cloud's.

What the shared pictures changed, over the same skies with one coarse picture a cloud (codes of 255, 1080p): the ground under .8 of cover 1.27 rms with 1 % of it over 8 codes, all of it at the edges of shadows, which are sharper; at .5 of cover 1.5 (1.4 %); seen from the ground 1.7, about 3 codes lighter near the horizon. A picture that is shared and one of the cloud's own differ by .013 of the light at most.

Times on an L4 alone, 1080p, in ms, with a picture a cloud and with shared ones:

| | frame | the ground's shadows | description, on the processor |
|---|---|---|---|
| cover .5, a still camera | 2.06, 1.24 | kept | |
| cover .8, a still camera | 2.78, 1.39 | kept | |
| cover .5, drifting | 41.3, 41.3 | .84, .76 | 4.4, 3.0 |
| cover .8, drifting | 85.8, 86.8 | 1.27, 1.21 | 7.0, 4.5 |
| cover .8 from above, drifting | 60.7, 60.7 | 1.60, 1.29 | 7.2, 4.6 |

A sky that drifts, or a camera that moves in it, costs what its walk costs in each frame: 38 ms at .5 and 82 ms at .8. (Read from other moments since: the last section.)

**Judged once more, on frames that were not tuned on** (`third.py`: nine of ours among nine photographs, fresh eyes, order by lot). All eighteen were told rightly. An ordinary viewer in a film would mostly not notice the single clouds and the sky that is seen steeply. What gives them away, the most telling first:

1. What lies under the sky is no place: a bare floor with a blurred round edge and no horizon.
2. Detail sits on the outline and not on the face.
3. Rounded undersides, balls on balls, where real heaps have flat dark bases at one height.
4. Clouds of one age: no shreds, no veils, no second layer above.
5. Whites stop at a pale grey and shadows at a middle one.
6. The edges of the shadows on the ground are too definite.
7. An even, slightly green sky, and far clouds without haze.
8. Sizes too alike.

The first and the last three are the scene's, and an author can mend them; the others are the engine's next work. (Rows of black pixels on huge ground boxes, in 3a and 3g, are the start of the shadow rays, which `c5/ray-start-54` mends.)

## 2026-12-28: a walk read from other moments

A sky that drifts, and a camera that goes by clouds, walked anew in every frame. Now walks are made at moments of the scene's own, 16 frames apart or 8 or 4, and a frame reads the two about it. What that is and when it is done stands in the densities' [specification](../../specs/2026-12-24-c12-densities-design.md), "A walk is read from other moments". Films of 1080p on an L4: skies of `P.Clouds` that drift at 40 m/s and more, four shots with a camera or a sun that moves (`tower`, `gap`, `lapse`, `land`), and two that nothing was tuned on (`pan`: a plane over a sea of clouds turns its head by 30 degrees in 3 s and draws its lens in; `steam`: a camera goes round a plume and a ring of an author's own by a house).

**Against each frame's own walk** (codes of 255, over 12 to 16 frames between two moments), and what a frame costs (ms, the card alone; short films, with their first two or three walks in them):

| | moments apart, frames | rms | over 2 codes | over 8 | frame, read | frame, own walk | card, read | card, own |
|---|---|---|---|---|---|---|---|---|
| sky at .5 of cover, drifting at 40 m/s | 16 | .24 | .10 % | .002 % | 12.6 | 37.2 | 10.0 | 39.8 |
| sky at .8, the same | 16 | .20 | .04 % | 0 | 20.6 | 81.5 | 15.5 | 84.2 |
| that from above | 16 | .39 | .49 % | .012 % | 20.3 | 58.0 | 12.9 | 60.3 |
| sky at .5, 300 m/s | 4 | .28 | .21 % | .003 % | 29.6 | 37.6 | 27.4 | 40.2 |
| `land`: five clouds go by over a town | 16 | .14 | .07 % | .001 % | 4.8 | 6.1 | 6.3 | 8.1 |
| `tower`: a camera goes by a tower, two heaps behind it | 4 | .30 | .33 % | .030 % | 4.1 | 4.4 | 5.0 | 6.2 |
| `gap`: a camera goes in between four | 16 | .85 | 1.06 % | .23 % | 4.1 | 5.5 | 3.9 | 6.4 |
| `lapse`: 10 degrees of sun a second, five drifting | 8 | .18 | .14 % | .011 % | 7.7 | 18.5 | 7.4 | 19.0 |
| `steam`, not tuned on | 4 | .94 | 1.46 % | .25 % | 3.5 | 3.4 | 3.4 | 4.1 |
| `pan`, not tuned on | none | 0 | 0 | 0 | 29.4 | 29.3 | 30.8 | 30.8 |
| .5, a shutter of 8 steps | 16 | .24 | .11 % | .002 % | 65.4 | 88.1 | 44.8 | 70.8 |
| `tower`, 8 steps | 4 | .27 | .27 % | .025 % | 15.7 | 15.1 | 16.8 | 18.2 |
| `gap`, 8 steps | 16 | .80 | 1.00 % | .21 % | 16.9 | 17.9 | 15.9 | 18.6 |

Errors and times are of one program (3946bf7e1e). "Card" is the work of the card alone. On the processor a sky's frame is described in 8 ms of a thread at .5 of cover and 13 to 14 at .8, and in 38 with a shutter of 8 steps. About 7 ms of that was the choice of the moments, which went over every ball of every cloud. The scene keeps its clouds' shapes since, and a cloud beside the picture is passed over whole (c9b1a214d6): the same choices, and the same frames byte for byte in nine of these films, in one of a cloud that grows and in two with a shutter of 8 steps. Describing a frame on one thread takes 8.3 ms at .8 now, where it was 13 and is 5.1 without any reading; 5.0 at .5 (8.1, 3.4), and .8 in `tower` (.7, .5). The table's times are from before that.

**What is left of the error** is nearly all at outlines. A walk has one line of sight for a pixel, so its outlines are jagged, and two moments mixed are smoother than the frame's own: by eye the read pictures are the better ones there. Sharpness inside the clouds (the energy of the finest differences) is .989 to .999 of the own walk's, and .98 in the two shots whose outlines are most of the picture (`gap`, `steam`), and changes by a hundredth at most between two moments: no pulsing was seen in strips of successive frames. In `steam` a far outline has flecks a pixel or two wide beside it at some frames, where one moment has cloud and the other none.

**What went wrong on the way, and what mended it:**

- Clouds behind the camera and balls below a cloud's floor counted as near, so moments came too close together or not at all: each ball counts by what of it is in the view.
- One thing behind another goes by at another speed. Read by one distance, a tower had a double line along its edge, and white behind a veil went out. A walk now says how far each of the two lies where there is a gap, and each is read where it was.
- What a cover leaves open is not what light gets through a cloud: light that is thrown on as it came goes farther. By a power of the open share, which the walk's own formula gives, white behind grey stays white.
- A cubic beside a bright edge goes below what is there: a dark line, a pixel wide, outside each white outline before a darker cloud. It is held to the four texels about the place and a sixteenth more.
- In a notch between two heads both moments hide what is seen now; the little that came through said nothing sure, and there were dark specks. It is taken from what is seen in the same notch then.
- In a quick turn (`pan`) some frames could be read from two moments and others between the same two not, and those were a twentieth sharper: every other frame. Two moments now serve all frames between them or none, and moments two frames apart, which save half of the walks at most, are not made.
- *A build that lied.* Three times no cloud was drawn at all, by either way, and the comparison said 0. ninja did not know that `bind.py` writes `air.slang` and `body.slang` beside the kernels, so in a build tree of another commit the kernels that only include them were left as they were. The build says it now, and the test asks that a cloud is there.

**For whoever goes on.** A cloud that grows still walks for each frame (24 ms for one heap at 1080p); the read would need the form at both moments and a way between them. A frame that stands alone costs two walks where its own was one. Bodies that an author's shader draws are not read. On a Mac the kernels compile and have not been run.
