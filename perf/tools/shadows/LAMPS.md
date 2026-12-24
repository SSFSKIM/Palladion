# Many local lamps with soft shadows

How the renderer should light a scene with more than eight lamps in view: a library with 27 desk lamps, a street at night with 61, a classroom under 8 tubes, each lamp with its own level over time. A study on kernels outside the engine. The code is `many.slang`; the order of the passes is `Many.many` in `many.py`.

## The result

@@RESULT@@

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

Measured 2026-12-24 on palladion-l4 with nobody beside; the card's power limit kept its clock under the most (1.3 to 1.6 GHz at the lowest). Best tenth of 40 frames. 4 rays a pixel, 16 own.

| | street, 61 lit | library, 14 lit | classroom, 8 tubes |
|---|---|---|---|
| csMFirst | 1.13 | .87 | .86 |
| csMNeed | .39 | .24 | .17 |
| csMBlock | .36 | .10 | .10 |
| csMRest | 1.66 | .71 | 1.46 |
| csMWide | .03 | .04 | .04 |
| csMKnow | 3.09 | .79 | 2.08 |
| csMPlain | .08 | .41 | .04 |
| csMAlone | .33 | .15 | .30 |
| csMOwn | 7.74 | 1.14 | 1.33 |
| csMGather, both | .64 | .35 | .67 |
| **light** | **15.5** | **4.8** | **7.1** |
| csMShade | .54 | .68 | .55 |
| light at 4K | 48.2 | 17.2 | 26.2 |
| second view of a blurred frame, 1080p | 1.3 | .9 | 1.7 |
| the same, 4K | 2.3 | 2.3 | 6.2 |

Half of the street's time is rays of its own surfaces: 36 % of its pixels ask for themselves (library 19 %, classroom 14 %).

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
- **Weak lamps are judged together.** Eight bulbs of a string, 3 % each, share the shadow of one kerb: each alone may be left to the blocks, together they lost a dark line of 16 codes.
- **A lamp counts by its colour, not by its luminance** (weights .34 .46 .20): a red sign has little luminance and still colours the ground.
- **A lamp's rays are dealt by its full level, not by its level now.** While a lamp fades, the pattern of rays stays and nothing jumps.
- **A lamp seen in a shiny surface is weighed by its mirrored light too** (with Fresnel), or a wet road boils.
- **A group's own memory is taken from the caches:** 16 KB of it made passes a third slower than 4 KB.

@@REST@@
