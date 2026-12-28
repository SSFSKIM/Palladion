# Modelling by script

Design page of `palladion-reference-sources`, 2026-12-28. Status: being built on `modelling`, words as `C3` read them (28 December).

## What it is for

A script that wants more than a ready-made solid has numpy. In the second wide round (`origin/c11/wide-2`) four of twelve authors each wrote, from nothing, shapes melted together by distance and a mesher for them; five wrote tubes and their frames; six their own noise. What they got looks like what an hour buys: knife edges, one smoothness everywhere, no trace of use. The statue's author: "The guide has nothing for sculpting."

Made things, land and stone are what a script does better than a bought or generated model: true axes, clean edges, small, and changed by a number. People, animals and plants stay with the library and the generator.

The primitive is one: **a solid whose form is worked out from other solids when the scene is built.** What comes out is an ordinary closed `P.Mesh`, so it is moved, cut, copied, scattered on, worn and lit as any other, and may go into the next operation. Nothing is added to the package's format or to the renderer.

## What a script says

```python
# A cast bracket: a block with a fillet where the post stands on it, a hole with a rounded rim
base = P.Box(.20, .12, .02, bevel=.002)
post = P.Cylinder(.03, .10, bevel=.002).shift(.05 * P.OUT)
bracket = P.Difference(P.Union(base, post, inner_radius=.012), P.Cylinder(.018, .3), bevel=.0015, color="#8d9196", metalness=1, roughness=.35)

# A statue's head, of soft masses
head = P.Union(P.Sphere((0, 0, 1.7), .11), P.Sphere((0, -.05, 1.63), .08), P.Tube([(0, 0, 1.4), (0, .01, 1.6)], (.06, .055)), inner_radius=.04)

# A frame round a door, a horn
trim = P.Extrusion(profile, along=[(0, 0, 0), (0, 0, 2.1), (.9, 0, 2.1), (.9, 0, 0)])
horn = P.Extrusion(P.Circle(.1), along=curve, size=lambda s: 1 - .8 * s, turn=lambda s: P.PI * s)

# Stone, plaster, beaten metal: a relief on any solid
boulder = P.Relief(P.Sphere(radius=1), "rock", seed=4, color="#8d8578", roughness=.9)
wall    = P.Relief(P.Box(4, .3, 3, bevel=.02), "plaster", height=.004)
coin    = P.Relief(P.Cylinder(1, .1, bevel=.02), lambda r: .03 * P.noise(r.place, .4, "cells"))

# Used things: bare edges, dirt in the hollows, dust on what faces up
crate = P.Weathered(P.Box(1, 1, 1, bevel=.02), "painted metal", color="#3b6f5c", wear=.5, dirt=.4)
bronze = P.Weathered(head, "bronze")

# Land that water has run over
hills = P.Terrain(400, 400, 60, kind="mountains", rain=.6, seed=3)
trees = P.Rows.on(hills, 4000, gap=2, up=P.OUT, where=lambda r: r.normal[2] > .8)
hut.move_to(hills.point_at(20, -40), aligned_edge=P.IN)                 # hills(20, -40) is how high it lies there
```

- **`P.Union`, `P.Difference`, `P.Intersection`** are the words for flat shapes already, `inner_radius` among them, and mean the same of solids. What they are given decides. `bevel=` rounds the edge that the cut makes, as it rounds a box's.
- **`P.Rounded(solid, radius)`** rounds all outer edges of any closed solid, a model's too. `bevel=` on a `Cylinder` and a `Cone` is exact and costs less.
- **What goes in** is taken as it stands on that line, isn't drawn unless it is added, and may change later without effect. One that has no one form is refused by name: what follows a value, bends (`bent_by`), is rigged or simulated, changes its points, is cut open, or is an open sheet. What was made bends, carries rows and marks, and is cut open like any solid. `cut_by` is the other cut: live, sharp, and moving as the scene plays.
- **Colours:** a union keeps on each part the colour of the solid it came from, gone over into one another as the seam does; where something was cut out one sees the `inside=` of what it was cut from. What is stated on the result wins. They go on through groups and further cuts. Gloss and metal are one for the whole, the first solid's: a mesh has one of each. `P.Weathered` says its colour itself, and is laid on last: a solid made of a worn one is refused, for wear goes by the form that it was read from.
- **`P.Terrain`** is asked like a field, `hills(x, y)`, and things are strewn on it by `P.Rows.on`.
- Ropes, cloth, broken things and what is strewn have their own words (`P.Rope`, `P.Cloth`, `P.Shards`, `P.Rows.on`); pieces and rows take these solids.
- **`finest=`** is the size in metres of the finest thing the mesh shows. Without it, it follows the smallest radius or relief asked for, held so that the mesh stays at about half a million triangles or fewer.
- **`P.noise(places, size, kind=)`** gives numbers for an array of places, for authors who shape points themselves. The soft one is number for number a shader's `noise`, so that a colour can follow a relief.

## How

*Distance.* Every solid answers `depth_at` ([inside a body](2026-12-25-inside-a-body.md)): by a formula or, of triangles, by the tree and winding numbers in `cpp/eval/depth.cpp`. An operation is arithmetic on those numbers; the seam is a smooth minimum whose width is chosen so that two walls at a right angle meet in what looks like the stated radius.

*Mesh.* Coarse cells that the skin may go through are divided until they are `finest` wide; each last cell gets one point, where the planes of the skin about it meet (dual contouring, Ju and others 2002), so that edges that should be sharp are, and a face for each cell edge that is crossed. Normals are the distance's own slope, not the triangles'.

*Relief* moves the points of such a mesh along their normals by a sum of noises, large ones first, each held back where the one before says so. The sharp edges of what goes in are rounded first by about the relief's height: no rough thing has any, and points moved to both sides of one would run through each other.

*Wear* is read from the form: how convex or hollow each point is at a few sizes (from the distance just inside and outside of the skin), how open it is (from the distance further out, at four sizes), which way it faces. The mesh carries three numbers a point as its colours, and one shader makes the look from them and from noise finer than any mesh. Paint, metal and stone lose their skin where they rub; planed wood and nothing else is polished there instead, darker and smoother, and has its year's rings about a pith that lies outside the board, and fibres of their true size, in metres.

*Land* is a height field. While it rises, rivers cut in by how much runs in them and how steep they are (the implicit solution of Braun and Willett 2013, every hollow drained as by Barnes and others 2014), first on a lattice of some 60 cells and then on each twice as fine, so that large valleys and small ones hang together. Then rain carries loose ground (Beyer 2015), and what is too steep slides. A water layer (Mei and others 2007) would add lakes and broad fans, at many times the cost.

*A sweep* carries its section without turning (`tubes.frames`: Wang and others 2008), gives a ring's leftover turn back along its length, and mitres corners by sliding the section along the way onto the plane between its two directions.

## What must be true

- A result is closed wherever what went in is, faces outwards, and has no triangle turned over.
- The same script gives the same bytes; a seed is stated or 0.
- What is asked for is what is seen: a radius of .01 measures .01 on the mesh, to a tenth.
- A result takes seconds at most as it comes, and nothing when nothing changed.

## Limits

These are forms for the whole scene. One that must change its form as it plays goes by `bent_by` or by samples. A part thinner than `finest` may be lost, and the build says so. A sweep whose way both turns and climbs in one corner can't keep `up=` through it and is refused there, as is a bend tighter than its shape is wide.
