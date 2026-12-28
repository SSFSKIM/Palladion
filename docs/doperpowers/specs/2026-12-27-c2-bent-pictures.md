# A drawing bent as a picture (C2)

For [one drawing becoming another](2026-12-27-c2-transform-as-one.md), and for whatever moves a sheet. Light on a hand, letters on a page, a group of glass and soft shadows can go along together. Paint the drawing **as it stands this instant**, on clear, then carry that picture on the net. This isn't a movie baked at build time.

* `Transform(a, b, as_one=True)` decides **per end**: bend paths where it can, the picture where it can't. For the meeting of the two, the typesetter's own outlines (`pld-measure` or a locked TeX page) give the letters, the path that wears a movie gives its extent. For the film they are real glyph nodes and a movie's own clock. The soft ground into which two unlike drawings melt is still the builder's approximation, from the underlying colours (neutral grey for a movie), not relit or played.
* A carrier path with `rest` filled or stroked by a `SoftPicture` in unit `Rest`. The picture's own map followed by `PaintUse.place` takes the source's own coordinates into the net at rest. The path cuts it, the net does not. `as_one` walks the outside of the padded triangles, so the picture covers the edge of its ink only once. Normal picture dependencies, order and cycle rules apply. A picture takes its groups, clips, masks, blends, shadows and isolated opacity inside; it is picked as **one** draw. Tint, opacity and blending against what lies behind are the carrier's. A picture inside it is another pass, inside first.
* **The light.** Give the source the authored pose of the whole. The engine then sees external lamps and casters in that frame as usual. Where the move itself is a Transform, its shared move, exponential size and the turn of the similarity fitted to matched outlines pose the source. The net already has those moves: they don't get applied twice. A turn of the whole under a lamp keeps the bright side toward the lamp; a wrist that bends further takes its light with it. For a wrist that needs to relight, make it a part with its own turn or use an articulated form. Don't infer turns from the net: a fold would move light on still parts.
* In a room whose surfaces, screens or sky [give light](2026-12-27-c2-given-light.md), the picture takes that of its room by the same pose, and gives it: what is painted by a net counts as the drawing that it is a picture of.
* A glow or shadow **of** the whole still follows the stage; those inside the sheet bend with it. A drawing throwing its shadow by `casts=` on a separate drawing cannot switch to a sheet: refuse it by name. An inset view or package shader cannot be drawn in a source yet. To lift that limit, the GPU's picture maker needs to schedule the shader's or view's own input texture ahead of the picture and keep that read in its key. It has no equivalent on the CPU.
* No second way of saying `apply_function`: that changes the shape's own points and what later actions read from them. Here the drawing itself doesn't change. At the lower level use `SoftPicture`, `PaintUse(..., unit="rest")` and `RestMesh`.

## Sharp and still

Each triangle the frame can see asks for a window at powers of two in **source** coordinates. The picture store keys on content, grid and window, not the moving net. Each density gets the union of the inverse views of the tiles that can use its triangles (including the outer tiles that read past the net), with a filter margin; round the window out to 256 cells or the drawing's edge. A local stretch needn't make the whole sheet finer.

The map back from output pixels to cells gives the two slopes of the cell coordinates. Take the longer one's length as width, the absolute determinant over that width as breadth, at least one eighth the width. Read a sheared box of those dimensions, its slope the projection of the second row on the first. Each column counts by its exact overlap, the short direction read at the middle of that overlap. A level whose breadth is 1 to 1.5 cells counts from zero to full, the rest from twice that density; up to 2 cells it counts alone. Hence no history or jump at a scale crossing. Both executors take the same steps on premultiplied encoded colours.

At most eight frames' worth of cells (at least 2^18 and at most 2^25), sides up to 16384. Beyond that, merge the most detailed windows down the ladder until they fit. A blur whose own grid would be too fine as it approaches zero takes the same bounded windows, with a blur pass on each axis. Here a sheet can be softer and the cap can force a level change. A very oblique stretch gives up detail in its narrow direction beyond 8:1. A drawing that crosses itself doesn't reveal independently blended layers: split off a crossing limb.

**On a card that leans.** A picture that the blur's own cells don't serve is, on a net that bends in the frame, a sheet, whose cells are as fine as each triangle asks, and on a plane that leans, bent there by a net or not, one picture laid as fine as its nearest part asks, of which each pixel reads all that it spans. Coarser sheets for the far part of a floor would cost a draw each and change along visible rows; one picture on the plane has neither, and older films keep their bytes. A net on such a card goes through both maps, the plane's and then its own. It and the card's own sharp pictures are read once for every two cells that a pixel spans, not for every four as a blurred one, by which their edges are ragged: at a pitch of .8 a picture there is .90 of 255 rms from the drawing instead of 2.63, at 1.15 it is .35 instead of 2.05. It costs 9 % of a frame of five such cards one over another at 1080p on an L4 (2.08 ms for 1.91) and 7.5 % at 4K (6.39 for 5.94). Films with a sharp picture on a card that leans change at its edges; the others keep their bytes. Its cells go by the net's mean size (two a pixel where it isn't stretched, 2^23 in all), so what a net stretches more than twice as much as the rest is softer there than in a sheet.

Making a scale is another draw of the source at its size, 8 bytes a colour cell or 2 for a tint. A moving light or changing content pays that again; a still source pays only for new scales or regions and, every frame, triangle lookup and filtering. This trades a pass and resampling for bending arbitrary paint and keeping the work of thousands of still shapes.

## Looked at

CPU, 15 frames each: a figure reaching as a lamp crosses, a bowl of fruit turning under a fixed lamp, small letters into a formula. The first two keep a single outline with the light on the room's side. A piece missing on one side of a word is only a point there: carrying its margin with it drew a long stray line as it opened, so only the pieces really there get a margin. Even so, matching letters individually closed their counters and swelled them into white lumps. So **where much of the ink is thin separate islands**, without explicit marks, carry both ends as blocks. Bring their longest sides together, limit the change of proportions, take a shallow bend from the centreline of a single body and cross over briefly in the middle. A sign with writing on a solid board still goes as a board. Tried with words of equal length, a word and a figure, two formulas and a line of text into a formula. Both pictures show at the crossover, with strokes of their own width.

Last direct frame beside the first on the net, over black. Mean absolute difference of the frame's RGB channels, 99th percentile among nonblack pixels of the direct drawing, and maximum, in codes of 255:

| | 1920 wide | 3840 wide |
|---|---:|---:|
| figure | .0153 / 4 / 32 | .0078 / 2 / 42 |
| still life | .0287 / 3 / 31 | .0218 / 2 / 42 |
| small type | .0092 / 26 / 31 | .0040 / 18 / 37 |

The type's equivalent edge width, six times the sum of a(1−a) over the sum of absolute horizontal and vertical differences (a is white on black), went from .924 to 1.079 pixels at 1080p, .893 to 1.028 at 4K.

### Time on the card

The same lit bowl (seven shapes), median of 21 laps on an L4 alone, Vulkan, validation off. Milliseconds for the whole 2D node with the pictures resident: this measures **reading** the picture on a net, not making or replacing it as a lamp moves. Direct is frame 3; frame 4 the same drawing just put on the net; frame 8 one fifth of the way into its turn.

| | Direct | Rest | Bending |
|---|---:|---:|---:|
| 1080p, records | .300 | .229 | .239 |
| 1080p, GPU front | .428 | .368 | .383 |
| 4K, records | .882 | .848 | .913 |
| 4K, GPU front | 1.141 | 1.125 | 1.170 |

On the same card with validation, the coloured and tinted sheets cross scales under an uneven stretch. Both front passes and records matched the CPU on every colour, coverage, record and picking word.
