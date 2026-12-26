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
- Four shared rays at half the size in place of two bring nothing, so what swings is not the grain of wide edges. Where it is hasn't been looked at.

### Times

The lamps' shares alone, one step a frame, palladion-l4, the middle of 40 frames, limit .25, ms:

| | 1080p | 4K today | 4K trial | of it: half-size surfaces, the read, own rays |
|---|---:|---:|---:|---|
| container_port | 3.53 | 9.33 | 6.81 | .62, 1.72, 1.45 (at both sizes) |
| hub_gear, 3 nodes | 5.29 | 13.87 | 11.47 | .74, 3.52, 2.76 |
| classroom | 1.47 | 4.56 | 4.78 | .56, 1.74, .95 |
| gearbox | 6.22 | 22.75 | 9.52 | .55, 1.59, 1.56 |

- **The read costs too much:** 1.2 to 1.7 ms for each node of three lamps, for it looks for the places anew each time. Which places answer for a surface has no lamp in it. So it is found once a view (`joins.slang`, 12 bits a surface), and each node only reads and mixes four words. Built (bb414ff15d), times still to come.
- What was at half the size for the lamps can serve the sky by the same words.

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

## 5. Next

1. The times and pictures with the joins; what still swings; the limit between .06 and .25.
2. Whole films at 1080p and 4K by pass on the 52nd's joined head, all eight, with the head's one lookup of materials (`c12/n6-light-at-place`), packages built from the same tree.
3. **The whole of a pixel's shading by the same rule**, and not the lamps alone: materials, lamps, sky and shading are 34.5 of the 47.5 ms. A place at half the size gets all of them, as a 1080p frame does; the finished light of the four about a pixel decides, in the codes that the eye sees, whether what lies between them will do; the rest is shaded at 4K. First how much of finished 4K pictures is known that way.
4. Then what is left of authors' materials at 4K: which textures and patterns have any detail there.
