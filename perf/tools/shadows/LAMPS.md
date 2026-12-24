# Many local lamps with soft shadows

How the renderer should light a scene with more than eight lamps in view: a library with 27 desk lamps, a street at night with 61, a classroom under 8 tubes, each lamp with its own level over time. A study on kernels outside the engine. The code is `many.slang`; the order of the passes is `Many.many` in `many.py`.

## The result

Two presets of one form, and "today": the study's copy of the engine's way (two rays a lamp, three lamps at a time), not the engine itself. One view at 1080p.

| | lamps lit | today | **quality**: 8 rays a pixel, 32 to 64 own | **fast**: 4 rays, 16 to 64 own |
|---|---|---|---|---|
| street, light + shading, ms | 61 | 50.4 + 3.3 | **20.9 + .5** | 18.6 + .5 |
| library | 14 | 5.7 + 1.7 | 8.1 + .7 | 7.3 + .7 |
| classroom | 8 tubes | 7.7 + 1.0 | 9.5 + .5 | 8.3 + .5 |
| street: error; pixels off by more than 10 codes | | .263; 15 700 | **.251; 6 000** | .277; 9 000 |
| library | | .020; 760 | .030; 730 | .036; 1 070 |
| classroom | | .089; 490 | .152; 580 | .162; 790 |
| pixels nearly black that are not so: street, library, classroom | | 25, 34, 18 | 54, 6, 5 | 72, 13, 8 |

Error is OKLab x 100 against 4096 rays a surface, the mean over the picture; a second exact picture is .078, .011 and .052 from the first.

- **For the street this is the way to go:** 2.5 times as fast as today's and a better still picture. Thin shadows (branches, wires) come out where today's way smears them.
- **For the library with 14 lamps lit and for the 8 tubes it is not:** neither faster nor more exact than today's. Where it wins depends on how far the lamps reach; see *When to use it*.
- **The aim of 2.5 ms for 27 lamps was not reached, and the street costs 2.6 times the library, not twice.** With today's way it costs 7 times the library.
- **In motion the street still changes a little more than today's:** .80 % of its pixels by more than 2 from frame to frame with *quality*, today .72, two exact films .29.

I recommend *quality*: 10 to 15 % dearer than *fast*, and a third fewer pixels that are off. Without the last step that keeps dark places from coming out black (`DARK=0`) either preset is 1 to 2 ms faster, and *fast* has 162 black pixels in the street in place of 72, and 145 in the library in place of 13. Those I probed lay at the edge of a shadow, where a few in a hundred rays arrive and all of theirs missed; one took a lamp for dark because its block did, on its own surface.

## The idea

Today a pixel sends two rays to every lamp, finds each lamp's share, filters it, and works out each lamp's light twice. All of it grows with the number of lamps. Here a pixel has a fixed number of rays, whatever the number of lamps:

1. **What a lamp would give, were nothing in its way, is worked out and not sampled.** Rays only find which part of it arrives.
2. **Most lamps are settled by a few rays for a whole neighbourhood.** One ray from every other pixel, to a lamp picked by what it can give there, says for each 8 x 8 tile which lamps all rays reached, which all rays missed, and which are *in dispute*: the only ones whose edges lie there. The street has 61 lamps lit and 3 to 4 in dispute in a tile; the library 14 and 1.
3. **A pixel's rays go to the lamps in dispute**, in even steps along these lamps laid end to end by what each gives.
4. **Neighbours share light, not shares of lamps.** What is filtered is the matte light and the mirrored light of all lamps together (three colours each), so the filter costs the same for 3 lamps and 60. A pixel with too few neighbours on its surface, or whose rays leave it unsure, sends rays of its own.
5. **Shading has no loop over lamps.** It multiplies the two lights by the surface's colours.

Nothing depends on an earlier frame, and no pattern changes with the frame number.

## Passes

In order, with ms on a quiet L4 at 1080p.

*Quality*, measured 2026-12-24 at 21:43Z on palladion-l4 with nobody beside; the best tenth of 40 frames. The card's power limit kept its clock under the most (1.3 GHz at the lowest).

| | street, 61 lit | library, 14 lit | classroom, 8 tubes |
|---|---|---|---|
| csMFirst | 1.19 | .88 | .87 |
| csMNeed | .41 | .24 | .17 |
| csMBlock | .38 | .10 | .10 |
| csMRest | 2.64 | 1.32 | 2.25 |
| csMWide | .04 | .04 | .04 |
| csMKnow | 3.58 | .87 | 2.25 |
| csMPlain | .07 | .41 | .04 |
| csMAlone | .34 | .17 | .30 |
| csMOwn | 11.50 | 3.64 | 2.74 |
| csMGather, both | .69 | .41 | .72 |
| **light** | **20.9** | **8.1** | **9.5** |
| csMShade | .53 | .67 | .54 |
| light at 4K (today) | 60.9 (166) | 23.4 (14.7) | 31.7 (25.0) |

More than half of the street's time is rays of its own surfaces: 36 % of its pixels ask for themselves (library 19 %, classroom 14 %).

| pass | works on | does |
|---|---|---|
| csMFirst | every tile; its 64 threads are first pixels, then lamps | culls lamps by the tile's box; weighs each lamp at six surfaces that stand for the tile (one a quarter, the one turned farthest away, one that lies second in a pixel); one ray from every other pixel; writes by 4 x 4 block which lamps were reached and missed, for all surfaces and for the block's own one alone |
| csMNeed | every tile; a thread a lamp | sorts lamps: free, faint, in dispute, left out. In dispute: rays of the 24 x 24 pixels about disagree, or too few asked for what is at stake. The weakest lamps in doubt are left to the blocks as long as all of them together are under 8 % of what arrives |
| csMBlock | 4 x 4 blocks | how much of each lamp arrives (4 bits a lamp, from the 20 x 20 pixels about, same surface only); the light of all faint lamps together |
| csMNear | tiles | the list of tiles with a lamp in dispute, and the others |
| csMRest | listed tiles | the pixel's 4 (or 8) rays |
| csMWide | blocks | which lamps rays reached and missed in the 12 x 12 pixels about, from the same surface; the narrowest edge there |
| csMKnow | listed tiles | the light: lamps settled in the 12 x 12 pixels in full or not at all, the rest by the rays; which lamps have an edge at this surface; how unsure its rays leave it; surfaces that can't tell are listed for rays of their own |
| csMPlain | tiles without dispute | the light, no rays |
| csEdges, csMAlone | tiles with an edge | surfaces with too few neighbours, or left unsure: listed |
| csMOwn | listed surfaces | 16 to 64 rays each to the lamps with an edge there |
| csMGather, twice | tiles with an edge | the filter, along rows and then columns |
| csMShade | every pixel | the picture |

The second view of a blurred frame takes the first one's light where it finds the same surface (`csMAgain`), and asks all lamps of the tile where it finds none (`csMOwnAll`).

## Storage

By pixel, four layers (surfaces of a pixel) of which the last three are nearly empty: matte light and mirrored light with their weights (2 x 16-bit float x 4, twice, for the filter's two passes); the measure they are kept in (2 x 16-bit float); light known without rays (2 x 11-11-10 float); rays taken (16 bits a ray); the lamps with an edge (32 bits); roughness (8 bits).
By 4 x 4 block: reached and missed, 1 bit a lamp each, three times (128 bits each); how much of each lamp arrives, 4 bits a lamp (256 bits); light of the faint lamps (2 x 16-bit float x 4); the block's own surface (64 bits); width of edges (16-bit float, twice).
By 8 x 8 tile: the lamps that reach it (64 bits), what each may give and the chance a first ray asks it (32 bits a lamp), the sorted lists (4 x 64 bits).

64 lamps in view is a limit of the masks. A frame with more needs a list a tile in place of a bit a lamp.

## Rules that each cost a visible fault

- **A block remembers one surface.** With one memory for all surfaces of a block, gear teeth and railings took a neighbour's "blocked" for their own and came out black. A surface that lies as none of the four blocks about it does asks every lamp of its tile itself (1.3 % of the street's pixels).
- **What neighbours share is measured by what lamps could give, never by what is believed to arrive.** Where the measure hung on belief, 4 x 4 blocks stood out by 5 to 10 codes. The measure is `(sum of w^1.5)^2 / (sum of w^2)` over the lamps that count in the tile: near the sum for equal lamps, and a lamp that the next tile leaves out changes it by next to nothing.
- **The narrowest edge about sets how far light is shared**, also in blocks where all rays agree.
- **Weak lamps are judged together.** Eight bulbs of a string, 3 % each, share the shadow of one kerb: each alone may be left to the blocks, together they lost a dark line of 16 codes. The rule narrows this fault and does not end it: the thin line under the street's kerb is still too light.
- **Light is not shared between surfaces whose measures differ by more than four times.** One pixel with a wrong measure otherwise makes its neighbours flash.
- **"All rays missed" is not "dark" where that lamp is all the light there is.** Eight misses are likely when a tenth of the lamp arrives; 24 rays more settle it.
- **A lamp counts by its colour, not by its luminance** (weights .34 .46 .20): a red sign has little luminance and still colours the ground.
- **A lamp's rays are dealt by its full level, not by its level now.** While a lamp fades, the pattern of rays stays and nothing jumps.
- **A lamp seen in a shiny surface is weighed by its mirrored light too** (with Fresnel), or a wet road boils.
- **A group's own memory is taken from the caches:** 16 KB of it made passes a third slower than 4 KB.

## Error in motion

60 frames, 1080p, camera moving; the exact film beside with 512 to 1024 rays. "Moves": pixels whose error changes by more than 2 (OKLab x 100) from a frame to the next along the same surface. "Step": how far the mean error of 16 x 16 pixels jumps from frame to frame, in codes: the 99th hundredth, and the mean over the frames of each frame's worst place.

| | error | moves | step, 99th | step, worst |
|---|---|---|---|---|
| street, exact again | .147 | .29 % | .12 | .5 |
| street, today | .289 | .72 % | 1.06 | 5.0 |
| street, quality | .261 | .80 % | 1.27 | 5.2 |
| street, fast | .285 | 1.05 % | 1.42 | 5.4 |
| library, exact again | .027 | .12 % | .10 | .4 |
| library, today | .028 | .12 % | .23 | 2.2 |
| library, quality | .035 | .12 % | .35 | 2.8 |
| library, fast | .039 | .17 % | .40 | 3.1 |
| classroom, exact again | .104 | .09 % | .15 | .4 |
| classroom, today | .120 | .06 % | 1.09 | 3.1 |
| classroom, quality | .168 | .21 % | 1.7 | 4.6 |
| classroom, fast | .181 | .41 % | 2.0 | 5.7 |

A step of an area is seen from about half a code to one (the viewer's test of 2026-12-24). Neither way is under that everywhere. I looked at the worst place of the street and of the classroom frame by frame with the contrast raised: no area blinks; soft shadows hold faint blotches that change as the camera passes. The measure is by place in the picture, so a fast pan adds to it for every way.

**A lamp that fades does not disturb its surroundings**: over 62 frames of the library while a lamp dims, camera still, the picture moves as the exact one does (.001 mean, no pixel by more than 2 with *quality*).

**In dark places** (4 to 30 codes) blotches of about 5 pixels are, as RMS in codes, street .53 (today .55), library .23 (.13), classroom .45 (.35), with *quality*. A viewer sees them from .34 on: so over the whole picture the library passes and the street and the classroom do not, with either way; in its worst places (about 1.0) the library does not pass either.

## A blurred frame

Eight steps of the shutter are drawn as two views; the second takes the light of the first and the rays cover the whole shutter.

| both views, light, ms, *quality* | 1080p | 4K |
|---|---|---|
| street | 22.4 | 62.3 |
| library | 9.4 | 24.0 |
| classroom | 13.8 | 43.7 |

The classroom's second view is dear (4.5 ms): 14 % of its surfaces are not found in the first view and ask all lamps.

Error of the blurred frame, *fast*, before the last fixes: street .312 (each view with rays of its own .303), library .043 (.036), classroom .163 (.157). No films of blurred frames were made.

## When to use it

One view at 1080p, light + shading, ms. *Fast* was measured before the rays for dark places; add 1 to 2 ms.

| lamps lit | today | fast, without them |
|---|---|---|
| library 9 | 3.1 + 1.7 | 3.6 + .7 |
| library 14 | 5.7 + 1.7 | 5.1 + .7 |
| library 27 | 8.0 + 1.7 | 4.8 + .7 |
| street 8 | 6.5 + 3.0 | 6.6 + .5 |
| street 16 | 14.0 + 3.0 | 8.1 + .5 |
| street 32 | 27.1 + 3.0 | 11.4 + .5 |

Today's way costs about .3 ms for each desk lamp and .8 ms for each street lamp. The new form starts at about 2 ms in the library and 6 in the street, and grows by .05 to .2 ms a lamp.

- **No single number of lamps is right.** With *quality* the new form is faster from about 10 lamps in the street, whose lamps reach far, and from about 24 in the library, whose lamps light a table each (estimated from these rows).
- **For the first rule keep "more than eight"**, as decided: it is right for lamps that reach far, where today's way gets dear. In the library with 14 lit it costs 1.4 ms and some exactness.
- **The finer rule: count the lamps that can reach a tile, as a mean over the picture**, not the lamps of the view. csMFirst has that number (`tileActive`); I did not measure where to cut.
- Count lamps that give light in this view (after culling by reach), not lamps in the scene.
- **Where the form stops being good:** in the street the measure is lamps in dispute in a tile, which csMNeed counts. Up to 4 the error is as good as today's or better; from 5 on it is a quarter to a third worse with *fast*, a tenth to a fifth with *quality*. It is no measure for all scenes: under the classroom's tubes, whose shadows are wide and soft, the error is about twice today's at any number.

## What a lamp needs in the schema

| field | why |
|---|---|
| kind: ball, rectangle, sun | three formulas; a tube is a long rectangle |
| place, direction, and for a rectangle its second axis | |
| colour and power (lumens; a sun in lux) | |
| level over time, apart from power | rays are dealt by the full level, so a lamp that flickers does not stir the others |
| radius, or half width and half height | sets how soft its shadows are |
| cone: inner and outer angle | a ball in a lampshade |
| clearance: a distance from its middle within which nothing blocks it | a bulb inside its own glass or shade, without an exception a thing |
| casts shadow, yes or no | today's field; the study's kernels always cast |

**No reach stated by the author.** It is worked out: where a white surface facing the lamp would show less than a set part of the picture's white. **The value used here, 5e-4 for each lamp, is too coarse for many lamps together:** beside 1e-6 it darkens the street by more than one code in 15 % of its pixels, by up to 13, mostly the lamps mirrored in the wet road. The library does not change. **Use 5e-5:** then the street is off by more than one code in .03 % of its pixels, by 1.8 at most; it costs the new form 1 ms there and today's way 19. Every picture here has the same reach, so the errors above do not contain this.

A rectangle needs one correction besides: its mirrored light, taken as from a point, has no upper limit for a surface that touches it, and made a white line flash beside a shop window. The study bounds it by the half sphere; whatever formula the engine uses needs the same bound.

## What it does not do

- More than 64 lamps in a view.
- Shadows of glass in colour, or partly transparent things: a ray is blocked or not.
- Light that lamps throw on through other surfaces.
- Lamps that take part only in some moments of the shutter: a lamp's level and place are one a frame.
- A held picture under a flickering lamp costs a whole frame's light. The rays could be kept (which lamp, reached or not: 16 bits a ray) and only the passes from csMKnow on run again; not built.
- Mac: not run there. The masks and the filter need nothing special; rays do.

## What to build first in the engine

1. The masks and lists by tile (csMFirst, csMNeed, csMBlock) as a product of their own. They cost 1 to 2 ms and show at once, on real scenes, how many lamps are in dispute.
2. The light in two sums, matte and mirrored, in place of shares by lamp, as a second kind of product beside `engine.lamp_shares`; lit3d then multiplies by colours and has no loop over lamps. The kind is chosen by the number of lamps lit in the view.
3. The remaining passes, with *quality* as the preset.
4. The second view from the first.
5. Then the own rays: they are more than half of the street's time, and any gain made for today's way (the slit rule) applies to csMOwn as well.

The constants in `many.slang` are the ones measured. `EPS` in `many.py` is still 5e-4; take 5e-5.

## The first form's 17.7 ms in the street, and where they went

First rays 2.8, sets .5, rays 2.5, light and shares 4.7, own rays 6.1, gather .6. Weights kept as half floats in 4 KB of group memory, weak lamps by blocks, any hit in place of the nearest for own rays, and an early end when 8 rays agree brought it to 10.3. The rules above then brought *fast* to 18.6: more surfaces ask for themselves (36 % where it was 24 %), and dark places ask more. Of the 18.6 first rays are 1.2, sets .8, rays 1.7, light 3.2, own rays 10.5, gather .7.

## Tried and dropped

- Shares by lamp for many lamps: storage and filter grow with the number.
- Lamps drawn by chance, new in every frame: boils.
- A thread that takes the next listed surface when it is done, as the engine's csOwn has it: 3.3 ms became 9.1 here.
- Lamps in a constant buffer: no gain.
- Own rays by the nearest hit: dearer, no better here, since the edge's width comes from the shared rays.
- One loop for all own rays in place of a second one for dark places: no faster; the cost is the rays.
- Asking again wherever a block says "dark" but the lamp is strong for this surface (`SURE`): fewer black pixels in the street, but twice as many wrong ones in the classroom.
- For three large lamps (the gearbox): 2.42 ms and .082 against today's 2.54 and .056. Today's stays.
- For eight suns (hub_gear): half the time, four to six times the error. Today's stays.

## Running it

`many.py SCENE TIME WAYS [ms] [by]`: errors or times; `lampfilm.py`: films; `manypair.py`: blurred frames; `probe.py`: one surface told lamp by lamp; `codes.py`: blotches in dark and bright places. Scenes in `night.py`. *fast* is `m4`, *quality* is `m8:own=32:SETTLED=16`. Times: palladion-l4, held clocks asked for but not kept by the card's power limit. Stills, crops and films are in `~/.local/share/palladion-3d-lamps/pictures` on the owner's Mac.

