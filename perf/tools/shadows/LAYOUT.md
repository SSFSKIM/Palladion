# Soft shadows: the settled form, for whoever writes the engine's kernels

One way for the L4 (rays), one for a machine without fast rays (kept maps). Both give each lamp's share of light at each surface of a pixel, from the frame alone. The code that was measured is `fast.slang` (L4) and `csMaps` in `shadow.slang` (maps); `study.py: fast()` is the order of the passes.

## The idea both share

A lamp is sampled at 64 points. A pixel asks only 4 of them; its neighbours in a 4 x 4 block ask the other 60, and a small filter along the surface puts the 64 together. Where an edge is wide the filter spans 8 x 8 pixels, whose four blocks hold four different points in each of the 64 cells of the lamp: 256 points for the same rays. The pattern repeats every 8 pixels and never changes with the frame number, so nothing depends on earlier frames and nothing boils.

## What a pixel with several triangles gets

Its four samples are grouped into surfaces: same material, normals within about 25 degrees, planes within 1.5 pixels. Two triangles of one smooth thing are one surface; a chair's leg before the floor makes two; the most is four. Every surface has its own rays, its own filter and its own light, and asks from the middle of the samples it covers, on its own plane. A neighbour is accepted by plane and normal, whichever of its surfaces matches. Shading then reads the light by pixel and surface. In the classroom 6 % of pixels hold more than one surface.

## L4: buffers

Per pixel and surface, as arrays of 4 layers of which layers 1 to 3 are touched only where a pixel holds more surfaces:

| buffer | format | holds |
|---|---|---|
| K | 2 x 32 bit | depth; triangle's normal (2 x 14 bit, octahedral), number of surfaces (4 bit) |
| S | 2 x 32 bit | shading normal (2 x 11), samples covered (4), moving group (6); triangle |
| V, V2 | 10-10-10-2 | the light of three lamps; in the 2 bits: 0 shared, else the pixel asked for itself and 1 still shares along its row, 2 along its column, 3 with nobody |
| D | 11-11-10 float | width of the edge met by the first ray, metres |
| B, W | by 4 x 4 pixels: 32 bit; 4 x 16 bit float | which lamps some first ray reached and some missed; mean width of the edges |
| lists | by tile of 8 x 8; by surface | tiles to work on; surfaces that ask for themselves (8 bytes each) |

The points: 4 runs of 64, each `(lamp x, y, place in the pixel x, y, moment of the shutter)`, 32 bytes. Scrambled Sobol points; the k-th of every run lies in the same cell of an 8 x 8 grid on the lamp.

The ray structure: still things one structure built once; each thing that moves as a whole one structure built once and placed at 8 moments of the shutter, a mask bit a moment; what bends is refitted or rebuilt a moment (times below).

## L4: passes in order

Times are ms on a quiet L4 (the best tenth of 40 frames), one view, 2 rays a pixel; in brackets 4 rays where that differs. Rays took the nearest hit. The GPU ran against its power limit, so its clock was not held at the most.

| pass | classroom, one sun, 1080p | 4K | gearbox, three large lamps, 1080p | 4K |
|---|---|---|---|---|
| 1 keys | 0.45 | 1.74 | 0.44 | 1.77 |
| 2 first rays | 0.27 | 1.05 | 0.52 | 2.16 |
| 3 tiles that need more | 0.01 | 0.01 | 0.01 | 0.02 |
| 4 the other rays | 0.10 (0.25) | 0.26 (0.65) | 0.55 (1.31) | 2.02 (5.39) |
| 5 tiles with an edge | 0.02 | 0.04 | 0.02 | 0.05 |
| 6 who is alone | 0.13 | 0.26 | 0.24 | 0.89 |
| 7 own rays | 0.47 (0.36) | 0.78 (0.64) | 0.64 (0.49) | 1.27 (0.98) |
| 8 filter, both ways | 0.14 | 0.35 | 0.37 | 1.58 |
| **2 to 8** | **1.13 (1.19)** | **2.77 (3.03)** | **2.36 (2.96)** | **8.01 (11.2)** |
| second view from the first | 0.26 | 0.89 | 0.26 | 0.76 |
| structure, rigid movers at 8 moments | none | none | 0.13 | 0.13 |

Groups of 16 x 16 pixels in place of 8 x 8 were tried. The first rays, the one pass here over the whole picture with shared memory and a barrier, were 7 to 8 % slower with them in the classroom and no faster in the gearbox, with the threads row by row in the classroom and with 8 x 8 after 8 x 8 in both scenes. All passes stay at 8 x 8.

Own rays may be 32 instead of 16: the thinnest stripes of light on a floor, a pixel wide, then lose nearly all of their dashes (0.81 codes of error there against 1.25). It adds 0.45 ms at 1080p and 0.76 at 4K in the classroom, 0.64 and 1.35 in the gearbox, once a blurred frame.

Pass 1 is not in the sums. It repeats the vertex fetch that shading from triangle numbers does, so fold the two; left as a pass of its own it costs a blurred frame 0.9 ms at 1080p and 3.5 at 4K.

What bends, ms a moment of the shutter, by its triangles:

| | 92 thousand | 827 thousand |
|---|---|---|
| refitted | 0.17 | 0.53 |
| rebuilt, for a fast build | 0.44 | 2.2 |
| rebuilt, for fast rays | 0.56 | 3.0 |

Two moments are enough for a sheet that bends slowly beside the shutter; a structure takes 5.6 and 50 MiB.

1. **Keys**: K and S from the triangle numbers of the 4 samples. An engine that shades from triangle numbers has most of this at hand.
2. **First rays**: one ray a surface a lamp, over the whole picture. The first point of neighbours lies in different quarters of the lamp. The thread group writes B and clears W.
3. **Tiles that need more**: a tile of 8 x 8 pixels, with the ring of 4 x 4 blocks about it (256 first rays), is listed if some ray reached a lamp and some missed it.
4. **The other rays** in those tiles, joined with the first; W from the widths met.
5. **Tiles with an edge**, by W with its ring; and a second list one step taller, for the pass across that feeds the pass down.
6. **Who is alone**: for each surface, how much of the filter's window its neighbours fill along the row and along the column. Under 0.8 in all, and with rays seen near by that differ, it is listed to ask for itself. It only lists: writing here would make the answer hang on the order of the threads.
7. **Own rays**: 16 a listed surface, 64 surfaces a group, dispatched by the list's length. A surface whose row (or column) is full takes the set of its place in it (4 sets of 16 make up the 64) and goes on sharing that way; one with nobody takes the same first 16 as every other such surface, since other points would leave a pattern of dots.
8. **Filter across, then down**, each by its list. Weights 1 2 2 2 1; in full where the edge is 8 pixels wide or more; 1 2 1 or less where it is under 4; growing to 1 2 2 2 2 2 2 2 1 between 16 and 32. The filter may thus reach over a quarter of an edge: twice as far was measurably soft.

**The second view of a blurred frame** runs one pass in place of 2 to 8: each surface goes to where it was in the first view (movers by their transform at that view's moment), takes the light of the up to 4 pixels there that lie on its plane, and is listed for own rays when it finds none. The rays of the first view must cover the whole shutter's moments, not its half.

## Rules that cost a day each when broken

- **Compare by plane, never by depth.** A neighbour belongs if its point lies within 1.5 pixels of my surface's plane and its normal within about 25 degrees.
- **The width of an edge is learned by 4 x 4 block, not by pixel.** A pixel whose own rays all pass knows no width and would stay a bright dot.
- **Nothing decided from neighbours may be written where they still read.** See pass 6.
- **Any-hit rays make the picture depend on the shape of the ray structure**: which blocker is met first sets the edge's width. Nearest hit costs about a tenth more and does not. With nearest hit a refit should give the picture of a rebuild (reasoned, not tested); still, refit from one structure at rest, not from the last frame's.
- **The first of each four points must turn from pixel to pixel**: consecutive Sobol points visit the lamp's quarters in turn, so "the first of four" is one quarter of the lamp everywhere, and shadows from the other three are missed.
- **A surface's plane is asked at the middle of the samples it covers**, not at the pixel's centre, which may lie off a thin thing.
- **Where parts pass through one another the middle of the samples may lie inside one of them**, and every ray from there is blocked: a black pixel, in the exact picture as well. So when a surface's samples lie more than a tenth of a pixel apart along its normal, take the sample's own place and triangle that is nearest the middle instead. An engine that asks once a pixel at a mean of samples has the same fault; one that shades each sample at its own place does not.
- **A point of a lamp under the surface's horizon must be replaced, not left out.** With a lamp half under the horizon some pixels hold no point that can light them; "nothing asked" then goes into the average as full light, in stripes. Take the next point of the run that the surface sees.
- **Rays start 0.5 mm and 1/10,000 of the depth off the surface** along the triangle's normal, not the shading normal.
- **The list of own surfaces needs a bound.** The study gives it 2 entries a pixel; the most seen is 0.14.
- **Glass** is a triangle that is not opaque: the ray goes on and multiplies what each layer lets through, and the layer's distance counts as a blocker's for the width. The answer does not depend on the order of the layers.

## Maps, where rays are slow

- Points a lamp: 16 maps of 2048 x 2048 for a sun (its edges are narrow, and what limits it is the texel), 64 of 1024 x 1024 for a lamp with an area (what limits it is the number of points). Either is 134 MB a lamp at 16 bits, 179 MB with levels.
- A texel's four depths are gathered and each is compared with **the receiver's plane at that texel**, not with one depth. This is what allows an offset of 0.3 texels and is worth more than four times the texels.
- Lay the maps of a lamp side by side **by place**: tiles of 126 texels with a border, all points' tiles of one place together. Whole maps one after another cost up to 10 times the time, since every read of a pixel falls on another page of memory.
- 4 reads a pixel, shared with neighbours and filtered as above.
- Movers go to maps of their own, drawn every frame, each lamp point at its own moment. Join them with the kept maps **by the nearer depth before the compare**, so that a thing that starts to move changes nothing.
- The level read is a whole one, from the pixel's size on the surface. Every level is drawn, none is averaged from a finer one.

Times on the L4, for the number of reads only (the filter is the older, slower one), 1080p and 4K:

| | reads and filter | movers, a frame | kept maps, once |
|---|---|---|---|
| classroom, 16 maps | 1.04, 3.5 | none | 3.0 |
| diorama, 16 maps | 0.77, 2.7 | 1.1 | 5.8 |
| gearbox, 3 lamps of 16 maps | 3.8, 26.5 | 6.0 | 8.2 |
| gearbox, 3 lamps of 64 maps | 36, 100 | 9.9 | 13.8 |

The last two rows are the L4 running out of cache, and the reason it should use rays. Nothing has been timed on a Mac. Its reads a pixel are 4 gathers a lamp, twice that where something moves, and 8 to 16 neighbours for the filter.

## The sky

The light of the sky, and the reach-limited light that fills corners, come from one set of rays over the half sphere by the cosine, shared and filtered as above, a hit's distance standing for the width. Asked at every pixel (4 rays) that costs 3.4 ms at 1080p and 12.7 at 4K for the classroom. The settled form asks coarsely:

1. **Coarse picture**: one pixel in 2 x 2 at 1080p, in 4 x 4 at 4K, takes the surface of one of its middle pixels: the nearest and the farthest in turn, like a chessboard, so that both sides of an edge have one near by. It keeps which pixel that was, and asks from there.
2. **4 rays** each, then passes 5 to 8 on the coarse picture, 16 own rays where a coarse pixel is alone. In o.z it keeps the share of hits nearer than 2 coarse pixels.
3. **Up**: every surface of the picture takes the up to 4 coarse pixels on its plane.
4. **Own rays**, 16, where it found none, or where over a quarter of the hits were that near: contacts.

The second view of a blurred frame takes the sky with the lamps' light in the same pass: 0.13 ms more at 1080p, 0.33 at 4K.

Quiet L4, ms. "Blurred" is the sky's whole price in a blurred frame; "all light" adds one sun and the second view:

| | sky | blurred | all light | error of the sky's share, of the fill's |
|---|---|---|---|---|
| classroom 1080p, 2 x 2 | 1.42 | 1.55 | 2.91 | 0.7 %, 1.6 % |
| classroom 4K, 4 x 4 | 3.01 | 3.35 | 7.02 | 0.7 %, 1.6 % |
| diorama 1080p, 2 x 2 | 0.86 | 0.96 | 2.06 | 0.9 %, 0.6 % |
| diorama 4K, 4 x 4 | 1.77 | 2.0 | 4.61 | 0.9 %, 0.5 % |

The aim was 0.6 and 2.5 ms for a blurred frame. The classroom misses it. What was left out:

- 4 x 4 at 1080p: 0.89 ms (0.59 with fewer own rays). Ragged contacts and broken black gaps that crawl.
- 4 x 4 at 4K with 8 coarse own rays and none for contacts: 2.05 ms, 2.4 blurred, inside the aim. Rows of dots in narrow gaps, dashes on thin lines.
- 2 rays in 2 x 2: 0.85 ms at 1080p. Streaks near contacts.
- 8 rays in place of 4: the error hardly moves, so the places are too far apart, not the rays too few.
- Short rays at every pixel (20 cm) and a coarse part for the rest: 2.9 ms at 1080p, 8.1 at 4K, and no better: the short part has edges of its own and needs the whole filter.
- Kept maps of directions for the sky's own light with short rays for the fill: not built as one. The maps alone cost 1.7 ms at 1080p, more than this whole form, and rays cut at the fill's reach save only a quarter of the rays' time.
- One filter for the sky and the lamps: not built. On the coarse picture the sky's filter is 0.13 ms at 1080p and as much at 4K; there is little left to join.

Without rays: 64 kept maps of 1024 x 1024, one a direction, evenly over the upper half sphere, 4 read a pixel and shared (134 MB). Filter what arrives and what could arrive apart, then divide. Error of the sky's share: 1.0 % in the classroom, where the light comes through windows, 0.9 % in the diorama. Everything must be drawn into them, also what is marked as casting no shadow, or the light comes in through the walls. **They cannot give the reach-limited part**: a map keeps what is nearest the sky, which indoors is the ceiling.

Screen-space horizons cannot see windows: indoors they give 60 to 80 % of the sky where 2 % arrives. They may stand for the reach-limited part alone.
