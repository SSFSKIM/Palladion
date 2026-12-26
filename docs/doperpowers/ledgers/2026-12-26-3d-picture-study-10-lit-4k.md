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

It must know the thing and not only the plane: rails, seams and painted marks lie on others by less than a pixel, and by the plane alone they took the light of what is beneath (`container_port`: .42% of the picture off by more than 16 codes, .13% today).

Against 256 rays a lamp, at 4K, one frame each, limit .06 of the light; percent of the pixels off by more than so many codes:

| | today: >2, >4, >8 | trial: >2, >4, >8 | fresh places: today, trial (at half the size + here) |
|---|---|---|---:|
| hub_gear 1050 | .33, .15, .06 | .31, .14, .05 | |
| classroom 100 | 1.16, .71, .32 | 1.24, .76, .36 | 294 k, 200 + 460 k |
| gearbox 1000 | 3.05, .98, .29 | 3.71, 1.29, .32 | 236 k, 127 + 603 k |

These are of the form that matched by plane alone. Times, `container_port` with things matched, and motion are still to come. In motion a place that goes from read to fresh and back must not swing: 3d-light's trial of the like for the sky was kept back for that.
