# Solids cut open: a shape that takes part of them away, and the face that is left

Format page for the ledger's row of the same name. Written 2026-12-24 by the schema's owner, after `science-animation`'s count of 204 random moments in 102 science films: see-through or cut-open things are in 19 % of them, 46 % in chemistry and cells, 33 % each in medicine and machines, and "an opened body, machine or ground at work" is a kind of moment of its own (8 %). Its map of the engine found cutting by a plane on no page. Open to objections from its readers: `C5-3d-content`, `3d-light`, `C12-densities`, `Palladion-advisor`, `C9`, `C3`. Status: **a shape, not built.**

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

// PropertyId
  CutColor            // 3, linear: of a Surface that is a body, the colour of its cut faces
```

- **What is left** of a body is what lies in it and in none of its cutters. All four shapes are convex, so a ray is inside one along a single stretch that a formula gives. That is why the list ends there: a wedge is a Box, and any other shape is a subtraction of bodies, which stays `P2`'s.
- **What is inside a body:** where its surface winds around the point more than zero times. A model put together from closed shells that overlap is then one body, as it looks.
- **Which body a cut face shows** where the point lies in several: the one with the smallest volume, which for bodies inside one another is the innermost. It is a constant of each and does not depend on where the camera stands, so nothing flips as it moves. Equal volumes: the later in the paint order.
- **How it looks:** the body's own Roughness and Metalness, no maps, the normal of the cutter's surface, and `CutColor`; where that is absent, BaseColor times the mean of its colour map. The face of a see-through body has the body's Opacity.
- **A sheet** (an open mesh, a formula surface that does not close) is cut and not filled. The SDK's ready-made solids say `body` themselves; the import says it of a mesh whose every edge has two triangles that run along it in opposite directions; an author may say otherwise.
- **Copies:** a Cutter that a `Copies` node or something above it names cuts the crowd where it stands; one that lies below a copied child is each copy's own.
- **Refused by name until built:** drawings, cards and labels below a node that is cut, and densities, for which a cut is a shorter stretch of the ray in the same formula. More than four Cutters on one surface.

## Notes for the builders (advice)

- *The nearest hit that is left does not tell whether there is a face.* A ray may leave the cutter inside the skin and meet the heart next, from outside: the face is the skin's. Each cut body has to be asked at the end of the ray's stretch. Candidates: a count for each body of what lies behind that point, made in one pass over the cut bodies; or a ray from the face, in the tiles where a cutter's surface is seen.
- *Rays* (shadows, sky, mirrors) meet a cut body as something not opaque: a hit inside a cutter is passed over. A shadow needs no more, since a ray that starts in the open and enters a body by its cut face still meets that body's far side. A mirrored ray needs the face too.
- *Blur:* a cut face lies where the cutter is and ends where the body does, so in the 3D picture's table of poses it goes by its cutter's. A body under a moving cutter counts as a moving one for the light that is kept.
- *What is kept* (shadows, key views, a room's light) has the cutters among its inputs.

## What an author writes (names are `C3`'s to settle)

```python
cut = P.CutPlane(normal=P.RIGHT)                  # takes away what lies to the right
heart.cut_by(cut, inside="#a33a3a")
scene.play(cut.animate.shift(2 * P.LEFT), run_time=3)
housing.cut_by(P.CutBox(size=3).move_to(corner))  # a quarter gone; the gears are no part of `housing` and stay whole
```

## Judged by

- Balls in one another, a torus and a cube, cut by each of the four shapes: faces and rings have the areas of the closed forms, at every angle of the camera.
- A body cut here beside the same body modelled already cut, both by the exact renderer and by the engine: the same picture, its shadows and mirror images included.
- An imported model that nobody has tuned for, with a plane sweeping through it, looked at in motion; its frames drawn alone equal the film's.
- Frame time with and without the cut, for a body of a thousand triangles and one of a million.
