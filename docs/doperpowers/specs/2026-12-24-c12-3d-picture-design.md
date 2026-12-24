# The 3D picture, designed as one

Asked for by the owner on 2026-12-24 ([below-package design](2026-12-11-below-package-design.md), end of 4.8): from the surfaces on screen to the encoder's input, one design that follows from speed and quality alone. Held by Palladion-advisor, with 3d-light for the light.

**Status: fourth draft. Nothing here binds yet.** What the parts hand each other (section 2) is settled first. Sections 3 to 7 are the proposal that section 2 has to carry; section 9 says which measurements decide them.

## Progress

- [x] (2026-12-24) First draft, from what was measured up to this day.
- [x] (2026-12-24) Second draft, after gpu-driven-rendering, 3d-light and cinematic-rendering: glass that moves is handed on as slabs, a sixth thing for rays, shares of a fixed size, the still view kept for later frames, meshes in clusters.
- [x] (2026-12-24) Third draft, after C12-cards, render-research, light-transport and progress-explainer: the lens and the finish, layers with samples and an order in one plane, the overlay as a record for each tile, the number of moments by tile.
- [x] (2026-12-24) incremental-animation's reading: views at a quarter and three quarters of the shutter, one finished picture where a tile moves as one, the order of the first passes.
- [x] (2026-12-24) Fourth draft, after C4-frame-output, C12-package-shaders and N3's lead: where the tone map stands under a finish, what a layer lets through, what lies behind a soft solid, the graph's rules. Fragments settled by measurement: depth, slopes and colour from the raster, four places, thin films blended (`reading_room` as delivered 19.9 to 7.8 and 15.8 to 6.2 ms).
- [ ] Debated with an independent critic.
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

**These frames have no lens blur and no finish.** `C4` asks for up to 4 screens of layers laid down in an average frame, 2 of them blurred by the lens, and estimates 5 ms at 1080p for that and 10 to 15 for the busiest. What this design aims at, not measured: at most 1 ms for the lens and 0.5 for bloom, grade and grain in an average frame. Not in that: smearing layers over the shutter (about 0.15 ms a screen for each read, by estimate, and a streak of 20 pixels wants 20 to 40 of them if done plainly) and drawing the layers that change (1 to 2 ms for 20 to 30 figures). Study 8 measures the whole, and the owner gets the figures.

An L4 moves about 300 bytes a nanosecond. At 1080p, 3.3 ms are 480 bytes for each pixel, for everything. Storing a picture of 16 bytes a pixel and reading it once costs 7% of that, and today's frame does so many times over. At 4K the same holds for four times the time.

**Where the time goes today**, by the measurements in the [causes ledger](../ledgers/2026-12-23-unseen-shots-causes.md):
- See-through things as lists: 27 of about 30 ms in the film, twice that with blur.
- The second view that blur needs: everything is drawn, lit and layered twice.
- Two passes that touch every pixel for blur: 2.3 ms in `kirchhoff`, more than its whole sharp frame.
- The picture stored between the 3D view, the composite and the output: 4.2 against 1.76 ms for an opaque 4K frame.
- Processors that describe eight moments of every object and label.

## 2. What the parts hand each other

**The rule: hand on what can still be asked at any place and any moment. Store a picture only where a later step reads its neighbours, another moment or another frame's.** Today every part hands on finished pixels at fixed moments, so each later part has to redo or reread them.

One step at the end, **the fold**, makes the frame. For each pixel, at each moment and sample that this pixel needs, it lays the see-through things and the overlay over the solid surface, tone-maps as root `I4` says, averages, and writes the encoder's codes. It is a family of lean kernels, one for each kind of tile, since the dearest path in a kernel sets the registers of every pixel it draws: splitting 2D's kernels by content was worth 1.5 to 2 times on the L4 (#904). What it reads:

| | What it holds | Asked at | Stored |
|---|---|---|---|
| **Solids** | Which triangle each sample sees and its depth. For each surface in a pixel (two or three at an edge) its light **without shadow**, matte and mirrored apart | a quarter of the shutter; three quarters, in the tiles that need both views | ids and depth, 8 bytes a sample; the light, 8 bytes a surface; motion, one for a tile that moves as one, 4 bytes a pixel where both views are needed |
| **Shares** | For each of those surfaces, how much of the light arrives: of all lamps together, a colour for the matte part and a number for the mirrored; four numbers for sky and fill | averaged over the shutter **for the pixel, not for the surface** | about 16 bytes a surface, whatever the number of lamps. In every lit tile, since a share is found with its neighbours' help |
| **Layers** | Every see-through thing whose place and colour a formula gives: a record each, and for each tile the list of those that touch it. The answer: which samples it covers, the light it adds and the light it lets through, three channels each and not clamped, so adding, multiplying and tinted glass are one form | any place, any moment, any point of the lens, exactly | records (turn, shift and scale over the shutter, the camera apart) and tile lists, no pixels |
| **Fragments** | See-through triangles that are no layer | *still tiles:* raw, four places a pixel in the tiles that have any, and an overflow. *Moving tiles and long lists:* folded beforehand into **slabs** | raw 16 bytes a place: depth, slopes, colour, the draw and its samples; a slab 16 to 20 bytes: colour, what it lets through, its nearest depth and its motion |
| **Overlay** | A small record for each tile: nothing; one colour and alpha for all moments; or an address of drawn pixels, with a shift for each moment. A drawn pixel has the colour, and its alpha at the four sample places | *still:* one answer for all moments, today's stored picture, kept from frame to frame. *Moving as one:* one drawing read at each moment's place. *Changing:* colour and alpha for each moment | the drawn tiles alone, 5 to 20% of a picture; those that change within themselves are under 5% |

**The scene for rays stands beside them** and the fold doesn't read it: all solids, also those the camera never sees, movers at every moment of the shutter, and layers as things that a ray can ask. Shares are made from it, later reflections and refraction too. So a layer's contract is *its opacity and colour along a ray, at a moment*, and the pixel's ray is only the commonest one. Likewise the solids' colour is a function of thing, triangle, place and moment that can be called where a ray hits.

**One order for things that share a plane.** Authors stack drawings on one plane, and rounding would then decide who is in front. The processor finds what shares a plane, puts it in the scene's order and moves each depth by a step (#912). Solids, layers, fragments and rays all read that one moved depth.

**Two layers that meet along an edge leave no seam**, because each says which samples it covers, 8 or 16 where solids have 4. An averaged edge is right inside one drawing only. A label's edge that lies on a 3D edge isn't correlated within the pixel; that is accepted.

**The overlay is drawn by the 2D function before the fold,** not in it. From the opening's and the close's description the GPU places a drawing whose outline keeps its shape; one whose shape changes (a graph being drawn, a morph) brings its outline for each moment.

**Why glass in motion becomes slabs.** At each of eight moments a pixel looks up a displaced place in one or both views. Raw, that is up to 512 bytes a pixel for one view, more than the whole frame may use. A slab a view is what blur reads today. A layer that lies among the fragments would have no place in it, so a slab is cut in two at the nearest layer's depth in that tile; what error is left is looked at. Long lists take the same way: a pixel with more than about eight fragments is folded by a group of threads of its own, which cannot also write the video's codes.

**A tile where all moves as one reads one finished picture.** Its layers, fragments and solid are put together once, light and coverage, and the moments are read along one path. That holds for 95% and more of the see-through tiles in `cats` and `reading_room`. Layers are asked at every moment only where things move against each other, 5% of the tiles or fewer in most shots.

**Tiles carry the decisions.** The picture's tiles are sorted before anything dear is drawn, in this order: the first view's ids and depth, each tile's motion, the classes, and only then colour, shares, layers and the second view. The motion of layers and fragments comes from a box for each record, so none is built for it; a box errs towards both views. Each class has its own kernel and its own dispatch, and a tile without glass pays nothing for glass elsewhere.
- *Motion:* still, moving as one, in need of both views; and **how many moments** the tile needs, from how far its things move in pixels, each read widened along its interval's motion. One moment of `branch`'s cards costs up to 0.93 ms of a frame, so eight everywhere is no plan. Of the new authors' shots with blur, still 12 to 90% of the tiles, moving as one 5 to 83, both views 0.2 to 25.
- *See-through:* none, layers alone, raw fragments, slabs.
- *Overlay:* absent, still, moving.
- *From frame to frame:* the 3D as in the frame before, or new.
- *Focus:* sharp, or softened by the lens (section 5a).
- Later, *bending glass:* a tile whose picture behind the glass is read at another place.

The classes come from bounds. The processor has them for meshes, cards and layers. A surface given by a formula has none, and one that moves would open the whole picture; its node writes every corner already, so it also gives a box for each part.

**When a picture is stored after all:**
1. *Another moment reads it:* in moving tiles, the finished picture where all moves as one; where both views are needed, the solids' light and the slabs, with motion and nearness, and in a few tiles what lies under the first view's nearest surface. A read along a path touches 16 pixels, so these are resolved pixels, without the list for edges.
2. *Its neighbours are read:* shares.
3. *Another frame reads it:* the 3D rests while a label writes itself on. Then `I4`'s triple, light over and under and the coverage, for each sample at edges, is the stored form of a still 3D view, and those frames draw no 3D.

4. *A finish, an author's effect or a dissolve reads it:* then the fold does everything up to the overlay and ends in **the composed light**: display-linear, white at 1, not clamped, four numbers a pixel in binary16. A second half makes the finish, lays on what is fixed to the frame and writes the codes (section 5a). While only a finish or an effect moves over a scene that rests, that picture is kept and the second half alone is drawn.

In a tile that is still within the shutter and new in this frame, nothing after the shares is stored: the solids are shaded in the fold.

**In the graph** (from N3's lead, read against the 49th):
- *One node where the 3D moves,* from the solids to the fold, since a fused form can skip storing only what has one reader, and Apple's tile lives in one pass. Its inputs are what doesn't depend on this frame's pixels: formula surfaces, pictures of cards and layers, the overlay's records. *Where the 3D rests, the solids are a product* and are kept. The description decides between the two on the processor.
- *All classes in one pass,* each with its own indirect dispatch. A tile's class follows from the frame's data alone, never from the size of a pool, or a frame drawn again could change bytes. A tuning field sends every tile to the general class: where a class claims to be exact its bytes must equal the general one's, and where it is a shortcut its error is stated.
- *Endings:* the codes of each output, and the composed light. Eight classes by five endings are 40 pipelines, 97 ms when nothing is cached.
- *Sizes learned from earlier frames* for the layers' tile lists, the overflow, the fragments' pages and the second view's tiles, all checked once, before the fold. Four places for every pixel would be 531 MB a view at 4K.
- *An own slot that is absent for a frame,* so that glass, blur, layers, shares and an overlay don't double the members each time: to be built.

**Who else asks:** a pick wants an entity and a depth for a pixel, without the fold.

*What this asks of root `I4`:* overlay, layers and solids meet in one place at one sample and one moment, so the correlation it wants is kept by construction.

## 3. See-through things by kind

A list entry per pixel and surface is the last resort, not the first form.

| Kind | Form | Known |
|---|---|---|
| Drawings on cards | A layer: a plane, and the drawing kept as a picture in the plane's coordinates | `branch` 13.96 → 1.75 ms, sharp (#912) |
| Flat shapes in the world: panes, discs, bars | The same layer *by formula:* a conic or a few straight edges, a colour or a gradient, tested at the pixel | Not tried. `saddle`, `kirchhoff` and `reading_room` have panes |
| Text, outlines of many edges, groups on one plane that move as one | The same layer *as a kept picture,* mixed as light, where a card's drawing mixes in encoded values | `hub_gear`'s road is 56 rings edge to edge at one opacity, one layer in truth. Its author had no gradient for a flat surface; the SDK should have one |
| Films under 1/64 opacity | Added by the hardware's blending, no order, where the pixel has no other see-through thing; otherwise a fragment. Two in the wrong order differ by at most the product of their opacities times the difference of their colours, 0.06 of a step of 255; ten over one another are 45 pairs, 1 to 3 steps with opposite colours at the very worst | `reading_room`: 2.73 → 0.11 see-through surfaces a pixel at 4K |
| Balls, ellipsoids, cylinders, cones | A layer: the ray's entry and exit in closed form; exact outlines, no triangles | Not tried. `forces` has clouds of them, moving all the time |
| Glows, clouds, haze | A layer that is a density with a closed integral along the ray, up to the solid's depth | Not tried. Authors stack translucent discs for this look today, since the library has nothing else |
| Curved meshes and formula surfaces | Fragments at four fixed places. The raster writes depth, slopes and colour. A number that the fold fetches and shades was tried and lost where many overlap (3.2 of 8.4 ms). Four places cost 2 to 5% more time than eight and half the memory | `reading_room` 200: 5.48 → 3.65, `hub_gear` 300: 3.27 → 2.59, whole frames, first form |

**The order between them** is by depth at the pixel, for the few that are there; up to 8 a pixel is the normal range (`cats` has 1.5 to 2.8 on average, 8 at most), and above it what shares a plane is joined before anything is sorted. A layer that the engine doesn't know as one goes to the fragments, so nothing is refused.

## 4. Blur

- **Layers need no second view.** They are asked at as many moments as their motion in the tile needs. A card whose *drawing* changes has one drawing for the shutter, as today; only its place is exact.
- **Solids and fragments** are drawn at a quarter of the shutter, and at three quarters only in the tiles where things move against each other. A moment is then at most a quarter of the shutter away from a view, half of today's way, and what hides something hides it half as long. Elsewhere the moments are looked up along one motion, or copied. Labels and layers are placed and not looked up, so they are described at the opening and the close.
- **Moments lie in the middle of their intervals.** Eight are then as near to the exact picture as sixteen are today ([page](../ledgers/2026-12-24-speed-kept-back-for-old-pictures.md)).
- **Light's shares stay with the pixel.** The solids' light of all lamps without shadow is one colour, looked up along the motion, and the pixel's share is one ratio in red, green and blue, light with shadows over light without, worked out over all lamps at once. One pass of rays serves both views, since each ray has its own moment. For a pixel that one surface covers through the shutter, each ray starts at the point of the surface that is under the pixel at that ray's moment. A still shadow then stays sharp on a thing that passes through it, and a shadow that moves blurs. Today's shares travel with the surface and smear. It is wrong only where the mix of lamps changes over a pixel within the shutter; such pixels can be told (a share neither 0 nor 1 on a surface that turns) and are shaded anew at the place found.
- **Labels** are described at the opening and the close; the GPU places them between.

## 5. Light

3d-light's design stands: a surface is shaded once in a pixel, in compute, from the point that the solids give; shadows and sky by rays; shares apart from the light. Under one sun it costs about 1.7 ms of a blurred frame at 1080p today (sun 1.0, sky 0.7). This design adds:

- A share is asked once for both views, and a lamp that casts on nothing visible costs nothing.
- **What light a layer needs.** *A plane* (card, pane, disc): lamps without shadow are smooth over it, so only the shadow is fine; its shares are asked in the plane's own coordinates, on cells of about 4 x 4 pixels and finer where a shadow's edge crosses, and kept from frame to frame while card, lamps and casters rest. *A small round thing:* one answer for sky and fill, and a few cells for the lamps; `forces` paid 25 ms a frame for one a pixel. *A glow* only sends light out: none. *A cloud:* its own shade in closed form toward the lamp, others' shadow by one ray, a share for each cell of 8 x 8.
- Only a layer through which the eye still sees a noticeable part asks at all.
- **Raster and rays must agree.** A chunk that the camera skips stays in the scene for rays, and a mesh drawn in fewer triangles is the same mesh for both, or it shadows itself.

## 5a. The lens and the finish

From `C4`'s [one camera](2026-12-23-c4-one-camera-design.md): the shutter first, then the lens, layer by layer, so that what a sharp layer hides is still there when the one before it goes soft; then bloom and halation, grade, an author's effects, grain, what is fixed to the frame, the output. Effects read and return light that is not clamped.

- **A flat layer out of focus is a picture too:** its drawing softened by the lens at a ladder of widths, steps of the fourth root of 2, two of them read and mixed. A new width is made every few frames while the camera moves in depth. One that leans reads the same ladder with a width that changes across it.
- **Solids and slabs out of focus** are light with depth, unclamped, in ranges of blur, cut at the depths of the blurred layers. Each range is softened by itself and laid with the layers in order. Only tiles that the blur reaches take this way.
  - *A solid that crosses a blurred layer's plane* stays whole in the range behind, and what stands before the plane is laid again on top. Cut in two, both edges come out half covered, and a thin line of background shows.
  - *What a soft solid hides* must be there when its edge goes soft: a second depth, drawn only within the blur's reach of a near edge, or a fill from the neighbours if its error can't be seen. This is what makes a lens look cheap when it is missing.
- **A glow** softens in closed form.
- **With a finish the fold ends in the composed light** (the fourth reason to store).
  - *The tone map stays in the fold.* By `I4` only the 3D's radiance goes through a look, before overlays and layers are laid on it; a label is mixed in encoded values over the finished scene. A tone map after the overlay would change a white label's colour as soon as any effect is on.
  - *Bloom needs light above white,* so with a finish the look is evaluated with a higher peak, which is an input of the fold; the output's last step brings it down. Bloom then works on one picture of drawings and 3D together, on a quarter of the size or less, and has to hold still under a light that moves by fractions of a pixel.
  - *The grade* covers drawings too, so it is a table on the composed light, before the author's effects.
  - *An author's effect* reads this one picture and no depth or motion until one declares it needs them (`B11`). It is stored whole and not by tiles, since effects read neighbours.
- **The instant of sharp layers** is the middle of the shutter, which is the middle of the two views. Whether the shutter smears a layer is a choice on its record.
- A shot without a finish, an effect or a lens takes the one-step fold and pays nothing.

## 6. Edges

3D frames are 0.6 to 1.9 steps from the same frame drawn finer, 2D frames 0.04 to 0.22. So solids' edges are where the picture is furthest from exact. Three forms are open:
1. **Eight or sixteen samples of ids.** The raster writes nothing but numbers now, which is what makes it thinkable. Memory grows with the samples.
2. **Exact areas from the triangles that the four samples name:** the fold clips the few triangles of an edge pixel against it. No more memory; a thing that no sample hits is still missed.
3. **Both, by pixel.** A layer's own edge is exact in any case; two that meet need samples.

`C9`'s exact renderer decides, since part of today's distance is shading and texture and not edges.

## 7. Geometry before the pixels

- **Meshes in clusters** of at most 64 corners and 128 triangles, with 8-bit corners, a box and a cone of normals each, made once when a mesh is first opened and kept by its hash, so the package doesn't change. A formula surface is clustered by its grid. A triangle's number stays cluster times 128 plus triangle, and a copy is a cluster with a row. Today each triangle fetches its three corners, about 2 ns a triangle: `container_port`'s 1.25 million take 2.6 ms, most of its frame.
- **Chosen on the GPU:** outside the picture, facing away, hidden behind what the same frame has drawn, outside the opened tiles for the second view.
- **Later without another format:** mesh shaders on both GPUs, a raster in compute for triangles under a pixel, dense meshes in fewer triangles.
- **Copies from a table** ([format](2026-12-24-table-of-rows.md)), placed on the GPU. The processor's work doesn't grow with the count (`B21`).

## 8. The two GPUs

- **Vulkan:** ids and depth from the raster; all else in compute, by tile class, with counts from the GPU. The second view's targets cover the box of its tiles and not the picture (ids and depth are 265 MB for a view at 4K).
- **Apple** (cinematic-rendering's design, being built): one render pass a view holds the solids, the see-through things and the films, and a tile kernel orders, blends and ends it. Storage is for each sample, 32 bytes: the solid's colour and draw, the head of an overflow list in memory, one layer at first and two if that is faster.
  - The hardware already shades only the visible opaque surface, so ids gain little there, until shares come from rays: then a first small pass stores the points, the rays run, and the pass in the tile reads the shares.
  - The fold can end in the tile and write the codes there. The overlay's input is finished before the pass begins.
  - Metal ends a pass part-way if the geometry outgrows its buffer, and what lives in the tile alone is lost. A bound on the triangles is being probed; above it, lists in memory stay.
  - On see-through scenes the mini is about half as fast with today's loop as with the old renderer, which works in the tile.

## 9. What decides it

Each study answers one question, on a branch, against the closed 48th and the exact picture where there is one.

| | Question | Measure | Falls if |
|---|---|---|---|
| 1 | **One fold for tile classes,** against today's chain of resolve, motion, lookup, composite and codes | `kirchhoff`, `container_port`, `classroom`, then `hub_gear` with slabs, as delivered, 1080p and 4K | it isn't at least a third quicker on the passes it replaces |
| 2 | **Flat shapes as layers** | `hub_gear`, `saddle`, `kirchhoff`, against fragments; time by layers a tile and by layers a pixel, apart | fragments are as quick at the counts films have. Else: the count at which a tile falls back to the raster |
| 3 | **Round things and densities as layers** | `forces`; a cloud and a glow beside an integral by many steps | triangles are as quick, blur included |
| 4 | **Edges:** samples or areas | 3D frames against the same drawn finer, then against `C9`; ms and bytes | – |
| 5 | **Apple's tile memory** | the ten scenes on the mini, against the old renderer | – |
| 6 | **Shares kept to the pixel** | the sliding panes, against 64 moments: today's, the one ratio, the ratio with shading anew | the rays that miss their surface at edges cost more than the smear, or a striped thing turning under a shadow's edge looks wrong |
| 8 | **The lens and the finish** | one lit shot with a focus pull, bloom and captions, against the same shot without them | – |
| 7 | **Clusters** | `container_port`, `reading_room`: in the ordinary raster first, then mesh shaders | the raster of `container_port` doesn't halve |

## 10. How the work under way fits

| Branch | Becomes |
|---|---|
| #912, cards as pictures | the layers' first kind. Its cells and tile lists are the layers' form until study 2 says otherwise |
| see-through triangles by number | the fragments |
| the second view in tiles | the tile classes' first pass |
| #843, shading once for each surface | the solids' colour |
| #890, soft shadows | the shares, moved to the pixel after study 6 |
| #907, kept 2D layers | the one store of drawn pictures, for cards too: a picture's name is its content, its size and its grid |
| tile memory on Metal | section 8; its design is written to section 2 |

## 11. What may go to the owner

- Root `I4` says that transparency **equals** sorted compositing. Films under 1/64 are within a stated error of it and not equal. If that stands in the way once measured, it is brought with the gain.
- The look of a drawing on a card at the edges between its own colours, as in flat 2D: pictures with #912.
