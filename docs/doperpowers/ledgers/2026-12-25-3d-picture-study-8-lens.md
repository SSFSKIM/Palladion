# Study 8 of the 3D picture, its lens over solids: which form gives the picture

The question, from [the design](../specs/2026-12-24-c12-3d-picture-design.md) (sections 5a and 9): out of focus, should solids be softened in ranges of depth, by asking the one view from many points of the lens, or by rays through the lens? In the inside of a clock, the first moving shot of study 12, nine tenths of a frame are soft.

**Ask the one view from many points of the lens.** With 8 of them a pixel, shared by 4 × 4 pixels where things are soft, it is nearer to the exact picture than four ranges with 512 places each, in every frame measured, and a scene that nobody made for this looks right at once. Three things belong to it:

- **A second depth:** the next thing that faces the eye behind the first. Each half of the view keeps its own light and depth, at edges and behind them.
- **A place of its own for what a mirror shows.** This was the largest error left, and no form had it. A flat mirror shows a room that lies as far behind it as the room is before it, so the room goes soft while the metal is sharp. A round one does so along its length and not across. **Four numbers a pixel** say it, and halve the error in polished scenes.
- **Rays for the highest preset,** and for what neither depth shows. For the whole picture they are far too slow.

## Error and time

1080p, the lens alone, in the middle of the shutter. The exact picture is a path tracer of this study with 5 bounces (25,600 paths a pixel in frame 100, 18,432 in frame 20, 24,576 in the gearbox); it agrees with the clock's Cycles target by eye. All forms read the same view, whose light has 3,000 or 4,000 paths a pixel, so only the lens differs. Each cell: RMS in steps of 255 / where the worst hundredth of the pixels begins (OKLab times 100), both over means of 4 × 4 pixels, since the exact picture still has grain.

| | clock 100 | clock 20 | `gearbox` 300, not made for this |
|---|---|---|---|
| **8 places a pixel** | **5.55 / 9.1** | **5.61 / 8.4** | **2.51 / 3.5** |
| 16 places a pixel | 4.87 / 7.1 | 5.05 / 7.3 | 2.46 / 3.4 |
| 8, mirrored light left on the metal | 7.34 / 11.8 | 5.76 / 8.7 | 2.51 / 3.5 |
| what the form can reach (1,024 true rays, light read from the view) | 4.09 / 5.7 | 3.23 / 3.9 | 2.22 / 2.8 |
| the same, mirrored light left on the metal | 6.64 / 10.6 | 3.94 / 5.7 | 2.26 / 3.0 |
| 4 ranges, 512 places in each | 7.39 / 11.9 | 10.96 / 19.3 | 2.68 / 4.0 |
| 3 ranges, 512 places in each | 7.68 / 12.5 | 6.80 / 11.6 | 3.52 / 5.2 |

These are the first form's numbers, in still frames. What it has become since, with the shutter, in motion and on scenes that it wasn't made for, is below; so are its times.

![The clock, frame 100: exact above, places on the lens below](2026-12-25-3d-picture-study-8-lens/clock.jpg)

## Why not ranges

![A spring that crosses two cuts](2026-12-25-3d-picture-study-8-lens/ranges-cut-a-spring.jpg)

They had the best I could give them: 512 places in every range, the second depth, a band beyond each cut that belongs to both sides, and several sets of cuts. What is left doesn't go away with more places:

- **A thing that crosses a cut falls apart.** The spring comes out torn and half transparent. Every cut has such a place somewhere, and the clock's plates and arms run through all of them. In sharp things it shows most, because a cut near the focus is needed to keep sharp things out of the blur.
- **Two things in one range don't hide each other.** The gear's teeth lose their dark gaps.

![The gearbox](2026-12-25-3d-picture-study-8-lens/unseen-gearbox.jpg)

A lens place asks what it sees and gets one answer, so what stands before what is right for every point of the lens by itself, and no cut exists. So a mixed form (ranges for wide discs) isn't needed either: the grain that was feared in wide discs doesn't come, since each place reads the view as coarsely as the places lie apart.

## How it works

A pixel p, seen from the point ω of the lens, meets a thing of disc c (in pixels, positive before the focus) at the place `p + ω·c` of the view. From near to far that is a straight line over the picture. **The line is walked by cells, large ones first,** each with its nearest and farthest disc, until a cell holds what the line meets; 5 steps on average. Then:

- *Smaller copies* tell near from far again at each size, where the gap would part things by half a cell. Light is read between the cells that hold the thing that was met, not across an edge: reading across is what leaks sharp things into the blur.
- *A half-covered pixel lets the rest through.* The line goes on behind it. What neither depth shows is left out, and the pixel's other places stand for it.
- *Pixels share.* The 16 pixels of a 4 × 4 block hold different parts of one even set of 128 places. What is soft takes the mean over 4 × 4, what is a little soft over 2 × 2, what is sharp nothing, and each disc is made as much smaller as the mean widens it. So sharp edges in front of blur stay sharp.
- *Order round the focus:* soft light before the focus is laid over the rest; soft light behind it fills only the part of the pixel that isn't sharp.

**Mirrored light.** The view keeps it apart already (section 2, "Reflections"). A mirrored ray ends at `Y = X + t·r`. Y moves by A with the place in the picture, in which the surface's own bend lies, and by B with the point of the lens; `D = A⁻¹B` is a 2 × 2 matrix, made from the length t that the mirrored ray has anyway and from the normals beside it. The light is then read at `q + D·ω`, once more at the matrix found there, and taken only if the two agree on the same surface.

![Mirrored light by its own matrix](2026-12-25-3d-picture-study-8-lens/mirrored-light.jpg)

An eye that moves sideways while the shutter is open is another point of the lens. So **the same four numbers move a reflection under a moving camera,** with nothing more to keep.

## With the shutter: one walk for both

A place gets a moment and a point of the lens together. For everything that shares one motion the line over the picture stays a line, since a moving eye and the lens both shift the view by an amount that is linear in 1/z: only its start and its slope change. So the walk is the same, once for each motion in the tile, and the nearest answer counts.

Eight frames of the clock at 960 × 540 beside C12-film-light's references of 16,384 paths a pixel (lens and shutter), a viewer's score in motion (ColorVideoVDP; the floor that the work goes by is 9.75 at the worst place):

| | whole | worst place | RMS |
|---|---|---|---|
| the walk, 8 places a pixel | **8.60** | **6.85** | 5.6 |
| the walk as it was at first | 7.93 | 5.16 | 7.4 |
| true rays through lens and shutter, light read from the same view | 9.0 | 6.1 | 3.9 |
| the same, whole paths where the view shows nothing | 9.00 | 7.7 | 3.4 |

So the walk has come to what one view can give, and **what limits the picture now is the view:** bright lines on chamfers that are thinner than a pixel, rough mirrors that look different from another point of the lens, and places that nothing in the view shows. More places a pixel change little (64: RMS 5.45).

What brought it there:

- **What a mirror shows, found by agreement.** The place asked is the one whose own matrix leads to it; for a mirror that moves, the point of a resting lens is found that would show the same (a fourth number, 1/t, is enough for that). The matrix runs through the whole chain of mirrors and is a mean over the lobe, weighted by light: the middle ray alone put a haze over dark parts.
- **A disc has two sizes.** The mean over 4 × 4 pixels widens it, so the light is gathered with a smaller one; but where a thing stands, how it moves and what it mirrors go by the true one.
- **Small bright things are drawn as the figure that the lens makes of them,** each a record of light, place and disc. Their rims are then exact and still while the focus moves.

## Scenes that it wasn't made for

960 × 540, lens and shutter, against exact pictures of 8,192 paths; RMS / where the worst hundredth begins, over means of 2 × 2 pixels. Classroom, diorama and ripple are C12-film-light's stages behind a lens; the last is new, made of what lenses usually fail at: leaves, grass and a lock of hair near the lens, each swaying its own way (119 motions), a fine pattern in focus behind them, and a soft ground with lamps.

| | before | now, view alone | now, with rays |
|---|---|---|---|
| classroom | 3.22 / 5.1 | 2.61 / 3.9 (before fault 3 was mended) | **1.95 / 2.7** |
| diorama | 0.58 / 0.8 | 0.57 / 0.8 | **0.56 / 0.8** |
| ripple | 0.36 / 2.2 | 0.36 / 2.2 | **0.36 / 2.2** |
| leaves and hair | 8.15 / 15.6 | 3.64 / 5.0 | 3.79 / 4.9 |

They found four faults that the clock had not shown:

1. **A tile kept too few motions.** With 4 of its own and 7 that come to it, leaves were cut off along tile edges. It keeps 8 and 32 now. The engine's lists hold 8, with a mark that there are more: foliage needs a longer list or that mark's rule, and I'll measure which.
2. **What is hidden counts too.** A tile was sorted by what it shows. Behind the edge of something near, some points of the lens see past it, so what it hides there decides how finely the tile is asked. The gap under a chair's back was filled with the seat.
3. **The surface behind must not skip the inner sides of open things.** A desk's shelf seen from the front showed the floor instead of its dark inside. It is culled as the first surface is, and no more.
4. **A lamp behind hair is bright in few pixels.** Its light is taken from the surface behind as well, and by how bright the thing is, not by how much of the pixel it fills; and whether something hides it is asked once in each of 4 × 4 pixels, all different, whose mean counts.

**Rays where the view can't tell.** About 1 in 100 places meets nothing in either surface, and 2 in 100 go behind both; a ray of its own then says what the place sees. In the classroom that is worth a fifth of the error (2.61 to 2.10 over the same view), and the torn rims where near blur ends are gone. In the other scenes it hardly matters.

![Leaves and hair before a fine pattern: exact above, 8 places a pixel with rays below](2026-12-25-3d-picture-study-8-lens/leaves.jpg)

![The classroom, a part of it: exact at the left, 8 places a pixel with rays at the right](2026-12-25-3d-picture-study-8-lens/classroom.jpg)

## Time

1080p on an L4 with nothing beside it, 8 places a pixel, least of 20 runs, ms. The clocks couldn't be held (the lowest was 930 of 2,040 MHz), so these are upper bounds:

| | clock 100 | clock 20 | gearbox | leaves and hair |
|---|---|---|---|---|
| lens alone | 4.8 | 5.0 | 2.9 | 9.4 |
| lens and shutter | 11.3 | 7.9 | 5.7 | 36.1 |
| of it: tiles asked at every pixel | 4.2 | 3.6 | 2.5 | 18.2 |
| of it: small bright things | 3.7 | 2.0 | 1.0 | 10.3 |

**This is still far over the aim** (1 ms in an average frame, 3 where all is soft), and the longer lists of motions have made it dearer: with 4 and 7 of them clock 100 took 7.6 ms. Where the time can go, in order: the longer list only in tiles that need it; true rays instead of the walk where more than about ten motions meet, since the walk's price grows with their number and a ray's doesn't; bright things from light without grain, which here is a third to a half of them; the sorting of tiles, the smaller copies and the last pass, 2 ms together in clock 100. Rays where the view can't tell cost 1.2 ms inside the walk's kernel for 1 place in 100; as a pass of their own, over a list, about 0.2 is likely, not measured.

## What it changes in the design

- **Section 2, "Solids":** where the lens or a second motion reaches, a pixel keeps the next thing that faces the eye behind the first, by more than a pixel of disc: its light, depth and motion, in those tiles only. A third surface isn't needed: rays see what these two don't.
- **Section 2, "Reflections":** four half-floats more, the matrix D, and 1/t, one over how far the mirrored ray went, for mirrors that move. It also gives a reflection's motion under a moving camera.
- **Section 5a, "Solids and slabs out of focus":** no ranges, no cuts, no four pictures of 8 bytes a pixel, and no split inside the fold before the shutter's mean: moment and lens are one mean. A layer or slab that stands between solids is asked by each place where its line crosses the plane, so a solid that crosses a blurred plane needs no rule of its own. For C4: the price is one read of the layer a place, in the tiles that the plane crosses; or two sums, before the plane and behind it.
- The picture beyond the frame's rim must be drawn as wide as the discs that reach in. Where the rim just goes on, it shows as a band.

## Open

- **The time**, as above. It is tuned in the engine, where the light and the tiles are real.
- **The view's own limits**, as above: bright lines thinner than a pixel need the light of a pixel's four samples apart, and rough mirrors need light made for the lens.
- Rays carry 32 paths here. In the engine they get the engine's own light, and that decides what they cost.
- Small lamps over black, and a pull of focus over many frames, haven't been scored.

Code: `spikes/3d-lens/` on `scratch/3d-lens`.
