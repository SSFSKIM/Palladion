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

**Times so far, on an L4 with nothing beside it, at 1080p, median:** the whole lens with 8 places a pixel takes 6.0 ms in clock 100, 6.9 in clock 20 and 3.2 in `gearbox`; with mirrored light left on the metal 3.2, 4.0 and 3.1. This is the first kernel, which walks every pixel of the frame, and it is **three to six times over what the lens may cost** (1 ms in an average frame). I expect most of that back, from tiles by class (sharp ones copied, smooth ones read without a walk: together a third of the clock and most of a common frame), half the places where nothing is nearly sharp, and mirrored light looked up only where its matrix moves it by more than a cell. That is the next piece of work, not yet a result. Rays: about 1.4 ms for each ray a pixel, so 22 ms for 16, which still show grain. Ranges were not timed: only their best picture was asked for.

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

## With the shutter

A place gets a moment and a point of the lens together. For everything that shares one motion the line over the picture stays a line, since a moving eye and the lens both shift the view by an amount that is linear in 1/z: only its start and its slope change. So the walk is the same, once for each motion in the tile, and the nearest answer counts.

Checked with true rays for moment and lens together, their light read from the one view (RMS / worst hundredth as above): clock 100 5.85 / 8.0, clock 20 4.06 / 6.3. Clock 152, where the balance swings while the shutter is open, 27.9 / 48: **that is not the lens.** The arm hides at mid-shutter what stands behind it, and polished shafts carry their lights round with them. It is study 9's part (rays for hidden instants, light made anew for turning metal), and the clock needs it.

## What it changes in the design

- **Section 2, "Solids":** where the lens or a second motion reaches, a pixel keeps the next thing that faces the eye behind the first, by more than a pixel of disc: its light and depth, 12 bytes, in those tiles only.
- **Section 2, "Reflections":** four half-floats more, the matrix D. It also gives a reflection's motion under a moving camera.
- **Section 5a, "Solids and slabs out of focus":** no ranges, no cuts, no four pictures of 8 bytes a pixel, and no split inside the fold before the shutter's mean: moment and lens are one mean. A layer or slab that stands between solids is asked by each place where its line crosses the plane, so a solid that crosses a blurred plane needs no rule of its own. For C4: the price is one read of the layer a place, in the tiles that the plane crosses; or two sums, before the plane and behind it.
- The picture beyond the frame's rim must be drawn as wide as the discs that reach in. Here the rim goes on instead, and it shows as a faint band.

## Open

- **The time**, as above.
- The walk is still 1 to 2 steps from what the form can reach; most of it is grain at edges between 1 and 4 px of disc.
- A score in motion (ColorVideoVDP): in still frames the exact picture's own grain hides the differences (its first 2,048 paths score 7.5 against all 25,600). It needs a cleaner exact picture, and a shot whose focus moves, with small bright lights.
- Reflections that lie outside the mirror as the view shows it: today they fall back to the metal's place. Rays are the cure.
- An independent check by the exact renderer.

Code: `spikes/3d-lens/` on `scratch/3d-lens`.
