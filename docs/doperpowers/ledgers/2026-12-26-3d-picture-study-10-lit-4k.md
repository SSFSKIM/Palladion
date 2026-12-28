# The 3D picture, study 10: light as fine as the eye can see it, in lit films at 4K

Written as it goes, from 26 December 2026. Branch `c12/n4-light-coarser`, a trial on `c5/lamps-52`. The aim: a lit film at 4K for no more than twice its 1080p time, with a picture no worse by eye.

## 1. Where a 4K frame's time goes

`pld-lit-film` (study 16's) at 3840x2160 over the frames that its 1080p table has, every third run of 12; palladion-l4 alone, the 51st's head. Milliseconds a frame, 1080p / 4K. `hub_gear`, `after_rain` and `lens_aperture` were refused at 4K on that head; I take it for the memory that `c12/n4-memory-by-lifetime` mends, but haven't checked.

| | down_landscape | before_play | saddle | reading_room | container_port | mean | times |
|---|---:|---:|---:|---:|---:|---:|---:|
| **Whole** | 12.1/33.9 | 20.7/56.2 | 12.0/33.4 | 19.4/69.2 | 13.4/44.7 | 15.5/47.5 | 3.1 |
| Lamps' shares | 1.9/5.9 | 7.1/21.5 | 1.0/3.0 | 11.1/36.6 | 3.9/13.2 | 5.0/16.0 | 3.2 |
| of it: a first ray for each pixel | .9/3.5 | 2.0/7.7 | .6/2.2 | 3.3/14.0 | 1.3/5.5 | 1.6/6.6 | 4.1 |
| Sky and fill | 2.9/5.2 | 6.2/11.9 | 2.7/4.9 | 0 | 3.6/9.3 | 3.1/6.3 | 2.0 |
| Authors' materials | 2.4/9.3 | 1.3/5.4 | 2.6/10.1 | 1.1/4.6 | 2.2/9.0 | 1.9/7.7 | 4.0 |
| of it: finding what a pixel shows a second time | 1.3/5.6 | .7/3.3 | .7/2.7 | .6/2.6 | 1.1/5.0 | .9/3.9 | 4.4 |
| Blur | .7/2.6 | 1.5/4.6 | 1.2/4.5 | 2.0/9.5 | .7/2.9 | 1.2/4.8 | 4.0 |
| Shading | .8/3.3 | 1.6/5.9 | .8/3.0 | 1.5/5.9 | 1.1/4.2 | 1.2/4.5 | 3.8 |
| Surfaces | 2.2/5.4 | 1.2/3.7 | 1.0/3.0 | 1.7/5.5 | .9/3.3 | 1.4/4.2 | 3.0 |
| MHz | 1987/1641 | 1894/1561 | 1790/1667 | 1864/1547 | 1910/1517 | | |

- **Twice is 31 ms, so 16.5 must go.** The lamps at a quarter of the places would give about 9 and a surface found once 3.5; the sky's knots at every 8th pixel in place of every 4th and blur at half the size where things are fast are the next ones. No one of them reaches it alone.
- Part of the factor is the clock, a sixth lower at 4K. Fewer rays draw less, so some of that comes back.

## 2. How much of the lamps' light is known at coarser places

`pld-light-over-time` at every pixel of three whole 4K frames of eight films, 256 rays a lamp and place, the same directions everywhere, so that what differs is light and not grain. All lamps together, on a matte surface of a half; a step is one of 255. A pixel is answered where the four places about it are on its own thing and plane, and by the light:

- *even*: the four differ by less than a step;
- *bends*: the rows and columns of places about them bend so little that what lies between is right to half a step.

Percent of the lit pixels answered / off by more than 2 steps, for places at every 2nd, 4th and 8th pixel each way:

| | light in part | 2: even | 2: bends | 4: even | 4: bends | 8: even | 8: bends |
|---|---:|---:|---:|---:|---:|---:|---:|
| container_port | 42 | 89.1/.003 | 91.3/.024 | 84.7/.008 | 85.4/.027 | 76.7/.010 | 76.6/.028 |
| hub_gear | 88 | 91.0/0 | 92.7/.002 | 84.4/0 | 85.5/.001 | 73.7/0 | 74.1/.001 |
| reading_room | 61 | 76.9/.003 | 80.4/.007 | 65.7/.006 | 69.6/.014 | 53.6/.010 | 57.6/.025 |
| before_play | 51 | 83.1/.004 | 89.0/.003 | 74.2/.005 | 79.2/.005 | 61.5/.019 | 64.9/.016 |
| saddle | 1 | 98.5/0 | 99.1/.002 | 97.9/0 | 98.2/.001 | 96.8/0 | 96.7/0 |
| after_rain | 4 | 84.8/.002 | 85.0/.004 | 76.7/.010 | 76.1/.009 | 65.5/.032 | 64.2/.026 |
| lens_aperture | 25 | 92.7/0 | 96.3/0 | 88.0/0 | 92.5/0 | 80.5/0 | 86.3/0 |
| down_landscape | 18 | 96.8/0 | 99.2/.001 | 93.6/0 | 98.1/.002 | 89.4/0 | 95.8/.002 |
| **mean** | | 89.1/.002 | 91.6/.005 | 83.1/.004 | 85.6/.007 | 74.7/.009 | 77.0/.012 |

- **Agreement of four places on one thing is enough at every 2nd pixel.** What lies between them unseen is .002% of the lit picture. In time that was not so (study 16's wheel).
- With places at every 2nd pixel some .33 of the places are asked in place of 1, at every 4th .21, at every 8th .25, before a fresh one's higher price is counted. Every 2nd comes first: it loses least to that price.

## 3. The trial

Two nodes and a test, and no new kernel that asks rays:

1. `engine.surfaces.coarser` makes of a view's surfaces the same product at half the size: each of a pixel's four samples there is one of the view's pixels here.
2. `engine.lamp_shares` runs on that as it is, with a camera of twice the pixel.
3. The kernel by which a shutter's second view takes the first one's light (`from_first.slang`) takes it from there: a surface gets what lies between the four places about it that are on its own thing and plane. Where a lamp's shares there differ by more than a limit, or none is of its thing, it goes on the list and `csOwn` asks for it.

It must know the thing and not only the plane: rails, seams and painted marks lie on others by less than a pixel, and by the plane alone they took the light of what is beneath (`container_port`: .42% of the picture off by more than 16 codes; by thing .26%; today's 4K .13%).

### Still pictures

Against 256 rays a lamp, one 4K frame each; percent of the pixels off by more than 2, 4 and 8 codes, and in squares of 2 by 2 by more than 4. "Limit": how much of a lamp's light the four places may differ by.

| | today | limit .06 | limit .25 |
|---|---|---|---|
| container_port 1750 | 1.35, .70, .37; .71 | 1.71, .92, .45; .88 | 1.76, .96, .52; .96 |
| hub_gear 1050 | .33, .15, .06; .07 | .31, .14, .05; .07 | .35, .16, .06; .08 |
| classroom 100 | 1.16, .71, .32; .66 | 1.24, .76, .36; .62 | 1.43, .94, .50; .91 |
| gearbox 1000 | 3.05, .98, .29; .72 | 3.72, 1.29, .32; .80 | 4.10, 1.57, .48; 1.36 |

### In motion

The error against 192 rays, and how much it changes from a frame to the next, over 8 frames (`hub_gear` 4); limit .12. Tiles are of the same part of the picture at either size. "Ever": tiles of 12 pixels whose error ever jumps by more than 4 codes, of 57,600.

| | today's 4K: rms of a pixel, of 4 px, of 12 px; ever | trial | today's 1080p (a pixel is 2 px) |
|---|---|---|---|
| classroom 290 | .80, .36, .15; 4 | .90, .40, .22; 99 | 1.06, .63, .28; 166 |
| gearbox 1000 | 1.01, .54, .21; 61 | 1.14, .66, .31; 260 | 1.38, 1.00, .42; 670 |
| hub_gear 1050 | .55, .14, .05; 0 | .55, .17, .06; 0 | .77, .38, .13; 1 |

- **Between today's 4K and today's 1080p by every measure.** At the scale of single pixels it is near the 4K, over 12 pixels about in the middle.
- Four shared rays at half the size in place of two bring nothing, so what swings most is not the grain of wide edges. The next part says what it is.

### What swung, and why

The tiles of 12 pixels whose error jumps most, looked at beside the exact picture:

1. **Places at half the size agreed because their own filter had made them alike.** Rays that neighbours share are put together by a filter; beside a limb a dark line of four pixels came out as a pale strip of twelve, and its four places agree on the strip. So at half the size all but the widest edges are now asked for by each place alone (`ShadowFrame::open` .95 in place of .5). It costs .05 to .3 ms.
2. **A shadow narrower than a place, where one thing touches another.** The two places on the farther thing are lit, the other two show the nearer thing, and between them lies one dark pixel that nobody asked. So where a place shows what stands before a surface's plane, that surface asks for itself (a 17th bit of the joins). It costs .2 to .9 ms.
3. **Wide soft edges**, some 25 pixels and more: a place's points are spread over twice the picture, and what they are uneven by with them. This is what 1080p has today, at less than its size. Left as it is.

12-pixel tiles whose error ever jumps by more than 4 codes, of 57,600, over 8 frames (`hub_gear` 4):

| | today's 4K | limit .12, neither cure | cure 1, limit .12 | cure 1, limit .06 | **both, limit .06** | today's 1080p |
|---|---:|---:|---:|---:|---:|---:|
| gearbox 1000 | 61 | 260 | 224 | 128 | **113** | 670 |
| classroom 290 | 4 | 99 | 90 | 80 | **77** | 166 |
| container_port 1750 | 54 | | | | **75** | 1823 |
| hub_gear 1050 | 0 | 0 | | | **0** | 1 |

And the stills, percent of the pixels off by more than 4, 8 and 16 codes:

| | today's 4K | both cures, limit .06 |
|---|---|---|
| container_port 1750 | .70, .37, .13 | .82, .35, .12 |
| hub_gear 1050 | .15, .06, .013 | .13, .04, .009 |
| gearbox 1000 | .98, .29, .061 | 1.25, .31, .043 |
| classroom 100 | .71, .32, .068 | .73, .34, .071 |

- **With both cures it is today's 4K picture, but for soft edges, whose error is a little larger and moves over a dozen pixels.** `container_port` was the worst before: twice as many pixels off by more than 16 codes.
- The card failed once while these ran, most likely by this branch's own loop check of #1019 beside them. A second run with the next build gave today's rows to the last digit, `hub_gear`'s and nearly the others' for the trial.
- **Tried and left out:** a slope that is only steep, told by the sixteen places about a pixel lying on a line, read in place of asked. It saved 1.7 ms of own rays in `gearbox`, .2 or less elsewhere, cost .8 to 1 ms in the joins, and `gearbox` swung in 165 tiles in place of 113.

Over 24 frames of `forces` (36 to 59, both cures, limit .06), by the brightness of large tiles, against 128 rays, today's 4K / trial: tiles of 24 pixels that swing by more than .34 codes (rms) 49 / 73 of 14,400, and by more than .9 none / none; of 48 pixels none / none, the worst peak to peak .99 / 1.11 codes. `container_port` 2708 to 2731 has today's side alone (155 of 14,400 at 24 pixels, none at 48): the trial's frames asked for more room and the tool that draws them could not make a frame again; mended.

### Times

The lamps' shares alone, one step a frame, palladion-l4, the middle of 40 frames, ms:

| | 1080p | 4K today | limit .25, places looked for by each node | joins, limit .12 | cure 1, limit .06 | both, limit .06 |
|---|---:|---:|---:|---:|---:|---:|
| container_port | 3.46 | 9.24 | 6.81 | 6.81 | 7.09 | 7.32 |
| hub_gear, 3 nodes | 5.13 | 13.62 | 11.47 | 9.55 | 9.70 | 10.61 |
| classroom | 1.46 | 4.48 | 4.78 | 4.39 | 4.70 | 5.09 |
| gearbox | 6.13 | 22.27 | 9.52 | 10.25 | 12.71 | 13.35 |

- Of these, once a view: the surfaces at half the size .55 to .74, the joins .68 to .82 (a tile looks up each place once; 1.2 when each pixel did). A node reads in .3 to .4.
- **One node alone hardly pays for the two passes that are once a view** (`classroom`). They pay when all of a pixel's shading uses them: section 5.
- Own rays at 4K are now the greatest part: 1.8 to 5.2 ms.
- **Together 36.4 ms in place of 49.6 over the four, 27% less.** 1080p's four are 16.2, so the lamps alone go from 3.1 times to 2.2.

## 4. Blur: the look-up along the motion is a quarter of it

The same frames as section 1, two views to a frame (the 51st's head), 1080p / 4K, ms:

| | down_landscape | before_play | saddle | reading_room | container_port | mean |
|---|---:|---:|---:|---:|---:|---:|
| **All of blur** | .71/2.63 | 1.46/4.57 | 1.16/4.50 | 2.13/10.28 | .70/2.90 | 1.23/4.98 |
| The look-up itself (`shutter.picture`) | .17/.76 | .24/.98 | .28/1.10 | .23/1.91 | .27/1.20 | .24/1.19 |
| Things that change their shape, drawn once more for their motion, up to three times | .19/.58 | .82/2.31 | .41/1.79 | 1.32/4.35 | .08/.44 | .56/1.90 |
| Each pixel's motion (`shutter.moved`) | .25/1.02 | .24/.95 | .23/.89 | .32/.98 | .20/.87 | .25/.94 |
| Looking for what neither view shows | .03/.07 | .06/.12 | .02/.05 | .02/2.00 | .07/.16 | .04/.48 |
| The rest | .08/.20 | .09/.22 | .22/.68 | .24/1.03 | .09/.24 | .14/.47 |

- **Coarser steps along the motion can save no more than a part of 1.2 ms** of a 47.5 ms frame. That isn't where 4K's blur goes.
- More than half is finding the motion, not using it, and most of that is a second to fourth drawing of the same shapes. A motion is known at half the size wherever one thing is seen: it is the smoothest of all that a pixel has. So the same joins as the lamps' (section 3) would do for it, or the triangle that the surfaces already name.
- The head with one view a frame does without the second view's part. What it leaves is to be measured there.

## 5. All of a pixel's shading by the same rule

Lamps, materials, sky and shading are 33.7 of a 4K frame's 47.5 ms. How much of a finished picture is known at half the size? Six films without blur, three frames each at 4K. A place is two pixels by two, and has for each thing the mean light of its pixels that show that thing alone. A pixel is answered where the places about it that have its thing differ by no more than 4 codes of 255 in any colour.

| | fresh, % of the pixels | 8-pixel tiles that have a fresh one, % | answered but off by >2 / >4 / >8 codes, % of the picture | 12 px tiles that swing by >2 |
|---|---:|---:|---|---:|
| classroom | 13.0 | 33 | .38 / .13 / .06 | 98 |
| container_port | 16.1 | 43 | .36 / .18 / .13 | 1545 |
| forces | 8.3 | 21 | .15 / .05 / .01 | 0 |
| hub_gear | 8.1 | 25 | .05 / .01 / .01 | 1 |
| gearbox | 5.6 | 15 | .06 / .02 / 0 | 0 |
| near | .3 | 1 | .02 / .01 / .01 | 0 |

- `container_port` is the worst, also when each copy is a thing of its own (measured again, the same to the digit). Its errors are as large as its colours, so I take them for lines and marks narrower than a place, which agreement doesn't see; not looked at.
- Fresh pixels are scattered: by whole tiles two to three times as much would be asked. So they go by a list, as surfaces do that ask for themselves.

What it would come to, by the means of section 1, ms a 4K frame (an estimate, nothing of it is built):

| | now | |
|---|---:|---|
| All shading at half the size, as a 1080p frame has it, at 4K's clock | | 11.9 |
| Half-size surfaces, joins, reading what lies between | | 1.7 |
| Materials and shading again for one pixel in ten, at 1.5 times the price | | 1.8 |
| Lamps' and sky's own rays there | | 3 |
| **Together** | **33.7** | **18.4** |

That makes the frame some 32 ms, against 31 for twice today's 1080p. Materials found once and the head with one view a frame come on top.

**How it could be built.** The rule needs no kernel of its own for each kind of light:

- **A view's surfaces at half its size are a product like the view's own** (`engine.surfaces.coarser`), so every node that shades from surfaces can be asked for it: its camera has twice the pixel, nothing else changes. The lamps' shares do it already.
- **A view of which only some pixels are asked is one too:** the same surfaces with nothing in the pixels that are answered. Study 16 measured what the nodes cost on such a view.
- What is new: the light of each surface at half the size as a product, the mask from it (by how it will look, in codes), and a resolve that takes an answered surface's light in place of shading it.

What it opens beyond these films: any light that a node gives by surface, bounced light and clouds' shadows included, costs a quarter where it is smooth, and 8K costs a 4K frame and its edges. Where it ends: a picture that is all detail (a field of grass, a fine print at its own size) has no smooth pixels and pays for both sizes.

**Settled with the advisor (ee3fc684:1093), and it changes the above:**

1. **Light at half the size, colour at every pixel, first.** Agreement in space proves light and not colour: a line one pixel wide lies between two places that agree, and `container_port` shows it. For our materials a surface's radiance is `base colour * P + Q` exactly, metal included, with P and Q of the light and of what else the material says. So P and Q come from half the size and the colour from the pixel. Where roughness, metal or a bent normal differ from the places', the surface is shaded at the pixel. Materials at half the size are a second step, behind a switch of their own, only where something says that there is no detail.
2. **Which way a tile goes is told by this frame alone,** never by the last one's count: a frame is a function of its package, number and settings. A tile where most would ask for themselves goes the full way and skips the half one.
3. The surfaces' product has three parameters from the start: how many pixels one of its pixels is wide, the instant, the margin. Light at key instants (study 16) needs the same product.
4. To be bounded for 1080p as well, and shown over 48 frames beside the stills, with one film more that has fine print and thin lines on its surfaces.

By 1 the estimate becomes: materials at every pixel as now (7.7, or 3.8 once they are found once), lamps 11, sky 3.5, shading 2.9. That is 21 to 25 ms in place of 33.7, so a frame of 35 to 39.

## 6. The trial: light at half the size, colour at every pixel

Branch `c12/n4-light-by-surface`, on 3d-light's joined head for the 52nd (`c5/light-52`, schema 68), which `c12/on-52nd` doesn't hold yet. `PLD_COARSER=1` turns it on, `PLD_COARSER=shares` has the lamps' shares alone at half the size (section 3), and `PLD_COARSER_CODES` is the limit below.

**What it does,** by nodes:

1. `engine.surfaces.coarser`, `engine.lamp_shares` with `by` 2 and `engine.surfaces.joins`, as in section 3.
2. `engine.light.places`: each surface of a place gives what it sends back of the light, in two colours of 32 bits without its own: what its matte part sends of white, and what it mirrors for each unit that it mirrors straight on. Beside them its normal and its roughness.
3. `engine.light.answers`: each surface of the view finds its own colour, roughness and normal as before, and takes the two colours from the places about it that are on its thing. It asks for itself where those places would make it differ by more than the limit in codes of what a screen shows (exposed, but before the look: to be put right), where its nearest place isn't of its thing, or where its roughness or its leant normal is not theirs.
4. `engine.lamp_shares.from_coarser` lists rays only for what 3 left, and `engine.lit3d` shades only that.

The sky's light is still asked at every pixel (it has knots already), and so is what is mirrored by rays, which wants every surface's shares: in a frame that has it, 4 can't save its rays. Painted surfaces and the second view of a blurred frame go the way they went.

**First stills** say (one step, 4K, against today's 4K):

- The limit matters little: 4 or 2 codes give the same picture but for a tenth of its differences. So what differs comes from the lamps' shares at half the size, not from the new step. The limit is 2 from here on.
- **Thin shadows go grey:** in `classroom` the shadows of wires, a pixel wide, came out washed, since four places in one agree. C12-cards found the same in its cells (the advisor, ee3fc684:1101). A place's own rays know how far off the thing is that they met, so they know the edge's width. A place that an edge narrower than two places crosses now says so, and all that it would answer asks for itself. A film for it is made: a net and a thread of 6 to 7 mm in thickness, spread fingers, and print of 17 and 30 pixels on a floor.

### What came of it: shading at half the size doesn't pay

Six stills at 4K, one step, the same frame by three ways: as today; with the lamps' shares alone at half the size (section 3); and with the light as well (this section). Milliseconds of the lamps, the passes at half the size, the rays of those that ask for themselves, and shading, together (a third NVIDIA L4 host, other jobs on the card a tenth of the time; the passes that no way changes agreed to 1 or 2% between the three):

| | today | shares at half | light at half too |
|---|---:|---:|---:|
| container_port | 13.0 | 11.7 | 13.1 |
| classroom | 6.2 | 6.6 | 8.4 |
| gearbox | 25.3 | 19.3 | 19.4 |
| hub_gear | 17.1 | 14.6 | 18.1 |
| forces | 6.5 | 6.6 | 7.5 |

- **`light.places` and `light.answers` cost 2.1 to 3.2 ms and save .4 to 2.2 of the resolve's.** A pixel must still find its triangle, its draw and its colour, and that is most of what shading costs. The estimate of section 5 counted authors' materials among what would be saved, and 1 of the advisor's answer took them out, rightly, by the picture.
- 11 to 37% of the surfaces ask for themselves, where the study's table had 6 to 16. By the rule that made them: 52 to 93% by the limit of 2 codes, 5 to 33% by a narrow edge (.6 in `fine`), 5 to 9 beside another thing, up to 10 on round, glossy things, whose highlight may be narrower than a place (a rule added when `classroom`'s tubes lost theirs).
- **A tile can't be told beforehand** (condition 2): tiles where most ask are 9 to 36% of all, and what is known before any light, a tile's things and their edges, finds 0 to 600 of those 12,000 to 46,000. They ask for the light's sake and not for the shapes'.
- The picture holds: off by more than 4 codes from today's 4K .08 to .80% of the pixels (`classroom` 1.03 before the rule for narrow edges), of it .03 to .20 by the light at half the size. Thin shadows, a net's and a thread's are there.

**So it is dropped.** What stays of it: a view's surfaces at another size as a product, the joins that read it, and that a place knows when an edge narrower than itself crosses it.

And of the lamps' part alone: it pays where lamps are dear (`gearbox` 6.1 ms, `hub_gear` 2.4, `container_port` 1.4) and not where they are cheap, since the product and the joins are 1.2 to 1.6 ms a view whatever the lamps cost. 3d-light's mirrored rays (`c5/mirrors-coarse`, in the 52nd) go by places too and need neither: a place is one pixel of the view that stands for those about it, and the pass that spreads it finds for each pixel the places of its own thing. The lamps can go the same way.

## 7. First rays by one pixel in 2 x 2: dropped as well

Branch `c12/n4-lamps-by-places`, on the 52nd's own `csFirst` (`PLD_BY_SOME`). One pixel in 2 x 2 sends its first ray to the lamps, another one of the four from place to place so that every row and column of a tile has two; the others on its plane take what it found. Tiles whose rays differ, in them or in the two blocks about them, then send all that they lack. Everything after that runs as it did.

4K stills, one step, a third NVIDIA L4 host, all lamps' passes in ms, today / trial, and of it the first pass and the tiles that lack rays:

| | all | first | lacking |
|---|---:|---:|---:|
| classroom | 3.64 / 3.80 | 1.70 / 1.42 | .41 |
| wires | 2.05 / 1.81 | 1.34 / .95 | .15 |
| fine | 4.67 / 4.13 | 2.26 / 1.24 | .67 |
| gearbox | 17.05 / 16.84 | 5.79 / 3.10 | 2.99 |

- Three quarters of the rays are gone and only 16 to 46% of the pass. **At 4K a first ray costs less than reading the pixel's surface and writing its two words.** Section 6 says the same of shading.
- The picture nearly held: .009 to .15% of the pixels off by more than 4 codes from today's. `wires` has shadows of one to two pixels, faint, under a camera that drifts by a third of a pixel a frame: 13 tiles of 12 pixels came or went by more than 2 codes over two frames.

## 8. Where a 4K frame goes on the 52nd

`c12/52-joined` at b3aeb0d5ce with this page's film tool, blurred, the packages built from the same tree, runs of 8 frames, every 240th (`fine` every 60th); palladion-l4 alone, ms a frame, 1080p / 4K. `hub_gear` and `forces` are the authors' own, whose lamps throw no shadows; sections 1 to 6 had them with shadows switched on.

| | classroom | gearbox | hub_gear | forces | fine |
|---|---:|---:|---:|---:|---:|
| **Whole** | 15.6 / 36.7 | 28.3 / 76.2 | 21.9 / 60.5 | 6.7 / 20.6 | 9.3 / 29.3 |
| times | 2.4 | 2.7 | 2.8 | 3.1 | 3.2 |
| Lamps | 1.6 / 4.7 | 7.7 / 24.7 | .2 / .2 | 0 | 1.9 / 6.6 |
| Sky and fill | 2.5 / 5.1 | 4.0 / 7.8 | 2.9 / 7.6 | 0 | .7 / 2.2 |
| Mirrored | 6.9 / 10.7 | 8.9 / 14.3 | 7.4 / 11.6 | 0 | 3.0 / 6.1 |
| Surfaces | 1.3 / 4.8 | 1.8 / 6.3 | 3.2 / 9.2 | 2.0 / 6.5 | 1.0 / 3.8 |
| Shading | 1.6 / 5.9 | 1.7 / 7.0 | 2.1 / 6.3 | .7 / 2.6 | 1.2 / 4.6 |
| Blur | .7 / 2.6 | 3.3 / 13.0 | 5.0 / 22.3 | 3.1 / 8.5 | .6 / 2.7 |
| Out | .4 / 1.1 | .4 / 1.1 | .4 / 1.1 | .4 / 1.1 | .4 / 1.1 |
| The rest | .6 / 1.9 | .5 / 1.9 | .7 / 2.3 | .6 / 1.8 | .6 / 2.1 |

- **Mirrored rays by places did for 4K what this study was after:** `classroom` 79 to 37 ms, `gearbox` had no room for a 4K frame before. They cost 1.6 times 1080p's, not 4.
- **The aim, twice, is 5.6 to 19.6 ms a frame away.** The greatest single excess is blur: past twice 1080p's it takes 12.4 ms in `hub_gear` and 6.5 in `gearbox`. Then the lamps in `gearbox` (9.3, of it the first rays 4.0 and what is asked through glass 2.9), shading (1.2 to 3.6) and surfaces (1.9 to 2.8).
- In `hub_gear` blur goes by shot: the look-up along the motion is 1.3 to 24 ms at 4K (.4 to 6.2 at 1080p), and the pixels under an overlay that moves over it up to 13 ms, where 1080p has .3 or less.

## 9. The tile in place of the pixel: how many tiles are plain

Sections 6 and 7 end in the same lesson: at 4K touching a pixel costs, not what is worked out for it. So the unit of work at 4K should be the tile. Of the tiles of 8 x 8 pixels, one frame a film, percent of all, 1080p / 4K (the trial's counters, `PLD_SAY_SHARES`; `hub_gear` and `forces` with their lamps' shadows on):

| | empty | one triangle | one plane | one plane in one light | that or empty |
|---|---:|---:|---:|---:|---:|
| fine 60 | 1 / 1 | 86 / 89 | 87 / 90 | 67 / 71 | 68 / 72 |
| forces 40 | 0 / 0 | 51 / 65 | 64 / 72 | 63 / 72 | 63 / 72 |
| classroom 100 | 2 / 2 | 45 / 58 | 48 / 57 | 38 / 49 | 40 / 52 |
| hub_gear 2164 | 0 / 0 | 5 / 14 | 12 / 34 | 10 / 32 | 10 / 32 |
| hub_gear 1050 | 0 / 0 | 3 / 11 | 6 / 30 | 5 / 29 | 5 / 29 |

One plane: every pixel of the tile shows one surface alone with all its samples, within a quarter of a pixel of one plane, with one normal, flat and shading. One light: of the last three lamps' node alone, no lamp's first rays differ in the tile or in the block about it; other nodes, the sky, what is mirrored and motion aren't asked yet. `gearbox` is left out: what was counted there was its glass.

- **More than half at 4K in three films of four, a third in `hub_gear`,** whose picture is round things and teeth. A tile there is one thing with a turning normal more often than one plane; a record that holds a plane alone caps at these numbers, one that holds a thing with a normal at its four corners reaches further. To be counted.
- 4K has 1.1 to 6 times the share of 1080p: what the tile saves grows with the picture's size, which is what the aim needs.

**With round things counted too** (one thing with its normals and depths at the tile's four corners, everything between within half a pixel and about a degree of what they give; one light as above; or empty), percent of all tiles at 4K:

| | one plane | one thing, round or flat |
|---|---:|---:|
| fine 60 | 72 | 76 |
| forces 40 | 72 | 80 |
| classroom 100 | 52 | 58 |
| hub_gear 2164 | 32 | 37 |
| hub_gear 1050 | 29 | 34 |
| gearbox 300, most of it empty | 99 | 99 |

- Less than I had expected: round things add 4 to 8 points, and limits twice as wide another one or two. In `hub_gear` three tiles of five hold the edge of something, and no record of one thing helps there.

**Blur has limits in plain pixels.** `shaders/regions/tile_class.slang`: a thing is still below .125 px of way, two motions count as one within 1 px, one read goes along 500 px at most; and `kSlow` is 2 px. The shutter's other lengths are of a 4K picture and scale with its height. So at 4K these four are twice as strict to the eye as at 1080p, and more tiles go to the kernels that search at each moment. Not tried yet.

## 10. The tiles' light: the first word of the record

Built for the 53rd (`c12/n4-glow-tiles`). `glow light` read every pixel of every frame to find what is brighter than the bloom's level, and in most films hardly anything is. Now a stored view says for each tile of 8 x 8 pixels how bright its brightest pixel can be shown: a float a tile, before the records in the view's `store` (`shaders/common/palladion/tile_light.slang`, form `y10.v3`). Whoever stores a pixel raises it, and `glow light` passes over a cell whose tiles are all under the level, that no overlay, line or card lies on. The cells beside it still spread into it.

**The first form didn't pay:** every pixel wrote its brightness, those of one tile together by wave operations, and a light's bound was 2.7 times its largest channel, which is what the strongest look can make of a full blue. `glow light` fell, but shading took more by as much: +.06 to .1 ms at 1080p, +.35 to 1.8 at 4K. Two changes:

- Under half of white a pixel writes nothing, and a word of 0 means just that. Most of most pictures is under it.
- The bound follows what the looks do: 1.51 times a grey at the dark end, falling to 1 where it is bright, more for saturated blue and red. Of a million lights in three looks none came above 1.002 of it.

Each pixel by itself turned out cheaper than one write for all the threads that run together. palladion-l4 alone, `pld-lit-film`, runs of 8 frames, ms a frame, before / after:

| | 1080p: glow light | shading | whole | 4K: glow light | shading | whole |
|---|---:|---:|---:|---:|---:|---:|
| saddle, with bloom | .300 / .190 | 2.51 / 2.52 | 22.22 / 22.06 | 1.24 / .65 | 11.02 / 10.92 | 74.6 / 73.3 |
| gearbox | .400 / .221 | 1.54 / 1.56 | 29.25 / 29.12 | 1.55 / .64 | 6.90 / 6.96 | 80.3 / 80.1 |
| hub_gear | .458 / .252 | .69 / .69 | 7.70 / 7.47 | 1.45 / .63 | 2.54 / 2.60 | 27.5 / 26.8 |
| forces | .291 / .186 | .60 / .61 | 6.96 / 6.86 | 1.10 / .43 | 2.43 / 2.51 | 22.2 / 21.7 |
| classroom | .475 / .387 | 1.35 / 1.38 | 16.65 / 16.49 | 1.67 / 1.28 | 5.64 / 5.66 | 41.2 / 40.3 |
| fine, a bright wall | .480 / .478 | 1.13 / 1.15 | 9.42 / 9.48 | 1.74 / 1.74 | 4.59 / 4.69 | 30.1 / 30.1 |
| over white nearly everywhere | .467 / .469 | .73 / .77 | 4.91 / 4.96 | 1.71 / 1.71 | 3.08 / 3.24 | 16.3 / 16.5 |

- **.1 to .2 ms a frame at 1080p and .4 to .9 at 4K where the picture isn't bright; .04 and .16 lost where all of it is.** The wholes differ by more from run to run than that; the two passes don't.
- The pictures are the same bytes at 1080p. At 4K some frames differ in a few bytes, and so does the trunk from itself, drawn twice: `fine` in 11 frames of 16, `classroom` in 8 of 8, `saddle` in 1 of 24.
- The bound is made of the light as it is stored, and a look follows the exposure. Under an exposure below 1 a word therefore says as much more as the dimmest light gains (1.51 times); found by review. Without it a full red at a sixteenth could be shown at .67 where its tile said .60. No picture test shows it: bloom begins as the square of what is over its level.
- **What a word costs is its writing.** A word that every pixel raises costs shading about what the reader saves; one that few pixels raise costs nothing. The rest of the record should be written once a tile, where ids are made, or by the few pixels that break it.

## 11. Blur's limits by the picture's height

Built for the 54th (`c12/n4-blur-by-height`). Section 9 names limits of the blur that stand in plain pixels. A limit that means "the eye can't see it" is now a part of the picture's height: `unit` is the shorter side over 1080, never under 1, and by it go the way under which a thing counts as still (`kHolds`), the way within which two motions count as one (`kAlike`), how far apart a place's samples lie, and `finer`. What a filter or its cost needs stays in pixels: how long a way it takes (`kFarthest`, `kColumns`), and how far one read reaches (`kFarWay`, 1.5 px).

**The last one had gone by the height as well at first, and that was wrong** (found by review): the reach of a read is the filter's and not the eye's, so with 3 px a moment a pattern of 3 px kept its stripes. Now a pixel whose moments lie between 1.5 px and 1.5 of a 1080p pixel apart takes three reads along the way of each moment in place of going to its places.

4K, palladion-l4 alone, ms a frame, before / after:

| | blur | of it the look-up | `shutter.overlays` | whole frame |
|---|---:|---:|---:|---:|
| hub_gear 1680 to 1688 | 38.4 / 29.7 | 19.5 / 21.3 | 11.0 / .5 | 53.0 / 43.6 |
| hub_gear 1000 to 1008 | 8.4 / 6.1 | 3.3 / 1.8 | .2 / .2 | 20.8 / 17.2 |
| gearbox 300 to 308 | 13.6 / 12.7 | 4.4 / 4.1 | .1 / .1 | 77.8 / 76.0 |
| classroom 200 to 208 | 3.2 / 3.0 | 1.7 / 1.6 | .2 / .1 | 41.1 / 38.2 |

Beside the mean of 64 moments, two frames each, rms in codes: hub_gear 1000 2.16 / 2.48 (1080p has 2.65), 1684 5.46 / 5.49, 2000 6.57 / 6.61, classroom 200 5.03 / 5.06, gearbox 300 1.42 / 1.43. So 4K is about as far from the truth as 1080p was, not nearer.

- The pixels under an overlay (9 to 13 ms in `hub_gear`) were tiles whose motions differ by 1 to 2 px of a 4K picture, which went to the kernels that search at every moment.
- **The look-up itself hardly gains: 21 ms where all of a picture turns.** That is the greatest single pass of a 4K frame now, and its next lever is the number of its reads, not its limits.

## 12. What shading costs: the sums of light, not the pixel

Section 7 ends with "at 4K touching a pixel costs, not what is worked out for it". For first rays that holds. **For `lit3d.resolve`, the greatest pass at 4K in most films, it doesn't:** kernels with one part taken out, 4K, palladion-l4 alone, `resolve` + `resolve left`, ms:

| | classroom | gearbox | fine | hub_gear |
|---|---:|---:|---:|---:|
| as it is | 4.98 + .59 | 6.40 + .43 | 4.57 + .19 | 2.54 + 1.26 |
| without what surfaces send on | 3.20 | 5.38 | 4.40 | same |
| without any light from all round | 2.19 | 4.66 | 3.84 | same |
| without the lamps | 4.56 | 4.58 | 3.43 | same |
| without both | 1.79 | 1.90 | 2.53 | same |
| without any sum of light | 1.70 | 1.66 | 1.88 | 1.83 |
| the surface alone, written | 1.31 | 1.27 | 1.06 | 1.88 |

- Reading a pixel's records and writing it is 1.1 to 1.9 ms; the sums of light are 2.7 to 4.7 in lit films. Reading the lights' records once a tile gains only .1 to .6.
- What surfaces send on is a loop over up to 64 places at every pixel (9 to 15 count at a point): 1.8 ms in `classroom`, 1.0 in `gearbox`. The rest of the light from all round is .7 to 1.0, the panels' lamps 1.1 to 1.8, the table of the lobe about .65.
- 1080p, as it is / without both: 1.28 / .47, 1.56 / .46, 1.16 / .64, .70 / .70.

**The places' sums from a grid (trial, `c12/n4-light-grid`).** A sum over places, divided by the sum of their weights, is smooth in space. So it is filled once a step into a grid of 64 x 64 x 64 on the lamps' own asinh scale and read by the picture's filter. By the numbers alone it is off by .17% at half of all points, 2 to 3% at one of 100 and 3 to 6% at one of 1000. Its cost doesn't depend on the number of places, so there could be more than 64.

## 13. What surfaces send on, from one grid

Built for the 55th (`c12/n4-sent-grid`, agreed with 3d-light). `engine.sent_grid` fills the grid of section 12 once for each different light, and every reader of a frame takes it from there: the lit view, its transparent layers, painted materials, and what a mirrored ray meets. The places are no longer in the record of the light from all round, so nothing a point costs hangs on how many there are.

- **It lies in the world and not before the camera.** Its knots go by the places alone, closer about their middle (asinh), so it is the same grid wherever the camera stands, and a point that no camera sees has an answer like any other. Beyond the last place's reach it is as at its edge.
- **Reading between the knots** against the exact mean at 4,096 points of a room of 8 x 6 x 3 m, each place with light of its own: off by .04% with 64 places and .5% with 1,024; at the worst point .1 and 3%. By numbers alone, other scenes with 1,024: a hall .4%, two rooms 80 m apart 1.2%, 400 m of open ground .9%.
- **Filling it takes .18 ms for 64 places and 2.7 for 1,024** on an L4: 2.6 us a place. A scene whose light stands still pays that once.

Whole films, every 240th run of 8 frames, palladion-l4 alone, ms a frame, before / after:

| | 1080p | 4K |
|---|---:|---:|
| classroom | 15.8 / 14.0 | 37.7 / 33.5 |
| of it: shading | 1.61 / 1.16 | 5.77 / 4.36 |
| of it: what is mirrored | 6.92 / 5.57 | 10.5 / 9.2 |
| gearbox | 29.0 / 28.9 | 74.3 / 74.8 |
| of it: shading | 1.73 / 1.57 | 6.80 / 6.30 |
| saddle, no such light | 7.05 / 7.03 | 19.4 / 19.1 |

About 1.7 of classroom's 4.2 ms at 4K is another pass that the first run had slower; the rest is the grid's.

**A second of a slow camera,** frames 200 to 224 at 1080p, against the loop over all places: `classroom` is off by .42 to .43 codes (rms) at every frame, `gearbox` by .15, one or two codes over whole walls. From a frame to the next that difference changes by .13 and .025 codes over blocks of 8 x 8 pixels, so nothing swims. Single blocks change by up to 4 codes. The one of 7, in `gearbox` 203, is a dark line of contact a pixel wide that is broken in either picture, at another pixel in each. Films without such light are the same bytes.

## 14. Where 4K stands

The 54th's films with the grid of section 13, every 240th run of 8 frames, palladion-l4 alone, ms of GPU a frame:

| | 1080p | 4K | times | over twice, ms |
|---|---:|---:|---:|---:|
| classroom | 13.99 | 33.53 | 2.4 | 5.6 |
| gearbox | 28.86 | 74.82 | 2.6 | 17.1 |
| saddle | 7.03 | 19.08 | 2.7 | 5.0 |
| reading_room | 11.63 | 37.68 | 3.2 | 14.4 |
| hub_gear | 8.88 | 28.50 | 3.2 | 10.7 |
| container_port | 6.90 | 20.96 | 3.0 | 7.2 |
| forces | 7.10 | 20.11 | 2.8 | 5.9 |
| mean | | | 2.9 | 9.4 |

The 9.4 ms over twice, by what they are spent on: transparent layers 2.24, finding the surfaces 1.74, lamps 1.67, shading 1.58, blur's look-up 1.51, motion and what it needs .80, writing the picture .36, glow .27. The sky's light is within twice, and what is mirrored is .93 below it.

**What stays over twice, and why.** A record of what is plain in a tile (section 9) that every pass reads would bring `classroom` to twice and `gearbox` to about 65 ms, 2.25 times. `forces` would save 2.2 of its 20 ms and `hub_gear` 1.4 of 28.5: their pictures are fine wire and machine parts at every place, so few tiles are plain, and what they cost is the look-up along ways twice as long in pixels, and more triangles at an edge. Nothing here says that those can't be had for less, only that knowing plain tiles doesn't do it.

**The look-up, tried and dropped:** reading a quarter of the texels along a way changes nothing by itself. Finding the ways is a third to a half of the pass, and one loop over 16 texels is faster at 4K than row after row (`2026-12-27-shutter-first-pass.md`, on its own branch, 766a0813b1).

**Transparent layers, tried and dropped:** a pixel whose layers cover it whole, put together once and not at each sample. In `reading_room`, alone on palladion-l4, the lists of such pixels take 1.4 ms less at 4K and the kernel that reads them 2.3 more: 34.9 ms against 35.1 at 4K, 11.1 against 10.8 at 1080p. It also broke tests of films whose views other nodes draw, and wasn't mended for that. What costs is the drawing into lists (10.3 of the 35 ms at 4K), before any pixel is put together.

## 15. The sky where nothing shares a plane

In `drawn_and_strange` (grass, fur, dandelions) the sky's openness was 110 of 192 ms of a 1080p film frame. A surface asks four rays that its neighbours of the same plane use too, and what has too few such neighbours asks 16 of its own after them. On a blade of grass the first four are wasted, in both of the blurred frame's views and in what moves.

**Built** (`c12/n4-sky-whole`, for the 55th):

1. What has less than half of the sharing window on its own plane is known before any ray is sent. It skips the four and asks its 16 at once.
2. Each ray is of one moment of the shutter, as the lamps' rays are. It meets what moves where it is then, and leaves a surface that moves from where that is then. Before, both views had the shade of a passing body as it stood at the first view's moment, one hard shade under a blurred body.
3. So a place that both views show has one light, and the second view takes it from the first at full size, by plane and normal. It sends rays only where the first has shown nothing.

Passes of a film frame at 1080p, a third NVIDIA L4 host alone, two runs each by turns (within 1 %), ms:

| | before | after | of it the sky, before | after |
|---|---:|---:|---:|---:|
| drawn_and_strange | 191.6 | 147.3 | 110.0 | 63.7 |
| life_and_the_body | 97.4 | 84.0 | 34.9 | 21.2 |
| gearbox | 31.6 | 31.5 | 4.3 | 4.5 |
| classroom | 19.7 | 19.6 | 1.9 | 1.8 |

**What moves is nearer to the truth.** A ball low over a floor, a bar that turns and a post along a wall, under the sky alone, film frames against the mean of eight plain steps with 256 rays, 1080p, in codes:

| | before | after |
|---|---:|---:|
| blocks of 8 x 8, rms | .473 | .364 |
| the same from frame to frame | .654 | .467 |
| the worst block | 44 | 23 |

The hard dark line along the bar is mostly gone. What stays, before and after, is a grain in the shade a few pixels wide right beside a fast body's edge, seen enlarged; the exact picture is smooth there.

**The films' pictures stay as good.** Four frames in motion beside 512 rays a surface, 1080p, codes rms; "steady" is how much the error of an 8 x 8 block changes from frame to frame:

| | picture, before / after | blocks | steady |
|---|---|---|---|
| drawn_and_strange | 2.92 / 3.02 | .978 / 1.016 | .703 / .713 |
| life_and_the_body | .845 / .864 | .303 / .313 | .389 / .398 |
| music | .152 / .165 | .065 / .078 | .067 / .079 |

Looked at side by side, a frame of `drawn_and_strange` and its hairs enlarged are the same picture; the largest difference of a block is 6 codes.

**Tried and dropped: a blade that borrows its neighbours' rays,** though they stand on other planes. The sky's share fell from 87 to 45 ms and the single picture was hardly worse (3.23 codes rms against 2.93). But what a blade borrows depends on who stands beside it, and that changes with every frame: the error of a block changed by 1.13 codes from frame to frame against .70, by 21 at the worst against 11. Lending only what far things take, or checking the borrowed light by a few rays of one's own, didn't cure it. A blade's own rays always go the same ways, so their error stays on the blade, where nobody sees it.

**Also dropped:** fewer, other ways in the second view (6 for 16). It took 150.7 ms in `drawn_and_strange` before the second view took from the first, but the small scene above was worse than before (.518): where only the second view shows a place, six rays are all it has. And 8 rays for every blade, about 130 ms: from frame to frame .96 codes against .70. That is for a quick setting.

## 16. Next, after the pause

1. The lamps' shares by the same thought (35 ms in `drawn_and_strange`; 2.3 of 5.1 s in the second round's film of that name): what shares with nobody asks for itself at once. And the sky on that film's fur, 2.0 s on the 54th, measured again with section 15.
2. The tile's record: written once by the pass that finds the surfaces and added to by the light, read first by the motion and by shading.
3. Shading: the panels' lamps and the lobe's table (section 12); kernels by the kinds of lamp that a film has.
4. Textures at 4K, as section 5 has it.
