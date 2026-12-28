# Blur of flat drawings that move, pixel by pixel in time

> C4, 2026-12-28. **For a frame that is flat alone it is in the engine,** on `c4/pixel-times`: the node `engine.overlay2d.moving` (`cpp/render/coverage2d/include/palladion/render/coverage2d/moving.h`, `sweep.h`, and "Sweeps" in `bin_layout.h`). In front of 3D and along the way are worked out and not built. The first figures below are a trial kernel's (`shaders/coverage2d/coverage2d_moving_trial.slang` and `cpp/render/coverage2d/tests/moving_times.cpp` on `c4/changing-forms`); all of them: `docs/doperpowers/ledgers/2026-12-27-c4-changing-forms/`. This is the third form of the idea. The first two (points with a time each; more moments for a tile) were overturned by their timing (last section).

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
- **What tells that a match is wrong:** the moment in between. An outline matched at moments k − 1 and k + 1 says where it is at k, and there the film has said it already. Where that lies further than ¼ px (or a twentieth of its way) from the outline of k, the two are not one thing that moves: a plot that jumps, a branch that is new, a letter that became another, a morph that joins two outlines. Nothing is drawn between them. This is asked of every pair that wasn't the same path under another map.
- **What isn't matched** stands still at its step's moment, as today, and the frame has 8 parts. So one form is never smeared into another; at worst it shows today's 8 outlines.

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
| `tangent_zoom` itself, frame 40 | 2.6 ms, 9.8 / 79 | **7.0 ms, .07 / 5.5** (8 parts: 9.5 ms, .09 / 2.8) | 2 |
| the same at 3840x2160 | 7.3 ms, 10 / 80 | **20.9 ms, .05 / 5.9** | 2 |
| a figure of five limbs, fast | .21 ms, 5.6 / 57 | **1.8 ms, .04 / 2.0** | 8 |
| the same, light on dark | .20 ms, 19 / 84 | **1.8 ms, .05 / 1.8** | 8 |
| the same, slow | .17 ms, 1.8 / 23 | **.17 ms, .26 / 3.6** | 2 |
| a bar, 60 px a step, on dark | .22 ms, 45 / 47 | **.77 ms, .04 / .1** | 8 |
| a page of 2,300 letters, the same zoom | 4.6 ms, 27 / 119 | **16.9 ms, .23 / 2.6** | 8 |
| the page, 70 px sideways | 4.9 ms, 38 / 106 | **16.6 ms, .38 / 1.5** | 8 |

- **The zoom adds 1.5 ms at 1080p and 5.3 at 2160p,** within the 2 and 8 asked for. `tangent_zoom` adds 4.4 and 13.6: an edge that moves lies in two of five of its tiles. The page adds 12: the second step below is for it.
- **What is still over 4 codes** in the zoom is one spot where two edges that hardly move cross in a pixel: there the 64 places say it, as in a still picture.
- **`tangent_zoom` against C9's own exact picture** (without its letters, which the trial has not): today 10.4 / 79, by pixel .37 / 8.9. The trial's exact picture is as far from C9's, .36 / 8.5, where the thick curve goes 1.1 px between two of the 64 instants that both are made of. Against the trial's own, of 1,024 instants: .09 / 2.8.
- **The time that is left** goes less into looks than into finding the times: every pixel of a tile tests the tile's pieces. Fewer looks (one instead of two where nothing passes) made the processor's Vulkan a quarter faster and the card not at all. That is where the engine's kernel has room: the pieces are known by row already.

## The engine's node

Measured with the engine itself (`palladion master`, the shutter open all the frame) on an L4 that other jobs used too and whose clock wasn't held, about 2,000 MHz. `tangent_zoom` is 216 frames, 148 of them drawn. Seconds for the whole film, its encoding included:

| | 8 even steps | **by pixel** | a drawn frame |
|---|---|---|---|
| `tangent_zoom`, 1920x1080 | .45 to .64 | **.98 to 1.14** | 3 to 4 ms more |
| the same, 3840x2160 | 1.23 to 1.51 | **3.0 to 3.7** | 12 to 15 ms more |
| `shear`, 1920x1080 | .53 to .58 | **.31 to .34** | faster |

- **`tangent_zoom`, frame 40, against C9's exact picture** (letters left out): even steps rms 4.73, most 79, 374,088 pixels over 4 codes; by pixel rms .26, most 7.3, 74 pixels over 4.
- **A frame alone and in its film** has the same bytes, at both sizes.
- **The first film after a start** took 3.5 to 4.4 s at 1080p and 5.4 to 5.8 at 2160p: frames are drawn again until the rooms are learned, and kernels are compiled.
- **Memory:** 1.1 GB for one frame at 1080p. In a film the loop draws several at once within what the card has left, 5 to 13 GB.
- **What stands beside it:** `pld_coverage2d_moving_gpu_test` (against the mean light of 512 moments; what rests keeps its bytes; drawn again is the same), on a card and on the processor's Vulkan.

Known, and left as it is:

- **Two outlines that become one, or another number of them,** are drawn by the even steps for that part of the shutter.
- **A frame has room for 2^28 looks (2 GB).** One that asks for more has fewer of each pixel, as many as fit whatever its pixels ask for (32 at 3840x2160 where all of them need many). `tangent_zoom` in 4K asks for 137 to 160 million, where its finest grid lies over the frame. Tried with a quarter of the room: the film ends, a frame alone and in the film is the same, and at 8 looks a pixel it is about as good as the even steps (rms 5.1 to 5.2 off the full one). Past 2^21 meetings of a piece with a tile, or 131,072 tiles in 8 parts, a frame has the even steps.
- **How many groups a card starts by one indirect dispatch** isn't asked: `tangent_zoom` in 4K needs 270,000, which NVIDIA's cards take and one that stops at 65,535 doesn't.
- **`palladion render` and `sheet`** draw flat packages by the renderer from before the frame loop, whose blur is the 8 steps still. Videos go by the loop.

## In front of 3D

**Not built.** Such a frame has today's even steps. Worked out so far, with the engine's node there (2026-12-28):

- **The node takes the picture behind it as an input** (its `ground`) and gives an overlay as before. A pixel that shows one value all the while keeps that value's record with its four places, so a still title has today's bytes over an edge of the 3D. A pixel with several looks lays each over the ground's light and leaves the mean as an opaque record, which every composite passes on untouched. So `engine.composite`, `engine.shutter.lookup` and `engine.over2d` stay as they are.
- **3D of one view** (nothing in it moves, or only its lamps): the ground is `engine.composite` of the view without an overlay, and the view is then composed once more with the node's result. In the looks' kernel that is `light_of(colour, pixel)` by `overlayOver`; a tile of one value that isn't opaque leaves its colour by part, since what is behind it differs from pixel to pixel. For flat layers in the world the ground is `engine.world2d`'s picture.
- **3D that moves:** the ground is the 3D's light at each of the shutter's 8 steps, in the tiles that the sweep names, a word each (11, 11 and 10 bits, encoded): 8 KB a tile, 67 MB where all of a 1080p frame moves. `shadeOver` in `shaders/regions/shutter.slang` works those 8 out already, run by run; a kernel beside it leaves them instead of adding them up. A look takes the mean of the steps that its share of the shutter covers, as that function does for a run of equal records.
- **The finish** (glare, the meter, an alpha) reads the middle step's own overlay, drawn as today: an opaque record would hide the 3D's light behind the whole of what a title sweeps. To be tested: a white title that moves over a dark 3D scene.
- The bound for it: a title that flies over `hub_gear` or `classroom`, timed; nothing where nothing moves.

**Not yet either:** what `fix_in_frame` lays over the finished picture is drawn at one moment of the shutter today, and stays so.

## In the engine

After `render-research`'s read (2026-12-28), whose points are taken in here.

- **Three passes after the fold.** One finds each pixel's times and writes the looks down, a word each (pixel, time, share), in two lists: those that at most one drawing's edge crosses, and those where edges of several meet. Then groups of 256 looks run the composite, or the 32-lane one with fragments, and work each cover out from the pieces of the tile. Then a pass averages them by pixel. The trial did all of it in one group; with groups and paints that would hold the finder's arrays and the levels' at the same time, near the 32 KB a Metal group may have. **To be timed against the one group** with drawn paints and one level; within a tenth the one group stays, as it has fewer parts.
- **The composite is today's source with entry points of its own.** What `levelsTile` and `levelsComplexTile` ask of `Walk`, of `pixelOf` and of `store` becomes something their caller gives: today's give a record's cover and compile to the same code, the new ones an instant's. So blends, ends, masks and paints stay one. **That interface is a commit of its own, with the same bytes out, and lands first.**
- **Room for the looks** follows the covers' scheme (`Upload::rough`): as much as frames took so far, the count reported, a frame that passes it drawn again with more.
- **The tile's record:** where an edged entry has its cover, `foldTiles` writes for these tiles which path tile has its pieces, so there is one fold.
- **A part is to the front passes what a step is today.** `P0` to `P5` run once a part in a form of their own (as `RUNS` is one). A draw names three poses, each a path, a map and a paint row; a camera's move has one path and three maps, so nothing more is outlined on the host. The way a curve is turned is the middle pose's, the number of its chords the most of the three; a segment has twelve words for four.
- **Bounds** are the sweep's: a chord covers an area of tiles and no line of them. Clipping goes by the hull of the three poses and halves all three at the same place, so that a contour stays closed at every instant; that is also what makes the winding at a tile's corner, which is the middle's, right at the others.
- **Hiding:** the fold has it by itself, since a tile that a piece sweeps isn't whole. `seen.h`'s "inside" and "opaque" have to mean all the while.
- **What changes without an edge** (a gradient that slides, a picture, an opacity, a group's fade, a kept layer that pans) moves a tile too, and asks for looks of its own there. A tile's shortcuts (opaque, one value) must hold in all three poses. Where the order of the drawings, a blend or a clip changes between steps, there are 8 parts.
- **Kept layers stay kept.** Only the drawings between them get looks where nothing below them moves in the tile; where a layer pans, it is read in each look, 8 to 16, until it can be read along its way.
- **What lies far outside the frame has to stay out of it.** Near a pole `tangent_zoom`'s curve goes 138,000 px out, at another height at every step, so between two steps its points swept the whole frame: 247,000 tiles a part where 400 are met. That was 10 GB a frame, and a card that stalled. An outline that is cut by its length is therefore held in a box a little larger than the frame: its way outside goes along the border, and what it goes round inside stays the same (`held_in`, `cpp/scene/src/overlay_motion.cpp`). A sweep whose pieces would still meet more than 8 million tiles keeps the even steps.
- **A line of a grid is told from the next one step by step,** on the screen or in the drawing's own space, wherever the two steps lie nearer: over half a shutter a line goes farther than to where its neighbour was.
- **Past what a tile may hold** (512 entries, 255 segments an entry) the tile falls back to the 8 steps. A frame is never refused.
- **Way in whole numbers:** a part whose way passes 1,024 px is split, or 32 bits don't hold the product.
- **Without a ground** (a film with alpha, a group's own picture) light and alpha are averaged apart, both premultiplied. That is off where the ground is dark; how far goes into this page.
- **The node** `engine.overlay2d.moving` is named by all steps' hashes in their order, and by the view's where it lies over 3D. For a flat frame it gives one step's overlay on the frame's ground, with the mean already in it, so everything after it takes the frame as a still one.
- **The faster setting** keeps today's 8 even steps, by a name of its own in the render's settings. By pixel is the default everywhere, the page of text included.

## The second step: along the way

**Aim: a page of 2,300 letters that zooms or pans within 6 ms at 1080p on an L4 at 1200 MHz** (today 4.6 with 27 codes of error, by pixel 17 with .2), and within four times that at 2160p.

A page of text that moves as a whole costs 10 ms more than today, since every letter is an edge. But such a page is one picture that slides, turns or grows, and the kept layers have it on a grid of its own already. Read along its way as a photograph is above, 8 looks would do, at a cost near today's reading of a layer (.5 ms) times how long the way is in cells. For letters that a kept layer doesn't hold: where all that moves in the frame shares one motion, its middle picture is drawn at four places half a pixel apart (2.3 ms) and gathered along each pixel's way (2 to 3 ms, estimated); a pan along an axis takes fewer. Where the page is opaque or lies on what moves with it, the mean is exact. Over something that moves otherwise, a layer's colour and alpha averaged apart are wrong, and three sums a channel (the mean light over a ground of 0, .2 and 1) say it to within half a code; that was worked out for the second form of this page. This is the next page, not a condition for this one.

## Order

1. The interface of the composite, by itself. Then the poses: matching and the curves through the steps, on the host, held against films drawn at 1,024 instants. Cases beside C9's: a gradient, a group with a fade, a soft mask, a multiply, a morph whose number of outlines changes, a plot that jumps, an outline that folds over itself, a shape clipped by its own moving outline, two shapes whose shares add to 1, a grid that brightens as it moves, a zoom whose speed grows from frame to frame.
2. Bins, the passes for looks and the node for flat frames. C9 judges `rig_drawn`, `shear`, `tangent_zoom` and `map_colours`.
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
