# Kept planes: a still drawing seen askew is drawn once and read

> **Parent:** `2026-12-24-c4-leaning-layers-design.md` (`C4`). Status: **the node is built and passes its tests on `c4/kept-planes`, a draft for no landing; films at 4K, the times and the rest of *What is built* are open** (2026-12-28, when new work paused).

## What it is for

In a drawn film the floor, the walls and the ceiling stand still and the camera moves. Upright layers that stand still are kept and read (`2026-12-23-n5-kept-layers-design.md`); what lies on a plane is drawn anew in every frame. In the clockmaker's room (22 layers, 5 planes, an L4) that is 3.5 of the frame's 11.9 ms at 1080p and 11.5 of 38.7 ms at 4K, the dearest part of it.

The parent decided to draw it anew, because of what keeping cost when it was tried (`C12-cards`, 2026-12-25): on cells of the plane's *own* space a floor to the horizon takes 330 to 470 million cells and a pixel reads 17 to 37 of them, since far off a pixel is long and narrow on the floor. That holds for cells of the plane's own space, and is no property of keeping.

**The primitive:** a picture kept *as seen from a place to stand*. The plane is drawn through the perspective of a key eye near the camera's; to any eye near that one its cells are nearly square and nearly a pixel's size, the horizon included. It serves whatever is flat and seen askew: planes here; cards that lean in a 3D scene, screens and pictures on walls. And it is where light on a sheet can go (`2026-12-26-c12-drawings-in-the-light.md`): the drawing is kept without the lamps' light, and the frame multiplies it by theirs, so a lamp may flicker over a kept wall.

**Where its structure caps a film:** it saves nothing for a drawing that changes in every frame, nor for a camera that passes a plane so fast that no key lasts. Both are drawn as today, at today's cost.

## Binding

1. **The key follows from the frame alone** (package, time, settings), never from the job, other frames or what is stored. So an edit elsewhere, a shard and a frame drawn alone give the same bytes, as for kept layers.
2. **What reads a plane's picture sees no difference.** `engine.planes2d` still makes one picture a plane for the frame, on the frame's pixels as the middle of the shutter shows them, with its levels, in the form of `world_layout.h`. The lens, the shutter, `lay` and the looks read that.
3. **Its cells are means of light**, with cover, as the parent's planes are. A plane's edges are mixed in light, and cells of encoded values would move them.
4. **Memory has a bound that every run meets alike,** by one account a frame: the parts that it reads with their borders and, where they have it, the cover by colour, the copies of the upright layers beside them, and the scratch of whatever is made in the frame, the most that any one batch of it takes. Past it the largest planes are drawn as today, the same ones in every run. What earlier frames used and no frame under way reads is the store's to let go, which changes no byte.
5. **A plane that no key can serve is drawn as today,** and that is settled before any part is listed: see *Whether a key serves*.
6. **Nothing of one frame's view is in a kept picture:** neither the fade of what comes close nor the cut at the eye's nearest, neither an opacity or brightness that may move, nor the lamps' light.

## How

**The key.** The plane's axes: its normal in the scene, and two in it that follow from the normal alone. The eye's height over the plane goes by steps of 1.35; its place along the plane by 0.35 of the lower end of its step of height. The camera's direction by the same axes goes by steps of 15 degrees, its roll too. The grid's start differs from plane to plane, by the plane's own numbers, so that a travel doesn't change all keys in one frame. The key eye is the middle of the grid's cell.

**Its cells.** As many a key pixel as give every eye of the grid's cell, looking as far aside as its step allows, at least 2 cells a pixel, or 1.41 in a large frame (`fine_frame`); 2.83 where the drawing's own detail asks (strokes and letters near a pixel wide as the key sees them, by their widths and sizes). So they follow from the drawing, the key and the frame's size. The picture is cut into parts of 126 tiles a side, with a tile more all round; a frame makes and reads those it sees.

**Whether a key serves.** The eye and the key are two views of one plane, so the map between them has a denominator, and behind the key it changes its sign. For all of the drawing that the frame reads, its border and the read's reach with it, and at every moment of the shutter: the plane lies before the key by a margin; the denominator keeps its sign and stays above a part of its largest value; a pixel is at least the cells that the step promises and at most three times as many; and the cells come to no more than a share of the frame's own pixels allows. These are told at the corners of the convex shape that is read, where each has its worst. The step of the direction is an angle for a common lens; a long lens turns its picture out of the key's in fewer degrees, so the step is the smaller of 15 degrees and half the lens's own angle. What fails one of these is drawn.

**What it holds.** A **run**: neighbours on one plane, from the back, whose content stands still and that keep their places to one another. Both are told in the plane's own space:
- *Stands still* has to be said for what lies on planes, as it is for cards (`Card::still`, which `Writer::add_plane` leaves false today): from the times at which the layer's content changes, the width and stretch of its strokes among them. As for kept layers it looks 12 frames about, so an edit further off leaves a part as it is, and one within them may let it be made anew.
- *Keep their places:* the map of each to the run's first is the same over the frames that this reach covers. So a floor and a camera that travel together keep their picture. A shadow that slides on the floor is no part of the floor's run, however little it slides in one frame.

The part's name is of what is drawn, in order: each content's hash, its map to the run's first, its blend and what cuts it, then the key and the cells. It holds no map to the scene, since the scene's origin goes with the camera.

Of a run of several layers the picture is their light and, by colour, what comes through them; so any of them may multiply. A layer that has an opacity or a brightness of its own, that comes near enough to the eye to fade, or that multiplies and may change in strength is a sheet by itself, whose picture is premultiplied light and one cover, as a card's: the reader then does with it what it does with a card's today. What changes lies between runs as a sheet drawn for the frame.

**Nodes.** `engine.planes2d.kept`, shared between frames, is `engine.planes2d` on the key's grid; its input is `engine.cards2d` for that part, which is laid out only when the part has to be made. The plan is made before that is known, so such a node says by the part's recipe alone how much it may need: a bound of its dispatches from the number of drawings, and an output of the part's fixed size. What lays the cards out is asked for at the first preparation, and again after a refusal. `engine.planes2d` takes the parts as further inputs, and a sheet says whether it is a card's or a key's. A grid's new parts are made in batches, of which each keeps to the scratch that the frame's account allows (the study of kept layers measured 8.9 GB for one batch at 4K; that is the case to avoid).

The keys' names say nothing of a layered world, so that `C12-cards` can take them for leaning cards. The line that multiplies a sheet by the lamps' light stands in one function of the kernel (`a4f41ff5`'s light on drawn worlds).

**The read.** The map from the frame's pixel to the key's cells is projective; at a pixel it is taken as its derivative, whose sides may lie askew. Each row of cells is cut at its own two ends along x and each column at its own along y; and of a cell that is cut, what lies on which side is told by its neighbours: an edge between their two colours, a slope, or some of each, as in the kept layers' read. A tile that holds one value is read by its word.

**When not.** Where the eye goes through more than a twelfth of the grid's cell in a frame, by what it does while the shutter is open, the plane is drawn for the frame. So are the largest where the account of binding 4 is past the frame's share (`most_layer_bytes`).

## What is built, and what isn't

Built: the scene's word for what stands still and where (`Card::still`, `Card::rests`: `LayerRule::holds_still`, `StillFinder::stand_of_layer`); the key
(`render/world2d/keys.h`); runs, parts and the bound by the parts' bytes (`planes.cpp`: `Keeper`, `KeptPart`, `frame_planes`); the shared node and its cards, laid
out where a part is made (`engine.planes2d.kept`, `coverage2d::LaterCards`); the read (`planes2d.slang`: `keyMean`).

What came out otherwise than above:
- **The cells don't ask what the drawing holds or where it lies.** They are the asked number, times what the steps can cost at the worst: 1.31 for the
  place, and for the direction the square of how much wider a pixel sees at the picture's corner (1.31 for a lens of 48 degrees). So a key has 1.7
  times the asked cells a pixel each way, in the middle. Smaller steps have fewer cells and last less long; which is cheaper was not measured.
- **Steps of the direction** are counted from the axis of the plane that the eye looks along most, two turns and a roll, so a wall seen face on is no special case.
- **A layer that goes with the camera** has a picture by itself, named by its drawing's size on the plane to 18 bits; it takes no neighbours in.
- **A slope in a cell is held to what the cell can hold.** Without that a cell of nothing beside an edge gave the pixel a cover of a few hundredths, and where
  three walls meet, what lays the planes made a dark pixel of it.

Seen (1080p, shutter open, an L4; kept against drawn, codes of 255 over the whole frame):
- The clockmaker's room, 160 frames: mean .008, the worst frame .013, no pixel off by more than 11, contrast 1.0001. From one frame to the next the
  difference moves by .012 on the mean and .023 at the most, so no key's change stands out. The market, 4 frames: mean .006, contrast 1.0002.
- **Painted planes are very slow where a key is made:** each part puts its paintings' copies through the stream and halves them anew. The market's first
  4 frames take 78 s with validation on. `LayerData` begins a card early and keeps its paintings resident (`LayerStore::begun`); a part needs the same.

Not built:
- Resident paintings for parts, as above. This comes first: until then the node is no gain for a film whose floor or walls are painted.
- 2.83 cells for strokes and letters near a pixel wide.
- In the account: the copies of the upright layers and the scratch of what is made. A part of 2048 cells each way takes the scratch of its drawings
  together, some 64 MB for one that covers it; each part is a unit of its own.
- A part that the front passes refuse ends the frame by name. It would have to be drawn as today, by a rule that every frame knows beforehand.
- Parts of one key are laid out one after another on one thread.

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
- In the room and the market, not only in a made scene, the share of what lies on planes that is kept is told, and is above nothing. A floor that travels with its camera makes its picture once; a shadow that slides over it doesn't end up in it.
- A camera that turns past a key's side, a long lens, a plane through the eye's nearest, a sheet that fades: drawn, or kept, but never a picture with a part missing.
- Times of the room, before and after, on one machine; the most that a frame with new keys takes; the memory at a corner of the grid with all planes at 4K.

## Open

- Without an open shutter nothing says how fast the eye goes. Then keys are used always, and a fast travel makes one in every frame, at several times the cost of drawing.
- Leaning cards in 3D (`C12-cards`) read it in a second step.
