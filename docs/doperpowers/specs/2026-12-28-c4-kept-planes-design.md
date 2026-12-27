# Kept planes: a still drawing seen askew is drawn once and read

> **Parent:** `2026-12-24-c4-leaning-layers-design.md` (`C4`). Status: **tried on the processor, go; the node is being built** (2026-12-28).

## What it is for

In a drawn film the floor, the walls and the ceiling stand still and the camera moves. Upright layers that stand still are kept and read (`2026-12-23-n5-kept-layers-design.md`); what lies on a plane is drawn anew in every frame. In the clockmaker's room (22 layers, 5 planes, an L4) that is 3.5 of the frame's 11.9 ms at 1080p and 11.5 of 38.7 ms at 4K, the dearest part of it.

The parent decided to draw it anew, because of what keeping cost when it was tried (`C12-cards`, 2026-12-25): on cells of the plane's *own* space a floor to the horizon takes 330 to 470 million cells and a pixel reads 17 to 37 of them, since far off a pixel is long and narrow on the floor. That holds for cells of the plane's own space, and is no property of keeping.

**The primitive:** a picture kept *as seen from a place to stand*. The plane is drawn through the perspective of a key eye near the camera's; to any eye near that one its cells are nearly square and nearly a pixel's size, the horizon included. It serves whatever is flat and seen askew: planes here; cards that lean in a 3D scene, screens and pictures on walls. And it is where light on a sheet can go (`2026-12-26-c12-drawings-in-the-light.md`): the drawing is kept without the lamps' light, and the frame multiplies it by theirs, so a lamp may flicker over a kept wall.

**Where its structure caps a film:** it saves nothing for a drawing that changes in every frame, nor for a camera that passes a plane so fast that no key lasts. Both are drawn as today, at today's cost.

## Binding

1. **The key follows from the frame alone** (package, time, settings), never from the job, other frames or what is stored. So an edit elsewhere, a shard and a frame drawn alone give the same bytes, as for kept layers.
2. **What reads a plane's picture sees no difference.** `engine.planes2d` still makes one picture a plane for the frame, on the frame's pixels as the middle of the shutter shows them, with its levels, in the form of `world_layout.h`. The lens, the shutter, `lay` and the looks read that.
3. **Its cells are means of light**, with cover, as the parent's planes are. A plane's edges are mixed in light, and cells of encoded values would move them.
4. **Memory has a bound that every run meets alike:** what one frame reads is held to its share, and the largest planes past it are drawn. What earlier frames used and no frame under way reads is the store's to let go, which changes no byte.

## How

**The key.** The plane's axes: its normal in the scene, and two in it that follow from the normal alone. The eye's height over the plane goes by steps of 1.35; its place along the plane by 0.35 of the lower end of its step of height. The camera's direction by the same axes goes by steps of 15 degrees, its roll too. The grid's start differs from plane to plane, by the plane's own numbers, so that a travel doesn't change all keys in one frame. The key eye is the middle of the grid's cell.

**Its cells.** As many a key pixel as give every eye of the grid's cell, looking as far aside as its step allows, at least 2 cells a pixel, or 1.41 in a large frame (`fine_frame`); 2.83 where the drawing's own detail asks (strokes and letters near a pixel wide as the key sees them, by their widths and sizes). So they follow from the drawing, the key and the frame's size. The picture is cut into parts of 126 tiles a side, with a tile more all round; a frame makes and reads those it sees.

**What it holds.** The neighbours on one plane, from the back, whose content stands still (`Card::still`) and that go alike (`go_alike`), laid on one another by today's kernel. A layer with an opacity or a brightness of its own is a run by itself, whose picture holds neither: they may be animated, and are applied by the reader, as is the fade by nearness (`CardLayer::nearest`), which is the frame's eye's. What changes lies between runs as a sheet drawn for the frame.

**Nodes.** `engine.planes2d.kept`, shared between frames, is `engine.planes2d` on the key's grid; its input is `engine.cards2d` for that part. The host lays those cards out only when the node must be made. `engine.planes2d` takes the parts as further inputs, and a sheet says whether it is a card's or a key's.

**The read.** The map from the frame's pixel to the key's cells is projective; at a pixel it is taken as its derivative, whose sides may lie askew. Each row of cells is cut at its own two ends along x and each column at its own along y; and of a cell that is cut, what lies on which side is told by its neighbours: an edge between their two colours, a slope, or some of each, as in the kept layers' read. A tile that holds one value is read by its word.

**When not.** Where the eye goes through more than a twelfth of the grid's cell in a frame, by what it does while the shutter is open, the plane is drawn for the frame. So are the largest where the parts of a frame would take more than what frames share (`most_layer_bytes`).

## What the trial showed

A program of its own, with the exact area of every shape in each cell and pixel, mixed in light; so it judges the read, not the kernels. Codes of 255, over the plane's pixels alone.

| | cells a pixel, at least | mean | off by more than 4 | contrast of neighbours |
|---|---|---|---|---|
| a papered wall with clocks, along the view, travel | 2, 1080p | .03 | .03 % | 1.004 |
| the same | 1.41, 4K | .03 | .07 % | 1.009 |
| a wall of hatching 1 to 3 px, a check, small letters | 2, 1080p | .24 | .9 % | .999 |
| the same | 1.41, 4K | .25 | 1.2 % | 1.007 |
| stones to the horizon | 2, 1080p | .29 | 1.3 % | 1.004 |
| the same | 1.41, 4K | .32 | 2.2 % | 1.004 |

- **The askew sides matter where the key changes.** A read whose pixel is a box along the cells passes on the mean, but hatching loses contrast by the side to which it is askew, 2.5 % either way, so it pulsed by 4.5 % as a hovering camera went from key to key. Cut row by row it is within 1 %.
- A camera that hovers at a corner of the grid used 4 keys in 120 frames, each made once; 8 is the most.
- One key lasts 50 to 190 frames in the room's travel, for its bench 24 to 64. Reckoned from the room's path: 20 million cells for all planes at 1080p, 40 at 4K.
- Lines about a pixel apart lose up to 14 % of what is left of their contrast.

## What shows that it is right

- `planes_exact` scenes, drawn with keys, against the exact pictures: no further from them than today's by more than the table's.
- The room and the market, films at 4K with and without: the frames before and after a key's change, and a hovering camera, looked at enlarged. A step that can be seen there stops the work.
- A frame drawn alone, in a shard and in a film has the same bytes. A frame whose parts are stored lays out no cards.
- Times of the room, before and after, on one machine; the most that a frame with new keys takes; the memory at a corner of the grid with all planes at 4K.

## Open

- Without an open shutter nothing says how fast the eye goes. Then keys are used always, and a fast travel makes one in every frame, at several times the cost of drawing.
- Leaning cards in 3D (`C12-cards`) read it in a second step.
