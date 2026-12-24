# The 3D picture, designed as one

Asked for by the owner on 2026-12-24 ([below-package design](2026-12-11-below-package-design.md), end of 4.8): from the surfaces on screen to the encoder's input, one design that follows from speed and quality alone. Held by Palladion-advisor, with 3d-light for the light.

**Status: first draft, for its readers. Nothing here binds yet.** What the parts hand each other (section 2) is settled first. Sections 3 to 7 are the proposal that section 2 has to carry; section 9 says which measurements decide them.

## Progress

- [x] (2026-12-24) First draft, from what was measured up to this day.
- [ ] Read by gpu-driven-rendering, incremental-animation, C12-cards, 3d-light, cinematic-rendering, render-research, palladion-e4.
- [ ] Section 2 settled.
- [ ] The studies of section 9.

## 1. What it is for

An author writes a lit scene with glass, glows, drawings on cards and labels, and the camera and the things move. The finished frame should look like film: soft shadows, clean edges, blur without ghosts. It should come as fast as the machine allows.

| At 1080p60 on an L4, with blur | Aim for five minutes | A frame may take | The closed 48th, new authors' shots |
|---|---:|---:|---:|
| 3D under one sun | 60 s | 3.3 ms | 12 ms, without shadows |
| 3D under three large lamps | 90 s | 5.0 ms | – |
| illustrated film with cards | 30 s | 1.7 ms | 26 ms |
| science, half of it 3D | 10 s | 0.55 ms, about what two encoder sessions take | 3.4 ms |

An L4 moves about 300 bytes a nanosecond. At 1080p, 3.3 ms are 480 bytes for each pixel, for everything. Storing a picture of 16 bytes a pixel and reading it once costs 7% of that, and today's frame does so many times over. At 4K the same holds for four times the time.

**Where the time goes today**, by the measurements in the [causes ledger](../ledgers/2026-12-23-unseen-shots-causes.md):
- See-through things as lists: 27 of about 30 ms in the film, twice that with blur.
- The second view that blur needs: everything is drawn, lit and layered twice.
- Two passes that touch every pixel for blur: 2.3 ms in `kirchhoff`, more than its whole sharp frame.
- The picture stored between the 3D view, the composite and the output: 4.2 against 1.76 ms for an opaque 4K frame.
- Processors that describe eight moments of every object and label.

## 2. What the parts hand each other

**The rule: hand on what can still be asked at any place and any moment. Store a picture only where a later step reads its neighbours or another moment.** Today every part hands on finished pixels at fixed moments, so each later part has to redo or reread them.

One pass at the end, **the fold**, makes the frame. For each pixel, at each moment and sample that this pixel needs, it lays the see-through things and the overlay over the solid surface, tone-maps as root `I4` says, averages, and writes the encoder's codes. It reads five things and nothing else:

| | What it holds | Asked at | Stored |
|---|---|---|---|
| **Solids** | Which triangle each sample sees, its depth, and one colour for each surface in a pixel | the shutter's opening; its close, in opened tiles only | ids and depth, 8 bytes a sample; the colour, 4 to 8 bytes a pixel and a list for edges |
| **Layers** | Every see-through thing whose place and colour a formula gives: a record each, and for each tile the list of those that touch it | any place, any moment, exactly | records and tile lists, no pixels |
| **Fragments** | See-through triangles that are no layer: number, depth, colour | the same moments as the solids | four fixed places a pixel, the rest in an overflow |
| **Overlay** | The 2D function's input for each tile | any moment, from a description at the opening and one at the close | the 2D function's own |
| **Light's shares** | For each lit pixel and class of lamp, the part of the light that arrives | averaged over the shutter **for the pixel, not for the surface** | a few bytes a pixel |

**Tiles carry the decisions.** One pass sorts the picture's tiles before anything dear is drawn: still, moving as one, or in need of both views; without layers, with few, with many; overlay absent, still or moving. Each class has its own kernel and its own dispatch. A tile without glass pays nothing for glass elsewhere. What was measured of the shares, on the new authors' shots with blur: still 12 to 90%, moving as one 5 to 83, both views 0.2 to 25.

**When nothing is stored at all:** in a frame, or a tile, that is still within the shutter, the fold needs only its own pixel. There the solids' colour is shaded in the fold and never written.

*What this asks of root `I4`:* overlay, layers and solids meet in one place at one sample and one moment, so the correlation it wants is kept by construction and no triple `(O, W, S)` has to be stored for it.

## 3. See-through things by kind

A list entry per pixel and surface is the last resort, not the first form.

| Kind | Form | Known |
|---|---|---|
| Drawings on cards | A layer: a plane, and the drawing kept as a picture in the plane's coordinates | `branch` 13.96 → 1.75 ms, sharp (#912) |
| Flat shapes in the world: panes, discs, rings, bars, text | The same layer. The drawing is the shape itself, given by its outline or a conic, with a constant colour or a gradient | Not tried. `hub_gear`'s glow is 100 rings; `saddle`, `kirchhoff` and `reading_room` have panes |
| Films under 1/64 opacity | Added by the hardware's blending, no order. Two of them in the wrong order change the picture by at most the product of their opacities times the difference of their colours, 0.06 of a step of 255 | `reading_room`: 2.73 → 0.11 see-through surfaces a pixel at 4K |
| Balls, ellipsoids, cylinders, cones | A layer: the ray's entry and exit in closed form; exact outlines, no triangles | Not tried. `forces` has clouds of them, moving all the time |
| Glows, clouds, haze | A layer that is a density with a closed integral along the ray, up to the solid's depth | Not tried. Authors stack translucent discs for this look today, since the library has nothing else |
| Curved meshes and formula surfaces | Fragments: a triangle's number at four fixed places, shaded in the fold | `reading_room` 200: 5.48 → 3.65, `hub_gear` 300: 3.27 → 2.59, whole frames, first form |

**The order between them** is by depth at the pixel, for the few that are there. A layer that the engine doesn't know as one goes to the fragments, so nothing is refused.

## 4. Blur

- **Layers need no second view.** They are asked at each moment. A card in a moving camera is eight reads of a picture that didn't change.
- **Solids and fragments** are drawn at the shutter's opening, and at its close only in the tiles where things move against each other. Elsewhere the moments are looked up along one motion, or copied.
- **Moments lie in the middle of their intervals.** Eight are then as near to the exact picture as sixteen are today ([page](../ledgers/2026-12-24-speed-kept-back-for-old-pictures.md)).
- **Light's shares stay with the pixel.** For a pixel that one surface covers through the shutter, each ray starts at the point of the surface that is under the pixel at that ray's moment. A still shadow then stays sharp on a thing that passes through it, and a shadow that moves blurs. Today's shares travel with the surface and smear.
- **Labels** are described at the opening and the close; the GPU places them between.

## 5. Light

3d-light's design stands: a surface is shaded once in a pixel, in compute, from the point that the solids give; shadows and sky by rays; shares apart from the light. This design adds three demands: a share is asked once for both views; a lamp that casts on nothing visible costs nothing; and glass, layers included, may take its light at a lower rate than one ray a layer. What a layer under a lamp needs (a card catches light, a cloud scatters it) is open.

## 6. Edges

3D frames are 0.6 to 1.9 steps from the same frame drawn finer, 2D frames 0.04 to 0.22. So solids' edges are where the picture is furthest from exact. Three forms are open:
1. **Eight or sixteen samples of ids.** The raster writes nothing but numbers now, which is what makes it thinkable. Memory grows with the samples.
2. **Exact areas from the triangles that the four samples name:** the fold clips the few triangles of an edge pixel against it. No more memory; a thing that no sample hits is still missed.
3. **Both, by pixel.** Layers have exact edges in any case.

`C9`'s exact renderer decides, since part of today's distance is shading and texture and not edges.

## 7. Geometry before the pixels

- **Chunks of triangles** chosen on the GPU: outside the picture, facing away, hidden behind what the same frame has drawn, outside the opened tiles for the second view. `container_port` draws 1.25 million triangles in 2.6 ms, most of its frame.
- **Dense meshes in fewer triangles** where their triangles are smaller than a pixel.
- **Copies from a table** ([format](2026-12-24-table-of-rows.md)), placed on the GPU. The processor's work doesn't grow with the count (`B21`).

## 8. The two GPUs

- **Vulkan:** ids and depth from the raster; all else in compute, by tile class, with counts from the GPU.
- **Apple:** the tile's own memory holds what the L4 has to store: ids, depth and the four fragments, 64 bytes a pixel at tiles of 16 x 16. A tile that needs only itself is folded there and never leaves. A tile that needs its neighbours' colours for blur is stored. The mini is about half as fast on see-through scenes with today's loop as with the old renderer, which has that form.

## 9. What decides it

Each study answers one question, on a branch, against the closed 48th and the exact picture where there is one.

| | Question | Measure | Falls if |
|---|---|---|---|
| 1 | **One fold for tile classes,** against today's chain of resolve, motion, lookup, composite and codes | `kirchhoff`, `container_port`, `classroom`, as delivered, 1080p and 4K | it isn't at least a third quicker on the passes it replaces |
| 2 | **Flat shapes as layers** | `hub_gear`, `saddle`, `kirchhoff`, against fragments by number | fragments are as quick at the counts films have |
| 3 | **Round things and densities as layers** | `forces`; a cloud and a glow beside an integral by many steps | triangles are as quick, blur included |
| 4 | **Edges:** samples or areas | 3D frames against the same drawn finer, then against `C9`; ms and bytes | – |
| 5 | **Apple's tile memory** | the ten scenes on the mini, against the old renderer | – |
| 6 | **Shares kept to the pixel** | the sliding panes, against 64 moments | the rays that miss their surface at edges cost more than the smear |

## 10. How the work under way fits

| Branch | Becomes |
|---|---|
| #912, cards as pictures | the layers' first kind. Its cells and tile lists are the layers' form until study 2 says otherwise |
| see-through triangles by number | the fragments |
| the second view in tiles | the tile classes' first pass |
| #843, shading once for each surface | the solids' colour |
| #890, soft shadows | the shares, moved to the pixel after study 6 |
| #907, kept 2D layers | the overlay's own; a kept layer and a card's picture should be one store |
| tile memory on Metal | section 8; its design is written to section 2 |

## 11. What may go to the owner

- Root `I4` says that transparency **equals** sorted compositing. Films under 1/64 are within a stated error of it and not equal. If that stands in the way once measured, it is brought with the gain.
- The look of a drawing on a card at the edges between its own colours, as in flat 2D: pictures with #912.
