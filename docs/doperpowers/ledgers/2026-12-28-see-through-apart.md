# What is seen through a thing moves by its own motion

A trial on the processor, the share of the picture that it concerns counted in three films, and the design of the kernel that is being built (C4, 28 December
2026). The general primitive: **see-through surfaces of one pixel that move
apart are each seen where their own motion has them.** It opens balls, bubbles and smoke rings before a moving world, a train's windows, glass that is
carried past print, veils over veils, anything lit behind anything half transparent.

## The fault

A finished video looks a frame up in two views. A view keeps one see-through layer for a pixel: all its see-through surfaces laid over each other, with
the motion and the depth of the nearest (`cpp/render/view3d/include/palladion/render/view3d/shutter.h`, "of two panes at one pixel that move
differently the farther one's edge is blurred as the nearer one is"). A bright line behind a moving ball is dragged along with the ball: pale patches
beside the ball's rim, cuts within it, straight steps where two balls cover each other. Plain at 1080p:

![shot2-again, frame 79: left as the film has it, right eight plain steps](2026-12-28-see-through-apart/shot2-again-79.png)

`shot2-again` (a science film's shot, 620 glass balls before eight waves) frame 79: 17 % of the tiles of 16 px have more than 3 codes of error, 7 % more
than 16. Eight plain steps are right there and take 188 ms of an L4 for 59.

## Four ways, on the processor

`2026-12-28-see-through-apart/trial.py`: soft and hard balls and a thin bright wave, 256 x 160, against 128 true moments; rms in sRGB codes (worst).
Ways of 25 to 35 px over the shutter in the first three scenes, 50 to 68 in the last two.

| | ball, still wave | two balls apart, a wave | four deep, each its way | hard balls, 68 px | thin wave, 49 px, behind still glass |
|---|---|---|---|---|---|
| today: one layer | 2.94 (76) | 3.30 (58) | 3.75 (81) | 3.6 (52) | 4.2 (87) |
| two layers: the nearest, and the rest | .23 (7) | 1.12 (40) | 1.56 (52) | .86 (35) | .49 (25) |
| 8 true moments | .23 (3) | .21 (2) | .23 (4) | .72 (12) | 4.0 (23) |
| 16 true moments | .18 (2) | .18 (2) | .18 (2) | .34 (5) | .48 (5) |
| 8 moments, each looked up along the nearest's motion | .45 (13) | .60 (11) | .69 (20) | 1.0 (22) | 1.1 (34) |
| **each surface by its own motion** | .17 (2) | .30 (4) | .30 (4) | .39 (5) | .44 (25) |

- **Two layers** hold for two things. With three that part it is wrong again, in the same way, at half the size.
- **True moments** are right at any depth, but they are moments: eight show eight balls once a way passes some 30 px, and a comb of whatever is thin. The
  number would have to go by the way, as the look-up's does.
- **Each by its own** is about as good as 16 moments in every scene, and what is fast stays smooth, since its looks cost a read each and not a drawing. Its worst
  pixels, 25 codes in the thin wave, are where the two views meet in the middle of the shutter, as with everything today.

![Four deep, each its own way](2026-12-28-see-through-apart/four-deep.png)
![Hard balls that go 68 px](2026-12-28-see-through-apart/fast-balls.png)

## Which tiles: counted in films

A tile of 16 px is **marked** where the see-through motions that come to it part by more than 1 px of a 1080p picture within a view's half of the shutter. A tile is
**kept** (its fragments are needed) where its own see-through surfaces do. Counted on the card in the lists as they are, two views, 1080p:

| film | frames | marked | kept | their fragments | deepest pixel |
|---|---|---|---|---|---|
| `hub_gear` | 400, 1000, 2000 | 0 | 0 | 0 | 33 |
| `saddle` | 300, 600, 1200 | 0 | 0 | 0 | 45 |
| `container_port` | 300, 700, 1100 | 0 | 0 | 0 | 30 |
| `shot2-again` | 20 | 12.3 % | 5.8 % | 8.8 MB | 16 |
| | 40 | 5.7 % | .6 % | 1.3 MB | 14 |
| | 79 | 20.4 % | 10 % | 24 MB | 18 |
| | 140 | 9.0 % | 3 % | 8.6 MB | 20 |
| | 200 | 22.9 % | 5 % | 16 MB | 26 |

At 2160p the first three are 0 too (`shot2-again` was not counted there; its memory should be about four times as much). Both views' whole lists would be 133 MB at
1080p and 530 at 2160p, so only the kept tiles are kept. Frame 200 is counted without what changes its shape, below.

![Frame 79: red, the tiles that are marked; blue, those that are more than 16 codes off today](2026-12-28-see-through-apart/marked-79.png)

The marked fifth of frame 79 holds 83 % of its tiles that are off by more than 16 codes. The rest are the short bars along the bright wave, which are opaque and
another fault. A limit of half a pixel marks 27 % for 89 %.

**What changes its shape must have a motion.** In 70 % of frame 200's tiles there is a see-through surface that changes its shape or is a copy that moves on a path
of its own, and for those the lists' tile pass knows no motion today: it takes the surface's own, which is none. They get it from the record that the opaque ones
use (`DrawEnds` and the points at both ends of the half), stored for each fragment when it is kept.

## The design

1. **Apart** (a pass over the lists, before they are resolved): each tile's see-through motions, all fragments and not the nearest alone, up to eight; the tile is
   kept where they part. A frame whose see-through draws cannot part by the limit, by their motions over their boxes, has none of these passes: `hub_gear` pays nothing.
2. **Keep** (over the kept tiles alone): their fragments to a pool that lives until the look-up, nearest first, 16 bytes each: motion, nearness, light, opacity.
   Two triangles of one draw that share a pixel become one fragment, or their edge shows. The pool's size is learned as the lists' is, and what does not fit goes
   today's way.
3. **The mark** is a kind of tile of its own, in the list that sorts tiles for the look-up. It has room for **more than one reason** and for **the number of moments by
   tile**: things that part are the first reason, mirrors and hairs finer than a pixel can be the second (below). The kernel is an entry of its own, so the others keep
   their code and their registers.
4. **The kernel.** For each moment and each motion of the tile: back to where that motion was at the view's instant, the four pixels there, of each the
   fragments that go by this motion, laid nearest first. That gives one layer for each motion with its light, opacity and depth. The layers in front of the
   moment's solid surface are laid over it by nearness. Where one is not found (hidden by a solid thing in this view, or outside it) the other view is asked. A
   tile that is not kept is read from today's layer, whose surfaces all go one way.

Rules that others meet:

- **Shading.** A fragment's light is that of the view in which it was drawn; nothing is lit at the moment, as for all that is looked up.
- **Cards.** A marked tile where a thing may lie among cards stays with the cards' kernels, and has today's one layer. Where all its cards are over the view
  it is looked up as any other. To be lifted if a film shows it.
- **Bent light.** A pane that bends what is behind it is moved by its surface's motion with the bent picture in it, as today.
- **Opacity** is asked for in one function, from the fragment's own record, so that glass that dims red, green and blue differently (`c12/clear-solids`) is a change
  in that place: 4 bytes more for a fragment. Both forms are to be measured.
- **One view** (`c12/one-view-54`) draws one instant and comes to all others by a pose: there "where was thing m at t" replaces `at - f v`, and the rest
  stands. Its fragments need the draw kept, not only the motion; the record has it.
- **Air** (`engine.shutter.air`) is a layer of its own before and behind; it is laid after the see-through things, as now.
- More than eight motions: the nearest of the eight. Paint that changes while the shutter is open: the paint of the two instants, as today.

## As it is written (branch `c4/parting`)

- **When it runs at all.** The processor says whether some see-through things of a frame may part (`ShutterData::parts`): by the ways that the corners of their boxes go, or
  because one of them changes its shape or is a copy (`ways`). It takes all of them together and not only those whose boxes overlap, so it says yes too often. Where it
  says no, the passes and their memory are absent.
- **Limits.** Things part from 2 px on over a view's half of the shutter in a 1080p picture (`parts_limit`, as much larger as the picture is). Motions that lead from
  one to the next by smaller steps are one group (`distinct.slang`'s `together`): a surface that bends has many motions and is one thing. A group is one layer. A tile has 8 motions, a pixel 16 fragments of 12 bytes: motion; nearness and opacity, halves; colour.
- **`shaders/view3d/apart.slang`**: `csApart` writes each tile's motions, `csKeep` the fragments of the tiles where they part, into one buffer behind the layer's list of
  tiles (a form has at most eight components). The pool learns its size as the lists' pools do.
- **The motion of what changes** is found by the fragment shader that keeps the fragment (`through_ways.slang`), in a pipeline of its own (`kWays`), so that others keep
  their code.
- **The kind `PARTED`** (`tile_class.slang`) comes from `GLASS` tiles alone, by the same sort run once more over the lists of all motions. `shutter_parted.slang` is
  the look-up: `csParted`, and `csOverParted` and `csPlacesParted` under an overlay.

## What it gives

On an L4 beside other jobs, 1080p, against 16 moments of the whole picture (tiles of 16 px by their rms in codes; `shot2` is `shot2-again`):

| | off by more than 3 | by more than 16 | rms | a frame |
|---|---|---|---|---|
| `shot2` 79, before | 10.0 % | 1.18 % | 2.81 | 81 ms |
| each by its own way | 4.9 % | .09 % | 1.40 | 90 ms |
| `shot2` 200, before | 7.7 % | 0 | 1.32 | 542 to 572 ms |
| each by its own way | **16.9 %** | .05 % | **1.74** | 579 to 801 ms |

16 moments of the whole picture take 430 ms for frame 79. The two times of frame 79 are means of 16 frames, taken twice within half a millisecond; those of frame
200 are of four frames and rough. `hub_gear` 1000, where nothing parts though the processor says that something may, has the same bytes, and its time (7.0 to 7.5 ms)
didn't grow.

![Frame 79: before, each by its own way, 16 moments](2026-12-28-see-through-apart/parted-79.png)

The test's three boxes that cross before still bars (`ShutterGpuOwn.WhatIsSeenThroughGoesItsOwnWay`), rms from 64 moments: .13, where 16 moments have .21, eight .44, and before 1.02.

**Open: a large surface that bends fast, with other things before it** (frame 200). It gets fine dark cracks along lines and tiles' edges, and here and there something
behind it shows through one:

![Frame 200: before, each by its own way, 16 moments](2026-12-28-see-through-apart/parted-200.png)

Its motions within a tile lie farther apart than eight of them can cover in steps of 2 px, so that it falls into several groups, and into others in the next tile. Where
the way back by one group's motion leads to a place of another group's, and the other's back to the first's, neither finds the surface. To be mended by *whose* a fragment
is and not by how it moves: the draw (and the copy) goes with the kept fragment, a group is what the fragments of one draw join, and the motions only say which draws part.
Until then the branch is not for a landing: films with such surfaces look worse by it.

To draw these again: the scene is `shot2-again` in `~/.local/share/palladion-science-animation/` on the MacBook, whose `scene.py` writes the package; then
`DUMP=out.rgba pld-frame-stages rate scene.pldn 79 1 1920 1080 8v`, and `16` in place of `8v` for the moments. For what a branch without this change gives, set
`parts` and `ways` to false at the end of `ShutterData`'s constructor.

**Not of this change:** under an overlay the edges of what is solid behind something see-through are off (up to 60 codes in a line of single pixels), in the same places
with and without it.

## The second reason: finer than a pixel

Two views have four samples each, so a mirror or a hair that is thinner than a pixel and glints has 8 looks where 16 moments have 64. Against 16 moments at 1080p,
rms in codes, two views beside eight pictures: `chemistry` 8.1 and 5.6 (7 % of the tiles are worse by more than 5 codes with two views), `history` 2.1 to 2.5 and .8 to 1.4
(1 to 2 %). `life` had 9.4 to 10.9 and 2.8 to 3.5, but most of that is a fault in the many lamps' shadows and not this (3d-light has it).

Looked at again in motion on 29 December, 24 frames of each at 1080p with the hairs' shadows mended (c5/hair-points), in scenes whose air and small streams are left out:
`life` with two views is as steady as with eight pictures (by the second difference in time 90.4 against 90.2, a frame 389 ms and not 1396); `chemistry`'s ice is grainier and
glitters more (53.0 against 48.6; 96 ms and not 480). The films as they are have light that changes within the shutter, so these frames are drawn by eight whole
pictures today and don't show it.

- **How it would be found:** in the light of the two views, a tile where the four samples of a pixel differ by more than some 5 codes after the picture's look *and* the pixel's
  neighbours don't continue it along an edge; and in the raster, triangles smaller than a pixel of a surface with roughness under .3.
- **What it would do:** the tile is drawn and lit at more moments, with everything outside the marked tiles masked out by depth. That is the only cure, since no look-up
  has what was not sampled.
- **Its price, reckoned and not measured:** a tenth of `chemistry`'s picture at eight moments, 20 to 30 ms on a frame of 160.
- **The way out today:** `--shutter-steps 8` (or 16) draws the whole film by plain steps.

## What a frame like `shot2-again`'s 79 costs

Measured, average of frames 79 to 86, 1080p, an L4 beside other jobs (rough): 69 ms, of which drawing and shading the see-through surfaces at two
instants 37 (materials 26, their lists 11), and the first pass 13. So one more instant of the whole picture is some 18 ms.

- **Moments by tile:** eight in place of two, in the tiles that need it. Were a quarter of the picture marked, about 8 x 18 x 1/4 = 37 ms more; sixteen, 74.
  The drawing itself must be held to those tiles (a depth mask), or it is not a quarter.
- **Each by its own:** no surface is drawn or shaded again. By count, a pixel reads 8 moments x 3 motions x 4 pixels x 3 fragments x 24 bytes = 7 kB in the marked
  tiles, twice what the first pass reads for a pixel: some 6 ms at a quarter of the picture. An estimate, not a measurement.
- **Nothing apart:** 0 for both.

## Order of work

1. ~~The mark and its count.~~ Done, above.
2. ~~The motion of what changes its shape and of copies, by fragment.~~ Written; below.
3. (Written; the bar is met by frame 79 and not by 200, above.) The kept lists and the kernel, in the views of the 3D light, where films are drawn; `shot2-again` 78 to 80 against eight steps and 16, by eye and in codes. The bar: where
   nothing is marked the same bytes and no time that can be measured; frame 79 at most 10 ms more at 1080p on an L4, and by eye like 16 moments.
4. More moments by tile, for the second reason, and for tiles with more motions than eight or with paint that changes, if films show that they need it.
