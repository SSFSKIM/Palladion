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

The number of own rays is a value of the preset: 16 unless it says otherwise, and 32 can be chosen: the thinnest stripes of light on a floor, a pixel wide, then lose nearly all of their dashes (0.81 codes of error there against 1.25). It adds 0.45 ms at 1080p and 0.76 at 4K in the classroom, 0.64 and 1.35 in the gearbox, once a blurred frame.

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
- **A surface shares or asks for itself lamp by lamp.** Pass 7 marks the surface as a whole, so one that asks for itself at one lamp's narrow edge also stops sharing the others: where another lamp's wide edge crosses it, its 4 raw rays stay as grain. `fast.slang` still has this fault. The engine keeps which lamps a surface asked and lets the filter go on for the rest (`shares` in `shaders/shadows/shared_rays.slang`).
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

The last two rows are the L4 running out of cache, and the reason it should use rays. 

### On a Mac

An M2 Pro at 1080p, ms, both ways run by the same code through Metal, Metal's own ray queries included. By the wall clock: a command buffer with the pass in it many times, less a shorter one. On an L4 this agrees with its time stamps to 0.3 ms.

| | classroom, one sun | gearbox, three large lamps |
|---|---|---|
| maps: reading and the older filter | 3.5 | 6.1 |
| maps: what moves, drawn each frame | none | 36.8 |
| kept maps, once | 10.7 | 45.5 |
| rays: 2 a pixel, 4 a pixel | 7.1, 7.0 | 26.6, 28.9 |
| second view from the first | 1.2 | 1.0 |

- **Reading 64 maps a lamp is cheap there**: 6.1 ms where the L4 needs 36 to 40. Maps are half the price of rays for a sun and less than a quarter for three lamps, as long as nothing moves.
- **What moves is the maps' price**: 192 layers of five levels in the gearbox, 37 ms, more than the rays cost. Fewer points for the movers' own maps, or rays for them alone, is what the Mac's form still needs. Neither was tried.
- The sky's light of a key view (4 rays, every pixel) is 68 ms, taking a frame's share from two of them 1.4, what they do not show 0.1.
- One run each, on the machine as it was, the gearbox's with other work on the processor (load 19).

## The sky: from key views

The light of the sky, and the reach-limited light that fills corners, come from one set of rays over the half sphere by the cosine. The still scene's share of it does not change while the camera moves, so it is lit at a few fixed times and carried. Code: `keyviews.py`, and `csNear`, `csFromKeys`, `csChosen` in `fast.slang`.

**A key view** is the still scene, drawn without what moves from the camera of its own time, unblurred, in the buffers K and S, and lit at every pixel: 4 rays, then passes 5 to 8. K and the light are kept. It depends on the scene and its time alone.

**A frame** takes its light from the key view before it and the one after:

1. **What moves** (only where something does): tiles where a mover shows, or can cover more than a tenth of a surface's half sphere. A still surface there sends 4 rays into a structure that holds the movers alone. A ray that meets one goes into the still scene as well, and what it would have brought there is the light lost. A mover's own surface asks for all of its light. Then passes 5 to 8.
2. **From the key views**: each still surface looks up its place in both, among 4 pixels, by plane and normal, as the second view of a blurred frame does. Found in both: `a + (b - a) * w`, w the frame's place in time between them, each weighted by how much of the 4 pixels it found. Found in one: that one. Then the lost light is taken off.
3. **What neither shows** asks for itself with 4 rays in the tiles that hold such surfaces, then passes 5 to 8, where the light carried over stands beside it as neighbours. So no edge shows between carried and fresh light (seen at 10 times the contrast in the sideways move).
4. The second view of a blurred frame takes all of it from the first in the lamps' pass, as before.

**Size**: the picture's at 1080p, half of each side at 4K. Half at 1080p is a sound cheaper choice.

**When**: a key view where the camera starts to move and one where it stops. Between them the next one stands at the first frame where frames times metres gone since the last passes 9, or the camera has turned 25 degrees, or 64 frames have passed. Count from the start of the scene or the last cut. The product is a constant because what neither view shows grows with the way between them (3 to 6 % of the picture a metre in the classroom) and is paid every frame, while a key view is paid once in N frames; the sum is least there. It gives 12 to 25 frames in the classroom's dolly and 42 in the diorama. The 9 is for things a few metres away; a scene of another size needs it scaled with its distances.

**Holds**: with the camera still both key views are the same bytes and so is every frame. Checked: 10 of 10 and 14 of 14 frames equal; and six moving frames the same drawn forwards, backwards and each by a renderer of its own.

Quiet L4, ms, middle of 40. "Blurred" is the sky's whole price a frame: both reads, fresh light, the key views' share and the second view (0.13 at 1080p and 0.33 at 4K in the classroom, 0.10 and 0.23 in the diorama, taken from the earlier measurement of that pass; the gearbox is given the diorama's).

| | movers | from the key views | fresh | key views' share | blurred | one frame alone |
|---|---|---|---|---|---|---|
| classroom 1080p, three times of the dolly | | 0.41, 0.34, 0.21 | 0.27, 0.19, 0.19 | 0.39, 0.46, 0.33 | 1.20, 1.12, 0.86 | 8 to 13 |
| the same, key views of half the side | | 0.37, 0.29, 0.18 | 0.25, 0.19, 0.19 | 0.10, 0.11, 0.07 | 0.85, 0.72, 0.57 | 2 to 4 |
| classroom 4K, half the side | | 1.25, 1.05, 0.81 | 0.75, 0.56, 0.65 | 0.37, 0.45, 0.33 | 2.7, 2.4, 2.1 | 9 to 14 |
| diorama 1080p | 0.38 | 0.32 | 0.05 | 0.10 | 0.95 | 9 |
| diorama 4K, half the side | 1.07 | 0.99 | 0.20 | 0.10 | 2.6 | 11 |
| gearbox 1080p | 1.08 | 0.30 | 0.07 | 0.09 | 1.6 | 9 |
| gearbox 4K, full size | 4.65 | 1.08 | 0.13 | 0.35 | 6.4 | 37 |

The aim was 0.4 and 2.5 ms. 4K meets it in most of the dolly; 1080p does not. Of a read's time 0.05 ms at 1080p and 0.39 at 4K is the pass itself (K and S in, light out), so folding the read into the shading pass saves about that. Full-size key views at 4K cost 1.4 to 1.75 ms a frame in the classroom.

Error and crawl are in RESULTS.md: the error is that of 4 rays at every pixel or a little better, the crawl a third of it in the classroom's dolly and the diorama, close to what the exact picture has with other rays.

**Moving things**
- Losing light by a second ray is exact on average. Multiplying the still light by the movers' open share is not: the teeth behind the gears came out more than 10 codes too bright.
- The tenth fades to full at 0.3. Fading from 0.01 to 0.03, or from 0.2 to 0.5, changed the error in neither the diorama nor the gearbox, so nothing is seen to stop. The bound is the mover's box: its area seen from the surface over that area plus pi times the squared distance to it, cut by its height above the horizon.
- The tiles near movers are 8 % of the picture in the diorama and 46 % in the gearbox.
- The test runs over every mover's box at every pixel: 0.13 ms at 1080p for a handful. With hundreds of movers, list them by place first or take every tile.
- Where everything moves, nothing is carried: the price is 4 rays at every pixel, 3.4 ms at 1080p and 12.7 at 4K in the classroom.
- "Still" must mean the same thing in a key view for both of its neighbours. The study calls a thing moving for the whole shot if it ever moves. A thing that moves once would better get a key view at its start and its stop; not built.

**What to store**: the light is linear in the sky's colours, so a number each for overhead, horizon and ground, and one for the fill, let the colours change for nothing. The study kept two numbers (sky, fill). 8 bits do not do: at 1 % of the sky, as deep in a room, a step is 39 % of the value, 10 bits 10 %, 10 bits of the square root 2 %, 16-bit float 0.1 %. Four 16-bit floats, 8 bytes, are the safe choice; read by the filtering hardware they need no unpacking. With K that is 16 bytes a surface: 33 MB a key view at 1080p, also for 4K at half the side, before the few pixels with more surfaces. Rendered with 8, 10 and 16 bits the classroom's error is 0.246, 0.242 and 0.242: its light is too bright to tell them apart.

**Not tried**: glass in the sky's rays; scenes that bend all over; the filter of the key view as wide as its long life would pay for. 8 rays in place of 4 take the error from 0.27 to 0.22 and add 0.15 ms a frame at 1080p.

### Without key views

The earlier form asked coarsely each frame: 4 rays at one pixel in 2 x 2 (4 x 4 at 4K), brought up by plane, 16 own rays at contacts; blurred 1.55 and 3.35 ms in the classroom, 0.96 and 2.0 in the diorama, where at 4K it is the cheaper one. It leaves streaks on flat walls and ragged foot lines, and crawls four times as much. It remains the cheaper one for a single frame drawn alone.

Kept maps of directions: 64 of 1024 x 1024, evenly over the upper half sphere, 4 read a pixel and shared (134 MB). Error of the sky's share 1.0 % in the classroom and 0.9 % in the diorama; 1.7 ms at 1080p. Everything must be drawn into them, also what is marked as casting no shadow, or light comes in through the walls. **They cannot give the reach-limited part**: a map keeps what is nearest the sky, which indoors is the ceiling.

Screen-space horizons cannot see windows: indoors they give 60 to 80 % of the sky where 2 % arrives.
