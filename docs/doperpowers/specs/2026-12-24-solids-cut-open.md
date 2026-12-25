# Solids cut open: a shape that takes part of them away, and the face that is left

Format page for the ledger's row of the same name. Written 2026-12-24 by the schema's owner, after `science-animation`'s count of 204 random moments in 102 science films: see-through or cut-open things are in 19 % of them, 46 % in chemistry and cells, 33 % each in medicine and machines, and "an opened body, machine or ground at work" is a kind of moment of its own (8 %). Its map of the engine found cutting by a plane on no page. Settled the same day with `C5-3d-content`, `3d-light`, `Palladion-advisor`, `C9` and `C3`; `C12-densities` has not written. Status: **built** on `c5/cut-open`: the record, the import, the picture and the rays of lamps and sky ([plan](../plans/2026-12-25-p1-c5-cut-open.md)). Mirrors take the same test of a hit when they land (`3d-light`); densities (`C12-densities`) and the exact renderer (`C9`) follow.

## What it is for

A heart opened to show its chambers, a gearbox without a quarter of its housing, the layers of the Earth, a plane that sweeps through a head. What must be true:

- One statement cuts one thing or a whole group, the parts inside it included or left whole as the author says, and the cut moves in a play like anything else.
- What is cut looks solid: the cut face is filled, in a colour of its own if the author gives one, takes light and shadow, and is mirrored. Bodies inside one another each show their own ring.
- What is taken away is gone for light too: it throws no shadow, and lamps and sky reach in.
- The cost goes by what the cut faces cover on screen and not by how many triangles the bodies have. No mesh is made anew. A film without a cut keeps its speed and its bytes.

## The record

```
/// Takes away what lies inside it from the solids whose nodes name it. It draws nothing. Its node carries it: place, turn,
/// size and skew, all animated. One that is not visible, or is flattened to nothing, takes nothing away.
enum CutterShape : ubyte {
  HalfSpace = 0,  // z > 0
  Box = 1,        // |x|, |y|, |z| < 1/2
  Ball = 2,       // |p| < 1/2
  Cylinder = 3,   // x² + y² < 1/4, |z| < 1/2
}
table Cutter { shape:CutterShape (id: 0); }      // a NodeKind

// Node
  cut_by:[uint];      // Cutters that act on this node and all below it, beside those named above it

// Surface
  body:bool;          // it bounds a body: where it is cut, the face is filled. false: a sheet, whose back shows
  body_with:uint;     // or it bounds one only together with others: the first of them, an earlier node, which states `body`

// PropertyId
  CutColor            // 3, linear: of a Surface that is a body, the colour of its cut faces
```

- **Where a Cutter stands:** anywhere in the tree, below the node that names it too. That is the usual case: a child of the body that it cuts goes along with it.
- **What is left** of a body is the closure of what lies in it and in none of its cutters: two half spaces that meet leave no sheet without thickness, and where a cutter's surface lies in the body's own, the body's own shows and no face: the skin that bounds what was taken goes with it, and that of a body which only touches the cutter from outside stays. All four shapes are convex, so a ray is inside one along a single stretch that a formula gives. That is why the list ends there: a wedge is a Box, and any other shape is a subtraction of bodies, which stays `P2`'s.
- **What is inside a body:** where its surface winds around the point more than zero times, counted in its own space before any transform, so a mirrored body stays one. A model put together from closed shells that overlap is then one body, as it looks.
- **Which body a cut face shows** where the point lies in several: the one with the smallest volume, which for bodies inside one another is the innermost. The volume is that of its shape at that instant (a mesh's as stated, a formula's as its values are then) times the size of its transform's determinant at the frame. It does not depend on where the camera stands, so nothing flips as it moves. Equal volumes: the later in the paint order.
- **How it looks:** the body's own Roughness and Metalness, no maps, and `CutColor`; where that is absent, BaseColor times the mean of its colour map (in linear light, weighted by its alpha, over the whole image). A glowing body, a sun, glows inside too: its face has the body's Emission (times the mean of its Emission map), and where `CutColor` is stated, that colour times the largest of those three numbers. The face looks towards the cutter. A see-through body's face has the body's Opacity, counts as one surface crossed as its skin does, and is seen from behind too, lit on the viewer's side as a two-sided surface is.
- **For light a cut face is a surface like any other:** it stops shadow rays, darkens sky and fill at its own distance, and is mirrored.
- **A sheet** (an open mesh, a formula surface that does not close) is cut and not filled. The SDK's ready-made solids say `body` themselves; the import says it of a mesh whose every edge has two triangles that run along it in opposite directions and whose volume is above zero (a closed mesh that faces inwards is a room and no body); an author may say otherwise, and is told so where the volume is not above zero. Surfaces that close only together are one body by `body_with`: the import says it of a mesh in several materials, the SDK of a polyhedron's faces. Their faces look as the first of them that is drawn. An outline that is still open, because the mesh has a hole, is closed straight across it, so `closed=True` fills a model that is open where nobody sees it, as many downloaded ones are. The same mends the outline of a polyhedron one of whose faces isn't shown. Where a body is not closed there is no picture to hold the engine to, so this is its own mending and no rule for a reference.
- **Copies:** a Cutter that a `Copies` node or something above it names cuts the crowd where it stands; one that lies below a copied child is each copy's own.
- **Refused by name until built:** a body below `Copies` that is cut (its copies' places are known on the GPU alone; copies that stand or flow inside a cut body are not cut and are drawn); drawings, cards and labels below a node that is cut; and, by the SDK, light and mist in the air (`P.Halo`, `P.Haze`, a cone), for which a cut is a shorter stretch of the ray in the same formula. A solid's own `glow=` is not cut and stays that of the whole solid. More than four Cutters on one surface.

## Notes for the builders (advice)

**Chosen since (`C5-cut-open`, 2026-12-25): the face is triangles.** It starts from the same segments as the outline below, for all four shapes, and makes one exact triangulation of them on the processor, an ordinary draw that stands under its cutter. So the picture, rays, mirrors, layers and blur read a face as they read any solid, and the rim is a triangle's edge like others. A plane through a million triangles takes about 4 ms on one core. Reasons and state: `docs/doperpowers/plans/2026-12-25-p1-c5-cut-open.md`, on `c5/cut-open` until that branch lands. The two notes on the outline and on ball and cylinder are the way not taken.

- *The nearest hit that is left does not tell whether there is a face.* A ray may leave the cutter inside the skin and meet the heart next, from outside: the face is the skin's. Each cut body has to be asked.
- *For planes, a half space's and a box's sides, first choice: the face as a filled outline* (built otherwise: a face is triangles, a draw like any other; the plan says why) (`Palladion-advisor`; geometry, nothing measured). Each triangle that crosses the plane leaves one segment on it, and a body's segments together are the exact, closed outline of its cut, filled where it winds above zero. Bodies in one another lie by volume, the smallest on top. What lies outside a box's side or in another cutter is left out by a formula. It gives the rim exact areas, where four places a pixel would crawl and the solids' own exact edges can't help, since the rim is no triangle's edge. Its cost goes by the triangles that cross the plane. It enters the view as a solid, with depth, body and the plane's normal. *The first form cuts on the processor,* since the front passes' tables are sized there (`C12-cards`): find the crossing triangles by their clusters' boxes, or by a small tree kept with the mesh until clusters exist, cut them, and hand a body's segments as one path to a `PictureContent`; the plane's map, near plane, exact areas and depth are on `c12/cards-plane`. A body whose corners only the GPU has (bent by a skeleton, or given by a formula) is worked out on the processor for this up to a size, and refused by name above it: a beating heart is just that case. Segments written by the GPU are the later form.
- *Ball and cylinder:* the same segments on the screen, closed along the cutter's own outline; or, if that gets long, a count at the pixel for each body of what lies behind the end of the ray's stretch. Planes come first: hearts, housings and the Earth are cut by them.
- *Rays* (shadows, sky, mirrors) meet a cut body as something not opaque: a hit inside a cutter is passed over. With one cutter a sun's shadow needs no more, since a ray that enters by the face still meets the body's far side. With two it does (a slab left between two half spaces has a face on both sides), and so does all that goes by the distance: fill, sky near things, mirrors.
- *What rays cost* (`3d-light`): the cut body alone is marked as not opaque, as surfaces with holes and glass are, so only rays that enter its box pay, by the triangles they cross before the first that is left. The bad case is a dense body cut near a lamp or the camera; to be timed on a million triangles before a figure is promised. A cutter that moves makes its body a moving one for the kept light of the sky, so a slow sweep through a large body is as dear as that body moving. A cut that stands still costs nothing there.
- *Blur:* a cut face goes into the 3D picture's table of poses by its cutter's. A point found on a cut body is asked again whether it lies in a cutter at that instant; if so it is passed over, and an instant that finds nothing else joins those that the view doesn't show. The face's outline slides along the body and doesn't go with the cutter: under a pixel that is nothing, and in a fast sweep those instants join the same queue.
- *What is kept* (shadows, key views, a room's light) has the cutters among its inputs.

## What an author writes

The words are `C3`'s (2026-12-24).

```python
heart = P.Sphere(inside="#a33a3a")
heart.cut_by(P.HalfSpace(P.RIGHT))                               # all to the right of its middle is gone
scene.play(heart.animate.rotate(90 * P.DEGREES, axis=P.OUT))     # an opened heart turns, and stays opened

plane = P.HalfSpace(P.RIGHT, at=6 * P.RIGHT)
head.cut_by(plane, goes_along=False)
scene.play(plane.animate.shift(12 * P.LEFT), run_time=5)         # sweeps through a head that may turn meanwhile

motor.cut_by(P.Box(3, 3, 3).move_to(corner), leave=motor["gears"])

other = heart.copy().cut_by(P.HalfSpace(P.LEFT))                 # the half that was taken away, to draw apart
```

- **What is given is the region that goes away:** an ordinary `P.Box`, `P.Cube`, `P.Sphere` or `P.Cylinder`, or `P.HalfSpace(direction, at=)`, all that lies on that side. So nobody has to remember which side of a plane is kept. It isn't drawn, as a layer's `clip` isn't, and is moved, turned and sized like any object. Without `at=` a half space begins in the middle of what it cuts.
- **It goes along with what it cuts,** as a clip goes with its layer: a body that was opened stays so when it turns. `goes_along=False` leaves it standing in the scene. A `P.VGroup` has no place of its own, so there it stands in the scene, and moves with the others if it is put into the group.
- **`leave=`** names parts that stay whole. The SDK writes the cut on the others.
- **`inside=`** is the body's and not the cut's, in the constructor, `.set(...)` and `.animate`: a colour until [what is inside a body](2026-12-25-inside-a-body.md) is built, which takes the same word.
- `x.cut_by(None)` makes it whole again. After a play the line acts at that moment.
- `closed=True` or `False` says of a surface or a model's part whether it bounds a body, where the SDK's own answer is wrong.

## Judged by

- Balls in one another, a torus and a cube, cut by each of the four shapes: faces and rings have the areas of the closed forms, at every angle of the camera.
- A body cut here beside the same body modelled already cut, both by the exact renderer and by the engine: the same picture, its shadows and mirror images included.
- Something that moves inside an opened body, as in most such films: copies that flow along a path through a cut vessel, whole and in the light that the cut lets in.
- A slab between two half spaces throws the shadow of a slab.
- An imported model that nobody has tuned for, with a plane sweeping through it, looked at in motion; its frames drawn alone equal the film's.
- A plane that sweeps fast through a round body, with blur, beside the exact renderer.
- Frame time with and without the cut, for a body of a thousand triangles and one of a million.
