# The light of a flat sheet on cells of its own: the trial of rule 3

For [drawings in the light](../specs/2026-12-26-c12-drawings-in-the-light.md), rules 3 and 8, step 1 of its order. By `C12-cards`, 26 December 2026. Question: is the light on a flat drawn sheet right when it is asked on cells of about 4 x 4 pixels in the sheet's own coordinates, finer where neighbours differ, instead of at every pixel?

## The answer

**Yes, with two additions to the test, and the pixel itself as its end.** With them, and light known exactly at each place, no pixel in any of 17 scenes is off by more than 5 codes of 255, at 4 x 4 or at 8 x 8, and nothing swims, steps or flickers. Without them the rule holds for columns, hands, walls, floors and near lamps, and loses what is thinner than a cell: gaps between fingers, threads, tips, small holes, and a net whose pitch is a cell's vanishes whole.

1. **A place asks over its whole cell,** its rays spread over it, and not at a point or over a pixel in its middle. Then nothing can lie between places.
2. **A cell is split where its rays met something whose shadow's edge is narrower than the cell,** and some rays passed. How wide an edge is follows from how far the ray went and how large the lamp is. This is the case that study 10's rule can't see: four places that agree on the same mean of a net.
3. Study 10's rule stays beside them, in its form *bends*.
4. **What is split ends at the pixel, which asks for itself.** Cells of a pixel's size on the sheet, read between four, soften every sharp edge, by up to 91 codes, and shimmer.

**Size: 8 x 8 is as right as 4 x 4 and has a third to a half of the places** in ordinary scenes. What finds thin things is a place's rays and not how close places lie: 32 rays a place at 8 x 8 find as much as 32 at 4 x 4, for a quarter of the rays. So I'd begin at 8 x 8 if a place has 32 rays of its own, and at 4 x 4 if it has 16; with 2 rays a place either size misses thin things.

**Rule 8 fails as written for sharp shadows.** Eight moments are enough where the shadow goes no more than some 8 pixels over the sheet, or twice the width of its edge. At 32 pixels a sharp edge is off by 32 to 75 codes and is blurred by 4 pixels. Pixels that ask for themselves should spread their rays over the shutter; moments are for the cells.

## What was done

[`cells.cpp`](2026-12-26-c12-sheet-light-on-cells/src/cells.cpp) and [`sheet.h`](2026-12-26-c12-sheet-light-on-cells/src/sheet.h): lamps, sky and fill as [the light page](../specs/2026-12-24-3d-light-definition.md) has them, casters by formula, 1,024 rays for each pixel or place and lamp. The scenes are in [`scenes.txt`](2026-12-26-c12-sheet-light-on-cells/src/scenes.txt), in metres, with no engine word in it, for `3d-light`'s kernel to draw as well. `run.sh` does everything; all results are in `results/` (`table.py` prints them).

- *The sheet* is white paper (.9, matte part alone) with drawn figures that have holes and hairs, about 1 mm a pixel, 1920 x 1080; 766,000 of the pixels have cover. Only cells under a pixel with cover are asked, and the places at a cell's four corners whether they have cover or not.
- *Cells* lie on a fixed grid of the sheet with sides of 2^-k metres, k by itself for each side from the pixel's own footprint, so a "4" is 2.8 to 5.7 pixels. A cell keeps each lamp's *share*; the light without shadow is worked out at the pixel. A split cell has four of half the side; what is split at 2 pixels is asked by the pixel.
- *When neighbours agree* is study 10's rule (`c12/n4-light-coarser`, section 2): a step is one of 255 on a matte surface of a half, all lamps together. *Even*: the four differ by less than a step. *Bends*: the rows and columns about them bend so little that what lies between is right to half a step.
- *Error* is on the white sheet after the look `vivid`, in codes, and in OKLab times 100, where 2 is just visible.

What it doesn't have: the default look `film`, which has more contrast; gloss; normals; real casters; the kernel's own filter. "Exact" is 1,024 rays with the same directions everywhere, good to about half a code.

## Stills

Each scene at 4 x 4. "Study 10 alone" is *even*, asked over a pixel about each place. The next columns are the rule above. "Split": percent of the first cells, for each lamp / for the sky. "Places": thousands, everything that is asked, all sizes and the pixels; for each lamp + for the sky.

| scene | study 10 alone: % of pixels off by more than 4 codes; worst | rule above: worst | OKLab, worst hundredth / worst | split | places |
|---|---:|---:|---:|---:|---:|
| column, softbox of 1 m (edge 330 px) | 0; 1 | 1 | .16 / .3 | 0 / 0 | 57 + 57 |
| column, small far lamp (edge 1.7 px) | 0; 1 | 0 | .02 / .0 | 1.3 / 0 | 65 + 57 |
| lamp 12 cm before the sheet, a pencil between | 0; 2 | 2 | .05 / .6 | 1.4 / 0 | 63 + 57 |
| seen at 75 degrees (418,000 px) | 0; 0 | 0 | .03 / .1 | 2.8 / 0 | 46 + 37 |
| seen at 85 degrees (151,000 px) | 0; 0 | 0 | .03 / .1 | 6.0 / 0 | 26 + 19 |
| at 80 degrees, turned by 45 in its plane (123,000 px) | .07; 13 | 0 | .01 / .0 | 1.6 / 0 | 30 + 27 |
| hand 2 cm before it, softbox (edge 7 px) | 0; 2 | 3 | .07 / 1.2 | 3.0 / 0 | 81 + 57 |
| hand 2 cm before it, sun (edge .2 px) | .010; **192** | 2 | .08 / .6 | 2.4 / 0 | 72 + 57 |
| sky alone, wall, floor, ball (2,074,000 px) | 0; 2 | 3 | .19 / 1.3 | 2.1 | 168 |
| feet on the floor, a post against them | 0; 1 | 1 | .13 / .6 | 2.1 / 2.5 | 71 + 71 |
| net, pitch of a cell | **22.9; 173** | 3 | .59 / 1.0 | 32 / 0 | 363 + 57 |
| net of 9 mm, turned | .022; **118** | 2 | .12 / .6 | 32 / 0 | 362 + 57 |
| threads of 2, 1 and .5 px | .25; **156** | 1 | .03 / .3 | 6.5 / 0 | 99 + 57 |
| pinholes of 3 px | .08; **201** | 1 | .30 / .6 | 18 / 3.5 | 160 + 69 |
| star's spikes | .012; **150** | 1 | .15 / .4 | 14 / 0 | 148 + 57 |
| net as a tree's leaves, two lamps of middling size | 0; 4 | 4 | .51 / 1.4 | 71, 76 / 0 | 334, 314 + 57 |
| a drawing of thin lines alone (36,000 px) | 0; 1 | 1 | .14 / .5 | 3.5 / .2 | 11 + 10 |

![Where it holds](2026-12-26-c12-sheet-light-on-cells/holds.png)

*The worst place of four scenes with the rule, 8 times: each pixel's light, cells, their difference 8 times over grey, who answered (grey the first cells, blue those of 2 pixels, orange the pixel, black no drawing). Column with the small lamp; hand with the softbox; 85 degrees; sky and ball. I can't tell the first two apart in any.*

![Where study 10's rule alone fails](2026-12-26-c12-sheet-light-on-cells/fails.png)

*With study 10's rule alone: a gap between fingers, a thread, a tip, a net of a cell's pitch, pinholes.* Pieces are cut out, with straight ends. A thread as a dashed line shows at once at normal size.

![The same with the rule](2026-12-26-c12-sheet-light-on-cells/mended.png)

*The worst places of the same scenes with the rule, first cells of 8 x 8 (blue 4, green 2).*

- *Even* alone splits 23% of a softbox's wide soft edge for no gain; *bends* none of it. But *bends* asked over a pixel misses the same thin things (189 codes).
- Splitting the neighbours of split cells too (study 16's closing) mends tips only in part: the thread's worst place goes from 156 to 64 codes, the net and the pinholes stay lost.
- Each of the two additions is needed: asking over the whole cell without the test of what was met leaves the net an even grey (126 codes) and all else right to 7.
- **Keep the share and not the light.** Before the near lamp, cells that keep the light split 21% with *even* where shares split 2%.

### Sizes

Worst code; thousands of places, all lamps and the sky, with the rule. "At once": what is split goes to the pixel with no size between.

| | 2 x 2 | 4 x 4 | 8 x 8 | 4 x 4, at once | 8 x 8, at once |
|---|---:|---:|---:|---:|---:|
| column, softbox | 1; 424 | 1; 113 | 2; 31 | 1; 113 | 2; 31 |
| column, small lamp | 0; 430 | 0; 121 | 0; 42 | 0; 123 | 0; 51 |
| near lamp | 2; 428 | 2; 120 | 2; 40 | 2; 123 | 1; 53 |
| 85 degrees | 0; 129 | 0; 45 | 0; 22 | 0; 45 | 0; 25 |
| 80 degrees, turned | 0; 193 | 0; 56 | 0; 19 | 0; 56 | 0; 19 |
| hand, softbox | 4; 442 | 3; 138 | 4; 59 | 1; 136 | 2; 64 |
| hand, sun | 1; 434 | 2; 128 | 2; 49 | 2; 131 | 2; 61 |
| sky, wall | 3; 566 | 3; 168 | 4; 73 | 3; 180 | 4; 143 |
| feet on the floor | 1; 443 | 1; 142 | 2; 62 | 1; 149 | 2; 108 |
| net, pitch of a cell | 2; 664 | 3; 420 | 2; 357 | 3; 357 | 2; 284 |
| threads | 0; 452 | 1; 156 | 1; 82 | 1; 163 | 1; 126 |
| pinholes | 1; 486 | 1; 228 | 1; 169 | 1; 283 | 1; 434 |
| star | 1; 482 | 1; 205 | 1; 139 | 1; 222 | 1; 232 |
| leaves | 4; 841 | 4; 704 | 5; 681 | 4; 1300 | 4; 1452 |

- *Steps between are hardly worth their passes* at 4 x 4: at once costs at most 7% more places in the ordinary scenes and fewer under the nets, 24% more with the pinholes, but 1.8 times as many under the leaves.
- *Groups.* The kernel takes cells in whole groups of 8 x 8: at 4 x 4 the figures touch 1,137 groups, 73,000 places where 57,000 are wanted; at 8 x 8 361 groups, 23,000 for some 16,000.
- *Slant and turn.* At 80 degrees and turned by 45 in the plane the first cells of "4" hold 5 pixels each, not 14, since neither side of a cell is foreshortened by itself: three times the places a pixel. Right all the same; at 85 degrees it would be nearer six (reckoned).

### The end of a split

With a last cell of a pixel's size on the sheet, read between its four places, .3 to 1.6% of the pixels are off by more than 4 codes in the scenes with sharp edges, 13 and 20% under the nets; worst 8 to 91.

![Cells of a pixel's size as the end](2026-12-26-c12-sheet-light-on-cells/sheet_end.png)

*Column; 80 degrees turned; a thread, which becomes a grey band.* A better read, over the pixel's whole footprint, would mend a part of it and wasn't tried.

## How many rays

All above is with light known exactly at each place. With 2 to 32 rays a place, turned at random and *without any filter over neighbours* (so worse than the kernel will be):

- **Study 10's step can't be the test then.** At 16 rays the grain alone is many steps: *even* and *bends* split 30% of the softbox's edge cells and 90% of the sky's, 554,000 to 569,000 places for 113,000, 2.5 million for 168,000. A share's difference of .25, as in study 10's trial, takes their place, with the test of what was met. With exact light that pair leaves .7% of the pixels off by more than 4 codes for the hand under the softbox (40 at worst), and none if an edge counts as narrow up to 4 cells; .4% for the sky, 1.3% for the leaves (.1% up to 4 cells).
- **To find thin things a place needs 16 to 32 rays of its own.** The thread, 4 x 4, worst codes at 2, 4, 8, 16, 32 rays: 150, 115, 57, 55, 4; the star 172, 156, 127, 60, 23. At 8 x 8 with 32 rays: 4 and 24. So 32 rays on 8 x 8, half a ray a pixel, find what 32 on 4 x 4 do. 16 on 4 x 4 is one a pixel, which is what a view's first pass asks today.
- The kernel's plan, 2 rays a place and 16 to 32 taken from neighbours, draws the soft parts well. But the rays that would find a thread are then 2 for 16 pixels. Its test should ask for the hits in the cell and the ring about it at the least, and thin things will still be missed now and then.

![Grain, and what 8 rays miss](2026-12-26-c12-sheet-light-on-cells/grain.png)

*Softbox's edge at 16 and at 32 rays; a thread at 8 rays a place; the sky at 32; and, for comparison, the leaves with exact light.*

## In motion

10 frames each: the camera goes past and nearer; it goes back over the distance where the whole sheet changes to coarser cells in one frame; the lamp moves. Study 10's measure: how much the error changes from a frame to the next, RMS in codes of a pixel, of 4 x 4 and of 12 x 12; the worst jump of a square of 12; how many of 14,400 squares ever jump by more than 4. (Today's 1080p in study 10, which includes its grain: .8 to 1.4, .4 to 1.0, .1 to .4; 1 to 670 squares of 57,600.)

| exact light at the places | pixel | 4 px | 12 px | worst jump | ever |
|---|---:|---:|---:|---:|---:|
| the rule, 4 x 4: 4 scenes going back over the ladder's step | .02 to .45 | .01 to .11 | .01 to .05 | .9 | 0 |
| the rule, 4 x 4: 8 scenes, camera | .01 to .16 | .01 to .10 | .00 to .04 | .8 | 0 |
| the rule, 4 x 4: 8 scenes, lamp | .00 to .16 | .00 to .14 | .00 to .10 | .8 | 0 |
| the rule, 8 x 8: all of these | .00 to .46 | .00 to .19 | .00 to .15 | 1.9 | 0 |
| *bends* over a pixel, no more: hand under the sun, camera | 1.5 | 1.0 | .36 | 31 | 11 |
| the same: threads, camera | 3.0 | 1.2 | .39 | 14 | 61 |
| ending in cells of a pixel's size: 80 degrees turned, camera | 2.5 | 1.5 | .89 | 9.8 | 83 |

- **Nothing swims, steps or flickers with the rule.** The ladder's step is not seen: both sizes are right to a code or two on either side of it, so no mixing between steps is needed.
- *Without the additions* the holes stay where they are on the sheet and change by whole cells while a shadow goes over them.
- *Grain is what may flicker.* It lies still on the sheet under a camera. With 16 rays and no filter, in the softbox's wide edge, it changes by 2.1 codes a pixel when the lamp moves and 130 squares jump; at 32 rays 1.0 and 1; at 8 x 8 with 32 rays 1.1 and 76, since the same grain is coarser. The kernel's filter has to be judged by this on 8 x 8 before that size is taken.

![A thread's shadow while the lamp moves](2026-12-26-c12-sheet-light-on-cells/moving.png)

*Four frames with* bends *over a pixel: 14 cells in a row of a thread's shadow are missing, and come back all at once when it reaches the next row of places.*

## In a shutter

The light kept at n moments, each of 64 instants reading the moment nearest to it, against each instant's own light. Worst code / pixels in a row that are off by more than 8, for a wide sheet that slides by "way" pixels:

| edge of the shadow | way | 1 | 2 | 4 | 8 | 16 | 32 |
|---|---:|---:|---:|---:|---:|---:|---:|
| .2 px and up (hand, sun) | 4 | 76 / 21 | 52 / 11 | 26 / 3 | 12 / 0 | 5 / 0 | 3 / 0 |
| | 8 | 101 / 41 | 76 / 21 | 49 / 11 | 27 / 3 | 12 / 0 | 5 / 0 |
| | 32 | 127 / 105 | 117 / 75 | 100 / 41 | **75 / 21** | 52 / 10 | 27 / 2 |
| 1.7 px (column, small lamp) | 4 | 32 / 4 | 14 / 1 | 7 / 0 | 1 / 0 | 0 / 0 | 0 / 0 |
| | 8 | 65 / 7 | 33 / 4 | 16 / 1 | 5 / 0 | 2 / 0 | 1 / 0 |
| | 32 | 86 / 28 | 80 / 15 | 64 / 7 | **32 / 4** | 14 / 1 | 4 / 0 |
| | 128 | 91 / 139 | 90 / 57 | 85 / 28 | 79 / 14 | 64 / 7 | 34 / 4 |
| 7 px (hand, softbox) | 8 | 30 / 26 | 13 / 4 | 5 / 0 | 4 / 0 | 3 / 0 | 2 / 0 |
| | 32 | 99 / 102 | 56 / 70 | 29 / 25 | 14 / 5 | 6 / 0 | 4 / 0 |
| 330 px (column, softbox) | 32 | 4 / 0 | 2 / 0 | 1 / 0 | 1 / 0 | 1 / 0 | 0 / 0 |
| | 128 | 21 / 49 | 10 / 13 | 4 / 0 | 2 / 0 | 1 / 0 | 1 / 0 |
| 1.7 px; **the lamp goes, the sheet rests** | 8 | 67 / 7 | 22 / 5 | 7 / 0 | 1 / 0 | 1 / 0 | 1 / 0 |
| | 32 | 86 / 30 | 48 / 25 | 25 / 12 | 7 / 0 | 3 / 0 | 0 / 0 |

- **It is the step that counts:** the way between two moments. For 6 codes at worst it may be a quarter of the edge's width, but needn't be less than half a pixel under the sun, or a pixel at an edge of 1.7. So 1 moment serves a softbox's wide shadow at 32 pixels, 8 serve the 7-pixel edge up to 16, and a sharp shadow wants one moment for each pixel of the way.
- An arm of 24 pixels that crosses the shadow needs as many as the wide sheet: 28 codes at 8 moments and 32 pixels, over 4 pixels.
- **A sharp edge is asked by the pixel anyway,** so the cure costs no place: such a pixel spreads its rays over the shutter's instants, each with the drawing of the same instant. That is what the exact column is. Moments are then for cells alone, whose edges are at least a cell wide, and 8 hold up to a way of twice the edge's width.
- **Where the drawing rests in the picture and the light moves** one picture is enough: the mean over the shutter, its rays spread in time. It is the exact answer, where moments would draw steps.

![In a shutter](2026-12-26-c12-sheet-light-on-cells/shutter.png)

*32 pixels of way. Each block from the top: exact, then 1, 2, 4, 8, 16, 32 moments. A wide sheet past the column's sharp shadow; an arm of 24 pixels there; a wide sheet past the hand's soft one. The shadow stands still in the picture and too few moments blur it.*

## What it asks of the design

1. *Rule 3, the test:* a place's rays are spread over its cell; besides study 10's test, a cell is split where some rays of its places met and some passed and the narrowest edge met is narrower than the cell. So the answer to a place needs one more number, the width of the narrowest edge met (or how near the nearest hit was). The engine's own kernel learns such a width by 4 x 4 pixels today (`csRest`).
2. *Rule 3, the end:* what is split is asked at the pixel for the pixel's own footprint, and isn't kept with the sheet. So a sheet at rest keeps its cells while the camera moves, and its sharp edges are asked again: 1 to 6% of the first cells in ordinary scenes. "Nothing changes with the camera but how fine the cells are" holds for the cells alone.
3. *Rule 3, the size:* first cells of 8 x 8 with 32 rays, or 4 x 4 with 16, by which is quicker; and straight from there to the pixel, unless a scene like the leaves decides otherwise.
4. *Counts:* 57,000 places a part at 4 x 4 for a sheet that fills 37% of the picture, 31,000 to 72,000 with 8 x 8 for lamp and sky together in the ordinary scenes. The page's 40,000 to 130,000 for a usual shot holds at 4 x 4 for one or two parts.
5. *Rule 8:* moments by the way over the edge's width, for cells; the shutter's instants at pixels that ask for themselves; one mean where the drawing rests.
6. *Still open:* all of it with the kernel's filter and real casters, above all grain in wide soft edges and the sky on coarse cells while a lamp moves; a sheet turned in its plane and seen at a slant, whose cells should perhaps follow the slant.
