# Drawings on planes: floors, walls, table tops and turned cards in a drawn world

> **Parent:** [one camera for everything](2026-12-23-c4-one-camera-design.md), rule 10 and step 2 of its building order (`C4`, `M6`). It extends [layers in the world](2026-12-24-c4-world-layers-engine-design.md) ("the engine page"), whose names it uses. Status: built for frames without 3D (52nd and 53rd landings); a pixel's looks on `c4/planes-looks`, for the 55th (2026-12-28). Refused by name until they are built: planes beside solids, `pick` in a scene that has a plane, and a flat or fixed entry that begins as it was seen on a plane. Binding once agreed: the record, the arithmetic, the picture's definition. The rest is `C4`'s to change by measurement.

## What it is for

The owner approved a market shot in which the camera goes from under a palm, over a paved square, to a well. Its ground runs from the camera's feet to the town. Without a ground, a drawn world is a row of cards: figures slide over the floor as the camera moves, and the focus has nothing to run along.

A layer today is an upright card that faces the camera. This adds one thing: **a plane fixed in the world, with a drawing on it.** The drawing gets there in one of two ways, and authors need both:

- **As seen:** a floor drawn in perspective, as a painter draws it. It looks as laid out until the camera moves.
- **In plan:** paving, a map, a sign's lettering, a river, a door, drawn face-on in true lengths. The plane puts it into perspective. Both grounds of the approved shot are of this kind.

The words, by `C3` (2026-12-24), with one rule for authors: **`at_distance` and `stand_on` never change what is seen; `lay_flat` and `lay_on` take a plan and put it there in true size; a card turns by Manim's `rotate`.**

```python
houses.at_distance(left=6, right=60)            # as seen: a wall
floor.at_distance(bottom=2, top=60)             # as seen: a floor or a ramp painted in perspective
floor.at_distance(below=1.6)                    # as seen, level: 1.6 under the eye (above=3: a ceiling)
shadow.at_distance(on=square)                   # as seen, on the square's plane
boy.stand_on(square)                            # as seen, upright, at the distance of the ground under his foot
boy.stand_on(square, at=(3, 12))                # at a place of the plan, in his own size

square = paving.lay_flat(below=1.6, near=2)     # a plan: its bottom edge 2 ahead, its up away from us
cover.lay_on(square)                            # a plan, in the square's own drawing
ground = P.Ground(below=1.6)                    # a ground without a drawing, to stand and lie on
scene.play(door.animate.rotate(-80*P.DEGREES, axis=P.UP, about_edge=P.LEFT))
```

- `below` and `above` count from the eye's height where the camera first stood, as distances do; `near` is 0 by default, the camera's feet. For a floor the author so says "level" and one number: two distances name a plane, but not always the one meant (a square meant to be level can come out as a ramp of 2 degrees).
- In a plan one unit drawn is one unit on the plane: the SDK takes the scale of the anchor's distance out in the entry's `L`. For a card that turns it stays in, since a card looks unchanged until it turns.
- `rotate` about an edge that isn't the anchor also moves the anchor along the arc. A flat object keeps Manim's squash without perspective.
- `stand_on` sets the distance once; that he comes before his ground holds. On level ground he stays on it as he walks. `always.stand_on(ramp)` comes second; until then a walk along a plane that isn't level is refused. `lay_on` a ground painted as seen is refused, with `at_distance(on=floor)` as the line to write.
- **What a script reads.** `square.point_at((3, 12))` is where a spot of a plan is seen, live while the camera moves, for a label, an arrow or the focus; `camera.project(x)` and `camera.label(words, at=x)` go by the picture too. `square.get_top()` and `next_to` on a plan count in the plan's own drawing, so that what is put beside its cover lies beside it on the ground.

**As built** (2026-12-26, `python/palladion/mobject/planes.py`):

- Everything is worked out as the film is compiled, from how the camera first stands, so its `fov`, `lens_shift` and place may be said after these words. The words that go by what is seen are refused once the camera has moved.
- A plan keeps its coordinates: a group that is put round it takes it to its place. So does what stands `at=` a place.
- `foot=` is the point of the drawing that touches the ground, `at=` a place of the ground's plan (agreed with `C2-shapes-svg` and `C3`: `P.Ground` becomes one class for these words and for the light on a drawn ground, with `below=` or a painter's `y, horizon=, eye=`).
- Refused by name, each with what to write instead: a second axis of a card; a plan that tips over; one that is turned and walks aside; a card given its distance after a play that then turns; two feet; a shader's paint, and a part brighter than white, on a plane (`_NOT_YET`, one table, from which a line goes when the engine draws it).

## The record

```
enum LayerPlane : ubyte { Upright = 0, AsSeen = 1, InPlan = 2 }
enum OnLayer : ubyte { Stands = 0, Lies = 1 }
WorldLayer:
  plane:LayerPlane (id: 5);   // Upright: today's card, which faces the camera. The others: a plane fixed in the world
  on:NodeRef (id: 6);         // another layer in the world, the ground of this one
  on_as:OnLayer (id: 7);      // Stands: upright on it. Lies: on its plane, which it takes over
PropertyId.PlaneTurn          // 4, a quaternion: from a card upright before the layout's camera to the plane, about the anchor
```

- **The plane** goes through the anchor, which stands where an upright layer's anchor stands (its place in the layout, `Distance` ahead). `PlaneTurn` turns it there, in the layout camera's axes: right, up, and back towards the eye, right-handed as the Camera node's. So a positive turn about `up` takes the card's right side away from the viewer, as Manim's `rotate` does. So `Distance` slides it, and a door or a card turns by animating `PlaneTurn`.
- **Its back** shows the drawing as through glass, mirrored.
- **`Lies`:** the plane is the other layer's at every moment, and paint order decides between the two. So a shadow, a puddle or a finer patch never flickers against its ground, and its author repeats no numbers.
- **`Stands`:** the layer is upright and lies whole before its ground (see "What covers what"). The SDK works out its `Distance` from where its foot is drawn on the ground, unless the author gives one.
- **A new entry on a plane** (`as_seen`, after a play) keeps the plane it has unless it is given another one.

## The arithmetic

With the engine page's names, an entry gives a constant map `M` from the layout to the plane's own coordinates `(u, v)`, in units, about the anchor:

- **In plan:** `(u, v) = R(θ₀)⁻¹ · (L(x) − L(anchor)) · d₀ / K₀`. It is the upright card's own map, so an unturned plane in plan is that card.
- **As seen:** the place where the ray of the layout's camera through `L(x)` meets the plane, as it stands at that moment. `M` is then a homography. What the ray meets behind the eye, or not at all, isn't shown, nor is what `L` itself doesn't show.
- **A layer that lies on another** takes that one's anchor. In plan its map is the ground's own as the plan is seen when it is laid, `M = M_ground · F⁻¹ · L`, with its own `L` and `F` the view group's transform at that moment: so what is drawn at a place of the plan comes to that place, also after the view has zoomed or turned between the two layouts. As seen, it is the ray of its own layout's camera, met with the ground's plane as that stands at that moment. Its own anchor serves only what is read from it. It keeps to the entry that its ground had when it was laid there. When the ground gets another entry, its places are carried over to where they are seen on the new plane at that moment: on the same plane that moves nothing. What lay behind the eye at that moment is seen nowhere, and stays where it was on its plane. That goes down a chain: what lies on something that lies on that ground is carried too. A ground that shows nothing (hidden, at opacity 0, without a drawing) is still a ground. *Order within one plane* (`C9`, 2026-12-25): of all things whose ground is already drawn, or that have none, the one painted first is drawn next. So paint order holds, and nothing vanishes behind its own ground, shown or not.

`L` itself may be a homography: `as_seen` after an entry on a plane begins as that one is seen. So `L`, `M` and what comes of them are nine numbers. An entry can have such an `L` and not stand on a plane, a sign that is taken off its wall:
  - *upright in the world,* it is a plane that faces the camera at its anchor's `z`, with the lens's even disc, its drawing taken in light; in the order and in `Stands` an upright layer like any other;
  - *flat or fixed,* it lies among the flat drawings in paint order, without blur, its edges averaged as encoded values like theirs. (A homography takes lines to lines, so its outlines can be drawn on the frame's own pixels.) *Not built.*
- **The width of a stroke** belongs to the drawing: it stays what it was in the layout's units at the last entry whose `L` was a similarity, through every later entry on or off a plane.

At an instant, `(u, v)` stands at `A + PlaneTurn · (u, v, 0)` in the axes of `P₀`, `A` being the anchor's place, and is seen by the engine page's formula for a point after the turn from `P₀` to `P`.

- **Layout to frame is a homography `H`** of nine numbers in their natural scale. From `(u, v)` to the frame the third row is the distance ahead of the eye, `z`, in units; of the whole `H` the third row is therefore `z` times the third number of what stands before the pose, and nobody rescales `H` at an instant. A place where `M`'s third number is not above 0 isn't shown.
- **`1/z` is linear across the screen.** So the lens's disc has the diameter `|linear function of the place on the screen|`, 0 along one line, the line of focus.
- Points at `z ≤ 0` aren't shown; the fade near the lens goes by each point's `z`.

## The picture

1. **A plane's drawing is taken in light,** at every size and at every point; images and smoothed pixels too, as in a blurred upright layer. An upright layer averages encoded values while it is sharp; a plane shows sharp, soft and distant parts at once, and two kinds of mean would lay a darker strip over the paving that runs along with the focus (a fine hatch reads 128 in the one and 188 in the other). So at its layout's own camera a drawing on a plane has its places and its flat colours exactly, and slightly other edges than a flat one.
2. **Blur:** at a place `q` of the picture, the mean over lens places `ω`, uniform on the unit disc, of the drawing at the one point `p` with `p + ω · r(p) = q`, `r` being the disc's radius, signed across the line of focus. As a gather that is all `p` with `|p − q| ≤ |r(p)|`, weighted by `(1 + ω · ∇r) / (π r²)`: an ellipse in closed form, with weights that sum to 1, so an opaque floor stays opaque. There is no ladder of widths and so no ring around a lamp. A lamp on a floor gives a disc that is brighter where it grows, by `1 + ω · ∇r`, since each place of the lens sees the floor at its own slant; its total is the lamp's. `r` is held to the engine page's cap (there `∇r = 0`). Where the eye comes so near to a plane that `|∇r|` would pass 0.9, the plane's whole `r` is scaled down to that, as if the lens were smaller for it; the line of focus stays. This comes first and the cap after it. The aperture, the lens and the focus are those of the shutter's middle, as everywhere; the plane's `1/z` is that of each moment, and so are `r`, that scaling and the fade.
3. **Over the shutter** by pose and camera at each moment. Between moments the nine numbers are mixed in their natural scale and divided afterwards. A drawing that itself moves in its layout meanwhile, by its node's own transform `A` (a shadow that slides over a floor), is in them: they are those of `pose · M · A`, and the distance is their third number by the third number of `M · A`, mixed in the same way. What lies on a ground takes its ground's moments, sharp or smeared, whatever its own shutter says. A group whose parts all move as one goes by that move as one object does: it comes before the drawing's stretch, on the right of the map, at every moment. (Held at a last number of 1, a wall would flash when the origin of its layout passes the eye.) The picture of the shutter's middle is read along each pixel's way. Where that way strays less than 6 pixels from a row or a column of the picture, the reads lie on its whole pixels; between them they would blur the plane's lines across the way too.
4. **All that is in one plane is one drawing** (2026-12-25, with `exact-2d`): a ground with what lies on it, and any other drawing in the same plane, such as a road and the pavement beside it. Whether two are in one plane is decided once a frame, at the shutter's three instants, where the numbers are exact (within one part in 10⁶; an instant at which both are seen from their edge is passed over). They are then one drawing for the whole shutter, whose distance, disc and order are those of the first layer drawn in it, while each layer's places go by its own numbers. Decided moment by moment, a drawing that slides on its ground under a moving camera would come in front of it and go behind it again between the instants, since each layer's numbers are mixed for themselves. The order runs over all of the plane, so a rug on the road that is painted after the pavement covers the pavement. Against an upright layer at just the plane's distance, the rank of the first layer drawn in the plane counts, whether that one shows or not. At each moment they are laid on one another place by place, in light and in the order said above, each with its own opacity, brightness, blend and fade. Each takes what is behind it to `C + T · B`, channel by channel, so where the ground is clear a `Plus` or a multiplying layer acts on the scene behind. Those maps are put one after another, and the lens and the shutter take the mean of the resulting `C` and `T`. A shadow on a floor out of focus so darkens the stones it lies on and not their blurred mean, and paving with ten patches blurs like paving. Blurred each by itself, they would differ from this only where edges of both meet within a blur.
5. **What covers what.** **Along each ray** (a place in the pixel, a place on the lens, an instant of the shutter) a drawing on a plane has the light and the cover of the point at which that ray meets it, and an upright layer has its own means at the pixel, as on the engine page. **The pixel is the mean, over the rays, of those laid on one another in the order of distance along each ray** (`exact-2d`'s wording, 2026-12-25). An upright layer whose distance a plane passes within the pixel's rays, and that doesn't stand on it, is asked by the ray as well there, as if it were a drawing on a plane of its own: a floor that ends at an upright back wall closes the corner as one that ends at a leaning wall does.

   So upright layers alone are laid as today, to the bit. A plane against an upright layer is as if by its mean wherever their order is the same for all of the pixel's rays. A plane changes its place among the others across the screen. All in one plane is one drawing, and the ray meets that. For `Stands` the layer has its own mean and is asked against the ground by the ray.

   *Why cover too, and not the order alone:* walls that end where they meet would let a quarter of the light behind through a soft corner.

   **How the engine does it.** It works from the means where the order of all that a pixel holds is the same for all its rays, and no two of them cover it in part. Every other pixel asks its looks (below, "A pixel's looks").
   - *The distance of each is that of the moment at which it is drawn:* of a plane and a smeared upright layer that of the moment (an upright layer's `z` goes through its three instants as its map does), of a sharp one that of the middle. So the line where a ground passes under a figure stays at his feet during a travel.
   - *Among upright layers* the order is the middle's, as today. A plane goes directly behind the first of them, counted from the back, that is nearer than it.
   - *Beyond its horizon* a plane keeps `1/z` as the linear function it is: 0 is farther than anything, and negative farther still.
   - *At one distance* (within one part in 10⁶ of `1/z`) paint order decides.

   Two relations stand above distance:
   - what **lies** on a plane comes right after it, by paint order, and shares its place;
   - what **stands** on a ground is never cut by it. With the figure's own alpha `a` at the pixel and moment (its opacity and its fade in it), the picture is `a` times the one in which the figure is opaque there, in its place by distance, and its ground is absent, and `1 − a` times the one in which the figure is absent and the ground is at its place by distance. Of several that stand on it, the nearest is asked first. Its ground here is the whole drawing of that plane, so a pavement doesn't cut the toes of someone who stands on the road beside it. Two grounds in different planes each ask their own. A figure that stands may blend normally or by `Plus`; another blend is refused by name. What stands on something that lies on a ground stands on that ground. *In numbers,* without a division: the figure's light counts once whatever `a` is, so the glow of a lamp that stands on a floor isn't hidden by it. Where nothing else lies between a figure and his ground, this is the ground laid behind all who stand on it.

   So toes drawn below the line where a figure stands are never cut (a running child's foot reaches 13% of his height below it), a soft or half-faded figure keeps its whole share there, and a wall or a table still covers who is behind it.

   Water that hides legs is a layer on which nobody `stands`.

## In the engine

- **The passes** *(built, 2026-12-26)*, for a frame with a plane; every other frame keeps its kernels and its times.
  1. `engine.cards2d` (`C12-cards`) draws each sharp plane on the frame's own pixels at the shutter's middle, wider by the disc and the way over the shutter.
  2. `engine.planes2d` lays all that is in one plane into one picture in light, a buffer and not a texture, and halves that as far as the discs need. A ground then costs one blur and one pass over the shutter, however much lies on it. The 3D fold and the lens over solids are to read this same picture. Two things keep a picture of their own and are laid after the lens: what slides within its plane during the shutter, and a blend that a light and an alpha can't carry over a ground that isn't opaque. Whatever lies above such a thing starts a new picture, so the order holds. When a sliding begins, that changes the shade by .04 of 255 in the mean and 8 at most; the exact pictures of those two frames differ by .02 and 8.
  3. `engine.lens2d.plane`, for a disc that changes across the picture: each tile of 16 x 16 pixels has cells of its own size, such that the widest disc in it reaches 9.5 of them, summed row by row over the ellipse. The size changes evenly from tile to tile, so there are no bands between sizes. Up to a radius of two pixels it is the mean over a smooth curve through the pixels instead.
  4. `engine.world2d.planes`, a kind of its own so that a scene of upright layers compiles none of it. Its passes: `find` finds for each plane and tile between which upright layers it stands; `lay` goes over every tile, lays what the means settle, and writes down for each pixel that asks what it holds; `ask` and `looks` lay those pixels anew. With more than eight planes a tile first lists those that show in it, foremost first, and leaves out what lies behind one that hides the whole tile; with fewer, going through them all is faster.
  4a. **A pixel's looks.** Two mean covers laid on one another as if they had nothing to do with each other give `1 - (1 - a)(1 - b)`, where two sides that share an edge cover `a + b`: a well of 24 sides came out pale and blocky.
     - *The primitive.* One fixed set of 64 looks, the same for every pixel (`shaders/common/palladion/pixel_looks.slang`): each is a place in the pixel, a place on the lens and a moment of the shutter. For everything under the pixel it says how much that covers there and how near it is, and the order is settled look by look, as in the reference by rays. Where two go through one another within a look's own small square, each lies before the other in its share of it.
     - *Steps instead of grain.* One set for all pixels makes no noise, but a share known to 1/64 would stand in a smooth blur as bars, and crawl in motion. So light and cover stay the smooth means that they are, and the looks say only how much of each is seen past the others. Covers that close sum to one, and a cover alone keeps its smooth edge. Before the looks are laid on one another, the odds of each cover are moved by one factor until a plane's covers in all looks add up to its smooth cover. In a sharp picture an edge is rebuilt as a straight line within its pixel, since read between the pixels' means it would lie over two.
     - *The colour of what is seen.* Of each surface the looks also add up its light where it is seen, so that a hidden side's colour doesn't mix in.
     - *A ground under a figure who is half clear* hides nothing that lies before the figure where he covers it, and everything that lies behind him.
     - *A way out, not a second form.* What the pixels ask is written into a buffer of 6 words for each pixel of the frame through a lens or a shutter and 2 without. From three quarters of it on the looks go over into the means, and with none left the means stand. By the means alone the films below are worse than the rule for two planes that came before.
     - *Quick light* takes the first 16 of the 64, which are spread evenly by themselves, one in each sixteenth of the shutter. A quick render's pictures and chunks have names of their own on every device (`LoopRequest::as_good`).
     - *A module of their own.* The kernels of `ask` and `looks`, for few things and for many, stand in `world2d_looks`: in the laying kernel every tile paid for their registers, and their shared memory is small, so that a Mac runs many groups at once.
     - *What it opens.* Every box, corner, folded paper, book, door in its frame, turned card in a deck; round things of flat sides; any number of planes under a pixel. With view3d's samples at the same looks, planes beside solids compare depths look by look, and the lens over both.
     - *Where it caps.* An upright layer gives a look only its mean cover: beside a plane its soft edge is taken as if it had nothing to do with the plane's (a soft back wall's upper corner behind a side wall: up to 43 codes over 25 pixels at 480 wide). What changes colour behind a soft edge is seen through it by its mean, as behind any card (45 codes in a patch of 15 by 7 pixels in a chequered wall). A pixel tells no more than twelve surfaces apart; of more, that which covers least goes with the nearest to it. A set of planes that meet is laid by its mean over the shutter, also behind something that moves.
     - *Held against the exact picture in two films* (`pld-world2d-film`, 1080p, through the lens; codes of 255 where the pictures differ by 2 or more; mean and 99.9th percentile):

       | | the rule for two planes | means alone | looks |
       |---|---|---|---|
       | market, 0 s | 18.6, 57 | 20.8, 54 | 1.5, 15 |
       | market, 4 s | 5.5, 43 | 17.5, 71 | 2.9, 28 |
       | market, 6.5 s | 2.6, 37 | 13.7, 84 | 2.2, 43 |
       | room, 0 s | 1.3, 6 | 5.3, 53 | 1.0, 12 |
       | room, 3.4 s | 1.3, 6 | 5.9, 18 | 0.8, 5 |
       | room, 7.5 s | 1.3, 7 | 4.9, 10 | 1.5, 8 |

     - *Its price,* on an L4 held at 1,200 MHz, 1080p: four soft walls that meet 2.0 ms beside their laying of 0.6; the market through the lens 4.4 ms (at 4K 17), sharp 0.14. A frame of planes that don't meet pays nothing but the marks.
  5. The shutter has nine numbers for a pixel's way, and the disc of the shutter's middle, an approximation; so has the fading of what comes close to the camera. A tile reads a long way only where the picture is. What turns past its edge while the shutter is open, or is passed by the eye, is drawn as it is seen from the side that shows it longer: its place is right, its pattern then is that side's (a line of a few pixels, for one frame). With the reads' spacing it is seen most on a floor close to the camera in a fast travel: .53 off in the mean, 15 at the 99.9th percentile, 24 at most; other floors .16 to .20.

  All pictures of a frame are kept until it ends, so grounds add up. A picture is needed only until the next step has read it: giving its memory on is not built.

- **One object with the cards of a 3D scene** *(agreed with `C12-cards` and `Palladion-advisor`, 2026-12-24)*. In the frame's description a layer on a plane is a `scene::Card`: its content, and in `Card::plane` for each step of the shutter `pose · M · A`, from the drawing to homogeneous scene coordinates in `M`'s natural scale, its last row being the third of `M · A`. A plane that passes through the eye of its layout's camera has no such map and is left out of the frame. Their number is bounded only by the 1,024 cards that a frame may read as pictures. The camera is the view's, with the lens's shift added; the frame's zoom, shift and roll go into its pose. `C12-cards` builds the sharp plane, after its shutter branch: for each of eight moments of the shutter the CPU works out the map from the pixel to the drawing and `1/z`, and one function answers which place of the drawing is at a pixel, how large the pixel is there, and `1/z`. `C4` builds the package, the evaluator, the blur over the ellipse (from that sharp picture, in cells of an eighth to a quarter of the disc, chosen by tile), the relations and the order, and lays it down in `world2d` where there is no 3D.
- **The order in one pass:** a pixel's list of upright layers is sorted; a plane with one place in it is inserted there; near the line where it changes places, the result is the mean over its possible places, with shares that sum to 1. A ground with figures on it goes behind them all, and only a pixel that has another layer between them needs the shares of their alpha. Two planes that cross are treated by their line in the same way; the exact mean of more than that is the reference's.
- **A sharp plane is drawn for the frame, not kept** (`C12-cards`' measurement, 2026-12-25). As kept parts a floor to the horizon asks for 45 pairs of cell sizes, 80 to 116 parts and 330 to 470 million cells, and a pixel reads 17 to 37 of them; the frame has 2 million pixels. So its paths go through the map straight onto the frame's own pixels: lines stay lines, coverage is the exact area, and a drawing that changes is no special case. At the shutter's other moments that picture is read through the map from one moment to the other. The blur gathers from the same picture, drawn past the frame's edge by the disc. Kept parts stay for a still drawing that is too heavy to draw in each frame.
- **Many shapes in one pixel** (built by `C12-cards`). Far out on a floor a pixel holds dozens of stones. Laid on one another by coverage alone, as today's paths do, stones that cover 95% come out at 61%, and the far floor takes the colour of its joints. The front passes keep 64 sample places for shapes that meet in a pixel, so there it is right within that sampling. The rows near the horizon get 2 to 64 cells a pixel, along the compression, averaged in light, for the sampling and for the 512 draws that a tile takes. Within one cell a shape's coverage mixes in light between what lies below and the shape laid over it, whose own opacity acts on encoded values as always: for a single edge that is what the finest cells give, so neither the border to finer cells nor the beginning of the blur shows. *Measured* on 6,400 stones to the horizon (2026-12-25): the far rows' colour follows by hand from the share of the joints, 200.3 190.3 170.4 of 255; drawn with that mix, 2 and 12 pixels below the horizon come within 0.2 of it. Mixed in encoded values they were 197 187 167; today's paths give 133 126 113 at 2 pixels. Compare far rows with that value or with `exact-2d`'s picture, never with paths drawn finer: those keep the paths' fault near the horizon and prefer the wrong mix.
- **`Seen`** gets nine numbers for a node on a plane, so that a label on a sign and a focus on a spot of the floor are right away from the anchor. **`PlaceIn`** *(agreed with `light-transport`)* gives a lamp's place for a part on a plane in plan as `PlaneTurn⁻¹ · (lamp − A)`, the height along the normal, in the plane's units; a far lamp, which has a direction and no place, answers with that direction turned the same way. For a part drawn as seen, as for an upright one, the axes are the upright card's at the anchor, since a painter drew it as it looks from the layout's eye. The back keeps the front's light. **`Order`** by a named object is refused between different planes.
- **3D:** a plane stands in the fold's list with `1/z` as three numbers. *Among solids out of focus* (`C12-lens-3d`, [study 8](../ledgers/2026-12-25-3d-picture-study-8-lens.md), 2026-12-25, in place of ranges cut by planes): the 3D view is asked from many points of the lens, and each follows a line from near to far. Where a plane has solids on both sides, each such place reads the plane's picture where its line crosses it, at its own moment, from the copy that is as soft as the places lie apart; in all other tiles the layer is laid by the layers' own pass. Both must agree where such tiles meet. A solid that is marked as standing on a ground comes before it, one that isn't goes into it by geometry.

**Measured on an L4 held at 1,200 MHz (2026-12-26):** all passes of a frame, in ms, and the planes' pictures, in MB. The planes are a paved floor to the horizon with a shadow, and walls about it; soft: with an open lens; travel: the camera moves in the shutter.

| | 1080p, sharp | soft | travel | soft, travel | 4K, sharp | soft | travel | soft, travel |
|---|---|---|---|---|---|---|---|---|
| one plane | 0.84 (11) | 1.82 (31) | 1.99 (14) | 2.83 (35) | 2.5 (45) | 6.8 (120) | 8.1 (53) | 10.5 (134) |
| two | 1.14 (16) | 2.50 (41) | 2.51 (17) | 3.65 (45) | 3.4 (62) | 9.3 (162) | 9.9 (67) | 13.4 (170) |
| four | 2.13 (32) | 4.43 (76) | 4.88 (35) | 6.55 (83) | 6.8 (126) | 18.3 (311) | 19.2 (136) | 24.2 (318) |

Six soft walls that meet take 1.2 ms more than the same apart at 1080p, and 4 ms at 4K. The CPU takes 1.3 to 2.9 ms a frame.

*Where it can still become much faster.* Two passes are far over what was expected of them. The lens takes 0.89 ms for one floor at 1080p (expected 0.10 to 0.20) and 4.1 at 4K; 0.54 of the 0.89 go into making each tile's cells and their running sums, which neighbouring tiles make again. Laying a floor in a travel takes 1.3 ms (expected about 0.4). Tried on the lens without gain: rows worked out once for the pixels beside one another, a window cut to each tile's reach, cells read without loops. A window shared by 32 x 32 pixels takes a quarter less at 4K and nothing less at 1080p, with a coarser disc for a small lamp.

## What shows that it is right

| | |
|---|---|
| The arithmetic | random points against projection in binary64, over poses, lenses, shifts, frames, turns; the layout's camera gives every place of the layout; an unturned plane in plan equals the upright card while the camera only moves; the origin of the layout passes the eye without a jump |
| The picture | `exact-2d`'s renderer by rays: a chequered floor to the horizon under a slow travel, without crawling; a uniform floor stays uniform at every aperture; a lamp on the floor through a focus pull: its total light and its disc |
| One plane, one drawing | a soft shadow and a sharp patch on paving, out of focus: at rest, sliding, and in the frame in which the sliding begins, without a visible change of shade |
| Order | a running figure on a sharp and on a soft floor; a shadow on a ground; a wall that sweeps past a figure; a half-transparent floor; a wall, a floor and a soft figure at one place |
| The whole | the market shot, drawn by the engine alone, beside the approved one: the owner |

## Open

- Shadows that standing figures cast on a ground: drawn by the author as a layer that lies on it. Cast by the engine only with 3D, or by `light-transport`'s light from a form.
- **Left of a pixel's looks:** two upright layers at one distance that share an edge (a window in its wall, a mosaic of cards) are darkened twice there through a lens, up to 65 codes along a line: each has only its own mean cover. Neighbours at one distance laid into one picture before the lens would end it. At the rim of the market's well pale dots of up to 50 to 68 codes stand in a few pixels. A plane's soft edge by itself ripples by 2 to 4 codes from pixel to pixel, since the lens takes a row's chord of the disc as one length (`lens_plane.slang`). A door seen past its own edge differs by 65 codes at most. No test judges how much room the frame's pixels get by default; two films and the scenes do. Fewer pixels that ask, and records only for tiles that do, are the next gains in time and memory.
- To build, in this order: `pick` in a scene with a plane (built, `c4/planes-pick`); a faster lens and a faster laying in a travel, with memory given on from one plane to the next; a flat or fixed entry with nine numbers; planes beside solids (`C12-lens-3d`).
