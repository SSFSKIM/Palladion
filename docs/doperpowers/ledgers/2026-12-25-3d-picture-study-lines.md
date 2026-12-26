# Thin lines in space: the form

The question, from [the design](../specs/2026-12-24-c12-3d-picture-design.md) (section 3): in which form does a line one or two pixels wide, or thinner than a pixel, standing or crossing twenty pixels while the shutter is open, come out as in the exact picture, and ten thousand threads in under a millisecond?

**Every straight piece is drawn once by the raster, as the area it sweeps while the shutter is open, and its coverage is worked out in closed form at each pixel. No list for each tile, no moments.** The lines end up as one picture of their own (light, cover, depth), which is laid over the finished solids once.

- **It is smooth where today's tubes are a comb.** A wind that turns by 8 pixels a shutter: error 7.2 steps of 255 (RMS over the pixels that a line touches), today 11.6. Spirals and fans that move by 23 pixels: 11.0 against 26.2. Lines at rest, a quarter of a pixel to six wide: 5.0 against 25.4. In two of seven pictures today is as good by number: a dense fast camera, and slow lines wider than a pixel.
- **10,000 threads of 8 pieces, all in view, take 0.98 ms at 1080p** and 2.2 at 4K when they move by 12 pixels a shutter in the middle, and 1.56 and 4.4 at 14 to 31 pixels. The same quads at eight moments take 3.7 and 6.8. One quad's time grows with the area it sweeps.
- **A pixel belongs to one piece of a curve,** so joints neither double nor gap, see-through and smeared too.

## The form

**The coverage.** The pixel is a square, the line a strip, its motion across itself a stretch. Seen across the line these are boxes laid over one another, and their integral is a cubic by pieces: exact for a straight strip at any slope, width and speed. No sample, no table.

**A line thinner than a pixel is a pixel wide and as much fainter,** in light. At its own width, a line of a quarter of a pixel jumps from one row of pixels to the next, in the exact picture too. This is your rule and I took it into the exact picture that I compare with. It has one consequence for the look: such a line's light is thinned *before* the look, so a thread eight times as bright as white and a quarter of a pixel wide shows nearly white, as on film. By the strict words of `I4` it would be a quarter of that light, and would grow brighter as soon as it moves. `rest.png` has both.

**Joints.** The plane that halves the angle between two pieces, at the middle of the shutter, says whose a pixel is. Both pieces work it out from the same three points in the same way.

**A curve that runs along itself** shows one stretch of itself after the other at one pixel. So each point looks where its curve stands on the point's cross-section at the opening and at the close, and the piece is the straight line between two such places. Without this, threads that ran 27 pixels along a bend had steps at every joint. Where a curve turns by more than 40 to 60 degrees to either side within that way (a small whirl in a fast camera), the joints move with the points instead, and the pieces share the pixel's time.

**Ends** cut the time: the head of a growing line or of a spark fades over the way it runs. A line that is drawn on keeps its points and has an end that moves, two numbers for the whole curve. A star is a piece without length, stretched along its motion.

**The middle of the shutter is a third pose.** With opening and close alone, a camera that flies round bends the way by half a pixel.

**What hides a line.** The point of the line that a pixel shows at an instant is a place in the world. It is looked up in the solids' depth where the middle of the shutter shows it. That is exact for all that rests in the world while the camera moves; what moves by itself is asked by its own pose. One instant for each fragment is enough: four change no digit in wind and glass, and 13.48 to 13.56 in the fast camera, and cost 0.4 ms. Compared at the pixel itself, without this, threads close above a globe vanished in a fast camera (26 steps in place of 13.5).

**Light and the look (`I4`).** A pixel's places see a moving line for unequal shares of the time. So a fragment hands on two more numbers, the mean share and the largest, and the last step develops up to four values and adds them by area. A line at rest needs two. This is what keeps bright lines from fraying at the edge at rest, and from going grey in motion.

**Order.** *Among lines:* sorted by curve, 4.59 steps in the coloured field lines, by piece 4.49, not at all 5.42; in wind and in the fast camera there is no difference. So the processor sorts by curve where there are few of them, and a crowd isn't sorted. *Before and behind glass and cards:* the lines' picture lies at its mean depth. *Haze:* each fragment asks for it at its own depth, as `C12-densities`' surfaces do.

## Errors

RMS in steps of 255 over the pixels that a line touches, then the OKLab distance times 100 (2 is just visible), mean and worst hundredth. The exact picture has 64 places a pixel and 16 to 128 instants at each, and a line counts once at a place, whatever its pieces do. "Today" is that same renderer with the raster's four places and eight instants, and the widths as they are. Against the exact picture of the widths as they are, its rows would be 18.8, 11.1, 26.1, 9.3, 11.9, 4.0 and 37.5.

| | Today | This form | Lines' light against the exact picture, today and this |
|---|---|---|---|
| At rest, 1/4 to 6 pixels wide, light on dark and dark on light | 25.4; 4.9, 41.5 | **5.0; 0.5, 8.1** | 0.96, 1.00 |
| Moved by 1.5 pixels | 14.9; 2.5, 27.6 | **7.0; 1.1, 9.7** | 0.98, 0.99 |
| Moved by 23 pixels | 26.2; 4.9, 40.6 | **11.0; 1.6, 18.4** | 0.97, 0.99 |
| Wind round a globe, 2,400 threads in view, 8 pixels, 5% over 24 | 11.6; 2.2, 17.1 | **7.2; 1.6, 8.5** | 0.98, 0.99 |
| Fast camera over a globe, 600 threads and arcs in view, 27 pixels, 5% over 51 | 12.6; 2.3, 17.9 | 13.6; 2.4, 20.1 | 0.98, 0.99 |
| Coloured field lines in haze, a pane before and one behind | 4.0; 0.8, 4.1 | 4.5; 0.9, 4.7 | 1.00, 0.99 |
| A line that grows by 25 pixels, sparks, stars | 39.1; 11.0, 45.7 | **15.2; 3.9, 22.0** | 0.86, 0.98 |

Two rows aren't better by number. *Fast camera:* so many smears overlap that today's steps average out, and what is left in mine is that overlapping smears are put together as if they were independent. It has no pattern, today has one. *Field lines:* they are over a pixel wide and move by 2 pixels, today's best case. My errors sit where two lines cross and at the tips of loops seen edge-on.

Pictures, each strip exact, exact with the width as it is, today, this form, and the errors four times enlarged below: `~/.local/share/palladion-3d-picture/lines/` on the MacBook (`wind.png` first).

## Times

palladion-l4, 2026-12-25, under the lock; medians of one second a row; the card at its limit of 72 W, 1,080 to 1,200 MHz (short passes in a real frame run faster). GPU ms, points' pass and quads:

| Median and 95% of the motion | 1080p | 4K | The same quads at 8 moments, 1080p, 4K |
|---|---:|---:|---:|
| 9,740 threads of 8 pieces, 12 and 24 pixels | **0.98** | 2.2 | 3.7, 6.8 |
| of 16 pieces | 1.24 | 2.5 | 5.4, 8.3 |
| of 8 pieces, 14 and 31 pixels | 1.56 | 4.4 | 3.9, 6.9 |

The points' pass is 0.08 to 0.11 of it. Laying the lines' picture over the solids, with the look, is 0.25 ms at 1080p as a pass of its own over every pixel; in the fold only tiles with lines pay for it.

**Why no lists.** `science-animation` timed both forms of the same Gaussian line on this card: quads 0.24 and 0.56 ms for 59,000 and 124,000 pieces, lists for each tile 0.34 and 1.9. A piece covers few of its tile's pixels, and a list asks it at all of them. The swept area doesn't change that: lists would hold a piece in every tile that it sweeps.

## What it means for the parts

- **One more thing handed on:** the lines' picture. Light and what it lets through in one binary16 target, mean share, largest share and depth beside it. The last step reads it in tiles that have lines and lays it over the *finished* solids: a line needs no moments there, since what hides it was asked before. Neither the one view nor the tile classes have to know more than "has lines".
- **Glass:** where lines lie before and behind a pane in one pixel, two such pictures, split at the pane's depth. Not tried yet; with one, `glass.png` shows nothing by eye.
- **Lens blur** is a wider strip with the same light, in the line's own record. No pass.
- **Glow:** the finish's, from the lines' light, 0.23 ms for the whole picture; inside the pieces it costs 30 times as much as they do (`science-animation`). A glow for one line alone gives its light to that same small picture with a factor of its own.
- **Lit lines.** Light on a round tube too thin to show its roundness has a closed form: the mean over the half that one sees, `sin θ · ((π − φ) cos φ + sin φ) / 4` for a matte one. It is worked out for a point of the curve and not for a pixel, with one shadow ray a point and lamp. Lines with light of their own, the commoner case in these shots, need none of it.
- **Rays** (shadows, mirrors) go on seeing the tube of triangles, where the author wants a shadow.
- **To a tube:** only a lit line ever needs one. From 4 pixels on the solid tube is drawn *under* the line, and the line fades out over it until 8. Both are lit by the same formula, so nothing jumps.

**A shutter of its own.** Two viewers who didn't know what they compared called fast field lines smeared by an honest shutter "a fault: lines swell into thick pale bands" (`science-animation`). A streak (wind, rain, sparks) wants the shutter, a mark that the eye follows doesn't. So a curve has a share of the shutter, 1 as filmed; here it is one factor on its two poses. What the default is for whom is a question of taste: it goes to the advisor with pictures.

## What is not known

- Motion from frame to frame hasn't been measured, nor the viewers' score.
- Nothing ran on Metal, nothing inside the engine.
- The light of lit lines, the fade to a tube, two pictures round a pane and lens blur are designs, not measurements.
- How far the time comes down. The same quads without any thought in them take 0.56 ms where the form takes 0.74 (1080p, palladion-l4-spot beside other work, so only the ratio counts), and 0.29 with one target in place of two. So the blending is as dear as the formula, and a smaller second target and a shorter formula have to come together.

## To repeat it

Branch `scratch/3d-lines`, `spikes/3d-lines/`: `cases.py` makes the test pictures, `truth.cpp` counts the exact ones, `lines3d.slang` is the form, `run.py` draws or times it, `judge.py` compares.
