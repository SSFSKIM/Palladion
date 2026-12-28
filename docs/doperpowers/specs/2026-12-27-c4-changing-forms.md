# Blur of flat drawings that move, pixel by pixel in time

> C4, 2026-12-28. A proposal with a trial kernel on the card; nothing of it is in the engine yet. Trial: `shaders/coverage2d/coverage2d_moving_trial.slang` and `cpp/render/coverage2d/tests/moving_times.cpp` on `c4/changing-forms`; all figures: `docs/doperpowers/ledgers/2026-12-27-c4-changing-forms/`. This is the third form of the idea. The first two (points with a time each; more moments for a tile) were overturned by their timing (last section).

## The gap

With the shutter open a flat drawing is drawn at 8 moments. What moves more than a pixel or two between them shows 8 outlines: a walk drawn in paths, a wing, a page that pans, any zoom of the camera over a flat drawing. In a zoom the outlines are up to 79 codes of 255 off (C9's `tangent_zoom`, frame 40), in a page of text that pans 106. A slow straight edge (`shear`, 2 px a step) shows a checkerboard of 2 to 6 codes.

**The bar:** one even band, within 4 codes of the exact picture, for any movement on the screen.

## The proposal

**Each pixel finds out when it changes, and is looked at in between.** A piece of an outline carries where it stands in the middle of a part of the shutter and how it moves through that part. For each piece that comes near it, a pixel works out the times at which the piece's edge comes into it and leaves it. Between two such times the pixel changes evenly, so a few looks give its mean light exactly enough: one look where no edge lies in it, two where one does, three where edges meet. A look is the whole picture of the pixel at that instant (every drawing, group, mask and blend), and the looks are averaged as light, weighed by how long each stands for.

So the cost follows how many edges pass, and not how far they go. An edge that crosses a pixel at 2 px or at 200 px a frame costs the same looks.

**In general terms** this is an integral over time whose places are chosen by what happens in a pixel. It holds for whatever has a place at each instant: an outline, a stroke's side, a clip, a gradient. Averages of cover over time (the usual shortcut) are not in it, because a share of time isn't a share of area.

**What it opens:** a camera that moves over any flat drawing, blurred limbs and wings in drawn figures, fast titles, lines that sweep; and speeds beyond any fixed number of moments.

## The parts of the shutter

A drawing's pieces are given for 8, 4, 2 or 1 equal parts of the shutter. Within a part a point goes along `m + t w + t² b`, `t` from −½ to ½: the middle, the way and the bend.

- **Where the numbers come from:** the film gives the outline at its 8 moments, as now. Begin, middle and end of a part lie on a curve through the four nearest of them. In the trial that is as good as asking the film at every instant (rms the same to a hundredth of a code).
- **The describer must give the true 8** for a flat drawing that moves. The two-view route (`Describer::at_two`) knows two moments and puts the others on straight lines between them; that stays right for what goes evenly, and a drawing whose outline changes there is asked for at each.
- **Whole numbers of 2⁻¹⁰ px,** so two pieces that share an end have it at the same place at every time, and no light comes through between them.
- **How many parts:** the fewest whose curves pass within 1/16 px of all 8 moments. A zoom needs 2, a slow slide 1, a figure that turns fast 8. Over 3D that moves it is always 8, since the picture behind is one of 8.
- **A drawing must be made of the same pieces throughout a part.** Drawings are matched before anything hidden is left out, by the draw they come from; then their contours, in order and by where they lie, since equal verbs alone prove nothing (a line that leaves the frame, a dash that enters shifts the others by one). A curve is cut into as many chords as any of its moments asks for.
- **An outline that is cut anew at every moment** is the common case and not a rarity: a plot under a moving camera is worked out for what the camera sees, so `tangent_zoom`'s curve has 579 to 591 points over one shutter, none of them the same point of the curve. Two such contours are matched by the share of their length, corners to corners. What slides along a curve by that is seen only as far as the curve bends on the way. In `tangent_zoom` it leaves .09 codes. What lies far outside the frame is cut off first, or a pole that goes 138,000 px up takes all of the length for itself.
- **What can't be matched** (another glyph, a trim that passes a corner, a dash that begins) stands still at its step's moment, as today, and the frame has 8 parts.

## A pixel's list of times

**It holds 14.** Times closer together than 1/2000 of a part are one. An edge takes two (it comes in and it leaves), so 7 edges can pass a pixel in a part: 56 in a frame of 8 parts.

**Past that, or where it is cheaper, the pixel is looked at in even times,** as many as leave no edge more than .55 px between two looks, and at most 512 in the frame. So a page of small letters in a fast pan is looked at like that; the page and the pan in the table are nearly all of this kind. Past 285 px a frame the distance between two looks grows past .55 px; at 570 px it is 1.1 px, which is still less than the pixel and its neighbour together, so I expect it to grow softer and not to break into outlines. That speed isn't looked at yet.

**It can't flicker,** for two reasons. Both ways are taken from the same outlines and approach the same number, so a pixel that goes from one to the other between two frames changes by the difference of their errors, not by a change of kind. And the choice is made by pixel, so no tile and no drawing goes over at once. Looked at: a line of letters and a grid that go 6 % faster from frame to frame, from 12 to 110 px a frame, over 20 frames. The mean of the whole picture is .003 to .019 codes from the exact one in all of them, and the worst tile's mean .13 to .30, never more than .05 from one frame to the next. Today's goes from .1 to 4 codes too dark over the same frames, and up to 19 in a tile.

## What happens between two looks

Every look is a whole picture, but what the looks don't bracket stands still between them. Three things are not edges:

- **A picture or a pattern that slides.** Its pixels would be looked at once if no edge comes near. So a paint that moves asks for looks of its own, and each look reads it along the way that it stands for: the reader already averages several reads along a line (`IMAGE_READS`), and gets the way added to it. A detailed picture, 1080p, slid sideways in one frame, against 512 reads (rms / largest, codes):

  | | 8 sharp looks (today) | 32 sharp | 64 sharp | **8, each read along its way** |
  |---|---|---|---|---|
  | 24 px | 2.7 / 63 | .15 / 3 | .04 / 1 | **.26 / 8** |
  | 70 px | 8.6 / 107 | 1.2 / 22 | .09 / 1 | **.09 / 1** |

  So 8 to 16 looks do at any speed, and no sharpness across the way is lost.
- **A gradient that slides** changes evenly between two looks except where a stop passes. It asks for looks a pixel's worth of its steepest stop apart, and for the same 512 at most.
- **A soft edge or a shadow** is a kept picture at each of its 8 places, and stays so at first: where a step is longer than the blur is wide, its outlines show as today. Later it is read along its way, like a picture.

## What stands still

**A pixel near which nothing moves is looked at once, by today's function on today's pieces, and its colour is passed on as it is, without going through light and back.** So a still line that crosses into a tile with movement has the same bytes on both sides of the border. A tile in which nothing moves isn't in the new pass at all, and in a frame whose description says that nothing moves there is no pass, no table and no byte of it.

## What it gives and costs

1920x1080 unless said, the shutter open all the frame, an L4 with its clock held at 1200 MHz, alone. Milliseconds are for bins, cover and mixing of these drawings; error in codes of 255 against the exact picture over the pixels that differ from the ground: rms / largest.

| | today, 8 moments | **by pixel** | parts |
|---|---|---|---|
| `rig_drawn`, frame 40 | .21 ms, 2.3 / 29 | **.32 ms, .19 / 4.1** | 4 |
| `shear`, frame 41 | .40 ms, .83 / 30 | **.44 ms, .17 / 3.6** (8 parts: .58, .08 / 2.8) | 4 |
| a zoom of 7 % in the frame, over a grid, axes, thick curves | 1.4 ms, 6.8 / 61 | **2.9 ms, .11 / 4.7** | 2 |
| the same at 3840x2160 | 4.0 ms, 7.6 / 66 | **9.3 ms, .07 / 6.8** | 2 |
| `tangent_zoom` itself, frame 40 | 9.8 / 79 | **.08 / 5.5** (8 parts: .09 / 2.8) | 2 |
| a figure of five limbs, fast | .21 ms, 5.6 / 57 | **1.8 ms, .04 / 2.0** | 8 |
| the same, light on dark | .20 ms, 19 / 84 | **1.8 ms, .05 / 1.8** | 8 |
| the same, slow | .17 ms, 1.8 / 23 | **.17 ms, .26 / 3.6** | 2 |
| a bar, 60 px a step, on dark | .22 ms, 45 / 47 | **.77 ms, .04 / .1** | 8 |
| a page of 2,300 letters, the same zoom | 4.6 ms, 27 / 119 | **16.9 ms, .23 / 2.6** | 8 |
| the page, 70 px sideways | 4.9 ms, 38 / 106 | **16.6 ms, .38 / 1.5** | 8 |

- **The zoom adds 1.5 ms at 1080p and 5.3 at 2160p,** within the 2 and 8 asked for. The page adds 12: the second step below is for it.
- **What is still over 4 codes** in the zoom is one spot where two edges that hardly move cross in a pixel: there the 64 places say it, as in a still picture.
- **`tangent_zoom` against C9's own exact picture** (without its letters, which the trial has not): today 10.4 / 79, by pixel .37 / 8.9. The trial's exact picture is as far from C9's, .36 / 8.5, where the thick curve goes 1.1 px between two of the 64 instants that both are made of. Against the trial's own, of 1,024 instants: .09 / 2.8.
- **The time that is left** goes less into looks than into finding the times: every pixel of a tile tests the tile's pieces. Fewer looks (one instead of two where nothing passes) made the processor's Vulkan a quarter faster and the card not at all. That is where the engine's kernel has room: the pieces are known by row already.

## In front of 3D

**The 3D comes first in those tiles.** Its 8 steps are resolved to what shows at the pixel's four places, and each look lays the drawing over the step it falls in. The result is a finished picture of the tile: nothing has to be handed on, and drawing and 3D are correlated as finely as the 3D has steps. For this (`light-transport`):

- One more constant and one entry in `shaders/regions/shutter.slang`'s `shadeOver`/`shadeListed`, which write the four places' light for the tiles of a list, with its `csHidden*` pass for pixels that both views leave open; and the same in `compose_step.slang`.
- The composed picture takes the tile's mean, and the finish sees an empty record there. The meter, the ids and the alpha read the middle step's own record, which is drawn as today.
- To be tested: a white title that moves over a dark 3D scene, since the finish then takes the title's light for the picture's (glare).

**Kept layers.** A cut overlay may only be averaged whole. At first an overlay with a drawing that moves is drawn uncut for those tiles.

**Not yet:** what `fix_in_frame` lays over the finished picture is drawn at one moment of the shutter today, and stays so.

## In the engine

- **The composite's own loop, with the cover worked out instead of read.** The tiles' ordered lists, groups, masks, ends, paints and blends stay as they are (`coverage2d_fold`, `coverage2d_levels`). Where `Walk::next` returns a draw's cover from a record, a variant returns it for an instant, from the pieces of the tile. Paints get the instant's place. There are two such kernels, as today: pixels that one edge crosses take its exact area; where two or more meet, the 64 places and their fragments.
- **All looks of a tile are shared out over its 256 lanes,** so one busy pixel doesn't hold up the others. This halved the time of the zoom.
- **A part is to the front passes what a step is today.** `P0` to `P5` and `foldTiles` run once a part, over the drawings that move and all that lies in their tiles. A draw names three poses, each a path and a map; a camera's move has one path and three maps, so nothing more is outlined on the host. A curve takes the most chords that any of its poses asks for, and a segment has twelve words for four: its middle, way and bend.
- **Bins** take a piece by all that it sweeps in its part, and so do the host's bounds (`bin.cpp`, `seen.h`). What is culled or hides something else is told by the sweep too: a thin fast bar must reach tiles that none of the 8 moments shows it in, and a drawing hides what is below only where it covers all the while. The winding at a tile's corner is that of the part's middle, and a pixel adds what passes it since.
- **A tile with more pieces or drawings than the group's memory holds** (64 and 16 in the trial) reads them from the buffer. It is slower and never refused.
- **The node** `engine.overlay2d.moving` is named by all steps' hashes in their order, and by the view's where it lies over 3D. Today equal steps share one node by their hash; a mean over time can't.
- **What I ask `render-research` to judge:** whether the variant belongs in the levels' kernel as a third way for `Walk` to get a cover, or in a kernel beside it that shares the blends; how the twelve words and the sweeps sit with the tiles by pairs of layers; and whether a tile's looks should be drawn in the group that finds them, as in the trial, or be written out as tiles of 256 looks that the kernels of today take as pixels.
- **No new shared record.** The result is a finished tile, so `motion.overlay.v2`, its readers and the pairs of layers (`c12/n5-layer-pairs`) stay as they are.

## The second step: along the way

A page of text that moves as a whole costs 10 ms more than today, since every letter is an edge. But such a page is one picture that slides, turns or grows, and the kept layers have it on a grid of its own already. Read along its way as a photograph is above, 8 looks would do, at a cost near today's reading of a layer (.5 ms) times how long the way is in cells. Where the page is opaque or lies on what moves with it, the mean is exact. Over something that moves otherwise, a layer's colour and alpha averaged apart are wrong, and three sums a channel (the mean light over a ground of 0, .2 and 1) say it to within half a code; that was worked out for the second form of this page. This is the next page, not a condition for this one.

## Order

1. The scalar definition in `cpp/render/coverage2d`, held against the exact pictures. Cases beside C9's: an outline that folds over itself, a shape clipped by its own moving outline, two shapes whose shares add to 1, a grid that brightens as it moves, a zoom whose speed grows from frame to frame.
2. Bins, the two kernels and the node for flat frames. C9 judges `rig_drawn`, `shear`, `tangent_zoom` and `map_colours`.
3. Over 3D, with a title that flies over `hub_gear` and `classroom`, timed.
4. Pictures and gradients read along their way.

**What would be too dear:** more than 2 ms added by a zoom at 1080p, or anything at all in a frame where nothing moves.

## Why not something else

| | why not |
|---|---|
| more moments for a tile, to 128 | the same quality, and in all 8 moments' worth of pixels at once: the zoom 16 ms, the page 61, the pan 78 |
| points with a time each, 64 a pixel and step | `rig_drawn` .44 ms with .27 / 4.2, the figure on dark 1.7 / 32: four times the error at the same price, and paints would need them too |
| the cover averaged over time | a share of time isn't a share of area: rms 3.6 where today has 5.1, and light comes through where two forms touch |
| a ramp widened by the movement | an approximation of that, with the same fault |
